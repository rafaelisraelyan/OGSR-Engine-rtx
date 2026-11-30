void ProbeTwilight(Renderer& renderer, ID3D12RootSignature* layout, ID3D12PipelineState* pso,
    const TransportFixture& fixture, Grid grid, ID3D12Resource* tau, ID3D12Resource* multiple,
    const std::filesystem::path& directory)
{
    constexpr std::array<double, 7> elevations{5, 0, -2, -3, -6, -7, -12};
    struct View { double elevation, azimuth, height, length; };
    constexpr std::array<View, 6> views{{{90, 0, .002, 60}, {8, 90, .002, 255},
        {0, 90, .002, 650}, {0, -90, .002, 650}, {-.4, -90, 1, 650}, {0, 0, .002, .000001}}};
    constexpr std::array<UINT, 4> steps{24, 48, 96, 192};
    constexpr UINT count = UINT(elevations.size()*views.size());
    constexpr UINT passes = 2*UINT(steps.size());
    constexpr UINT64 bytes = UINT64(count)*passes*sizeof(Diagnostic);
    auto* device = renderer.Device();
    std::array<Input, count> rays{};
    size_t i = 0;
    for (const double elevation : elevations)
        for (const auto& view : views)
        {
            auto ray = PackMedium(fixture.medium);
            ray.planet.z = float(view.height);
            ray.planet.w = float(view.length);
            ray.sun = Pack(Direction(elevation, 90), fixture.medium.g);
            ray.view = Pack(Direction(view.elevation, view.azimuth), fixture.medium.homogeneous);
            rays[i++] = ray;
        }
    const auto upload = Buffer(device, sizeof(rays), D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ);
    const auto output = Buffer(device, bytes, D3D12_HEAP_TYPE_DEFAULT,
        D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    const auto readback = Buffer(device, bytes+2*passes*sizeof(UINT64),
        D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST);
    const D3D12_RANGE noRead{0, 0};
    void* map = nullptr;
    ThrowIfFailed(upload->Map(0, &noRead, &map), "Map twilight upload");
    std::memcpy(map, rays.data(), sizeof(rays));
    upload->Unmap(0, nullptr);

    D3D12_DESCRIPTOR_HEAP_DESC desc{};
    desc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    desc.NumDescriptors = 2;
    desc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    ComPtr<ID3D12DescriptorHeap> heap;
    ThrowIfFailed(device->CreateDescriptorHeap(&desc, IID_PPV_ARGS(&heap)), "Create twilight descriptors");
    const auto stride = device->GetDescriptorHandleIncrementSize(desc.Type);
    const auto cpu = heap->GetCPUDescriptorHandleForHeapStart().ptr;
    const auto gpu = heap->GetGPUDescriptorHandleForHeapStart().ptr;
    device->CreateShaderResourceView(tau, nullptr, {cpu});
    device->CreateShaderResourceView(multiple, nullptr, {cpu+stride});
    D3D12_QUERY_HEAP_DESC timer{};
    timer.Type = D3D12_QUERY_HEAP_TYPE_TIMESTAMP;
    timer.Count = 2*passes;
    ComPtr<ID3D12QueryHeap> queries;
    ThrowIfFailed(device->CreateQueryHeap(&timer, IID_PPV_ARGS(&queries)), "Create twilight timestamps");
    UINT64 frequency = 0;
    ThrowIfFailed(renderer.Queue()->GetTimestampFrequency(&frequency), "Twilight timestamp frequency");
    if (!frequency)
        Fail("Twilight timestamp frequency is zero");

    renderer.ExecuteImmediate([&](ID3D12GraphicsCommandList* list)
    {
        ID3D12DescriptorHeap* heaps[]{heap.Get()};
        list->SetDescriptorHeaps(1, heaps);
        list->SetComputeRootSignature(layout);
        list->SetPipelineState(pso);
        list->SetComputeRootShaderResourceView(0, upload->GetGPUVirtualAddress());
        list->SetComputeRootUnorderedAccessView(1, output->GetGPUVirtualAddress());
        const UINT lut[]{TauWidth, TauHeight, 0, 0};
        const Options options{grid.width, grid.height, 0, 0, 0, 0,
            float(fixture.groundAlbedo), MinSeriesDenominator};
        list->SetComputeRoot32BitConstants(3, 4, lut, 0);
        list->SetComputeRoot32BitConstants(4, 8, &options, 0);
        list->SetComputeRootDescriptorTable(5, {gpu});
        list->SetComputeRootDescriptorTable(8, {gpu+stride});
        TransitionResource(list, output.Get(), D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        for (UINT pass = 0; pass < passes; ++pass)
        {
            const UINT batch[]{pass*count, count, steps[pass%steps.size()], 0};
            const std::array<Float4, 3> fog{{{}, {}, {0, 0, 0, pass < steps.size() ? 1.f : 0.f}}};
            list->SetComputeRoot32BitConstants(2, 4, batch, 0);
            list->SetComputeRoot32BitConstants(12, 12, fog.data(), 0);
            list->EndQuery(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 2*pass);
            list->Dispatch(DispatchGroupCount(count, 32), 1, 1);
            InsertUavBarrier(list, output.Get());
            list->EndQuery(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 2*pass+1);
        }
        TransitionResource(list, output.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
        list->CopyBufferRegion(readback.Get(), 0, output.Get(), 0, bytes);
        list->ResolveQueryData(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 0, 2*passes, readback.Get(), bytes);
    }, "twilight AP regression");

    const D3D12_RANGE read{0, SIZE_T(bytes+2*passes*sizeof(UINT64))};
    ThrowIfFailed(readback->Map(0, &read, &map), "Map twilight results");
    const auto* data = static_cast<const char*>(map);
    const std::vector<char> capture(data, data+bytes);
    std::array<UINT64, 2*passes> ticks{};
    std::memcpy(ticks.data(), data+bytes, sizeof(ticks));
    readback->Unmap(0, &noRead);
    Write(directory/"twilight-inputs.f32", rays.data(), sizeof(rays));
    Write(directory/"twilight-rays.f32", capture.data(), capture.size());
    std::ofstream csv(directory/"twilight-timestamps.csv");
    csv << "pass,mode,steps,rays,start,end,frequency\n";
    for (UINT pass = 0; pass < passes; ++pass)
        csv << pass << ',' << (pass < steps.size() ? "single" : "full") << ','
            << steps[pass%steps.size()] << ',' << count << ',' << ticks[2*pass] << ','
            << ticks[2*pass+1] << ',' << frequency << '\n';
    if (!csv)
        Fail("Write twilight metadata");
}
