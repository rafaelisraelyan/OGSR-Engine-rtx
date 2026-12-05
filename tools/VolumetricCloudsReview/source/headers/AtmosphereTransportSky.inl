struct SkyPipelines
{
    ComPtr<ID3D12PipelineState> bake, direct, lookup;
};

struct SkyFrame { const char* name; double heightKm, sunElevation; };

void ProbeSkyFrame(Renderer& renderer, ID3D12RootSignature* layout, const SkyPipelines& pipelines,
    const TransportFixture& fixture, Grid multipleGrid, ID3D12Resource* tau, ID3D12Resource* multiple,
    const SkyFrame& frame, UINT w, UINT h, const std::filesystem::path& directory, std::ostream& csv)
{
    constexpr UINT layers = 8, frameWidth = 160, frameHeight = 72, rays = frameWidth*frameHeight+20;
    constexpr UINT queryCount = 6;
    constexpr UINT64 rayBytes = UINT64(rays)*2*sizeof(Diagnostic);
    constexpr UINT64 alignment = D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT;
    constexpr UINT64 textureOffset = (rayBytes + sizeof(UINT64)*queryCount + alignment - 1)/alignment*alignment;
    auto* device = renderer.Device();
    const auto input = Buffer(device, sizeof(Input), D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ);
    const auto output = Buffer(device, rayBytes, D3D12_HEAP_TYPE_DEFAULT,
        D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    const auto sky = Texture(device, w, h, layers);
    const auto skyDesc = sky->GetDesc();
    std::array<D3D12_PLACED_SUBRESOURCE_FOOTPRINT, layers> footprints{};
    UINT64 copyBytes = 0;
    device->GetCopyableFootprints(&skyDesc, 0, layers, textureOffset, footprints.data(), nullptr, nullptr, &copyBytes);
    const auto readback = Buffer(device, textureOffset+copyBytes, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST);
    auto packed = PackMedium(fixture.medium);
    packed.planet.z = float(frame.heightKm);
    packed.sun = Pack(Direction(frame.sunElevation, 90), fixture.medium.g);
    const D3D12_RANGE noRead{0, 0};
    void* map = nullptr;
    ThrowIfFailed(input->Map(0, &noRead, &map), "Map sky input");
    std::memcpy(map, &packed, sizeof(packed));
    input->Unmap(0, nullptr);

    D3D12_DESCRIPTOR_HEAP_DESC desc{};
    desc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    desc.NumDescriptors = 4;
    desc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    ComPtr<ID3D12DescriptorHeap> descriptors;
    ThrowIfFailed(device->CreateDescriptorHeap(&desc, IID_PPV_ARGS(&descriptors)), "Create sky descriptors");
    const auto stride = device->GetDescriptorHandleIncrementSize(desc.Type);
    const auto cpu = descriptors->GetCPUDescriptorHandleForHeapStart().ptr;
    const auto gpu = descriptors->GetGPUDescriptorHandleForHeapStart().ptr;
    device->CreateShaderResourceView(tau, nullptr, {cpu});
    device->CreateShaderResourceView(multiple, nullptr, {cpu+stride});
    device->CreateShaderResourceView(sky.Get(), nullptr, {cpu+2*stride});
    device->CreateUnorderedAccessView(sky.Get(), nullptr, nullptr, {cpu+3*stride});

    D3D12_QUERY_HEAP_DESC timer{};
    timer.Type = D3D12_QUERY_HEAP_TYPE_TIMESTAMP;
    timer.Count = queryCount;
    ComPtr<ID3D12QueryHeap> queries;
    ThrowIfFailed(device->CreateQueryHeap(&timer, IID_PPV_ARGS(&queries)), "Create sky timestamps");
    UINT64 frequency = 0;
    ThrowIfFailed(renderer.Queue()->GetTimestampFrequency(&frequency), "Sky timestamp frequency");
    if (!frequency)
        Fail("Sky timestamp frequency is zero");

    renderer.ExecuteImmediate([&](ID3D12GraphicsCommandList* list)
    {
        ID3D12DescriptorHeap* heaps[]{descriptors.Get()};
        list->SetDescriptorHeaps(1, heaps);
        list->SetComputeRootSignature(layout);
        list->SetComputeRootShaderResourceView(0, input->GetGPUVirtualAddress());
        list->SetComputeRootUnorderedAccessView(1, output->GetGPUVirtualAddress());
        const UINT tauOptions[]{TauWidth, TauHeight, 0, 0};
        const Options multipleOptions{multipleGrid.width, multipleGrid.height, 0, 0, 0, 0,
            float(fixture.groundAlbedo), MinSeriesDenominator};
        const UINT skyOptions[]{w, h, frameWidth, frameHeight};
        UINT batch[]{0, rays, 96, 0};
        list->SetComputeRoot32BitConstants(2, 4, batch, 0);
        list->SetComputeRoot32BitConstants(3, 4, tauOptions, 0);
        list->SetComputeRoot32BitConstants(4, 8, &multipleOptions, 0);
        list->SetComputeRoot32BitConstants(11, 4, skyOptions, 0);
        list->SetComputeRootDescriptorTable(5, {gpu});
        list->SetComputeRootDescriptorTable(8, {gpu+stride});
        list->SetComputeRootDescriptorTable(10, {gpu+3*stride});
        list->SetPipelineState(pipelines.bake.Get());
        list->EndQuery(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 0);
        list->Dispatch(DispatchGroupCount(w, 8), DispatchGroupCount(h, 8), 2);
        TransitionResource(list, sky.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
                           D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        list->EndQuery(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 1);

        TransitionResource(list, output.Get(), D3D12_RESOURCE_STATE_COMMON,
                           D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        list->SetPipelineState(pipelines.direct.Get());
        list->EndQuery(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 2);
        list->Dispatch(DispatchGroupCount(rays, 32), 1, 1);
        InsertUavBarrier(list, output.Get());
        list->EndQuery(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 3);

        list->SetPipelineState(pipelines.lookup.Get());
        list->SetComputeRootDescriptorTable(9, {gpu+2*stride});
        batch[0] = rays;
        list->SetComputeRoot32BitConstants(2, 4, batch, 0);
        list->EndQuery(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 4);
        list->Dispatch(DispatchGroupCount(rays, 32), 1, 1);
        TransitionResource(list, output.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
                           D3D12_RESOURCE_STATE_COPY_SOURCE);
        list->EndQuery(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 5);

        list->CopyBufferRegion(readback.Get(), 0, output.Get(), 0, rayBytes);
        list->ResolveQueryData(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 0, queryCount, readback.Get(), rayBytes);
        TransitionResource(list, sky.Get(), D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,
                           D3D12_RESOURCE_STATE_COPY_SOURCE);
        for (UINT layer = 0; layer < layers; ++layer)
        {
            D3D12_TEXTURE_COPY_LOCATION to{}, from{};
            to.pResource = readback.Get();
            to.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            to.PlacedFootprint = footprints[layer];
            from.pResource = sky.Get();
            from.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            from.SubresourceIndex = layer;
            list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
        }
    }, "sky generation, direct and lookup");

    const D3D12_RANGE read{0, SIZE_T(textureOffset+copyBytes)};
    ThrowIfFailed(readback->Map(0, &read, &map), "Map sky readback");
    const auto* data = static_cast<const char*>(map);
    const std::vector<char> rayData(data, data+rayBytes);
    std::array<UINT64, queryCount> ticks{};
    std::memcpy(ticks.data(), data+rayBytes, sizeof(ticks));
    const size_t rowBytes = w*sizeof(Float4);
    const size_t layerBytes = rowBytes*h;
    std::vector<char> tableData(layerBytes*layers);
    for (UINT layer = 0; layer < layers; ++layer)
        for (UINT y = 0; y < h; ++y)
            std::memcpy(tableData.data()+layer*layerBytes+y*rowBytes,
                data+footprints[layer].Offset+UINT64(y)*footprints[layer].Footprint.RowPitch, rowBytes);
    readback->Unmap(0, &noRead);
    const std::string name = std::string(frame.name)+"_"+std::to_string(w);
    Write(directory/(name+".sky.rgba32f"), tableData.data(), tableData.size());
    Write(directory/(name+".rays.f32"), rayData.data(), rayData.size());
    Write(directory/(name+".input.f32"), &packed, sizeof(packed));
    const auto allocation = device->GetResourceAllocationInfo(0, 1, &skyDesc).SizeInBytes;
    csv << name << ',' << fixture.name << ',' << frame.heightKm << ',' << frame.sunElevation
        << ',' << w << ',' << h << ',' << frameWidth << ',' << frameHeight << ',' << rays
        << ',' << layers << ',' << tableData.size() << ',' << allocation;
    for (const auto tick : ticks)
        csv << ',' << tick;
    csv << ',' << frequency << '\n';
    if (!csv)
        Fail("Write sky metadata");
}

void ProbeSky(Renderer& renderer, ID3D12RootSignature* layout, const SkyPipelines& pipelines,
    const TransportFixture& fixture, Grid grid, ID3D12Resource* tau, ID3D12Resource* multiple,
    const std::filesystem::path& directory)
{
    const auto table = directory/"sky.csv";
    const bool first = !std::filesystem::exists(table);
    std::ofstream csv(table, std::ios::app);
    csv << std::setprecision(10);
    if (first)
        csv << "case,medium,height_km,sun_degrees,lut_width,lut_height,image_width,image_height,rays,"
               "layers,bytes,allocation,bake_start,bake_end,direct_start,direct_end,lookup_start,lookup_end,frequency\n";
    const bool earth = std::string(fixture.name) == "earth_ground";
    const std::vector<SkyFrame> frames = earth ? std::vector<SkyFrame>{
        {"day", .002, 45}, {"sunset", .002, 0}, {"twilight", .002, -6},
        {"twilight_step_sun", .002, -5.95}, {"twilight_step_height", .0025, -6},
        {"high", 16, -6}} : std::vector<SkyFrame>{{"aerosol", .002, 0}};
    for (const auto& frame : frames)
        for (const UINT w : {96u, 192u})
            ProbeSkyFrame(renderer, layout, pipelines, fixture, grid, tau, multiple, frame,
                          w, w*2/3, directory, csv);
}
