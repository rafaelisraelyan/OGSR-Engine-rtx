'use strict';

// Изменения привязаны к проверенным postimages r10. Подмена базового контекста
// приводит к ошибке до запуска компилятора.
function replace(source, anchor, next) {
    if (source.split(anchor).length !== 2) throw new Error(`Неоднозначный якорь r10: ${anchor}`);
    return source.replace(anchor, next);
}

function historyFile(source) {
    const edits = [
        ['constexpr UINT64 DenoiseResultStride = 80;', `constexpr UINT64 DenoiseResultStride = 80;
constexpr UINT64 DynamicHistoryStride = 144;
constexpr UINT64 DynamicResultStride = 128;

#include "CloudMotion.inl"`],
        ['    bool Active() const', `    UINT reprojection, policy, fixture, frameRate, spatial, captureAll, mutation;
    bool Active() const`],
        ['        ReadViewOption(L"OGSR_DENOISE_COMPACT",1)', `        ReadViewOption(L"OGSR_DENOISE_COMPACT",1), ReadViewOption(L"OGSR_DENOISE_REPROJECT",3),
        ReadViewOption(L"OGSR_DENOISE_POLICY",2), ReadDenoiseNumber(L"OGSR_DENOISE_FIXTURE",14),
        ReadDenoiseNumber(L"OGSR_DENOISE_RATE",240), ReadViewOption(L"OGSR_DENOISE_SPATIAL",1),
        ReadViewOption(L"OGSR_DENOISE_CAPTURE_ALL",1), ReadViewOption(L"OGSR_DENOISE_MUTATION",3)`],
        ['    auto fixtures = std::move(scenes);', `    if (settings.fixture && settings.resetTest)
        Fail("Choose either the dynamic fixture or the r10 reset fixture");
    auto fixtures = std::move(scenes);`],
        ['            scenes.push_back(shot);', `            auto frame = shot;
            frame.denoiseFrameSeconds = 1.0f / float(settings.frameRate ? settings.frameRate : 60u);
            ApplyCloudMotionFixture(frame,settings.fixture,frame.denoiseFrameSeconds * float(index - 1),index);
            scenes.push_back(std::move(frame));`],
        ['D3D12_ROOT_PARAMETER parameters[6]{};', 'D3D12_ROOT_PARAMETER parameters[7]{};'],
        ['    D3D12_ROOT_SIGNATURE_DESC desc{};', `    parameters[6].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    parameters[6].Descriptor = {1,0};
    D3D12_ROOT_SIGNATURE_DESC desc{};`],
        ['        temporal = Pipeline(device,layout.Get(),"CloudResolve.hlsl"', `        const char* resolve = settings.reprojection ? "DynamicCloudResolve.hlsl" : "CloudResolve.hlsl";
        if (settings.reprojection)
            motionUpload = Buffer(device,256,D3D12_HEAP_TYPE_UPLOAD,D3D12_RESOURCE_STATE_GENERIC_READ);
        temporal = Pipeline(device,layout.Get(),resolve`],
        ['        spatial = Pipeline(device,layout.Get(),"CloudResolve.hlsl"', '        spatial = Pipeline(device,layout.Get(),resolve'],
        ['        compose = Pipeline(device,layout.Get(),"CloudResolve.hlsl"', '        compose = Pipeline(device,layout.Get(),resolve'],
        ['        const InputFields&... fields)', `        const CloudMotionFrame& current, const std::array<UINT64, 8>& motionIdentity,
        const InputFields&... fields)`],
        ['            history[0] = Allocate(DenoiseHistoryStride);', '            history[0] = Allocate(HistoryStride());'],
        ['            history[1] = Allocate(DenoiseHistoryStride);', '            history[1] = Allocate(HistoryStride());'],
        ['            result = Allocate(DenoiseResultStride);', '            result = Allocate(ResultStride());'],
        ['            filtered = Allocate(DenoiseHistoryStride);', '            filtered = Allocate(HistoryStride());'],
        ['        reset = resized || step == 1 || key != next;', `        const bool stationary = key == next;
        reset = resized || step == 1 || (settings.reprojection ?
            !hasCompletedMotion || motionIdentity != completedIdentity || frameMode != completedMode ||
                frameSampling != completedSampling : !stationary);
        key = std::move(next);
        if (settings.reprojection)
        {
            if (!panorama && current.projection.mode != 1)
                Fail("Dynamic cloud history requires the packed perspective mode 1");
            pendingMotion = current;
            pendingIdentity = motionIdentity;
            motionConstants = MakeCloudMotionConstants(current,reset ? current : completedMotion,
                settings.reprojection,settings.policy,step,stationary);
            if (settings.mutation == 1u)
            {
                motionConstants.lowWindDelta.x = -motionConstants.lowWindDelta.x;
                motionConstants.lowWindDelta.z = -motionConstants.lowWindDelta.z;
                motionConstants.highWindDelta.x = -motionConstants.highWindDelta.x;
                motionConstants.highWindDelta.z = -motionConstants.highWindDelta.z;
            }
            if (settings.mutation == 2u)
                std::swap(motionConstants.lowWindDelta,motionConstants.highWindDelta);
            if (settings.mutation == 3u)
                motionConstants.previousForward.z *= -1.0f;
            void* mapped = nullptr;
            const D3D12_RANGE noRead{0,0};
            const D3D12_RANGE written{0,sizeof(motionConstants)};
            ThrowIfFailed(motionUpload->Map(0,&noRead,&mapped),"Map motion frame snapshot");
            std::memcpy(mapped,&motionConstants,sizeof(motionConstants));
            motionUpload->Unmap(0,&written);
        }`],
        ['            key = std::move(next);\n            ++generation;', '            ++generation;'],
        ['        list->SetComputeRootUnorderedAccessView(4,after.Address());', `        list->SetComputeRootUnorderedAccessView(4,after.Address());
        if (settings.reprojection)
            list->SetComputeRootConstantBufferView(6,motionUpload->GetGPUVirtualAddress());
        TransitionResource(list,output,D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
            D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        list->SetComputeRootShaderResourceView(3,output->GetGPUVirtualAddress());`],
        [`        after.SetState(list,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);

        TransitionResource(list,output,D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
            D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        list->SetComputeRootShaderResourceView(3,output->GetGPUVirtualAddress());`,
        '        after.SetState(list,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);'],
        ['    UINT64 ResultBytes() const { return UINT64(width)*height*DenoiseResultStride; }', `    UINT64 ResultBytes() const { return UINT64(width)*height*ResultStride(); }
    UINT64 ResultStride() const { return settings.reprojection ? DynamicResultStride : DenoiseResultStride; }
    const CloudMotionConstants& MotionConstants() const { return motionConstants; }`],
        ['        ++sequence;', `        ++sequence;
        if (settings.reprojection)
        {
            completedMotion = pendingMotion;
            completedIdentity = pendingIdentity;
            completedMode = mode;
            completedSampling = sampling;
            hasCompletedMotion = true;
        }`],
        ['    void Invalidate() { key.clear(); }', '    void Invalidate() { key.clear(); hasCompletedMotion = false; }'],
        ['    bool SpatialEnabled() const { return mode == 1u || mode == 4u; }', `    UINT64 HistoryStride() const { return settings.reprojection ? DynamicHistoryStride : DenoiseHistoryStride; }
    bool SpatialEnabled() const { return settings.reprojection ? settings.spatial != 0 : mode == 1u || mode == 4u; }`],
        ['    ComPtr<ID3D12Resource> ranks;', `    ComPtr<ID3D12Resource> ranks, motionUpload;
    CloudMotionFrame pendingMotion{}, completedMotion{};
    CloudMotionConstants motionConstants{};
    std::array<UINT64, 8> pendingIdentity{}, completedIdentity{};
    UINT completedMode = 0, completedSampling = 0;
    bool hasCompletedMotion = false;`],
    ];
    return edits.reduce((text, [anchor, next]) => replace(text, anchor, next), source);
}

function probeFile(source) {
    const edits = [
        ['    UINT denoiseStep=0, denoiseFault=0, denoiseMode=UINT_MAX, denoiseSampling=UINT_MAX;', `    UINT denoiseStep=0, denoiseFault=0, denoiseMode=UINT_MAX, denoiseSampling=UINT_MAX;
    double denoiseLowSeconds=0, denoiseHighSeconds=0;
    float denoiseFovScale=1, denoiseFrameSeconds=0;`],
        ['        const celestial::TimeSample time{ms,ms,frame,queued || benchmark ? 1u : frame,scene.epoch,1,scene.paused,discontinuity};', `        const UINT64 session=queued || benchmark || denoise.reprojection || denoise.fixture ? 1u : frame;
        const celestial::TimeSample time{ms,ms,frame,session,scene.epoch,1,scene.paused,discontinuity};`],
        ['        auto cloud = scene.timeline ? SharedTimelineConstants', `        wind.displacement.x += scene.denoiseLowSeconds * 6.0;
        wind.displacement.z += scene.denoiseLowSeconds * 3.0;
        auto cloud = scene.timeline ? SharedTimelineConstants`],
        ['        const bool mixed = cloud.transitionParams.x > 1.5f;', `        const bool mixed = cloud.transitionParams.x > 1.5f;
        const auto upperWind = clouds::FixedCloudAdvection(
            wind.timeSeconds + scene.diversityHighWindSeconds + scene.denoiseHighSeconds,{12.0,-17.0});`],
        ['            const auto upperWind = clouds::FixedCloudAdvection(wind.timeSeconds+scene.diversityHighWindSeconds,{12.0,-17.0});\n', ''],
        ['            projectionCb = upload(&projection,sizeof(projection),256);', `            projection.right.w *= scene.denoiseFovScale;
            projection.up.w *= scene.denoiseFovScale;
            projectionCb = upload(&projection,sizeof(projection),256);`],
        ['            frameDenoise->Prepare(width,height,scene.denoiseStep,scene.denoiseFault,!pipelines.projection,', `            const auto& position=cloud.cameraPositionTime;
            const CloudMotionFrame motion{{position.x,position.y,position.z,0},bounds,projection,
                light.sun,lunar.sun,light.irradiance,lunar.irradiance,CloudMotionWeather(scene),
                wind.displacement,upperWind.displacement,scene.denoiseFrameSeconds};
            const std::array<UINT64, 8> motionIdentity{time.session,time.timeEpoch,mediumGeneration,scene.sources,
                scene.enabled,pipelines.projection,projection.mode,scene.paused};
            frameDenoise->Prepare(width,height,scene.denoiseStep,scene.denoiseFault,!pipelines.projection,`],
        ['                identity,advection,inputs,cloud,projection,celestialOptions);',
            '                motion,motionIdentity,identity,advection,inputs,cloud,projection,celestialOptions);'],
        ['            (denoise.resetTest || count<=576 || captureStep==1',
            '            (denoise.captureAll || denoise.resetTest || count<=576 || captureStep==1'],
        ['denoiseOffset+DenoiseResultStride*pixel+8*sizeof(float)',
            'denoiseOffset+frameDenoise->ResultStride()*pixel+8*sizeof(float)'],
        ['            Write(directory/(name+".resolved.f32"),read+denoiseOffset+frameDenoise->RawBytes(),frameDenoise->ResultBytes());', `            Write(directory/(name+".resolved.f32"),read+denoiseOffset+frameDenoise->RawBytes(),frameDenoise->ResultBytes());
            if (denoise.reprojection)
            {
                const auto& motion=frameDenoise->MotionConstants();
                Write(directory/(name+".motion"),&motion,sizeof(motion));
                std::vector<Float4> gpuRays(count);
                for (UINT pixel=0;pixel<count;++pixel)
                    std::memcpy(&gpuRays[pixel],data.data()+4*planeBytes+UINT64(pixel)*sizeof(Diagnostic)+
                        offsetof(Diagnostic,state),sizeof(Float4));
                Write(directory/(name+".rays.f32"),gpuRays.data(),gpuRays.size()*sizeof(Float4));
                Write(directory/(name+".projection"),&projection,sizeof(projection));
            }`],
        ['    csv << \'\\n\';\n    std::ofstream viewCsv;', `    if (denoiseFixtures && denoise.fixture)
        csv << ",transition_selector,source_weight,target_weight,outer_weight";
    csv << '\\n';
    std::ofstream viewCsv;`],
        ['        csv << \'\\n\';\n        if (viewCsv.is_open())', `        if (denoiseFixtures && denoise.fixture)
        {
            const float outer = cloud.transitionParams.x > 2.5f ? cloud.transitionAux.y : 0.0f;
            const float inner = cloud.transitionParams.x > 2.5f ? cloud.transitionAux.x : cloud.transitionParams.y;
            csv << ',' << cloud.transitionParams.x << ',' << (1.0f-outer)*(1.0f-inner)
                << ',' << (1.0f-outer)*inner << ',' << outer;
        }
        csv << '\\n';
        if (viewCsv.is_open())`],
    ];
    return edits.reduce((text, [anchor, next]) => replace(text, anchor, next), source);
}

module.exports = {CloudHistory: historyFile, SharedCloudProbe: probeFile};
