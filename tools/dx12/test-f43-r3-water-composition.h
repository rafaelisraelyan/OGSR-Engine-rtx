#pragma once

// Стенд меняет только смещение воды и наличие карты World Distortion.
// Входы — аналитическая сцена с двумя подводными слоями, тонким силуэтом и берегом.
struct WaterCompositionProbe
{
    gamedistortion12::Renderer distortion;
    gamedistortion12::Frame frame;
    ComPtr<ID3D12Resource> depth, distortionTexture;
    ComPtr<ID3D12DescriptorHeap> dsvs, distortionSrv;
    D3D12_CPU_DESCRIPTOR_HANDLE dsv{}, readOnlyDsv{};
    ComPtr<ID3D12QueryHeap> timestamps;
    ComPtr<ID3D12Resource> timingReadback;
    uint64_t ticksPerSecond = 0;

    struct Outcome
    {
        std::vector<uint8_t> image;
        double waterMicroseconds = 0.0, worldMicroseconds = 0.0;
    };

    explicit WaterCompositionProbe(WarpScene& scene)
    {
        constexpr D3D12_INPUT_ELEMENT_DESC meshLayout[] = {
            {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
            {"NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
            {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 24, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
            {"BLENDINDICES", 0, DXGI_FORMAT_R32G32B32A32_UINT, 0, 32, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
            {"BLENDWEIGHT", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 48, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        };
        Require(distortion.Initialize(*scene.device.Get(), {meshLayout, static_cast<UINT>(std::size(meshLayout))}),
            "Initialize production World Distortion");
        D3D12_DESCRIPTOR_HEAP_DESC heap{D3D12_DESCRIPTOR_HEAP_TYPE_DSV, 2, D3D12_DESCRIPTOR_HEAP_FLAG_NONE, 0};
        Require(scene.device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(dsvs.GetAddressOf())), "Composition DSV heap");
        depth = scene.CreateTexture2D(kWidth, kHeight, 1, DXGI_FORMAT_R32_TYPELESS,
            D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL, D3D12_RESOURCE_STATE_DEPTH_WRITE);
        dsv = dsvs->GetCPUDescriptorHandleForHeapStart();
        readOnlyDsv = {dsv.ptr + scene.device->GetDescriptorHandleIncrementSize(heap.Type)};
        D3D12_DEPTH_STENCIL_VIEW_DESC view{};
        view.Format = DXGI_FORMAT_D32_FLOAT;
        view.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
        scene.device->CreateDepthStencilView(depth.Get(), &view, dsv);
        view.Flags = D3D12_DSV_FLAG_READ_ONLY_DEPTH;
        scene.device->CreateDepthStencilView(depth.Get(), &view, readOnlyDsv);

        heap = {D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 1, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, 0};
        Require(scene.device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(distortionSrv.GetAddressOf())), "Composition SRV heap");
        distortionTexture = scene.CreateTexture2D(2, 2, 1, DXGI_FORMAT_R8G8B8A8_UNORM);
        constexpr uint32_t maskPixels[] = {0xdc007fffu, 0xdc007fffu, 0xdc007fffu, 0xdc007fffu};
        Require(scene.allocator->Reset(), "Composition upload allocator");
        Require(scene.list->Reset(scene.allocator.Get(), nullptr), "Composition upload list");
        std::vector<ComPtr<ID3D12Resource>> upload;
        scene.UploadTexture2D(distortionTexture.Get(), 2, 2, DXGI_FORMAT_R8G8B8A8_UNORM, maskPixels, 8, upload);
        Require(scene.list->Close(), "Composition upload close");
        ID3D12CommandList* lists[] = {scene.list.Get()};
        scene.queue->ExecuteCommandLists(1, lists);
        scene.WaitGpu();
        scene.device->CreateShaderResourceView(distortionTexture.Get(), nullptr, distortionSrv->GetCPUDescriptorHandleForHeapStart());

        const D3D12_QUERY_HEAP_DESC timingDesc{D3D12_QUERY_HEAP_TYPE_TIMESTAMP, 3, 0};
        Require(scene.device->CreateQueryHeap(&timingDesc, IID_PPV_ARGS(timestamps.GetAddressOf())),
            "Create composition timestamp heap");
        Require(scene.queue->GetTimestampFrequency(&ticksPerSecond), "Read composition timestamp frequency");
        D3D12_HEAP_PROPERTIES readbackHeap{D3D12_HEAP_TYPE_READBACK};
        D3D12_RESOURCE_DESC buffer{};
        buffer.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        buffer.Width = 3 * sizeof(uint64_t);
        buffer.Height = buffer.DepthOrArraySize = buffer.MipLevels = buffer.SampleDesc.Count = 1;
        buffer.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        Require(scene.device->CreateCommittedResource(&readbackHeap, D3D12_HEAP_FLAG_NONE, &buffer,
            D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(timingReadback.GetAddressOf())),
            "Create composition timestamp readback");

        frame.identity.viewProjection = {1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
        frame.fogPlane[3] = 1.0f;
        auto& quad = frame.particles.quads.emplace_back();
        for (size_t i = 0; i < quad.size(); ++i)
            quad[i] = {(i & 1) ? 0.70f : -0.70f, i < 2 ? 0.50f : -0.90f, 0.1f, 0xffffffffu,
                (i & 1) ? 1.0f : 0.0f, i < 2 ? 0.0f : 1.0f};
        auto& draw = frame.draws.emplace_back();
        draw.state.cull = D3D12_CULL_MODE_NONE;
        draw.quadCount = 1;
    }

    static void Copy(WarpScene& scene, ID3D12Resource& source, ID3D12Resource& target, D3D12_RESOURCE_STATES targetState)
    {
        D3D12_RESOURCE_BARRIER barriers[] = {
            {D3D12_RESOURCE_BARRIER_TYPE_TRANSITION, D3D12_RESOURCE_BARRIER_FLAG_NONE},
            {D3D12_RESOURCE_BARRIER_TYPE_TRANSITION, D3D12_RESOURCE_BARRIER_FLAG_NONE},
        };
        barriers[0].Transition = {&source, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_SOURCE};
        barriers[1].Transition = {&target, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, targetState, D3D12_RESOURCE_STATE_COPY_DEST};
        scene.list->ResourceBarrier(2, barriers);
        scene.list->CopyResource(&target, &source);
        for (auto& barrier : barriers)
            std::swap(barrier.Transition.StateBefore, barrier.Transition.StateAfter);
        scene.list->ResourceBarrier(2, barriers);
    }

    Outcome Read(WarpScene& scene, ID3D12PipelineState& water, bool worldDistortion,
        uint32_t slot, uint32_t viewMode = 0u)
    {
        if (worldDistortion)
            Require(distortion.Prepare(*scene.device.Get(), slot, *scene.renderTarget.Get(), *depth.Get(), frame),
                "Prepare production World Distortion");

        scene.beforeWater = [&](D3D12_CPU_DESCRIPTOR_HANDLE rtv)
        {
            scene.list->OMSetRenderTargets(0, nullptr, FALSE, nullptr);
            Copy(scene, *scene.opaqueColorTex.Get(), *scene.renderTarget.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET);
            Copy(scene, *scene.opaqueDepthTex.Get(), *depth.Get(), D3D12_RESOURCE_STATE_DEPTH_WRITE);
            if (worldDistortion)
                distortion.SaveOpaqueDepth(*scene.list.Get(), slot, *depth.Get());
            D3D12_RESOURCE_BARRIER barrier{};
            barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            barrier.Transition = {depth.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                D3D12_RESOURCE_STATE_DEPTH_WRITE, D3D12_RESOURCE_STATE_DEPTH_READ};
            scene.list->ResourceBarrier(1, &barrier);
            scene.list->OMSetRenderTargets(1, &rtv, FALSE, &readOnlyDsv);
            scene.list->EndQuery(timestamps.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 0);
        };
        scene.afterWater = [&](D3D12_CPU_DESCRIPTOR_HANDLE rtv)
        {
            scene.list->EndQuery(timestamps.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 1);
            scene.list->OMSetRenderTargets(0, nullptr, FALSE, nullptr);
            D3D12_RESOURCE_BARRIER barrier{};
            barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            barrier.Transition = {depth.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                D3D12_RESOURCE_STATE_DEPTH_READ, D3D12_RESOURCE_STATE_DEPTH_WRITE};
            scene.list->ResourceBarrier(1, &barrier);
            if (worldDistortion)
            {
                const gamedistortion12::Renderer::Binding writer{&frame.draws.front(),
                    distortionSrv->GetGPUDescriptorHandleForHeapStart(), {}};
                Check(distortion.Record(*scene.list.Get(), slot, *scene.renderTarget.Get(), rtv, dsv, *distortionSrv.Get(),
                    frame, std::span(&writer, 1)) == 1, "Expected one production distortion writer");
                scene.list->OMSetRenderTargets(0, nullptr, FALSE, nullptr);
            }
            scene.list->EndQuery(timestamps.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 2);
            scene.list->ResolveQueryData(timestamps.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 0, 3, timingReadback.Get(), 0);
        };
        Outcome outcome{};
        outcome.image = scene.RenderAndReadback(&water, viewMode, 128u);
        scene.beforeWater = {};
        scene.afterWater = {};
        const D3D12_RANGE read{0, 3 * sizeof(uint64_t)}, noWrite{0, 0};
        uint64_t* ticks = nullptr;
        Require(timingReadback->Map(0, &read, reinterpret_cast<void**>(&ticks)), "Map composition timestamps");
        outcome.waterMicroseconds = double(ticks[1] - ticks[0]) * 1.0e6 / double(ticksPerSecond);
        outcome.worldMicroseconds = worldDistortion ? double(ticks[2] - ticks[1]) * 1.0e6 / double(ticksPerSecond) : 0.0;
        timingReadback->Unmap(0, &noWrite);
        return outcome;
    }
};

// Считываем ровно первый mip из архивной записи, уже опознанной в индексе VFS.
// Это позволяет проверить штатную текстуру без отдельного извлечения ассета.
void LoadWaterDistortionArchiveEntry(WarpScene& scene, const std::filesystem::path& path, uint64_t offset)
{
    std::ifstream archive(path, std::ios::binary);
    Check(bool(archive), "Open stock DuDv archive");
    Check(offset <= uint64_t(INT64_MAX), "Stock DuDv archive offset");
    archive.seekg(static_cast<std::streamoff>(offset));
    std::array<uint32_t, 32> dds{};
    archive.read(reinterpret_cast<char*>(dds.data()), sizeof(dds));
    Check(bool(archive) && dds[0] == 0x20534444 && dds[1] == 124 && dds[21] == 0x31545844,
        "Expected VFS water_dudv DDS BC1");
    const auto width = dds[4], height = dds[3];
    Check(width == 256 && height == 256, "Expected stock DuDv dimensions");
    const uint32_t rows = height / 4;
    const uint32_t pitch = width / 4 * 8;
    std::vector<uint8_t> blocks(rows * pitch);
    archive.read(reinterpret_cast<char*>(blocks.data()), blocks.size());
    Check(bool(archive), "Read stock BC1 top mip");
    scene.waterDistortionTex = scene.CreateTexture2D(width, height, 1, DXGI_FORMAT_BC1_UNORM);
    Require(scene.allocator->Reset(), "Reset stock BC1 allocator");
    Require(scene.list->Reset(scene.allocator.Get(), nullptr), "Reset stock BC1 list");
    std::vector<ComPtr<ID3D12Resource>> upload;
    scene.UploadTexture2D(scene.waterDistortionTex.Get(), width, rows, DXGI_FORMAT_BC1_UNORM, blocks.data(), pitch, upload);
    Require(scene.list->Close(), "Close stock BC1 list");
    ID3D12CommandList* lists[] = {scene.list.Get()};
    scene.queue->ExecuteCommandLists(1, lists);
    scene.WaitGpu();
    const auto stride = scene.device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    const auto rain = scene.srvHeap->GetCPUDescriptorHandleForHeapStart().ptr + 11ull * stride;
    D3D12_SHADER_RESOURCE_VIEW_DESC view{};
    view.Format = DXGI_FORMAT_BC1_UNORM;
    view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    view.Texture2D.MipLevels = 1;
    scene.device->CreateShaderResourceView(scene.waterDistortionTex.Get(), &view, {rain + stride});
    std::printf("Water carrier: stock VFS BC1 %ux%u offset=%llu\n", width, height,
        static_cast<unsigned long long>(offset));
}

enum class WaterProbeLayer : uint8_t { Dry, Foreground, Near, Far };

void TestWaterComposition(WarpScene& scene, const std::string& waterSource, ID3DBlob& waterVertex, bool readbacks)
{
    WaterCompositionProbe probe(scene);
    auto noOffsetSource = waterSource;
    ReplaceOnce(noOffsetSource, "lerp(screenUv, distortedUv, refractionWeight)", "screenUv");
    auto water = CompileShader(waterSource, "waterMain", "ps_5_0");
    auto noOffset = CompileShader(noOffsetSource, "waterMain", "ps_5_0");
    auto waterPso = scene.CreateWaterPso(waterVertex, *water.Get(), true);
    auto noOffsetPso = scene.CreateWaterPso(waterVertex, *noOffset.Get(), true);
    auto displacementSource = waterSource;
    ReplaceOnce(displacementSource, "float4 ShadeWater(PSInput input)",
        "#define ViewMode 46u\nfloat4 ShadeWater(PSInput input)");
    ReplaceOnce(displacementSource, "return float4(ToDisplay(transmitted), 1.0f);", R"hlsl(
    {
        const float2 shift = (refractionUv - screenUv) * dimensions;
        const uint2 code = uint2(round(clamp(shift, -63.0f, 63.0f) * 512.0f + 32768.0f));
        return float4(code.x >> 8, code.x & 255u, code.y >> 8, code.y & 255u) / 255.0f;
    }
)hlsl");
    auto displacement = CompileShader(displacementSource, "waterMain", "ps_5_0");
    auto displacementPso = scene.CreateWaterPso(waterVertex, *displacement.Get(), true);

    for (uint32_t phase = 0; phase < 6; ++phase)
    {
        const auto camera = phase < 3 ? XMVectorSet(float(phase) * 0.03f, 1.6f, -4.7f, 1.0f) :
            XMVectorSet(0.7f + float(phase - 3) * 0.03f, 8.0f, 5.0f, 1.0f);
        const auto target = phase < 3 ? XMVectorSet(0, 0, 5, 1) : XMVectorSet(0, 0, 7, 1);
        constexpr float nearPlane = 0.2f, farPlane = 100.0f;
        const auto view = XMMatrixLookAtLH(camera, target, XMVectorSet(0, 1, 0, 0));
        const auto projection = XMMatrixPerspectiveFovLH(XM_PIDIV4, 1.0f, nearPlane, farPlane);
        const auto vp = view * projection;
        const auto inv = XMMatrixInverse(nullptr, vp);
        XMStoreFloat4x4(&scene.frameData.viewProjection, XMMatrixTranspose(vp));
        XMStoreFloat4x4(&scene.frameData.inverseViewProjection, XMMatrixTranspose(inv));
        XMStoreFloat4(&scene.frameData.cameraPosition, camera);
        scene.frameData.waterWeather.x = 0.04f * float(phase);
        scene.frameData.fogInverseRange = 0.015f;
        void* mapping{};
        Require(scene.frameCb->Map(0, nullptr, &mapping), "Map composition frame constants");
        std::memcpy(mapping, &scene.frameData, sizeof(scene.frameData));
        scene.frameCb->Unmap(0, nullptr);

        std::vector<uint32_t> colors(kWidth * kHeight, 0xff404040u);
        std::vector<float> depths(kWidth * kHeight, 1.0f);
        std::vector<WaterProbeLayer> layers(kWidth * kHeight, WaterProbeLayer::Dry);
        for (uint32_t y = 0; y < kHeight; ++y)
        {
            for (uint32_t x = 0; x < kWidth; ++x)
            {
                const auto k = y * kWidth + x;
                const float nx = 2.0f * (float(x) + 0.5f) / kWidth - 1.0f;
                const float ny = 1.0f - 2.0f * (float(y) + 0.5f) / kHeight;
                const auto a = XMVector3TransformCoord(XMVectorSet(nx,ny,0,1), inv);
                const auto b = XMVector3TransformCoord(XMVectorSet(nx,ny,1,1), inv);
                const auto ray = XMVectorSubtract(b, a);
                if (XMVectorGetY(ray) >= 0.0f)
                    continue;
                const float distance = -XMVectorGetY(a) / XMVectorGetY(ray);
                if (distance <= 0.0f || distance >= 1.0f)
                    continue;
                const auto waterPoint = XMVectorMultiplyAdd(ray, XMVectorReplicate(distance), a);
                const float waterEyeZ = XMVectorGetZ(XMVector3TransformCoord(waterPoint, view));
                const bool body = x >= 106 && x < 124 && y >= 146 && y < 201;
                const bool limb = x >= 124 && x < 144 && y >= 172 && y < 175;
                const bool prop = x >= 153 && x < 171 && y >= 166 && y < 192;
                const bool inFront = x == 99 || (body && y < 158);
                const bool nearObject = body || limb || prop;
                layers[k] = inFront ? WaterProbeLayer::Foreground : nearObject ? WaterProbeLayer::Near : WaterProbeLayer::Far;
                colors[k] = inFront ? 0xff0000f0u : nearObject ? 0xff10f010u :
                    ((x / 8 + y / 8) % 2 ? 0xffa02010u : 0xfff03010u);
                const float submergedDistance = x > 181 ? 0.004f * (kWidth - x) : 1.8f;
                const float sceneEyeZ = waterEyeZ + (inFront ? -0.5f : nearObject ? 0.30f : submergedDistance);
                depths[k] = std::clamp(farPlane / (farPlane - nearPlane) * (1.0f - nearPlane / sceneEyeZ), 0.0f, 1.0f);
            }
        }
        scene.SetRefractionInputs(colors, depths);
        probe.frame.projectionDepth = {farPlane / (farPlane - nearPlane),
            -nearPlane * farPlane / (farPlane - nearPlane), 1.0f, 0.0f};

        const unsigned slot = phase % 2;
        const auto displacementImage = probe.Read(scene, *displacementPso.Get(), false, slot, 46u).image;
        std::vector<float> displacementPixels;
        for (uint32_t y = 148; y < 190; ++y)
        {
            for (uint32_t x = 95; x < 176; ++x)
            {
                const auto k = y * kWidth + x;
                if (layers[k] == WaterProbeLayer::Dry || layers[k] == WaterProbeLayer::Foreground)
                    continue;
                const auto pixel = k * 4;
                const auto codeX = (int(displacementImage[pixel]) << 8) | displacementImage[pixel + 1];
                const auto codeY = (int(displacementImage[pixel + 2]) << 8) | displacementImage[pixel + 3];
                // Вне отрисованной поверхности остался исходный кадр, его код не является UV.
                if (displacementImage[pixel] == (colors[k] & 255u) &&
                    displacementImage[pixel + 1] == ((colors[k] >> 8) & 255u) &&
                    displacementImage[pixel + 2] == ((colors[k] >> 16) & 255u) &&
                    displacementImage[pixel + 3] == (colors[k] >> 24))
                    continue;
                displacementPixels.push_back(std::hypot(float(codeX - 32768), float(codeY - 32768)) / 512.0f);
            }
        }
        Check(displacementPixels.size() >= 500, "Too few GPU water displacement pixels");
        std::ranges::sort(displacementPixels);
        const auto p50 = displacementPixels[displacementPixels.size() / 2];
        const auto p95 = displacementPixels[displacementPixels.size() * 95 / 100];
        const auto maximum = displacementPixels.back();
        const float maxAllowed = std::min(16.0f, 0.00625f * kWidth) + 0.003f;
        std::printf("Water UV phase=%u samples=%zu p50=%.3fpx p95=%.3fpx max=%.3fpx limit=%.3fpx\n",
            phase, displacementPixels.size(), p50, p95, maximum, maxAllowed);
        Check(maximum <= maxAllowed && p95 > 0.05f, "Water emission must be visible and obey the pixel limit");
        if (readbacks)
        {
            char path[80];
            std::snprintf(path, sizeof(path), "water-compose-%u-uv.rgba", phase);
            std::ofstream capture(path, std::ios::binary);
            capture.write(reinterpret_cast<const char*>(displacementImage.data()), displacementImage.size());
            Check(bool(capture), "Composition displacement output");
        }
        const std::array images{
            probe.Read(scene, *noOffsetPso.Get(), false, slot),
            probe.Read(scene, *waterPso.Get(), false, slot),
            probe.Read(scene, *noOffsetPso.Get(), true, slot),
            probe.Read(scene, *waterPso.Get(), true, slot),
        };
        for (size_t mode = 0; mode < images.size(); ++mode)
        {
            const auto& image = images[mode].image;
            unsigned changed = 0, switchedLayer = 0;
            for (size_t k = 0; k < layers.size(); ++k)
            {
                if (layers[k] == WaterProbeLayer::Dry || layers[k] == WaterProbeLayer::Foreground)
                    continue;
                const auto pixel = k * 4;
                const auto& baseline = images.front().image;
                changed += std::abs(int(image[pixel + 1]) - int(baseline[pixel + 1])) > 4 ||
                    std::abs(int(image[pixel + 2]) - int(baseline[pixel + 2])) > 4;
                switchedLayer += (image[pixel + 1] > image[pixel + 2]) !=
                    (baseline[pixel + 1] > baseline[pixel + 2]);
            }
            std::printf("Water composition phase=%u slot=%u mode=%c changed=%u layer_switch=%u water_us=%.2f world_us=%.2f\n",
                phase, slot, "ABCD"[mode], changed, switchedLayer,
                images[mode].waterMicroseconds, images[mode].worldMicroseconds);
            if (mode == 1)
                Check(changed > 100 && switchedLayer == 0, "Water must shift color without switching submerged layers");
            if (readbacks)
            {
                char path[80];
                std::snprintf(path, sizeof(path), "water-compose-%u-%c.rgba", phase, "ABCD"[mode]);
                std::ofstream capture(path, std::ios::binary);
                capture.write(reinterpret_cast<const char*>(image.data()), image.size());
                Check(bool(capture), "Composition readback output");
            }
        }
    }
    scene.AssertNoDebugErrors();
    std::puts("PASS: water/world distortion 2x2 production shader and recorder executed.");
}
