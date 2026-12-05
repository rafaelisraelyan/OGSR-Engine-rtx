struct CelestialPipelines
{
    ComPtr<ID3D12PipelineState> bake, lookup, disk, compose, ap, moonDisk, moonPortrait, stars;
};

void DrawCelestialFrame(Renderer& renderer, ID3D12RootSignature* layout, const CelestialPipelines& pipelines,
    const TransportFixture& fixture, Grid grid, ID3D12Resource* tau, ID3D12Resource* multiple,
    const celestial::State& state, double height, UINT width, UINT heightPx, const std::string& name,
    const std::filesystem::path& directory, std::ostream& csv, const celestial::MoonState* moon = nullptr,
    const BinnedStars* stars = nullptr, double celestialMicros = 0, double binMicros = 0, float backgroundVisibility = 1)
{
    constexpr UINT skyWidth = 192, skyHeight = 128, skyLayers = 8, portrait = 64*64;
    const UINT passes = stars ? 11 : moon ? 10 : 5;
    auto* device = renderer.Device();
    const UINT count = width*heightPx;
    const UINT apOffset = (stars ? 6 : moon ? 5 : 3)*count;
    const UINT64 bytes = UINT64(apOffset+(moon ? 2+portrait : 1))*sizeof(Diagnostic);
    const auto input = Buffer(device, (moon ? 4 : 2)*sizeof(Input), D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ);
    const auto output = Buffer(device, bytes, D3D12_HEAP_TYPE_DEFAULT,
        D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    const auto readback = Buffer(device, bytes+2*passes*sizeof(UINT64),
        D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST);
    const auto sky = Texture(device, skyWidth, skyHeight, skyLayers);
    auto packed = PackMedium(fixture.medium);
    packed.planet.z = float(height);
    packed.sun = Pack(state.toSun, fixture.medium.g);
    const double az = ((double(width/2)+.5)/width-.5)*2*std::numbers::pi;
    const double el = std::numbers::pi*(.5-(double(heightPx/3)+.5)/heightPx*.75);
    packed.view = Pack({std::cos(el)*std::cos(az), std::sin(el), std::cos(el)*std::sin(az)}, fixture.medium.homogeneous);
    std::array<Input, 4> rays{packed, packed, packed, packed};
    rays[1].sun = Pack({std::hypot(state.toSun.x, state.toSun.z), state.toSun.y, 0.0}, fixture.medium.g);
    if (moon)
    {
        rays[2].sun = Pack(moon->toMoon, fixture.medium.g);
        rays[2].irradiance = Pack(celestial::LunarIrradiance(fixture.medium.irradiance, *moon));
        rays[3] = rays[2];
        rays[3].sun = Pack({std::hypot(moon->toMoon.x, moon->toMoon.z), moon->toMoon.y, 0.0}, fixture.medium.g);
    }
    const size_t inputBytes = (moon ? 4 : 2)*sizeof(Input);
    const D3D12_RANGE noRead{0,0};
    void* map = nullptr;
    ThrowIfFailed(input->Map(0, &noRead, &map), "Map celestial inputs");
    std::memcpy(map, rays.data(), inputBytes);
    input->Unmap(0, nullptr);
    ComPtr<ID3D12Resource> starSamples, starRanges;
    if (stars)
    {
        const auto upload = [&](const void* data, size_t size)
        {
            auto resource = Buffer(device, size, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ);
            ThrowIfFailed(resource->Map(0, &noRead, &map), "Map star upload");
            std::memcpy(map, data, size);
            resource->Unmap(0, nullptr);
            return resource;
        };
        starSamples = upload(stars->samples.data(), stars->samples.size()*sizeof(Float4));
        starRanges = upload(stars->ranges.data(), stars->ranges.size()*sizeof(StarRange));
    }

    D3D12_DESCRIPTOR_HEAP_DESC desc{};
    desc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    desc.NumDescriptors = 4;
    desc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    ComPtr<ID3D12DescriptorHeap> descriptors;
    ThrowIfFailed(device->CreateDescriptorHeap(&desc, IID_PPV_ARGS(&descriptors)), "Create celestial descriptors");
    const auto stride = device->GetDescriptorHandleIncrementSize(desc.Type);
    const auto cpu = descriptors->GetCPUDescriptorHandleForHeapStart().ptr;
    const auto gpu = descriptors->GetGPUDescriptorHandleForHeapStart().ptr;
    device->CreateShaderResourceView(tau, nullptr, {cpu});
    device->CreateShaderResourceView(multiple, nullptr, {cpu+stride});
    device->CreateShaderResourceView(sky.Get(), nullptr, {cpu+2*stride});
    device->CreateUnorderedAccessView(sky.Get(), nullptr, nullptr, {cpu+3*stride});
    D3D12_QUERY_HEAP_DESC timer{};
    timer.Type = D3D12_QUERY_HEAP_TYPE_TIMESTAMP;
    timer.Count = 2*passes;
    ComPtr<ID3D12QueryHeap> queries;
    ThrowIfFailed(device->CreateQueryHeap(&timer, IID_PPV_ARGS(&queries)), "Create celestial timestamps");
    UINT64 frequency = 0;
    ThrowIfFailed(renderer.Queue()->GetTimestampFrequency(&frequency), "Celestial timestamp frequency");
    if (!frequency)
        Fail("Celestial timestamp frequency is zero");

    renderer.ExecuteImmediate([&](ID3D12GraphicsCommandList* list)
    {
        ID3D12DescriptorHeap* heaps[]{descriptors.Get()};
        list->SetDescriptorHeaps(1, heaps);
        list->SetComputeRootSignature(layout);
        list->SetComputeRootUnorderedAccessView(1, output->GetGPUVirtualAddress());
        const UINT tauOptions[]{TauWidth, TauHeight, 0, 0};
        const Options multipleOptions{grid.width, grid.height, 0, 0, 0, 0,
            float(fixture.groundAlbedo), MinSeriesDenominator};
        const UINT dimensions[]{skyWidth, skyHeight, width, heightPx};
        UINT batch[]{0, count, 96, 0};
        std::array<Float4, 3> celestialOptions{};
        celestialOptions[0] = {float(std::sin(celestial::SolarAngularRadius)),
            float(celestial::DiskProjectedSolidAngle(celestial::SolarAngularRadius)), 1, stars ? backgroundVisibility : 0};
        if (moon)
        {
            celestialOptions[1] = Pack(moon->toMoon, std::sin(moon->angularRadius));
            celestialOptions[2] = Pack(moon->moonToSun, celestial::LunarDiffuseAlbedo);
        }
        list->SetComputeRoot32BitConstants(2, 4, batch, 0);
        list->SetComputeRoot32BitConstants(3, 4, tauOptions, 0);
        list->SetComputeRoot32BitConstants(4, 8, &multipleOptions, 0);
        list->SetComputeRoot32BitConstants(11, 4, dimensions, 0);
        list->SetComputeRoot32BitConstants(12, 12, celestialOptions.data(), 0);
        list->SetComputeRootDescriptorTable(5, {gpu});
        list->SetComputeRootDescriptorTable(8, {gpu+stride});
        list->SetComputeRootDescriptorTable(10, {gpu+3*stride});
        list->SetComputeRootShaderResourceView(0, input->GetGPUVirtualAddress()+sizeof(Input));
        list->SetPipelineState(pipelines.bake.Get());
        list->EndQuery(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 0);
        list->Dispatch(DispatchGroupCount(skyWidth,8), DispatchGroupCount(skyHeight,8), 2);
        TransitionResource(list, sky.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
            D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        list->EndQuery(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 1);
        list->SetComputeRootShaderResourceView(0, input->GetGPUVirtualAddress());
        list->SetComputeRootDescriptorTable(9, {gpu+2*stride});
        TransitionResource(list, output.Get(), D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        const auto pass = [&](ID3D12PipelineState* pso, UINT first, UINT size, UINT slot)
        {
            batch[0] = first;
            batch[1] = size;
            list->SetComputeRoot32BitConstants(2, 4, batch, 0);
            list->SetPipelineState(pso);
            list->EndQuery(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 2*slot);
            list->Dispatch(DispatchGroupCount(size,32), 1, 1);
            InsertUavBarrier(list, output.Get());
            list->EndQuery(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 2*slot+1);
        };
        pass(pipelines.lookup.Get(), 0, count, 1);
        pass(pipelines.disk.Get(), count, count, 2);
        if (moon)
        {
            TransitionResource(list, sky.Get(), D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,
                D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
            list->SetComputeRootShaderResourceView(0, input->GetGPUVirtualAddress()+3*sizeof(Input));
            list->SetPipelineState(pipelines.bake.Get());
            list->EndQuery(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 10);
            list->Dispatch(DispatchGroupCount(skyWidth,8), DispatchGroupCount(skyHeight,8), 2);
            TransitionResource(list, sky.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
                D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
            list->EndQuery(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 11);
            list->SetComputeRootShaderResourceView(0, input->GetGPUVirtualAddress()+2*sizeof(Input));
            pass(pipelines.lookup.Get(), 3*count, count, 6);
            list->SetComputeRootShaderResourceView(0, input->GetGPUVirtualAddress());
            pass(pipelines.moonDisk.Get(), 4*count, count, 7);
            pass(pipelines.moonPortrait.Get(), apOffset+2, portrait, 9);
        }
        if (stars)
        {
            list->SetComputeRootShaderResourceView(13, starSamples->GetGPUVirtualAddress());
            list->SetComputeRootShaderResourceView(14, starRanges->GetGPUVirtualAddress());
            pass(pipelines.stars.Get(), 5*count, count, 10);
        }
        pass(pipelines.compose.Get(), 2*count, count, 3);
        celestialOptions = {};
        list->SetComputeRoot32BitConstants(12, 12, celestialOptions.data(), 0);
        pass(pipelines.ap.Get(), apOffset, 1, 4);
        if (moon)
        {
            list->SetComputeRootShaderResourceView(0, input->GetGPUVirtualAddress()+2*sizeof(Input));
            pass(pipelines.ap.Get(), apOffset+1, 1, 8);
        }
        TransitionResource(list, output.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
        list->CopyBufferRegion(readback.Get(), 0, output.Get(), 0, bytes);
        list->ResolveQueryData(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 0, 2*passes, readback.Get(), bytes);
    }, "celestial frame with fixed medium dependencies");

    const D3D12_RANGE read{0, SIZE_T(bytes+2*passes*sizeof(UINT64))};
    ThrowIfFailed(readback->Map(0, &read, &map), "Map celestial readback");
    const auto* data = static_cast<const char*>(map);
    const std::vector<char> capture(data,data+bytes);
    std::vector<UINT64> ticks(2*passes);
    std::memcpy(ticks.data(), data+bytes, ticks.size()*sizeof(UINT64));
    readback->Unmap(0, &noRead);
    Write(directory/(name+".celestial.f32"), capture.data(), capture.size());
    Write(directory/(name+".input.f32"), rays.data(), inputBytes);
    const auto memory = [&](ID3D12Resource* resource) {
        const auto d = resource->GetDesc();
        return device->GetResourceAllocationInfo(0, 1, &d).SizeInBytes;
    };
    csv << name << ',' << fixture.name << ',' << state.time.sampledMs << ',' << state.toSun.x << ','
        << state.toSun.y << ',' << state.toSun.z << ',' << state.sunElevation/envsun::Radians << ',' << height
        << ',' << width << ',' << heightPx << ',' << width/2 << ',' << heightPx/3 << ','
        << memory(tau)+memory(multiple)+memory(sky.Get())+memory(output.Get()) << ','
        << memory(input.Get())+memory(readback.Get())+(stars ? memory(starSamples.Get())+memory(starRanges.Get()) : 0);
    for (const auto tick : ticks)
        csv << ',' << tick;
    csv << ',' << frequency;
    if (moon)
        csv << ',' << moon->toMoon.x << ',' << moon->toMoon.y << ',' << moon->toMoon.z << ','
            << moon->illuminatedFraction << ',' << moon->lambertPhase << ',' << moon->angularRadius;
    if (stars)
        csv << ',' << celestialMicros << ',' << binMicros << ',' << stars->samples.size() << ',' << stars->visibleFlux
            << ',' << backgroundVisibility;
    csv << '\n';
    if (!csv)
        Fail("Write celestial frame metadata");
}

void ProbeCelestial(Renderer& renderer, ID3D12RootSignature* layout, const CelestialPipelines& pipelines,
    const TransportFixture& fixture, Grid grid, ID3D12Resource* tau, ID3D12Resource* multiple,
    const std::filesystem::path& directory)
{
    const auto filename = directory/"celestial.csv";
    const bool first = !std::filesystem::exists(filename);
    std::ofstream csv(filename, std::ios::app);
    csv << std::setprecision(15);
    const bool lunar = bool(pipelines.moonDisk);
    const bool unified = bool(pipelines.stars);
    if (first)
    {
        csv << "case,medium,sampled_ms,sun_x,sun_y,sun_z,elevation_deg,height_km,width,height,pick_x,pick_y,"
            "default_bytes,cpu_visible_bytes,bake_start,bake_end,lookup_start,lookup_end,disk_start,disk_end,"
            "compose_start,compose_end,ap_start,ap_end";
        if (lunar)
            csv << ",moon_bake_start,moon_bake_end,moon_lookup_start,moon_lookup_end,moon_disk_start,moon_disk_end,"
                "moon_ap_start,moon_ap_end,portrait_start,portrait_end";
        if (unified)
            csv << ",stars_start,stars_end";
        csv << ",frequency";
        if (lunar)
            csv << ",moon_x,moon_y,moon_z,moon_fraction,moon_lambert,moon_radius";
        if (unified)
            csv << ",celestial_us,bin_us,star_samples,visible_flux,visibility";
        csv << '\n';
    }
    constexpr uint64_t base = uint64_t((std::chrono::sys_days(std::chrono::year{2012}/8/3)-celestial::Epoch).count())*
        envsun::DayMilliseconds;
    const auto timeAt = [&](uint64_t ms, uint64_t frame) {
        return celestial::TimeSample{base+ms, base+ms, frame, 1, 1, 1, false, celestial::Discontinuity::None};
    };
    if (unified)
    {
        using Clock = std::chrono::steady_clock;
        using Micros = std::chrono::duration<double, std::micro>;
        const auto render = [&](celestial::TimeSample time, const std::string& name, UINT width, double height,
            std::optional<Vec3> sunFixture = {}, bool alignStar = false, float visibility = 1.0f)
        {
            const auto start = Clock::now();
            const auto sun = sunFixture ? celestial::Capture(time, celestial::SolarSource::DirectionFixture, *sunFixture)
                                        : celestial::CaptureSun01(time);
            const auto state = celestial::CaptureUnified(*sun);
            const auto end = Clock::now();
            if (!state)
                Fail("Invalid unified celestial snapshot");
            const UINT rows = width*9/20;
            const auto stars = BinStars(*state, fixture.medium, height, width, rows, alignStar);
            const auto binTime = Micros(Clock::now()-end).count();
            DrawCelestialFrame(renderer, layout, pipelines, fixture, grid, tau, multiple, state->sun, height,
                width, rows, name, directory, csv, &state->moon, &stars, Micros(end-start).count(), binTime, visibility);
        };
        if (std::string_view(fixture.name) == "vacuum")
        {
            auto time = timeAt(0,1);
            render(time,"stars_vacuum_160",160,0);
            render(time,"stars_vacuum_320",320,0);
            time.discontinuity = celestial::Discontinuity::Seek;
            time.timeEpoch++;
            render(time,"stars_seek_160",160,0);
            render(time,"stars_masked_160",160,0,{},false,0);
            render(time,"stars_occulted_160",160,0,{},true);
        }
        else
        {
            constexpr std::array<unsigned, 15> minutes{255, 300, 345, 361, 397, 540, 840, 1110,
                1290, 1327, 1380, 1440, 1570, 1740, 1801};
            for (size_t i = 0; i < minutes.size(); ++i)
                render(timeAt(minutes[i]*60000u,i+1),"unified_"+std::to_string(minutes[i]),160,.002);
            render(timeAt(15ull*envsun::DayMilliseconds,16),"deep_night",160,.002,Direction(-24,90));
            render(timeAt(0,17),"moonlit_twilight",160,.002,Direction(-16,90));
        }
        return;
    }
    if (lunar)
    {
        if (std::string_view(fixture.name) == "earth_ground")
            for (unsigned frame = 0; frame < 15; ++frame)
            {
                const auto time = timeAt((uint64_t(frame/5)*1440+(frame%5)*330)*60000, frame+1);
                const auto sun = celestial::CaptureSun01(time);
                const auto moon = celestial::CaptureMoon(*sun);
                if (!moon)
                    Fail("Invalid lunar timestamp");
                DrawCelestialFrame(renderer, layout, pipelines, fixture, grid, tau, multiple, *sun,
                    .002, 160, 72, "lunar_time_"+std::to_string(frame), directory, csv, &*moon);
            }
        else
            for (unsigned i = 0; i < 8; ++i)
            {
                const double phase = std::numbers::pi*(1.0-i/4.0);
                const auto centre = Direction(30, 0);
                const auto light = centre*(-std::cos(phase))+Vec3{std::sin(phase),0,0};
                const auto moon = celestial::MoonGeometry(centre*380000, light*149597870.7+centre*380000);
                const auto sun = celestial::Capture(timeAt(0, i+1), celestial::SolarSource::DirectionFixture, light);
                DrawCelestialFrame(renderer, layout, pipelines, fixture, grid, tau, multiple, *sun,
                    0, 160, 72, "lunar_phase_"+std::to_string(i), directory, csv, &moon);
            }
        return;
    }
    if (std::string_view(fixture.name) != "vacuum")
    {
        constexpr std::array<unsigned, 12> minutes{255, 300, 345, 397, 540, 840, 1110, 1290, 1320, 1380, 1440, 1740};
        for (size_t i = 0; i < minutes.size(); ++i)
        {
            const auto state = celestial::CaptureSun01(timeAt(minutes[i]*60000u, i+1));
            if (!state)
                Fail("Invalid celestial day sequence");
            DrawCelestialFrame(renderer, layout, pipelines, fixture, grid, tau, multiple, *state,
                .002, 160, 72, "day_"+std::to_string(minutes[i]), directory, csv);
        }
    }
    struct Case { const char* name; double elevation; };
    constexpr double radius = celestial::SolarAngularRadius/envsun::Radians;
    constexpr std::array<Case, 8> cases{{{"clear_disk", 5}, {"touch_low", radius}, {"half", 0},
        {"touch_high", -radius}, {"hidden", -radius-.08}, {"civil", -6}, {"nautical", -12}, {"astronomical", -18}}};
    for (size_t i = 0; i < cases.size(); ++i)
    {
        if (std::string_view(fixture.name) == "vacuum" && i > 4)
            break;
        const auto& item = cases[i];
        const auto state = celestial::Capture(timeAt(0, i+1), celestial::SolarSource::DirectionFixture,
            Direction(item.elevation, -90.02));
        if (!state)
            Fail("Invalid celestial disk fixture");
        for (const UINT width : {160u,320u})
        {
            if (width == 320 && i > 4)
                continue;
            DrawCelestialFrame(renderer, layout, pipelines, fixture, grid, tau, multiple, *state,
                0, width, width*9/20, std::string(fixture.name)+"_"+item.name+"_"+std::to_string(width), directory, csv);
        }
    }
}
