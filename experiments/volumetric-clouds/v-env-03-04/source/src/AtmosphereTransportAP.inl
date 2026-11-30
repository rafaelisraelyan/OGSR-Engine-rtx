struct ApPipelines
{
    ComPtr<ID3D12PipelineState> bake, direct, lookup, compose;
};

void ProbeAp(Renderer& renderer, ID3D12RootSignature* layout, const ApPipelines& pipelines,
    const TransportFixture& fixture, Grid multipleGrid, ID3D12Resource* tau, ID3D12Resource* multiple,
    const std::filesystem::path& directory)
{
    constexpr UINT slices = 65, directions = 24, frameWidth = 96, frameHeight = 48;
    constexpr UINT count = frameWidth*frameHeight;
    auto* device = renderer.Device();
    constexpr std::array<double,10> lengths{0, .000001, .00001, .001, .2, 2, 5, 59, .1, .1};
    const std::string medium = fixture.name;
    const auto base = PackMedium(fixture.medium);
    const Float4 sigma{.06f,.04f,.025f,0};
    const Float4 source{.018f,.026f,.035f,0};
    const auto tableFile = directory/"ap.csv";
    const bool first = !std::filesystem::exists(tableFile);
    std::ofstream csv(tableFile, std::ios::app);
    csv << std::setprecision(10);
    if (first)
        csv << "case,width,height,slices,directions,query_count,sigma_r,sigma_g,sigma_b,j_r,j_g,j_b,base_j_r,base_j_g,base_j_b,"
            "atlas_bytes,atlas_allocation,bake_start,bake_end,direct_start,direct_end,lookup_start,lookup_end,frequency\n";

    for (bool fog : {false, true})
    {
        std::array<Float4,3> fogConstants{};
        if (fog)
            fogConstants = {sigma, source};
        if (medium == "dense")
            fogConstants[2] = {.013f,.078f,.041f,0};
        const std::string name = medium + (fog ? "_fog" : "_clear");
        const UINT total = count*2 + UINT(lengths.size()) + 2;
        const UINT64 viewBytes = UINT64(total)*sizeof(Diagnostic);
        constexpr UINT queryCount = 6;
        constexpr UINT64 alignment = D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT;
        const UINT64 atlasOffset = (viewBytes + queryCount*sizeof(UINT64) + alignment-1)/alignment*alignment;
        std::array<Input, 1+lengths.size()> packed{};
        packed.fill(base);
        for (auto& ray : packed)
        {
            ray.planet.z = .002f;
            ray.sun = Pack(Direction(5,90), fixture.medium.g);
        }
        for (size_t i = 0; i < lengths.size(); ++i)
            packed[i+1].planet.w = float(lengths[i]);
        packed[9].view = Pack({0,-1,0}, fixture.medium.homogeneous);
        packed[10].planet.z = 65.0f;

        const auto input = Buffer(device, sizeof(packed), D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ);
        const auto out = Buffer(device, viewBytes, D3D12_HEAP_TYPE_DEFAULT,
            D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
        const auto atlas = Texture(device, slices, directions, 2);
        const auto atlasDesc = atlas->GetDesc();
        std::array<D3D12_PLACED_SUBRESOURCE_FOOTPRINT,2> footprints{};
        UINT64 atlasBytes = 0;
        device->GetCopyableFootprints(&atlasDesc, 0, 2, atlasOffset, footprints.data(), nullptr, nullptr, &atlasBytes);
        const UINT64 readSize = atlasOffset+atlasBytes;
        const auto gpuRead = Buffer(device, readSize, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST);
        const D3D12_RANGE noRead{0,0};
        void* map = nullptr;
        ThrowIfFailed(input->Map(0, &noRead, &map), "Map AP queries");
        std::memcpy(map, packed.data(), sizeof(packed));
        input->Unmap(0, nullptr);

        D3D12_DESCRIPTOR_HEAP_DESC heapDesc{};
        heapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        heapDesc.NumDescriptors = 4;
        heapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        ComPtr<ID3D12DescriptorHeap> heap;
        ThrowIfFailed(device->CreateDescriptorHeap(&heapDesc, IID_PPV_ARGS(&heap)), "Create AP descriptors");
        const auto step = device->GetDescriptorHandleIncrementSize(heapDesc.Type);
        const auto cpu = heap->GetCPUDescriptorHandleForHeapStart().ptr;
        const auto gpu = heap->GetGPUDescriptorHandleForHeapStart().ptr;
        device->CreateShaderResourceView(tau, nullptr, {cpu});
        device->CreateShaderResourceView(multiple, nullptr, {cpu+step});
        device->CreateShaderResourceView(atlas.Get(), nullptr, {cpu+2*step});
        device->CreateUnorderedAccessView(atlas.Get(), nullptr, nullptr, {cpu+3*step});
        D3D12_QUERY_HEAP_DESC queryDesc{};
        queryDesc.Type = D3D12_QUERY_HEAP_TYPE_TIMESTAMP;
        queryDesc.Count = queryCount;
        ComPtr<ID3D12QueryHeap> queries;
        ThrowIfFailed(device->CreateQueryHeap(&queryDesc, IID_PPV_ARGS(&queries)), "Create AP timestamps");
        UINT64 frequency = 0;
        ThrowIfFailed(renderer.Queue()->GetTimestampFrequency(&frequency), "AP timestamp frequency");
        if (!frequency)
            Fail("AP timestamp frequency is zero");

        renderer.ExecuteImmediate([&](ID3D12GraphicsCommandList* list)
        {
            ID3D12DescriptorHeap* heaps[]{heap.Get()};
            list->SetDescriptorHeaps(1, heaps);
            list->SetComputeRootSignature(layout);
            list->SetComputeRootShaderResourceView(0, input->GetGPUVirtualAddress());
            list->SetComputeRootUnorderedAccessView(1, out->GetGPUVirtualAddress());
            UINT batch[]{0,count+UINT(lengths.size()),96,0};
            const UINT tauOptions[]{TauWidth,TauHeight,0,0};
            const Options multipleOptions{multipleGrid.width,multipleGrid.height,0,0,0,0,
                float(fixture.groundAlbedo),MinSeriesDenominator};
            const UINT dimensions[]{slices,directions,frameWidth,frameHeight};
            list->SetComputeRoot32BitConstants(2, 4, batch, 0);
            list->SetComputeRoot32BitConstants(3, 4, tauOptions, 0);
            list->SetComputeRoot32BitConstants(4, 8, &multipleOptions, 0);
            list->SetComputeRoot32BitConstants(11, 4, dimensions, 0);
            list->SetComputeRoot32BitConstants(12, 12, fogConstants.data(), 0);
            list->SetComputeRootDescriptorTable(5, {gpu});
            list->SetComputeRootDescriptorTable(8, {gpu+step});
            list->SetComputeRootDescriptorTable(10, {gpu+3*step});
            list->SetPipelineState(pipelines.bake.Get());
            list->EndQuery(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 0);
            list->Dispatch(DispatchGroupCount(slices,8), DispatchGroupCount(directions,8), 1);
            TransitionResource(list, atlas.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
                               D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
            list->EndQuery(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 1);

            TransitionResource(list, out.Get(), D3D12_RESOURCE_STATE_COMMON,
                               D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
            list->SetPipelineState(pipelines.direct.Get());
            list->EndQuery(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 2);
            list->Dispatch(DispatchGroupCount(batch[1],32),1,1);
            InsertUavBarrier(list, out.Get());
            list->EndQuery(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 3);
            batch[0] = batch[1];
            list->SetComputeRoot32BitConstants(2, 4, batch, 0);
            list->SetComputeRootDescriptorTable(9, {gpu+2*step});
            list->SetPipelineState(pipelines.lookup.Get());
            list->EndQuery(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 4);
            list->Dispatch(DispatchGroupCount(count,32),1,1);
            InsertUavBarrier(list, out.Get());
            list->EndQuery(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 5);
            list->SetPipelineState(pipelines.compose.Get());
            batch[0] = total-2;
            list->SetComputeRoot32BitConstants(2, 4, batch, 0);
            list->Dispatch(1,1,1);
            TransitionResource(list, out.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
                               D3D12_RESOURCE_STATE_COPY_SOURCE);
            list->CopyBufferRegion(gpuRead.Get(), 0, out.Get(), 0, viewBytes);
            list->ResolveQueryData(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 0, queryCount, gpuRead.Get(), viewBytes);
            TransitionResource(list, atlas.Get(), D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,
                               D3D12_RESOURCE_STATE_COPY_SOURCE);
            for (UINT layer = 0; layer < 2; ++layer)
            {
                D3D12_TEXTURE_COPY_LOCATION to{}, from{};
                to.pResource = gpuRead.Get();
                to.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
                to.PlacedFootprint = footprints[layer];
                from.pResource = atlas.Get();
                from.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
                from.SubresourceIndex = layer;
                list->CopyTextureRegion(&to,0,0,0,&from,nullptr);
            }
        }, "aerial perspective transport, atlas and composition");

        const D3D12_RANGE readRange{0,SIZE_T(readSize)};
        ThrowIfFailed(gpuRead->Map(0, &readRange, &map), "Map AP readback");
        const auto* readData = static_cast<const char*>(map);
        const std::vector<char> rays(readData, readData+viewBytes);
        std::array<UINT64,queryCount> ticks{};
        std::memcpy(ticks.data(), readData+viewBytes, sizeof(ticks));
        constexpr size_t rowBytes = slices*sizeof(Float4);
        constexpr size_t layerBytes = rowBytes*directions;
        std::array<char,2*layerBytes> atlasData{};
        for (UINT layer = 0; layer < 2; ++layer)
            for (UINT row = 0; row < directions; ++row)
                std::memcpy(atlasData.data()+layer*layerBytes+row*rowBytes,
                    readData+footprints[layer].Offset+UINT64(row)*footprints[layer].Footprint.RowPitch,rowBytes);
        gpuRead->Unmap(0, &noRead);
        Write(directory/(name+".ap.rgba32f"),atlasData.data(),atlasData.size());
        Write(directory/(name+".ap-rays.f32"),rays.data(),rays.size());
        Write(directory/(name+".ap-inputs.f32"),packed.data(),sizeof(packed));
        csv << name << ',' << frameWidth << ',' << frameHeight << ',' << slices << ',' << directions
            << ',' << lengths.size() << ',' << fogConstants[0].x << ',' << fogConstants[0].y << ',' << fogConstants[0].z
            << ',' << fogConstants[1].x << ',' << fogConstants[1].y << ',' << fogConstants[1].z
            << ',' << fogConstants[2].x << ',' << fogConstants[2].y << ',' << fogConstants[2].z
            << ',' << atlasData.size() << ',' << device->GetResourceAllocationInfo(0,1,&atlasDesc).SizeInBytes;
        for (const auto tick : ticks)
            csv << ',' << tick;
        csv << ',' << frequency << '\n';
        if (!csv)
            Fail("Write AP metadata");
    }
}
