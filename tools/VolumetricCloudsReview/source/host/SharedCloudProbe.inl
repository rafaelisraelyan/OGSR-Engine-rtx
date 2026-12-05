enum GroundShadowMode : UINT
{
    GroundOff, GroundQuality, GroundTiming, GroundGbv, GroundCalibration,
};

struct GroundShadowRun
{
    UINT mode = GroundOff;
    UINT steps = 96;
    UINT mapWidth = 64;
    bool fix01 = false;
};

struct SharedCloudVariant
{
    ComPtr<ID3D12PipelineState> view, sun, moon, stars, evaluate, endpointVisibility;
    ComPtr<ID3D12PipelineState> groundProbe, groundMap;
};

struct SharedCloudPipelines
{
    SharedCloudVariant fixed, transition;
    ComPtr<ID3D12PipelineState> compose;
    bool audit, diskOnly;
    ViewFrontend frontend;
    ComPtr<ID3D12PipelineState> measuredHistory;
    ComPtr<ID3D12PipelineState> frozenFixed, frozenTransition;
    UINT projection = 0;
    GroundShadowRun ground;
    SharedCloudVariant diversityFixed, diversityTransition;
    UINT diversity = 0;
};

SharedCloudPipelines MakeSharedCloudPipelines(ID3D12Device* device, ID3D12RootSignature* layout, bool diskCandidate,
    ViewFrontend frontend, UINT projection, GroundShadowRun ground = {}, UINT diversity = 0)
{
    const bool fixedOnly = ReadViewOption(L"OGSR_DIVERSITY_FIXED_ONLY",1) != 0;
    const bool denoise = ReadViewOption(L"OGSR_DENOISE",1) != 0;
    if (projection)
    {
        SharedCloudPipelines result{};
        result.frontend = frontend;
        result.projection = projection;
        result.ground = ground;
        result.diversity = diversity;
        const auto init = [&](SharedCloudVariant& variant, const char* shader, bool candidate = false) {
            const char* suffix = candidate ? "-v07-diversity" : "-v07";
            if (ground.mode != GroundCalibration)
                variant.view = Pipeline(device,layout,shader,
                    candidate && ReadViewOption(L"OGSR_DIVERSITY_DENSITY",1) ? "ProbeDiversityDensity" : "RenderSharedCloud",true,
                    candidate && denoise ? "-v07-diversity-denoise" : ground.mode ? suffix : "-perspective");
            if (ground.mode)
            {
                if (ground.mode != GroundTiming)
                    variant.groundProbe = Pipeline(device,layout,shader,"ProbeGroundShadow",true,suffix);
                variant.groundMap = Pipeline(device,layout,shader,"BuildGroundShadow",true,suffix);
            }
        };
        const UINT validation = ground.mode==GroundGbv && diversity ? ReadViewOption(L"OGSR_DIVERSITY_GBV",2) : 0;
        if (!validation)
        {
            init(result.fixed,"SharedAtmosphereCloud.hlsl");
            if (ground.mode!=GroundGbv && !fixedOnly)
                init(result.transition,"SharedAtmosphereCloudTransition.hlsl");
        }
        if (diversity)
        {
            if (!ground.mode) Fail("Diversity perspective requires a ground shadow PSO");
            if (validation!=2)
                init(result.diversityFixed,"SharedAtmosphereCloud.hlsl",true);
            if ((!fixedOnly && ground.mode!=GroundGbv) || validation==2)
                init(result.diversityTransition,"SharedAtmosphereCloudTransition.hlsl",true);
        }
        return result;
    }
    const bool reference = !diskCandidate;
    const bool audit = GetEnvironmentVariableW(L"OGSR_DISK_AUDIT",nullptr,0) > 0;
    wchar_t gbv[16]{};
    const DWORD modeLength = GetEnvironmentVariableW(L"OGSR_DISK_GBV",gbv,std::size(gbv));
    const bool diskOnly = modeLength < std::size(gbv) && std::wstring_view(gbv,modeLength) == L"disk";
    if (diskOnly && reference)
        Fail("Targeted disk GBV requires sample evaluation");
    const char* sun = reference ? (audit ? "AuditDrawSolarDisk" : "DrawSolarDisk") :
        (audit ? "AuditGatherSolarDisk" : "GatherSolarDisk");
    const char* moon = reference ? (audit ? "AuditDrawLunarDisk" : "DrawLunarDisk") :
        (audit ? "AuditGatherLunarDisk" : "GatherLunarDisk");
    const auto variant = [&](const char* shader, bool candidate = false) {
        const char* suffix = candidate ? "-diversity" : "";
        return SharedCloudVariant{diskOnly ? nullptr : Pipeline(device, layout, shader, "RenderSharedCloud", true,
            candidate && denoise ? "-diversity-denoise" : frontend.enabled ? "-view-frontend" : suffix),
            Pipeline(device, layout, shader, sun, true), Pipeline(device, layout, shader, moon, true),
            diskOnly ? nullptr : Pipeline(device, layout, shader, "DrawStars", true, suffix),
            reference ? nullptr : Pipeline(device, layout, shader,
                audit ? "AuditEvaluateDiskSamples" : "EvaluateDiskSamples", true, suffix),
            audit && !diskOnly ? Pipeline(device, layout, shader, "SampleEndpointVisibility", true) : nullptr};
    };
    SharedCloudPipelines result{diskOnly ? SharedCloudVariant{} : variant("SharedAtmosphereCloud.hlsl"),
        frontend.fixtures==5 || fixedOnly ? SharedCloudVariant{} : variant("SharedAtmosphereCloudTransition.hlsl"),
        diskOnly ? nullptr : Pipeline(device, layout, "SharedAtmosphereCloud.hlsl", "ComposeSharedCloud", true),
        audit, diskOnly, frontend, frontend.history ? Pipeline(device,layout,"SharedCloudMeasuredHistory.hlsl",
            "ResolveMeasuredHistory",true,"-history") : nullptr,
        frontend.fixtures==4 ? Pipeline(device,layout,"SharedAtmosphereCloud.hlsl","RenderSharedCloud",true) : nullptr,
        frontend.fixtures==4 ? Pipeline(device,layout,"SharedAtmosphereCloudTransition.hlsl","RenderSharedCloud",true) : nullptr};
    result.diversity = diversity;
    if (diversity)
    {
        result.diversityFixed = variant("SharedAtmosphereCloud.hlsl",true);
        if (!fixedOnly)
            result.diversityTransition = variant("SharedAtmosphereCloudTransition.hlsl",true);
    }
    return result;
}

constexpr UINT DiskSamplesPerFrame = 2 * 16 * 32;
constexpr UINT DiskSampleStride = 64; // Layout DiskSample в CelestialSky.hlsl.
constexpr UINT64 DiskSampleBytes = UINT64(DiskSamplesPerFrame) * DiskSampleStride;
static_assert(DiskSamplesPerFrame == 1024 && DiskSampleBytes == 65536);

struct SharedCloudCase
{
    std::string name;
    clouds::StaticWeatherMode weather;
    double sunElevation, heightKm;
    UINT timeMinute, sources;
    bool enabled = true, mixed = false;
    int lunarFixture = 0;
    std::optional<clouds::WeatherTimelineVisual> timeline;
    double aerosol = 1;
    uint64_t epoch = 1;
    UINT extraMs = 0;
    bool paused = false;
    UINT width = 0, height = 0, auditLane = UINT_MAX;
    double sunAzimuth = 90;
    bool replayDynamic = false;
    double windSecondsOffset=0;
    UINT ordinalSkip=0;
    bool resizeProbe=false, publishFenceProbe=false;
    char benchmarkArm=0;
    UINT benchmarkBlock=0, benchmarkStep=0;
    bool benchmarkMoving=false;
    UINT groundMode=0, groundValidation=0, groundStepOverride=0;
    double groundYaw=0, groundWindSeconds=0;
    int groundBlock=-1, groundRepeat=-1;
    UINT groundFixMapWidth=0;
    std::optional<double> diversityPitch;
    double diversityHighWindSeconds=0;
    float diversityWorldX=0, diversityWorldZ=0;
    bool diversityAimSun=false;
    bool fixSunFixture=false;
    std::optional<float> fixWeatherType;
    std::string groundFixScene;
    UINT denoiseStep=0, denoiseFault=0, denoiseMode=UINT_MAX, denoiseSampling=UINT_MAX;
    double denoiseLowSeconds=0, denoiseHighSeconds=0;
    float denoiseFovScale=1, denoiseFrameSeconds=0;
};

std::vector<SharedCloudCase> DynamicSharedCases(const std::filesystem::path& directory)
{
    using Weather = clouds::StaticWeatherMode;
    clouds::WeatherTimelinePlan plan;
    plan.modes = {Weather::Clear,Weather::Overcast,Weather::RainSF,Weather::Clear};
    plan.segmentDuration = 24*480.0f;
    constexpr UINT startMinute = 840;
    std::vector<SharedCloudCase> cases;
    for (UINT frame = 1; frame <= 100; ++frame)
    {
        const bool pause = frame == 6;
        const UINT offset = (frame-(pause ? 2 : 1))*8;
        SharedCloudCase scene{"weather_"+std::to_string(frame),Weather::Clear,0,.5,startMinute+offset,3};
        scene.enabled = frame != 78;
        scene.paused = pause;
        scene.heightKm += frame > 67 && frame < 73 ? .03*(frame-67) : 0;
        scene.timeline = clouds::EvaluateWeatherTimeline(plan,float(offset)*60);
        scene.aerosol = frame < 9 ? 1.0 : frame < 13 ? 1.5 : frame < 49 ? 2.0 : frame < 57 ? 1.0 :
            frame < 90 ? 2.5 : 1.0;
        cases.push_back(std::move(scene));
    }
    const auto saved = cases.at(91);
    const auto savePath = directory/"standalone-weather-snapshot.txt";
    {
        std::ofstream snapshot(savePath);
        snapshot << 1 << ' ' << saved.timeMinute << ' ' << saved.extraMs << ' ' << std::setprecision(17)
                 << saved.heightKm << ' ' << saved.aerosol << ' ' << saved.enabled << '\n';
        if (!snapshot) Fail("Save standalone weather snapshot");
    }
    SharedCloudCase restored{"restored_92",Weather::Clear,0,.5,0,3};
    UINT signature = 0;
    std::ifstream snapshot(savePath);
    if (!(snapshot >> signature >> restored.timeMinute >> restored.extraMs >> restored.heightKm >>
          restored.aerosol >> restored.enabled) || signature != 1 || restored.timeMinute < startMinute)
        Fail("Load standalone weather snapshot");
    restored.timeline = clouds::EvaluateWeatherTimeline(plan,
        float(restored.timeMinute-startMinute)*60 + float(restored.extraMs)*.001f);
    restored.epoch = 2;
    cases.push_back(std::move(restored));

    SharedCloudCase same{"same_weather_static",Weather::Overcast,0,.5,1110,3};
    same.epoch = 3;
    cases.push_back(same);
    clouds::WeatherTimelinePlan samePlan;
    samePlan.modes = {Weather::Overcast,Weather::Overcast};
    samePlan.segmentDuration = 32400;
    same.name = "same_weather_mixed";
    same.timeline = clouds::EvaluateWeatherTimeline(samePlan,float(same.timeMinute-startMinute)*60);
    cases.push_back(std::move(same));

    plan.hasInterrupt = true;
    plan.interruptSegment = 1;
    plan.interruptPhase = .5f;
    plan.interruptTarget = Weather::Clear;
    plan.interruptDuration = 12*480.0f;
    const float interrupt = clouds::WeatherTimelineInterruptStart(plan);
    const std::array<float,6> deltas{-1.0f,0.0f,1.0f,.25f*plan.interruptDuration,
        .75f*plan.interruptDuration,plan.interruptDuration};
    for (UINT index = 0; index < deltas.size(); ++index)
    {
        const float offset = interrupt+deltas[index];
        SharedCloudCase scene{"interrupt_"+std::to_string(index),Weather::Clear,0,.5,
            startMinute+UINT(offset/60),3};
        scene.extraMs = UINT(offset*1000) % 60000u;
        scene.timeline = clouds::EvaluateWeatherTimeline(plan,offset);
        scene.epoch = 4;
        cases.push_back(std::move(scene));
    }
    auto exactZero = cases.at(cases.size()-5);
    exactZero.name = "interrupt_zero_reference";
    exactZero.timeline->kind = clouds::WeatherTimelineKind::TwoState;
    cases.push_back(std::move(exactZero));
    auto exactOne = cases.at(cases.size()-2);
    exactOne.name = "interrupt_one_reference";
    exactOne.timeline.reset();
    exactOne.weather = Weather::Clear;
    cases.push_back(std::move(exactOne));
    return cases;
}

clouds::CloudFrameConstants SharedTimelineConstants(const clouds::WeatherTimelineVisual& visual,
    const clouds::Camera& camera, UINT width, UINT height, const clouds::CloudAdvectionSample& wind)
{
    using namespace clouds;
    const auto preset = [](StaticWeatherMode mode) {
        CloudParams params;
        ApplyStaticWeatherMode(mode,params);
        return params;
    };
    const auto fixed = [&](const CloudParams& params) {
        return BuildCloudConstants(camera,params,width,height,wind,CloudDebugMode::Final);
    };
    const auto transition = [&](const CloudParams& a, const CloudParams& b, float t) {
        if (t <= 0) return fixed(a);
        if (t >= 1) return fixed(b);
        return BuildTransitionCloudConstants(camera,LerpCloudParams(a,b,t),a,b,t,width,height,wind,CloudDebugMode::Final);
    };
    const auto a = preset(visual.source), b = preset(visual.target), c = preset(visual.outer);
    switch (visual.kind)
    {
    case WeatherTimelineKind::Legacy:
        if (visual.sourceMix <= 0) return fixed(a);
        if (visual.sourceMix >= 1) return fixed(b);
        return fixed(LerpCloudParams(a,b,visual.sourceMix));
    case WeatherTimelineKind::LegacyInterrupted:
    {
        const auto blend = ResolveLegacyInterrupt(visual,a,b,c);
        if (!blend.blendDensity) return fixed(blend.common);
        return BuildTransitionCloudConstants(camera,blend.common,blend.current,c,visual.outerMix,
            width,height,wind,CloudDebugMode::Final);
    }
    case WeatherTimelineKind::TwoState:
        return transition(a,b,visual.sourceMix);
    case WeatherTimelineKind::ThreeState:
        if (visual.outerMix <= 0) return transition(a,b,visual.sourceMix);
        if (visual.outerMix >= 1) return fixed(c);
        return BuildThreeStateCloudConstants(camera,LerpCloudParams(LerpCloudParams(a,b,visual.sourceMix),c,visual.outerMix),
            a,b,c,visual.sourceMix,visual.outerMix,width,height,wind,CloudDebugMode::Final);
    default:
        Fail("Invalid dynamic weather timeline state");
    }
}

std::vector<SharedCloudCase> DiskGateCases(const std::filesystem::path& directory)
{
    using Weather = clouds::StaticWeatherMode;
    std::vector<SharedCloudCase> scenes{
        {"disk_day_clear", Weather::Clear, 40, .5, 1327, 3},
        {"disk_overcast", Weather::Overcast, 70, .5, 620, 3},
        {"disk_original_rainsf", Weather::RainSF, 31, .5, 620, 3},
        {"disk_cloud_off", Weather::Overcast, 70, .5, 620, 3, false},
        {"disk_half_horizon", Weather::Clear, 0, 0, 1327, 3},
        {"disk_hidden", Weather::Clear, -1, 0, 1327, 3},
        {"disk_dusk", Weather::Partly, -6, .5, 1327, 3},
        {"disk_full_moon", Weather::Partly, -24, .5, 0, 2, true, false, 1},
        {"disk_new_moon", Weather::Partly, -24, .5, 0, 2, true, false, -1},
        {"disk_seam", Weather::Clear, 23, .5, 620, 3},
        {"disk_pole", Weather::Clear, 90, .5, 620, 3},
        {"disk_cloud_edge", Weather::Overcast, 0, 1.20, 620, 3},
        {"disk_cloud_edge_upper", Weather::Overcast, 0, 1.40, 620, 3},
    };
    scenes[9].sunAzimuth = 180;
    constexpr float beforeOne = 0x1.fffffep-1f;
    constexpr std::array<float,4> weights{0,1-beforeOne,beforeOne,1};
    constexpr std::array names{"zero","after_zero","before_one","one"};
    for (const bool three : {false,true})
    {
        for (UINT i = 0; i < weights.size(); ++i)
        {
            const auto weight = weights[i];
            auto& scene = scenes.emplace_back(SharedCloudCase{
                std::string(three ? "three_" : "two_")+names[i]+"_96",Weather::Clear,0,.5,1128,3});
            scene.timeline = clouds::WeatherTimelineVisual{
                three ? clouds::WeatherTimelineKind::ThreeState : clouds::WeatherTimelineKind::TwoState,
                Weather::Overcast,Weather::RainSF,Weather::Clear,three ? .5f : weight,three ? weight : 0};
            if (!three && weight < .01f)
                scene.auditLane = 64u*13u+16u;
            else if (three && weight > .99f)
                scene.auditLane = 64u*13u+20u;
        }
    }
    for (auto& scene : scenes)
    {
        scene.width = 64;
        scene.height = 28;
    }
    const auto historical = DynamicSharedCases(directory);
    for (auto scene : historical)
    {
        if (scene.name != "interrupt_2")
            continue;
        scene.width = 128;
        scene.height = 57;
        scene.replayDynamic = true;
        scenes.push_back(std::move(scene));
    }
    return scenes;
}

std::vector<SharedCloudCase> ViewQualificationCases(std::vector<SharedCloudCase> fixtures)
{
    using Weather = clouds::StaticWeatherMode;
    std::erase_if(fixtures,[](const SharedCloudCase& scene) {
        return !scene.name.starts_with("two_") && !scene.name.starts_with("three_") &&
            scene.name != "disk_overcast" && scene.name != "disk_cloud_off" && scene.name != "interrupt_2";
    });
    SharedCloudCase day{"day_both",Weather::Partly,40,.5,1327,3};
    day.width=64;
    day.height=28;
    auto zero=day;
    zero.name="zero_sources";
    zero.sources=0;
    auto rain=day;
    rain.name="thin_rainsf";
    rain.weather=Weather::RainSF;
    rain.timeMinute=620;
    rain.sunElevation=31;
    auto high=day;
    high.name="high_cloud_after_sunset";
    high.sources=1;
    high.sunElevation=-.1;
    high.heightKm=.002;
    high.weather=Weather::Overcast;
    fixtures.insert(fixtures.end(),{day,zero,rain,high});
    for (const auto& shape : std::array<std::array<UINT,2>,3>{{{7,5},{1,5},{5,1}}})
    {
        auto synthetic=day;
        synthetic.name="index_"+std::to_string(shape[0])+"x"+std::to_string(shape[1]);
        synthetic.width=shape[0];
        synthetic.height=shape[1];
        fixtures.push_back(synthetic);
    }
    return fixtures;
}

std::vector<SharedCloudCase> StationaryHistoryCases(const std::vector<SharedCloudCase>& fixtures)
{
    std::vector<SharedCloudCase> sequence;
    for (const std::string_view name : {"day_both","three_before_one_96","index_7x5"})
    {
        const auto found = std::find_if(fixtures.begin(),fixtures.end(),[&](const auto& scene){return scene.name==name;});
        if (found==fixtures.end()) Fail("Missing stationary history fixture");
        for (UINT i=0;i<8;++i)
        {
            auto scene=*found;
            scene.name+="_h"+std::to_string(i);
            scene.paused=i>0;
            sequence.push_back(std::move(scene));
        }
    }
    return sequence;
}

std::vector<SharedCloudCase> InvalidationHistoryCases()
{
    using Weather=clouds::StaticWeatherMode;
    using Kind=clouds::WeatherTimelineKind;
    SharedCloudCase scene{"initial",Weather::Overcast,0,.525,1131,3};
    scene.width=64;
    scene.height=28;
    std::vector<SharedCloudCase> sequence;
    const auto push=[&](const char* name) {
        scene.name=name;
        sequence.push_back(scene);
    };
    push("initial");
    scene.paused=true;
    push("pause");
    scene.paused=false;
    push("resume_still");
    scene.heightKm=.61;
    push("observer_move");
    push("observer_still");
    scene.windSecondsOffset=123.456789125;
    push("fp64_wind");
    ++scene.timeMinute;
    push("time_change");
    scene.sources=1;
    push("lighting_change");
    scene.timeline=clouds::WeatherTimelineVisual{Kind::TwoState,Weather::Overcast,Weather::RainSF,Weather::Clear,.25f,0};
    push("weather_two");
    scene.timeline=clouds::WeatherTimelineVisual{Kind::ThreeState,Weather::Overcast,Weather::RainSF,Weather::Clear,.25f,.375f};
    push("weather_three");
    push("weather_still");
    ++scene.epoch;
    push("seek_epoch");
    scene.ordinalSkip=1;
    push("ordinal_gap");
    scene.ordinalSkip=0;
    scene.width=65;
    scene.height=29;
    scene.resizeProbe=true;
    push("resize");
    scene.resizeProbe=false;
    push("resize_still");

    scene.heightKm=.525;
    scene.width=64;
    scene.height=28;
    scene.windSecondsOffset=0;
    scene.timeMinute=1131;
    scene.sources=3;
    scene.timeline.reset();
    // Изолируем воспроизводимость публикации от темпа CPU. Publisher сам проверяет ready fence.
    scene.publishFenceProbe=true;
    push("lut_baseline");
    scene.aerosol=2;
    for (UINT i=0;i<32;++i)
    {
        scene.name="lut_wait_"+std::to_string(i);
        sequence.push_back(scene);
    }
    return sequence;
}

std::vector<SharedCloudCase> HistoryBenchmarkCases()
{
    using Weather=clouds::StaticWeatherMode;
    std::vector<SharedCloudCase> sequence;
    for (bool moving : {false,true}) for (UINT block=0;block<6;++block)
    {
        const std::string_view order=block%2==0 ? "ABC" : "CBA";
        for (char arm : order) for (UINT i=0;i<32;++i)
        {
            SharedCloudCase scene{"",Weather::Partly,40,moving ? .45+.005*i : .5,1327,3};
            scene.width=128;
            scene.height=56;
            scene.benchmarkArm=arm;
            scene.benchmarkBlock=block;
            scene.benchmarkStep=i;
            scene.benchmarkMoving=moving;
            scene.name=std::string(moving ? "moving_" : "steady_")+arm+"_"+std::to_string(block)+"_"+std::to_string(i);
            sequence.push_back(std::move(scene));
        }
    }
    return sequence;
}

std::vector<SharedCloudCase> HistoryValidationCases()
{
    using Weather=clouds::StaticWeatherMode;
    std::vector<SharedCloudCase> sequence;
    for (UINT i=0;i<5;i++)
    {
        SharedCloudCase scene{"gbv_history_"+std::to_string(i),Weather::Partly,40,.5,1327,3};
        scene.width=7;
        scene.height=5;
        sequence.push_back(std::move(scene));
    }
    return sequence;
}

constexpr UINT64 HistoryPixelBytes=160;

#include "GroundShadowProbe.h"
#include "DiversityFixtures.inl"
#include "FixFixtures.inl"

std::vector<SharedCloudCase> VisualSmokeCases(UINT mode)
{
    using Weather = clouds::StaticWeatherMode;
    std::vector<SharedCloudCase> scenes;
    if (mode==1)
    {
        constexpr uint64_t base = uint64_t((std::chrono::sys_days(std::chrono::year{2012}/8/3)-celestial::Epoch).count())*
            envsun::DayMilliseconds;
        const auto sunAt = [&](UINT minute) {
            const uint64_t t=base+uint64_t(minute)*60000;
            const celestial::TimeSample time{t,t,1,1,1,1,false,celestial::Discontinuity::FirstSample};
            const auto sun=celestial::CaptureSun01(time);
            if (!sun) Fail("Visual smoke dawn sample");
            return sun->sunElevation;
        };
        constexpr double civilDawn=-6.0*std::numbers::pi/180.0;
        const auto findDawn = [&](UINT day) {
            double previous=sunAt(day);
            for (UINT minute=day+1; minute<day+1440; ++minute)
            {
                const auto next=sunAt(minute);
                if (previous<civilDawn && next>=civilDawn) return minute;
                previous=next;
            }
            Fail("Visual smoke dawn crossing unavailable");
        };
        const UINT start=findDawn(0), finish=findDawn(1440);
        for (UINT frame=0; frame<=96; ++frame)
        {
            const UINT minute=start+((finish-start)*frame+48)/96;
            SharedCloudCase scene{"day_"+std::to_string(frame),Weather::Partly,0,.5,minute,3};
            scene.width=384;
            scene.height=144;
            scenes.push_back(scene);
        }
        return scenes;
    }
    clouds::WeatherTimelinePlan plan;
    plan.modes={Weather::Clear,Weather::Partly,Weather::Overcast,Weather::RainSF,Weather::Clear};
    plan.segmentDuration=240.0f;
    for (UINT frame=0; frame<=80; ++frame)
    {
        SharedCloudCase scene{"weather_"+std::to_string(frame),Weather::Clear,0,.5,750,3};
        scene.extraMs=frame*12000;
        scene.width=320;
        scene.height=180;
        scene.groundMode=1;
        scene.timeline=clouds::EvaluateWeatherTimeline(plan,float(frame)*12.0f);
        scenes.push_back(scene);
    }
    return scenes;
}

#include "CloudHistory.inl"

void ProbeSharedCloud(Renderer& renderer, ID3D12RootSignature* layout, const SharedCloudPipelines& pipelines,
    const TransportFixture& fixture, Grid grid, ID3D12Resource* tau, ID3D12Resource* multiple,
    const std::filesystem::path& directory, bool dynamic)
{
    using Weather = clouds::StaticWeatherMode;
    const bool gate = GetEnvironmentVariableW(L"OGSR_DISK_GATE",nullptr,0) > 0;
    const bool gbv = renderer.GpuValidationEnabled();
    const GroundShadowRun ground = pipelines.ground;
    const bool groundTiming=ground.mode==GroundTiming, groundCalibration=ground.mode==GroundCalibration;
    const bool benchmark=pipelines.frontend.fixtures==4;
    const bool timingsOnly = benchmark || groundTiming || (!ground.mode &&
        GetEnvironmentVariableW(L"OGSR_DISK_TIMES_ONLY",nullptr,0) > 0);
    const auto denoise = ReadDenoiseSettings();
    const bool denoiseControl=ReadViewOption(L"OGSR_DENOISE_CONTROL",1)!=0;
    const bool denoiseFixtures=denoise.Active() || denoiseControl;
    const bool timestampsOnly = benchmark || groundTiming || (denoiseFixtures && denoise.timing);
    const UINT visualSmoke=ReadViewOption(L"OGSR_VISUAL_SMOKE",2);
    auto scenes = visualSmoke ? VisualSmokeCases(visualSmoke) : ground.mode ? GroundShadowCases(ground) : benchmark ? HistoryBenchmarkCases() :
        pipelines.frontend.fixtures==5 ? HistoryValidationCases() :
        pipelines.frontend.fixtures==3 ? InvalidationHistoryCases() :
        dynamic ? DynamicSharedCases(directory) :
        gate ? DiskGateCases(directory) : std::vector<SharedCloudCase>{
        {"day_no_clouds", Weather::Partly, 40, .5, 1327, 3, false},
        {"day_clouds", Weather::Partly, 40, .5, 1327, 3},
        {"day_sun_only", Weather::Partly, 40, .5, 1327, 1},
        {"day_moon_only", Weather::Partly, 40, .5, 1327, 2},
        {"low_sun", Weather::Partly, 6, .5, 330, 3},
        {"sunset", Weather::Partly, -.1, .002, 1327, 3},
        {"after_sunset", Weather::Partly, -1, .002, 1327, 1},
        {"rain_sf", Weather::RainSF, 31, .5, 620, 3},
        {"overcast", Weather::Overcast, 31, .5, 620, 3},
        {"transition", Weather::Overcast, 31, .5, 620, 3, true, true},
        {"twilight", Weather::Partly, -12, .5, 1380, 3},
        {"moon_full", Weather::Partly, -24, .5, 0, 2, true, false, 1},
        {"moon_full_no_clouds", Weather::Partly, -24, .5, 0, 2, false, false, 1},
        {"moon_new", Weather::Partly, -24, .5, 0, 2, true, false, -1},
        {"zero_sources", Weather::Partly, 40, .5, 1327, 0},
    };
    if (!ground.mode && (pipelines.frontend.fixtures==1 || pipelines.frontend.fixtures==2))
        scenes=ViewQualificationCases(std::move(scenes));
    if (pipelines.frontend.fixtures==2)
        scenes=StationaryHistoryCases(scenes);
    const UINT formCapture = ReadViewOption(L"OGSR_CLOUD_FORM_CAPTURE",4);
    constexpr std::array<UINT,5> ablations{0,8,13,14,15};
    const UINT formAblation = ablations[ReadViewOption(L"OGSR_CLOUD_FORM_ABLATION",4)];
    const bool denserPrimary = ReadViewOption(L"OGSR_CLOUD_FORM_DENSER",1) != 0;
    if (formCapture==1)
        std::erase_if(scenes, [](const auto& scene) {
            return scene.name!="day_24" && scene.name!="day_42" && scene.name!="weather_20";
        });
    if (formCapture==2)
    {
        std::erase_if(scenes, [](const auto& scene) {
            const auto index=std::stoi(scene.name.substr(scene.name.find('_')+1));
            return index%4!=0 && scene.name!="day_42";
        });
        if (ground.mode)
        {
            const auto part = std::find_if(scenes.begin(),scenes.end(),[](const auto& scene) {
                return scene.name=="weather_20";
            });
            if (part==scenes.end()) Fail("Partly control missing");
            const auto recipe=*part;
            auto control=recipe;
            control.name="weather_20_yaw";
            control.groundYaw=12;
            scenes.push_back(control);
            control=recipe;
            control.name="weather_20_wind";
            control.groundWindSeconds=45;
            scenes.push_back(control);
            control=recipe;
            control.name="weather_20_off";
            control.groundMode=0;
            scenes.push_back(control);
        }
    }
    if (formCapture==3)
    {
        const auto matched = std::find_if(scenes.begin(),scenes.end(),[](const auto& scene) {
            return scene.name=="day_42" || scene.name=="weather_20";
        });
        if (matched==scenes.end()) Fail("Timing control missing");
        const auto recipe=*matched;
        scenes.assign(24,recipe);
    }
    if (formCapture==4)
    {
        if (visualSmoke!=2) Fail("Rain control requires perspective");
        SharedCloudCase rain{"rainsf_static",Weather::RainSF,31,.5,620,3};
        rain.width=256;
        rain.height=144;
        rain.groundMode=1;
        auto interrupt=rain;
        interrupt.name="rain_interrupt";
        interrupt.timeline=clouds::WeatherTimelineVisual{clouds::WeatherTimelineKind::ThreeState,
            Weather::Overcast,Weather::RainSF,Weather::Clear,.35f,.45f};
        scenes={rain,interrupt};
    }
    const UINT diversityCapture = ReadViewOption(L"OGSR_DIVERSITY_CAPTURE",9);
    const UINT diversityGbv = ReadViewOption(L"OGSR_DIVERSITY_GBV",2);
    const bool zeroHigh = ReadViewOption(L"OGSR_DIVERSITY_ZERO_HIGH",1) != 0;
    const bool doubleHigh = ReadViewOption(L"OGSR_DIVERSITY_DOUBLE_HIGH",1) != 0;
    const bool skipHighLight = ReadViewOption(L"OGSR_DIVERSITY_HIGH_LIGHT_OFF",1) != 0;
    const bool skipHighGround = ReadViewOption(L"OGSR_DIVERSITY_HIGH_GROUND_OFF",1) != 0;
    const bool typeDiagnostic = ReadViewOption(L"OGSR_DIVERSITY_TYPES",1) != 0;
    const bool homogeneous = ReadViewOption(L"OGSR_DIVERSITY_HOMOGENEOUS",1) != 0;
    if (diversityCapture)
    {
        if (!visualSmoke) Fail("Diversity captures require visual smoke");
        if (diversityCapture < 6)
            UpdateDiversityCases(scenes,diversityCapture,visualSmoke==2);
        else
            UpdateFixCases(scenes, diversityCapture);
        if (ReadViewOption(L"OGSR_DIVERSITY_NO_RECEIVER",1))
            for (auto& scene : scenes) scene.groundMode = 0;
    }
    if (ReadViewOption(L"OGSR_DIVERSITY_FIXED_ONLY",1))
    {
        if (!visualSmoke) Fail("Fixed-only capture requires visual smoke");
        std::erase_if(scenes, [](const auto& scene) { return scene.timeline.has_value() || scene.mixed; });
        if (scenes.empty()) Fail("Fixed-only capture has no scenes");
    }
    if (diversityGbv)
    {
        if (!gbv || ground.mode!=GroundGbv || pipelines.diversity!=3)
            Fail("Diversity GBV requires the combined ground validation route");
        if (diversityGbv==2)
        {
            for (auto& scene : scenes)
            {
                scene.name += "_transition";
                scene.timeline = DiversityTransition();
            }
        }
    }
    const UINT referenceSampling = ReadViewOption(L"OGSR_DIVERSITY_REFERENCE",1);
    const UINT macroOff = ReadViewOption(L"OGSR_DIVERSITY_MACRO_OFF",1);
    const UINT fixedHigh = ReadViewOption(L"OGSR_DIVERSITY_FIXED_HIGH",1);
    const UINT opticalPercent = ReadFixPercent(L"OGSR_DIVERSITY_OPTICS",100);
    const UINT coverageOffset = ReadFixPercent(L"OGSR_DIVERSITY_COVERAGE",200);
    if (!visualSmoke && !ground.mode && gate && !dynamic && !gbv)
    {
        wchar_t fixture[80]{};
        const DWORD length = GetEnvironmentVariableW(L"OGSR_DISK_FIXTURE",fixture,std::size(fixture));
        if (length >= std::size(fixture))
            Fail("OGSR_DISK_FIXTURE value is too long");
        if (length)
        {
            const std::wstring_view selected(fixture,length);
            std::erase_if(scenes,[&](const auto& scene) {
                return std::wstring(scene.name.begin(),scene.name.end()) != selected;
            });
        }
        else if (GetEnvironmentVariableW(L"OGSR_DISK_FOCUS",nullptr,0) > 0)
        {
            constexpr std::array<std::string_view,10> focus{"disk_half_horizon","disk_hidden",
                "two_zero_96","two_after_zero_96","three_zero_96","three_after_zero_96",
                "three_before_one_96","interrupt_2","disk_cloud_off","disk_pole"};
            std::erase_if(scenes,[&](const auto& scene) {
                return std::find(focus.begin(),focus.end(),scene.name) == focus.end();
            });
        }
        if (scenes.empty())
            Fail("OGSR_DISK_FIXTURE does not name a disk gate fixture");
    }
    if (!ground.mode && gbv && pipelines.frontend.fixtures!=5)
    {
        if (!gate) Fail("Disk GBV requires OGSR_DISK_GATE");
        std::erase_if(scenes,[](const auto& scene) { return scene.name != "three_before_one_96"; });
    }
    const bool vacuum = std::string_view(fixture.name) == "vacuum";
    if (denoiseFixtures)
    {
        if (dynamic || !visualSmoke || pipelines.diversity!=3 || pipelines.frontend.phase ||
            pipelines.frontend.history || groundTiming || groundCalibration)
            Fail("Denoise requires stationary combined FIX-01 and fresh full rays");
        PrepareDenoiseCases(scenes,denoise);
    }
    const UINT cloudSteps = denoiseFixtures && denoise.primary ? denoise.primary : denserPrimary ? 192 : 96;
    constexpr UINT airSteps = 96;
    const UINT mainTicks = dynamic ? 14 : 10;
    const bool gather = pipelines.transition.evaluate != nullptr || pipelines.fixed.evaluate != nullptr;
    const bool sampleReadback = gather && pipelines.audit;
    const UINT historyTicks = mainTicks + (gather ? 2 : 0);
    const bool historyAvailable = pipelines.measuredHistory != nullptr;
    const bool queued = dynamic || (historyAvailable && !benchmark);
    const UINT wholeFrameTicks = historyTicks + (historyAvailable ? 2 : 0);
    const UINT groundTick = wholeFrameTicks;
    const UINT denoiseTick = wholeFrameTicks + (benchmark ? 2 : 0) + (ground.mode ? 6 : 0);
    const UINT ticksCount = denoiseTick + (denoise.Active() ? 6u : 0u);
    auto* device = renderer.Device();
    NoiseVolume noise;
    WeatherMap weather;
    const NoiseParams noiseSettings;
    noise.Initialize(renderer, noiseSettings);
    noise.Generate(noiseSettings);
    weather.Initialize(renderer, 7331);
    const auto upload = [&](const void* data, size_t size, size_t allocation) {
        auto resource = Buffer(device, allocation, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ);
        void* map = nullptr;
        const D3D12_RANGE noRead{0,0};
        ThrowIfFailed(resource->Map(0, &noRead, &map), "Map cloud transport input");
        std::memcpy(map, data, size);
        resource->Unmap(0, nullptr);
        return resource;
    };
    D3D12_DESCRIPTOR_HEAP_DESC heap{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, dynamic ? 7u : 4u,
                                    D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, 0};
    const auto stride = device->GetDescriptorHandleIncrementSize(heap.Type);
    const auto makeDescriptors = [&](ID3D12Resource* frameTau, ID3D12Resource* framePsi) {
        ComPtr<ID3D12DescriptorHeap> descriptors;
        ThrowIfFailed(device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&descriptors)), "Create cloud transport descriptors");
        const auto cpu = descriptors->GetCPUDescriptorHandleForHeapStart().ptr;
        device->CreateShaderResourceView(frameTau, nullptr, {cpu});
        device->CreateShaderResourceView(framePsi, nullptr, {cpu+stride});
        device->CreateShaderResourceView(noise.ShaderResource(), nullptr, {cpu+2*stride});
        device->CreateShaderResourceView(weather.ShaderResource(), nullptr, {cpu+3*stride});
        return descriptors;
    };
    const auto fixedDescriptors = makeDescriptors(tau,multiple);
    std::unique_ptr<CloudHistory> cloudHistory;
    if (denoise.Active())
        cloudHistory=std::make_unique<CloudHistory>(device,denoise);
    std::ofstream denoiseCsv;
    if (denoiseFixtures)
    {
        denoiseCsv.open(directory/"denoise.csv");
        if (!denoiseCsv) Fail("Open denoise evidence CSV");
        denoiseCsv << "name,step,sequence,generation,reset,fault,mode,sampling,readback,fence,temporal_start,temporal_end,"
            "spatial_start,spatial_end,resolved_start,resolved_end,total_start,total_end,frequency\n";
    }
    UINT64 frequency = 0;
    ThrowIfFailed(renderer.Queue()->GetTimestampFrequency(&frequency), "Cloud transport timestamps");
    if (frequency == 0)
        Fail("Cloud transport timestamp frequency is zero");
    std::ofstream csv(directory / (std::string(fixture.name)+".shared.csv"));
    csv << "name,width,height,enabled,transition,source_mask,time_ms,session,epoch,frame,medium_generation,"
           "sun_elevation,observer_height,moon_fraction,solar_shadow_cap_m,shadow_steps,cloud_steps,air_steps,"
           "default_resource_bytes,view_start,view_end,solar_start,solar_end,lunar_start,lunar_end,star_start,star_end,"
           "compose_start,compose_end,frequency,prepare_ms,readback_wall_ms" << std::setprecision(10);
    std::ofstream groundCsv;
    if (ground.mode)
    {
        groundCsv.open(directory/(std::string(fixture.name)+".ground.csv"));
        if (!groundCsv) Fail("Open ground shadow evidence CSV");
        groundCsv << "name,width,height,map_width,map_height,min_x,min_z,extent_m,receiver_y,shadow_mode,"
            "ground_steps,ref_steps,cap_m,validation_kind,wind_x_m,wind_z_m,yaw_deg,pitch_deg,time_ms,"
            "sun_elevation_deg,sun_azimuth_deg,transition_mode,cloud_enabled,block,repeat,warmup,frequency,"
            "whole_start,probe_start,probe_end,map_start,map_end,view_start,view_end,whole_end,submitted_fence\n"
            << std::setprecision(17);
    }
    std::ofstream groundFixParityCsv;
    GroundFixParity groundFixParity;
    if (ground.fix01 && !groundTiming)
    {
        groundFixParityCsv.open(directory/(std::string(fixture.name)+".fix-parity.csv"));
        if (!groundFixParityCsv) Fail("Open FIX-01 ground shadow parity CSV");
        groundFixParityCsv << "name,view_exact_mismatches,diagnostic_exact_mismatches,sky_exact_mismatches,"
            "baseline_neutral_mismatches,cloud_off_mismatches,solar_only_max_relative,solar_scale_max_relative\n"
            << std::setprecision(17);
    }
    std::ofstream generations;
    std::unique_ptr<DynamicAtmosphereLut> publisher;
    ComPtr<ID3D12PipelineState> apPso;
    if (dynamic)
    {
        generations.open(directory/"lut-generations.csv");
        generations << "frame,requested_mie,published_mie,published_id,pending_id,work,rejected_id,published_now,cache_hit,"
                       "ready_fence,consumer_fence,published_request_frame,retired_count\n" << std::setprecision(12);
        publisher = std::make_unique<DynamicAtmosphereLut>(renderer,layout,fixture,grid,tau,multiple);
        apPso = Pipeline(device,layout,"AtmosphereTransportAP.hlsl","TwilightAp",true);
        csv << ",update_start,update_end,ap_start,ap_end,weather_kind,source_weather,target_weather,outer_weather,source_mix,outer_mix,"
               "wind_x_m,wind_z_m,paused,resized,actual_mie";
    }
    csv << ",evaluate_start,evaluate_end,disk_allocation_bytes,record_ms,submit_ms";
    if (visualSmoke)
        csv << ",visual_mode,weather_kind,source_weather,target_weather,weather_mix,wind_x_m,wind_z_m,moon_y,ground_steps";
    if (denoiseFixtures && denoise.fixture)
        csv << ",transition_selector,source_weight,target_weight,outer_weight";
    csv << '\n';
    std::ofstream viewCsv;
    if (pipelines.frontend.fixtures || pipelines.frontend.enabled)
    {
        viewCsv.open(directory/"view-dispatch.csv");
        viewCsv << "name,width,height,phase_code,trace_samples,view_groups,audit_measured\n";
    }
    std::ofstream historyCsv;
    if (historyAvailable)
    {
        historyCsv.open(directory/"history.csv");
        historyCsv << "name,ordinal,generation,reset,phase_code,samples,dense,history_start,history_end,frequency,"
                      "bytes,allocated_bytes,history_address,last_use,previous_complete,frame_slot,inflight_before,"
                      "consumer_fence,read_role,write_role,invalid\n";
    }
    std::ofstream benchmarkCsv;
    if (benchmark)
    {
        benchmarkCsv.open(directory/"benchmark.csv");
        benchmarkCsv << "name,arm,block,step,moving,samples,phase,history_start,history_end,gpu_start,gpu_end,readback_bytes,"
                        "cpu_fence_wait_ms,poison_upload,history_allocation\n";
    }
    using Readback = std::pair<uint64_t,std::function<void()>>;
    std::deque<Readback> outstanding;
    struct FrameLifetime
    {
        Renderer& renderer;
        bool needsDrain;
        ~FrameLifetime()
        {
            if (needsDrain && !renderer.TryWaitForGpu())
                TerminalFailClosed("Shared cloud frame sequence ownership");
        }
    } lifetime{renderer,queued};
    ComPtr<ID3D12Resource> history;
    std::vector<char> historyKey;
    uint64_t historyLastUse=0, lastHistoryOrdinal=0;
    UINT generation=0, nextPhase=pipelines.frontend.startPhase;
    UINT64 historyBytes=0;
    constexpr uint64_t base = uint64_t((std::chrono::sys_days(std::chrono::year{2012}/8/3)-celestial::Epoch).count())*
                                envsun::DayMilliseconds;
    uint64_t frame = 0;
    uint64_t lastEpoch = 0;
    for (const auto& scene : scenes)
    {
        const bool useHistory=historyAvailable && (!benchmark || scene.benchmarkArm=='C');
        if (vacuum && std::string_view(scene.name) != "zero_sources" && std::string_view(scene.name) != "moon_full")
            continue;
        using Clock = std::chrono::steady_clock;
        const auto start = Clock::now();
        const uint64_t ms = base+uint64_t(scene.timeMinute)*60000+scene.extraMs;
        frame+=1+scene.ordinalSkip;
        const bool resized = scene.resizeProbe || (dynamic && !pipelines.frontend.fixtures && frame == 88);
        if (resized) renderer.Resize(384,216);
        if (scene.publishFenceProbe && !renderer.TryWaitForGpu())
            TerminalFailClosed("Publication fixture previous fence");
        auto gpuFrame = queued ? renderer.BeginFrame() : Renderer::Frame{};
        if (queued && !gpuFrame.valid) Fail("Queued cloud frame unavailable");
        const UINT slot=gpuFrame.backBufferIndex;
        const auto inflight=renderer.InflightSubmissionCount();
        if (publisher) publisher->Request(scene.aerosol,frame);
        const Model& medium = publisher ? publisher->Active().medium : fixture.medium;
        auto* frameTau = publisher ? publisher->Active().tau.Get() : tau;
        auto* framePsi = publisher ? publisher->Active().psi.Get() : multiple;
        const uint64_t mediumGeneration = publisher ? publisher->Active().id : vacuum ? 2 : 1;
        const double physicalMie = publisher ? publisher->Active().aerosol : 1;
        const auto descriptors = publisher ? makeDescriptors(frameTau,framePsi) : fixedDescriptors;
        const auto gpu = descriptors->GetGPUDescriptorHandleForHeapStart().ptr;
        const UINT width = scene.width ? scene.width : dynamic && frame >= 88 ? 128 : 160;
        const UINT height = scene.height ? scene.height : width*9/20;
        static_assert(sizeof(Diagnostic) == 64);
        const auto regions = MakeSharedCloudAuditLayout(width,height,airSteps,cloudSteps,dynamic ? 2 : 0,ticksCount);
        const UINT count = regions.pixels;
        const UINT mapWidth = ground.fix01 ? scene.groundFixMapWidth :
            !ground.mode ? 0u : ground.mode==GroundGbv ? 16u : ground.mapWidth;
        const UINT64 mapRecords = UINT64(mapWidth)*mapWidth;
        const UINT64 planeBytes = UINT64(count)*sizeof(Diagnostic);
        if (ground.mode && (!mapWidth || mapRecords>count || GroundProbeCount>count ||
            5*planeBytes>regions.imageBytes || queued || benchmark))
            Fail("Ground shadow output planes and serialized frame ownership");
        if (ground.fix01 && (width!=256 || height!=144 || (mapWidth!=96 && mapWidth!=192)))
            Fail("FIX-01 resolution exceeds scoped snapshot layout");
        const UINT mapCount = static_cast<UINT>(mapRecords);
        const UINT groundSteps=scene.groundStepOverride ? scene.groundStepOverride : ground.steps;
        const UINT refSteps=(ground.mode==GroundQuality || groundCalibration) && scene.groundMode==2 ?
            GroundReferenceSteps : 0;
        const UINT auditLane = visualSmoke || benchmark || pipelines.projection ? UINT_MAX :
            scene.auditLane < count ? scene.auditLane : width*(height*42/72)+width/2;
        const UINT64 imageBytes = regions.imageBytes;
        const UINT64 auditBytes = regions.auditBytes;
        const UINT64 apBytes = dynamic ? 2*sizeof(Diagnostic) : 0;
        const UINT64 metadataSize = useHistory ? UINT64(count)*sizeof(Diagnostic) : 0;
        const UINT64 size = regions.frameBytes+metadataSize;
        const auto discontinuity = !dynamic || frame == 1 ? celestial::Discontinuity::FirstSample :
            lastEpoch != scene.epoch ? celestial::Discontinuity::Seek : celestial::Discontinuity::None;
        const UINT64 session=queued || benchmark || denoise.reprojection || denoise.fixture ? 1u : frame;
        const celestial::TimeSample time{ms,ms,frame,session,scene.epoch,1,scene.paused,discontinuity};
        lastEpoch = scene.epoch;
        const auto sun = !scene.fixSunFixture && (visualSmoke || dynamic || scene.replayDynamic) ? celestial::CaptureSun01(time) :
            celestial::Capture(time,celestial::SolarSource::DirectionFixture,Direction(scene.sunElevation,scene.sunAzimuth));
        if (!sun) Fail("Cloud lighting sun fixture");
        const auto realMoon = celestial::CaptureMoon(*sun);
        if (!realMoon) Fail("Cloud lighting moon fixture");
        const Vec3 moonPosition = Direction(35,200)*380000.0;
        const auto moon = scene.lunarFixture == 0 ? *realMoon : celestial::MoonGeometry(moonPosition,
            moonPosition*(scene.lunarFixture > 0 ? -100.0 : 100.0));
        const celestial::UnifiedState state{*sun, moon, celestial::SiderealAngle(time.sampledMs)};
        const auto stars = BinStars(state, medium, scene.heightKm, width, height, false);
        if (stars.samples.empty()) Fail("Cloud lighting star fixture has no samples");
        const auto ranges = upload(stars.ranges.data(), stars.ranges.size()*sizeof(StarRange),
            stars.ranges.size()*sizeof(StarRange));
        const auto samples = upload(stars.samples.data(), stars.samples.size()*sizeof(Float4),
            stars.samples.size()*sizeof(Float4));

        clouds::Camera camera;
        camera.position = {scene.diversityWorldX,float(scene.heightKm*1000.0),scene.diversityWorldZ};
        clouds::CloudParams a{}, b{};
        clouds::ApplyStaticWeatherMode(scene.weather, a);
        clouds::ApplyStaticWeatherMode(Weather::RainSF, b);
        // RainSF снимается в момент входа в сцену. Абсолютное время Солнца
        // остаётся прежним, а время ветра идёт от начала этой же сессии.
        const uint64_t sessionStart = scene.weather == Weather::RainSF || scene.mixed ? ms : base;
        auto wind = clouds::FixedCloudAdvection(double(time.sampledMs-sessionStart)/1000.0+
            scene.groundWindSeconds, {6.0,3.0});
        if (dynamic || scene.replayDynamic)
        {
            constexpr uint64_t timelineOrigin = base + 840ull*60000;
            const double elapsed = double(time.sampledMs-timelineOrigin)/1000.0+scene.windSecondsOffset;
            clouds::CloudAdvection advection;
            advection.Advance(1,std::min(elapsed,7200.0),{.24,.12},false);
            advection.Advance(2,std::max(elapsed-7200.0,0.0),{-.08,.25},false);
            wind = advection.Snapshot();
        }
        wind.displacement.x += scene.denoiseLowSeconds * 6.0;
        wind.displacement.z += scene.denoiseLowSeconds * 3.0;
        auto cloud = scene.timeline ? SharedTimelineConstants(*scene.timeline,camera,width,height,wind) :
            scene.mixed ? clouds::BuildTransitionCloudConstants(camera,clouds::LerpCloudParams(a,b,.5f),
            a,b,.5f,width,height,wind,clouds::CloudDebugMode::Final) :
            clouds::BuildCloudConstants(camera,a,width,height,wind,clouds::CloudDebugMode::Final);
        if (formAblation)
        {
            const float ablation=static_cast<float>(formAblation);
            cloud.weatherC.w=ablation;
            cloud.transitionSource.weatherC.w=ablation;
            cloud.transitionTarget.weatherC.w=ablation;
            cloud.transitionOuter.weatherC.w=ablation;
        }
        if (scene.fixWeatherType)
            cloud.weatherA.y += *scene.fixWeatherType;
        const bool mixed = cloud.transitionParams.x > 1.5f;
        const auto upperWind = clouds::FixedCloudAdvection(
            wind.timeSeconds + scene.diversityHighWindSeconds + scene.denoiseHighSeconds,{12.0,-17.0});
        const bool diversityActive = pipelines.diversity && (mixed || cloud.stormFrontParams2.w <= 0.5f);
        if (diversityActive)
        {
            // Геометрические профили новых низких полей достигают большей заполненности.
            // Оптический масштаб фиксируем для всей серии, включая light и ground rays.
            if (pipelines.diversity & 1u)
            {
                const auto scaleLow = [&](auto& state) {
                    if (coverageOffset && state.stormFrontParams2.w <= 0.5f)
                        state.weatherA.x += (float(coverageOffset) - 100.0f) * 0.002f;
                    if (state.stormFrontParams2.w <= 0.5f)
                        state.layerShape.z *= opticalPercent ? 0.01f * float(opticalPercent) : 0.32f;
                };
                scaleLow(cloud);
                scaleLow(cloud.transitionSource);
                scaleLow(cloud.transitionTarget);
                scaleLow(cloud.transitionOuter);
            }
            cloud.referenceMacro3.z = float(std::fmod(upperWind.displacement.x,320000.0));
            cloud.referenceMacro3.w = float(std::fmod(upperWind.displacement.z,320000.0));
            cloud.visualFlags.z = zeroHigh ? 0.0f : DiversityCoverage(scene);
            cloud.visualFlags.w = float(pipelines.diversity | (doubleHigh ? 4u : 0u) |
                (skipHighLight ? 8u : 0u) | (skipHighGround ? 16u : 0u) | (typeDiagnostic ? 32u : 0u) |
                (homogeneous ? 64u : 0u) | (referenceSampling ? 128u : 0u) | (macroOff ? 256u : 0u) | (fixedHigh ? 512u : 0u));
        }
        const auto cb = upload(&cloud, sizeof(cloud), (sizeof(cloud)+255)&~size_t(255));
        Input light = PackMedium(medium);
        light.planet.z = float(scene.heightKm);
        light.sun = Pack(state.sun.toSun, medium.g);
        light.irradiance = Pack(scene.sources & 1 ? medium.irradiance : Vec3{});
        auto lunar = light;
        lunar.sun = Pack(state.moon.toMoon, medium.g);
        lunar.irradiance = Pack(scene.sources & 2 ? celestial::LunarIrradiance(medium.irradiance, state.moon) : Vec3{});
        auto moonDisk = light;
        moonDisk.irradiance = Pack(scene.sources & 2 ? medium.irradiance : Vec3{});
        const std::array<Input,3> inputs{light,lunar,moonDisk};
        const auto input = upload(inputs.data(),sizeof(inputs),sizeof(inputs));
        const double yaw = scene.diversityAimSun ?
            std::atan2(state.sun.toSun.x,state.sun.toSun.z)*180.0/std::numbers::pi : scene.groundYaw;
        const double pitch = scene.diversityPitch.value_or(GroundPitch);
        PerspectiveProjection projection{};
        ComPtr<ID3D12Resource> projectionCb;
        if (pipelines.projection)
        {
            projection = ground.mode ? GroundShadowProjection(width,height,yaw,pitch) :
                FixedPerspective(width,height,pipelines.projection);
            projection.right.w *= scene.denoiseFovScale;
            projection.up.w *= scene.denoiseFovScale;
            projectionCb = upload(&projection,sizeof(projection),256);
        }
        ComPtr<ID3D12Resource> apInput;
        if (dynamic)
        {
            std::array<Input,2> rays{light,lunar};
            for (auto& ray : rays)
            {
                ray.view = Pack(Direction(17,25),medium.homogeneous);
                ray.planet.w = .75f;
            }
            apInput = upload(rays.data(),sizeof(rays),sizeof(rays));
        }
        std::array<Float4,3> celestialOptions{{
            {float(std::sin(celestial::SolarAngularRadius)),
                float(celestial::DiskProjectedSolidAngle(celestial::SolarAngularRadius)), 1, scene.sources ? 1.0f : 0.0f},
            Pack(state.moon.toMoon, std::sin(state.moon.angularRadius)),
            Pack(state.moon.moonToSun, scene.sources & 2 ? celestial::LunarDiffuseAlbedo : 0),
        }};
        if (ground.mode)
            celestialOptions={GroundSquare,
                Float4{float(mapWidth),float(mapWidth),float(scene.groundMode),float(groundSteps)},
                Float4{GroundSunCapM,float(refSteps),float(scene.groundValidation),1}};
        auto* frameDenoise=diversityActive ? cloudHistory.get() : nullptr;
        if (frameDenoise)
        {
            if (queued)
                Fail("Denoise uses the serialized combined FIX-01 fixture");
            const std::array identity{mediumGeneration,time.timeEpoch,UINT64(scene.sources),
                UINT64(scene.enabled),UINT64(pipelines.projection),time.sampledMs};
            const std::array advection{wind.displacement.x,wind.displacement.z,
                scene.diversityHighWindSeconds};
            const float margin=std::max(0.0f,cloud.weatherC.z);
            const bool threeState=mixed && cloud.transitionParams.x > 1.5f;
            const Float4 bounds{(threeState ? cloud.transitionParams.z : cloud.cameraForwardLayerBottom.w-margin)*.001f,
                (threeState ? cloud.transitionParams.w : cloud.layerShape.x+margin)*.001f,cloud.shaping.y*.001f,
                cloud.cameraPositionTime.y*.001f};
            const auto& position=cloud.cameraPositionTime;
            const CloudMotionFrame motion{{position.x,position.y,position.z,0},bounds,projection,
                light.sun,lunar.sun,light.irradiance,lunar.irradiance,CloudMotionWeather(scene),
                wind.displacement,upperWind.displacement,scene.denoiseFrameSeconds};
            const std::array<UINT64, 8> motionIdentity{time.session,time.timeEpoch,mediumGeneration,scene.sources,
                scene.enabled,pipelines.projection,projection.mode,scene.paused};
            frameDenoise->Prepare(width,height,scene.denoiseStep,scene.denoiseFault,!pipelines.projection,
                scene.denoiseMode==UINT_MAX ? denoise.mode : scene.denoiseMode,
                scene.denoiseSampling==UINT_MAX ? denoise.sampling : scene.denoiseSampling,bounds,
                motion,motionIdentity,identity,advection,inputs,cloud,projection,celestialOptions);
        }
        else if (cloudHistory)
            cloudHistory->Invalidate();
        const UINT captureStep=scene.denoiseStep;
        const bool captureDenoise=denoiseFixtures && !timestampsOnly &&
            (denoise.captureAll || denoise.resetTest || count<=576 || captureStep==1 || captureStep==4 || captureStep==8 ||
             captureStep==16 || captureStep==32 || captureStep==denoise.frames);
        UINT phaseCode=pipelines.frontend.phase;
        bool historyReset=false;
        ComPtr<ID3D12Resource> historyPoison;
        uint64_t previousUse=0;
        if (useHistory)
        {
            if (frame > (1u<<24) || generation >= (1u<<24))
                Fail("History evidence ordinal/generation exceeds exact FP32 integer range");
            std::vector<char> key;
            const auto append=[&](const auto& field) {
                const auto* bytes=reinterpret_cast<const char*>(&field);
                key.insert(key.end(),bytes,bytes+sizeof(field));
            };
            append(width); append(height); append(time.sampledMs); append(time.session); append(time.timeEpoch);
            append(mediumGeneration); append(scene.sources); append(scene.enabled); append(mixed);
            append(wind.displacement.x); append(wind.displacement.z);
            append(inputs); append(cloud); append(celestialOptions);
            historyReset=historyKey!=key || (lastHistoryOrdinal && frame!=lastHistoryOrdinal+1) ||
                (benchmark && scene.benchmarkStep==0);
            if (historyReset)
            {
                historyKey=std::move(key);
                ++generation;
                nextPhase=pipelines.frontend.startPhase;
            }
            else
            {
                phaseCode=1+nextPhase;
                nextPhase=(nextPhase+1)&3;
            }
            const UINT64 bytes=UINT64(count)*HistoryPixelBytes;
            if (bytes!=historyBytes)
            {
                history=Buffer(device,bytes,D3D12_HEAP_TYPE_DEFAULT,D3D12_RESOURCE_STATE_COMMON,
                    D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
                const std::vector<UINT> pattern(bytes/sizeof(UINT),0x7fc01234u);
                historyPoison=upload(pattern.data(),bytes,bytes);
                historyBytes=bytes;
                historyLastUse=0;
            }
            previousUse=historyLastUse;
        }
        const auto frameHistory=useHistory ? history : ComPtr<ID3D12Resource>{};
        const auto historyAddress=frameHistory ? frameHistory->GetGPUVirtualAddress() : 0;
        const bool previousComplete=!previousUse || renderer.IsFenceComplete(previousUse);
        UINT64 historyAllocation=0;
        if (frameHistory)
        {
            const auto desc=frameHistory->GetDesc();
            historyAllocation=device->GetResourceAllocationInfo(0,1,&desc).SizeInBytes;
        }
        const bool sparse=phaseCode!=0, diagnosticSparse=sparse && !useHistory;
        const UINT phase=sparse ? phaseCode-1 : 0;
        const UINT phaseX=phase&1, phaseY=phase>>1;
        const UINT traceSamples=sparse ? ((width+1-phaseX)/2)*((height+1-phaseY)/2) : count;
        const bool auditMeasured=auditLane<count && (!sparse ||
            (((auditLane%width)&1)==phaseX && (((auditLane/width)&1)==phaseY)));
        const UINT historyGeneration=generation;
        const auto output = Buffer(device, size, D3D12_HEAP_TYPE_DEFAULT,
            D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
        ComPtr<ID3D12Resource> poison;
        if (diagnosticSparse)
        {
            const std::vector<UINT> pattern(size/sizeof(UINT),0x7fc01234u);
            poison=upload(pattern.data(),size,size);
        }
        ComPtr<ID3D12Resource> disk;
        UINT64 diskAllocation = 0;
        if (gather)
        {
            disk = Buffer(device, DiskSampleBytes, D3D12_HEAP_TYPE_DEFAULT,
                D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
            const auto desc = disk->GetDesc();
            diskAllocation = device->GetResourceAllocationInfo(0,1,&desc).SizeInBytes;
        }
        const UINT64 denoiseOffset=regions.readbackBytes+metadataSize+(sampleReadback ? DiskSampleBytes : 0);
        const UINT64 denoiseBytes=captureDenoise && frameDenoise ?
            frameDenoise->ResultBytes()+(denoise.compact ? 0 : frameDenoise->RawBytes()) : 0;
        const auto readbackBytes = timestampsOnly ? 8ull*ticksCount :
            denoiseOffset + denoiseBytes;
        const auto readback = Buffer(device, readbackBytes, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST);
        D3D12_QUERY_HEAP_DESC timer{D3D12_QUERY_HEAP_TYPE_TIMESTAMP, ticksCount, 0};
        ComPtr<ID3D12QueryHeap> queries;
        ThrowIfFailed(device->CreateQueryHeap(&timer,IID_PPV_ARGS(&queries)), "Create cloud timers");
        const auto prepared = Clock::now();
        const UINT options[]{scene.enabled ? 1u : 0u, cloudSteps, auditLane, regions.capacity};
        const SharedCloudVariant& variant = diversityActive ?
            (mixed ? pipelines.diversityTransition : pipelines.diversityFixed) :
            (mixed ? pipelines.transition : pipelines.fixed);
        auto* viewPso=variant.view.Get();
        const bool updateGround=ground.mode && scene.groundMode==2;
        const bool probeGround=updateGround && !groundTiming && (!ground.fix01 || scene.groundFixScene=="partly");
        const bool writeGroundDiagnostics=ground.mode && !groundCalibration && !groundTiming;
        if (ground.mode && ((!groundCalibration && !viewPso) ||
            (updateGround && !variant.groundMap) || (probeGround && !variant.groundProbe)))
            Fail("Incomplete ground shadow PSO set");
        if (benchmark && scene.benchmarkArm=='A')
            viewPso=mixed ? pipelines.frozenTransition.Get() : pipelines.frozenFixed.Get();
        double recordMs = 0;
        Renderer::ImmediateTrace submission;
        const auto record = [&](ID3D12GraphicsCommandList* list)
        {
            const auto recordStart = Clock::now();
            if (benchmark)
                list->EndQuery(queries.Get(),D3D12_QUERY_TYPE_TIMESTAMP,wholeFrameTicks);
            if (ground.mode)
                list->EndQuery(queries.Get(),D3D12_QUERY_TYPE_TIMESTAMP,groundTick);
            if (publisher)
            {
                list->EndQuery(queries.Get(),D3D12_QUERY_TYPE_TIMESTAMP,10);
                publisher->Record(list,descriptors.Get());
                list->EndQuery(queries.Get(),D3D12_QUERY_TYPE_TIMESTAMP,11);
            }
            if (diagnosticSparse)
            {
                TransitionResource(list,output.Get(),D3D12_RESOURCE_STATE_COMMON,D3D12_RESOURCE_STATE_COPY_DEST);
                list->CopyBufferRegion(output.Get(),0,poison.Get(),0,size);
            }
            TransitionResource(list,output.Get(),diagnosticSparse ? D3D12_RESOURCE_STATE_COPY_DEST : D3D12_RESOURCE_STATE_COMMON,
                D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
            if (historyPoison)
            {
                TransitionResource(list,frameHistory.Get(),D3D12_RESOURCE_STATE_COMMON,D3D12_RESOURCE_STATE_COPY_DEST);
                list->CopyBufferRegion(frameHistory.Get(),0,historyPoison.Get(),0,historyBytes);
                TransitionResource(list,frameHistory.Get(),D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
            }
            ID3D12DescriptorHeap* heaps[]{descriptors.Get()};
            list->SetDescriptorHeaps(1,heaps);
            list->SetComputeRootSignature(layout);
            list->SetComputeRootShaderResourceView(0,input->GetGPUVirtualAddress());
            list->SetComputeRootUnorderedAccessView(1,output->GetGPUVirtualAddress());
            const UINT tauOptions[]{TauWidth,TauHeight,0,0};
            const Options multipleOptions{grid.width,grid.height,0,0,0,0,float(fixture.groundAlbedo),MinSeriesDenominator};
            const UINT dimensions[]{0,0,width,height};
            list->SetComputeRoot32BitConstants(3,4,tauOptions,0);
            list->SetComputeRoot32BitConstants(4,8,&multipleOptions,0);
            list->SetComputeRoot32BitConstants(11,4,dimensions,0);
            list->SetComputeRoot32BitConstants(12,12,celestialOptions.data(),0);
            list->SetComputeRootDescriptorTable(5,{gpu});
            list->SetComputeRootDescriptorTable(8,{gpu+stride});
            list->SetComputeRootShaderResourceView(13,samples->GetGPUVirtualAddress());
            list->SetComputeRootShaderResourceView(14,ranges->GetGPUVirtualAddress());
            list->SetComputeRootConstantBufferView(15,cb->GetGPUVirtualAddress());
            list->SetComputeRootDescriptorTable(16,{gpu+2*stride});
            list->SetComputeRoot32BitConstants(17,4,options,0);
            if (projectionCb)
                list->SetComputeRootConstantBufferView(20,projectionCb->GetGPUVirtualAddress());
            if (frameDenoise)
                frameDenoise->BeginTrace(list);
            if (ground.mode)
            {
                const UINT batch[]{0,count,airSteps,0};
                list->SetComputeRoot32BitConstants(2,4,batch,0);
                list->EndQuery(queries.Get(),D3D12_QUERY_TYPE_TIMESTAMP,groundTick+1);
                if (probeGround)
                {
                    if (ground.fix01)
                    {
                        auto probeOptions=celestialOptions;
                        probeOptions[0]=GroundFixWitnessDisk;
                        list->SetComputeRoot32BitConstants(12,12,probeOptions.data(),0);
                    }
                    list->SetPipelineState(variant.groundProbe.Get());
                    list->Dispatch(1,1,1);
                    InsertUavBarrier(list,output.Get());
                    if (ground.fix01)
                        list->SetComputeRoot32BitConstants(12,12,celestialOptions.data(),0);
                }
                list->EndQuery(queries.Get(),D3D12_QUERY_TYPE_TIMESTAMP,groundTick+2);
                list->EndQuery(queries.Get(),D3D12_QUERY_TYPE_TIMESTAMP,groundTick+3);
                if (updateGround)
                {
                    list->SetPipelineState(variant.groundMap.Get());
                    list->Dispatch(DispatchGroupCount(mapCount,32),1,1);
                    // Дорасчёт земли стартует после полной записи поля из того же снимка.
                    InsertUavBarrier(list,output.Get());
                }
                list->EndQuery(queries.Get(),D3D12_QUERY_TYPE_TIMESTAMP,groundTick+4);
            }
            ID3D12PipelineState* passes[]{viewPso,variant.sun.Get(),variant.moon.Get(),variant.stars.Get(),pipelines.compose.Get()};
            for (UINT pass = 0; pass < std::size(passes); ++pass)
            {
                const UINT batch[]{count*pass,count,airSteps,pass==0 ? phaseCode : 0u};
                list->SetComputeRoot32BitConstants(2,4,batch,0);
                if (gather && pass == 1 && !diagnosticSparse)
                {
                    list->EndQuery(queries.Get(),D3D12_QUERY_TYPE_TIMESTAMP,mainTicks);
                    TransitionResource(list,disk.Get(),D3D12_RESOURCE_STATE_COMMON,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
                    list->SetComputeRootUnorderedAccessView(18,disk->GetGPUVirtualAddress());
                    list->SetPipelineState(variant.evaluate.Get());
                    list->Dispatch(DispatchGroupCount(DiskSamplesPerFrame,32),1,1);
                    TransitionResource(list,disk.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
                    list->SetComputeRootShaderResourceView(19,disk->GetGPUVirtualAddress());
                    list->EndQuery(queries.Get(),D3D12_QUERY_TYPE_TIMESTAMP,mainTicks+1);
                }
                else if (gather && pass == 1)
                {
                    list->EndQuery(queries.Get(),D3D12_QUERY_TYPE_TIMESTAMP,mainTicks);
                    list->EndQuery(queries.Get(),D3D12_QUERY_TYPE_TIMESTAMP,mainTicks+1);
                }
                list->EndQuery(queries.Get(),D3D12_QUERY_TYPE_TIMESTAMP,2*pass);
                if (passes[pass] && (pass==0 ? traceSamples!=0 : !diagnosticSparse))
                {
                    list->SetPipelineState(passes[pass]);
                    list->Dispatch(DispatchGroupCount(pass==0 ? traceSamples : count,32),1,1);
                    InsertUavBarrier(list,output.Get());
                }
                list->EndQuery(queries.Get(),D3D12_QUERY_TYPE_TIMESTAMP,2*pass+1);
                if (pass==0 && useHistory)
                {
                    list->EndQuery(queries.Get(),D3D12_QUERY_TYPE_TIMESTAMP,historyTicks);
                    const UINT historyBatch[]{static_cast<UINT>(regions.frameBytes/sizeof(Diagnostic)),count,width,phaseCode};
                    const UINT historyOptions[]{historyGeneration,static_cast<UINT>(frame),0,0};
                    list->SetComputeRoot32BitConstants(2,4,historyBatch,0);
                    list->SetComputeRoot32BitConstants(17,4,historyOptions,0);
                    list->SetComputeRootUnorderedAccessView(18,historyAddress);
                    list->SetPipelineState(pipelines.measuredHistory.Get());
                    list->Dispatch(DispatchGroupCount(count,32),1,1);
                    InsertUavBarrier(list,frameHistory.Get());
                    InsertUavBarrier(list,output.Get());
                    list->SetComputeRoot32BitConstants(17,4,options,0);
                    list->EndQuery(queries.Get(),D3D12_QUERY_TYPE_TIMESTAMP,historyTicks+1);
                }
                else if (pass==0 && historyAvailable)
                {
                    list->EndQuery(queries.Get(),D3D12_QUERY_TYPE_TIMESTAMP,historyTicks);
                    list->EndQuery(queries.Get(),D3D12_QUERY_TYPE_TIMESTAMP,historyTicks+1);
                }
            }
            if (variant.endpointVisibility && !diagnosticSparse)
            {
                list->SetPipelineState(variant.endpointVisibility.Get());
                list->Dispatch(DispatchGroupCount(count,32),1,1);
                InsertUavBarrier(list,output.Get());
            }
            if (dynamic)
            {
                const UINT batch[]{regions.apOffset,2,airSteps,0};
                const std::array<UINT,12> localMedium{};
                list->SetComputeRoot32BitConstants(2,4,batch,0);
                list->SetComputeRoot32BitConstants(12,12,localMedium.data(),0);
                list->SetComputeRootShaderResourceView(0,apInput->GetGPUVirtualAddress());
                list->SetPipelineState(apPso.Get());
                list->EndQuery(queries.Get(),D3D12_QUERY_TYPE_TIMESTAMP,12);
                list->Dispatch(1,1,1);
                InsertUavBarrier(list,output.Get());
                list->EndQuery(queries.Get(),D3D12_QUERY_TYPE_TIMESTAMP,13);
            }
            if (frameDenoise)
            {
                frameDenoise->Record(list,output.Get(),queries.Get(),denoiseTick);
                if (captureDenoise)
                    frameDenoise->Copy(list,readback.Get(),denoiseOffset,!denoise.compact);
            }
            else if (cloudHistory)
                for (UINT i=0; i<6; ++i)
                    list->EndQuery(queries.Get(),D3D12_QUERY_TYPE_TIMESTAMP,denoiseTick+i);
            if (benchmark)
                list->EndQuery(queries.Get(),D3D12_QUERY_TYPE_TIMESTAMP,wholeFrameTicks+1);
            if (ground.mode)
                list->EndQuery(queries.Get(),D3D12_QUERY_TYPE_TIMESTAMP,groundTick+5);
            TransitionResource(list,output.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS,D3D12_RESOURCE_STATE_COPY_SOURCE);
            if (pipelines.diskOnly)
            {
                const UINT64 diskOffset = UINT64(count)*sizeof(Diagnostic);
                list->CopyBufferRegion(readback.Get(),diskOffset,output.Get(),diskOffset,2*diskOffset);
            }
            else if (!timestampsOnly)
                list->CopyBufferRegion(readback.Get(),0,output.Get(),0,size);
            list->ResolveQueryData(queries.Get(),D3D12_QUERY_TYPE_TIMESTAMP,0,ticksCount,readback.Get(),timestampsOnly ? 0 : size);
            if (sampleReadback && !diagnosticSparse)
            {
                TransitionResource(list,disk.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_COPY_SOURCE);
                list->CopyBufferRegion(readback.Get(),regions.readbackBytes+metadataSize,disk.Get(),0,DiskSampleBytes);
            }
            recordMs = std::chrono::duration<double,std::milli>(Clock::now()-recordStart).count();
        };
        FrameLifetime frameLifetime{renderer,false};
        uint64_t submittedFence = 0;
        if (queued)
        {
            record(gpuFrame.list);
            frameLifetime.needsDrain = true;
            renderer.Present(gpuFrame,nullptr);
            submittedFence = renderer.LastSubmittedFenceValue();
            if (useHistory)
            {
                historyLastUse=submittedFence;
                lastHistoryOrdinal=frame;
            }
            if (publisher)
            {
                publisher->Submitted(submittedFence);
                publisher->WriteEvent(generations,frame,scene.aerosol,submittedFence);
            }
        }
        else
        {
            std::jthread watcher;
            if (gbv)
            {
                Log("GBV recording begins: %s",scene.name.c_str());
                watcher = std::jthread([&](std::stop_token stop) {
                    const char* names[]{"pre-record","record","close","execute","signal","fence wait","fence complete",
                        "debug message drain","complete"};
                    for (unsigned i = 0; i < 16 && !stop.stop_requested(); ++i)
                    {
                        for (unsigned tick = 0; tick < 20 && !stop.stop_requested(); ++tick)
                            std::this_thread::sleep_for(std::chrono::milliseconds(100));
                        if (!stop.stop_requested())
                            Log("GBV progress: %s",names[submission.stage.load(std::memory_order_acquire)]);
                    }
                });
            }
            renderer.ExecuteImmediate(record,"shared atmosphere/cloud readback",&submission);
            if (ground.mode || denoiseFixtures)
            {
                submittedFence = renderer.LastSubmittedFenceValue();
                if (!submittedFence || !renderer.IsFenceComplete(submittedFence))
                    TerminalFailClosed("Ground shadow frame fence completion");
            }
            if (useHistory)
            {
                submittedFence=renderer.LastSubmittedFenceValue();
                historyLastUse=submittedFence;
                lastHistoryOrdinal=frame;
            }
            if (gbv)
            {
                for (size_t stage = Renderer::ImmediateTrace::Record; stage < Renderer::ImmediateTrace::Complete; ++stage)
                    Log("GBV stage %zu: %.3f ms",stage,std::chrono::duration<double,std::milli>(
                        submission.times[stage+1]-submission.times[stage]).count());
            }
        }
        const auto submitMs = queued ? 0.0 : std::chrono::duration<double,std::milli>(
            submission.times[Renderer::ImmediateTrace::Wait]-submission.times[Renderer::ImmediateTrace::Close]).count();
        const auto completed = Clock::now();
        UINT64 memory = 0;
        for (auto* resource : {output.Get(), frameTau, framePsi, noise.ShaderResource(), weather.ShaderResource()})
        {
            const auto desc = resource->GetDesc();
            memory += device->GetResourceAllocationInfo(0,1,&desc).SizeInBytes;
        }
        const auto waitMs=queued ? 0.0 : std::chrono::duration<double,std::milli>(
            submission.times[Renderer::ImmediateTrace::Fence]-submission.times[Renderer::ImmediateTrace::Wait]).count();
        const auto consume = [=,&denoiseCsv,&csv,&viewCsv,&historyCsv,&benchmarkCsv,&groundCsv,&groundFixParityCsv,&groundFixParity]
        {
        // Буферы, heap и query принадлежат владельцу до подтверждения fence.
        (void)descriptors; (void)cb; (void)input; (void)output; (void)queries; (void)samples; (void)ranges;
        (void)apInput; (void)disk;
        (void)frameHistory; (void)historyPoison; (void)projectionCb;
        void* map = nullptr;
        const D3D12_RANGE range{0,readbackBytes}, noRead{0,0};
        ThrowIfFailed(readback->Map(0,&range,&map), "Map cloud transport readback");
        if (gbv) Log("GBV readback mapped: %s",scene.name.c_str());
        const auto* read = static_cast<const char*>(map);
        const size_t rangeStart = pipelines.diskOnly ? size_t(count)*sizeof(Diagnostic) : 0;
        const size_t rangeEnd = timestampsOnly ? 0 : pipelines.diskOnly ? 3*rangeStart : size;
        std::vector<char> data(read+rangeStart,read+rangeEnd);
        std::array<UINT64,32> ticks{};
        std::memcpy(ticks.data(),read+(timestampsOnly ? 0 : size),ticksCount*sizeof(UINT64));
        const auto name = std::string(fixture.name)+"_"+scene.name;
        if (sampleReadback && !diagnosticSparse)
            Write(directory/(name+".disk-samples.f32"),read+regions.readbackBytes+metadataSize,DiskSampleBytes);
        if (captureDenoise && denoise.compact)
        {
            std::vector<std::array<float,3>> preview(count);
            for (UINT pixel=0; pixel<count; ++pixel)
            {
                if (frameDenoise)
                    std::memcpy(preview[pixel].data(),read+denoiseOffset+frameDenoise->ResultStride()*pixel+8*sizeof(float),3*sizeof(float));
                else
                {
                    const UINT64 plane=pipelines.projection ? 0 : 5*planeBytes;
                    Diagnostic value;
                    std::memcpy(&value,data.data()+plane+UINT64(pixel)*sizeof(value),sizeof(value));
                    const auto extra=pipelines.projection ? value.feedback : Float4{};
                    preview[pixel]={value.air.x+extra.x,value.air.y+extra.y,value.air.z+extra.z};
                }
            }
            Write(directory/(name+".preview.rgb.f32"),preview.data(),preview.size()*sizeof(preview[0]));
        }
        else if (captureDenoise && frameDenoise)
        {
            Write(directory/(name+".raw-medium.f32"),read+denoiseOffset,frameDenoise->RawBytes());
            Write(directory/(name+".resolved.f32"),read+denoiseOffset+frameDenoise->RawBytes(),frameDenoise->ResultBytes());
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
            }
        }
        else if (captureDenoise)
        {
            Write(directory/(name+".native-view.f32"),data.data(),planeBytes);
            const UINT nativeColorPlane = pipelines.projection ? 0u : 5u;
            Write(directory/(name+".native-color.f32"),data.data()+nativeColorPlane*planeBytes,planeBytes);
        }
        if (captureDenoise && !denoise.compact)
        {
            std::array<UINT64,3> evaluations{};
            for (UINT pixel=0; pixel<count; ++pixel)
            {
                Diagnostic value;
                std::memcpy(&value,data.data()+4*planeBytes+UINT64(pixel)*sizeof(value),sizeof(value));
                evaluations[0]+=static_cast<UINT64>(value.feedback.w);
                evaluations[1]+=static_cast<UINT64>(value.air.w);
                evaluations[2]+=static_cast<UINT64>(value.ground.w);
            }
            std::ofstream counts(directory/(name+".counts.csv"));
            if (!counts) Fail("Open sampling counters");
            counts << "primary_cells,solar_light_samples,lunar_light_samples\n"
                << evaluations[0] << ',' << evaluations[1] << ',' << evaluations[2] << '\n';
        }
        if (denoiseCsv.is_open())
        {
            const auto totalStart=ground.mode ? ticks[groundTick] : gather ? std::min(ticks[0],ticks[mainTicks]) : ticks[0];
            const auto totalEnd=frameDenoise ? ticks[denoiseTick+5] : ground.mode ? ticks[groundTick+5] : ticks[9];
            denoiseCsv << name << ',' << scene.denoiseStep << ',' << (frameDenoise ? frameDenoise->Sequence() : 0)
                << ',' << (frameDenoise ? frameDenoise->Generation() : 0) << ',' << bool(frameDenoise && frameDenoise->Reset())
                << ',' << scene.denoiseFault << ',' << (frameDenoise ? frameDenoise->Mode() : 0)
                << ',' << (frameDenoise ? frameDenoise->Sampling() : 0) << ',' << captureDenoise
                << ',' << submittedFence;
            for (UINT i=0;i<6;++i)
                denoiseCsv << ',' << (frameDenoise ? ticks[denoiseTick+i] : 0);
            denoiseCsv << ',' << totalStart << ',' << totalEnd << ',' << frequency << '\n';
        }
        if (frameDenoise)
            frameDenoise->PublishCompleted();
        readback->Unmap(0,&noRead);
        if (!benchmark && !pipelines.diskOnly && auditMeasured)
        {
            Diagnostic audit{};
            std::memcpy(&audit,data.data()+imageBytes,sizeof(audit));
            const UINT cells = ValidateSharedCloudAudit(audit.air.x,audit.air.y,audit.air.w,auditLane,regions.capacity);
            if (!timingsOnly)
                Write(directory/(name+".cells.f32"),data.data()+imageBytes,(1+2*UINT64(cells))*sizeof(Diagnostic));
        }
        if (visualSmoke && formCapture!=3 && (!denoiseFixtures || (captureDenoise && !denoise.compact)))
        {
            using RGB = std::array<float,3>;
            static_assert(sizeof(RGB)==3*sizeof(float));
            std::vector<RGB> colors(count);
            const size_t plane=pipelines.projection ? 0 : 5ull*count;
            for (size_t pixel=0; pixel<count; ++pixel)
            {
                Diagnostic record;
                std::memcpy(&record,data.data()+(plane+pixel)*sizeof(record),sizeof(record));
                const auto cloudL=pipelines.projection ? record.feedback : Float4{};
                colors[pixel]={record.air.x+cloudL.x,record.air.y+cloudL.y,record.air.z+cloudL.z};
            }
            Write(directory/(name+".rgb.f32"),colors.data(),colors.size()*sizeof(RGB));
            if (formCapture)
            {
                std::vector<float> fields;
                const bool keepGround=ground.mode && (formCapture==2 || formCapture==4 || diversityCapture);
                fields.reserve(size_t(count)*(keepGround ? 5 : 1));
                const auto load = [&](size_t i) {
                    Diagnostic record;
                    std::memcpy(&record,data.data()+i*sizeof(record),sizeof(record));
                    return record;
                };
                for (size_t pixel=0; pixel<count; ++pixel)
                {
                    fields.push_back(load(pixel).feedback.w);
                    if (keepGround)
                    {
                        const auto receiver=load(2ull*count+pixel);
                        fields.push_back(receiver.ground.w);
                        fields.push_back(receiver.state.x);
                        fields.push_back(receiver.feedback.w);
                        fields.push_back(load(pixel).ground.w);
                    }
                }
                Write(directory/(name+".fields.f32"),fields.data(),fields.size()*sizeof(float));
                if ((homogeneous || diversityCapture == 6) && pipelines.projection)
                {
                    std::vector<std::array<float,3>> rays(count);
                    for (size_t pixel=0; pixel<count; ++pixel)
                    {
                        const auto primary = load(4ull*count+pixel);
                        rays[pixel] = {primary.state.x,primary.state.y,primary.state.z};
                    }
                    Write(directory/(name+".rays.f32"),rays.data(),rays.size()*sizeof(rays[0]));
                    Write(directory/(name+".projection"),&projection,sizeof(projection));
                    Write(directory/(name+".ground-probe.f32"),data.data()+3ull*count*sizeof(Diagnostic),
                        GroundProbeCount*sizeof(Diagnostic));
                }
                if (diversityCapture == 6 && pipelines.projection)
                {
                    std::vector<std::array<float,9>> direct(count);
                    for (size_t pixel=0; pixel<count; ++pixel)
                    {
                        const auto ground = load(2ull*count+pixel);
                        direct[pixel] = {ground.air.x,ground.air.y,ground.air.z,ground.ground.x,
                            ground.ground.y,ground.ground.z,ground.ground.w,ground.state.x,ground.state.w};
                    }
                    Write(directory/(name+".ground-applied.f32"),direct.data(),direct.size()*sizeof(direct[0]));
                }
                if (diversityCapture==1 || diversityCapture==5)
                {
                    std::vector<std::array<float,4>> optics(count);
                    for (size_t pixel=0; pixel<count; ++pixel)
                    {
                        const auto primary = load(pixel);
                        optics[pixel] = {primary.ground.x,primary.ground.y,primary.ground.z,primary.feedback.w};
                    }
                    Write(directory/(name+".optics.f32"),optics.data(),optics.size()*sizeof(optics[0]));
                    if (scene.name == "partly_a" || scene.name == "horizon" || scene.name == "zenith")
                    {
                        std::vector<std::array<float,3>> airTau(count);
                        for (size_t pixel=0; pixel<count; ++pixel)
                        {
                            const auto primary = load(pixel);
                            airTau[pixel] = {primary.state.x,primary.state.y,primary.state.z};
                        }
                        Write(directory/(name+".air-tau.f32"),airTau.data(),airTau.size()*sizeof(airTau[0]));
                    }
                }
            }
        }
        else if (!visualSmoke && !timingsOnly && pipelines.projection)
        {
            const auto plane = size_t(count)*sizeof(Diagnostic);
            if (ground.fix01)
            {
                groundFixParity.Record(groundFixParityCsv,scene,name,data,count);
                const bool keepComparisons = scene.groundFixScene=="partly" || scene.groundFixScene=="overcast" ||
                    scene.groundFixScene=="cloud_off";
                const bool keepWind = scene.groundFixScene.starts_with("wind_") && mapWidth==192;
                if (keepComparisons || keepWind || gbv)
                    Write(directory/(name+".view.f32"),data.data(),plane);
                if (scene.groundFixScene=="partly" || gbv)
                    Write(directory/(name+".diagnostic.f32"),data.data()+4*plane,plane);
                if (scene.groundMode!=0 || keepComparisons || gbv)
                    Write(directory/(name+".ground-view.f32"),data.data()+2*plane,plane);
            }
            else if (!groundCalibration && scene.groundMode!=1)
            {
                Write(directory/(name+".view.f32"),data.data(),plane);
                const bool corePair = !scene.name.starts_with("wind_") && !scene.name.starts_with("sun_") &&
                    !scene.name.starts_with("rotate_") && !scene.name.starts_with("horizon_");
                if (!ground.mode || corePair)
                    Write(directory/(name+".diagnostic.f32"),data.data()+4*plane,plane);
            }
            Write(directory/(name+".projection"),&projection,sizeof(projection));
            Write(directory/(name+".input.f32"),inputs.data(),sizeof(inputs));
            Write(directory/(name+".cloud-cbv"),&cloud,sizeof(cloud));
            if (writeGroundDiagnostics && !ground.fix01)
                Write(directory/(name+".ground-view.f32"),data.data()+2*plane,plane);
            if (updateGround)
                Write(directory/(name+".ground-map.f32"),data.data()+plane,mapCount*sizeof(Diagnostic));
            if (probeGround)
                Write(directory/(name+".ground-probes.f32"),data.data()+3*plane,GroundProbeCount*sizeof(Diagnostic));
        }
        else if (!visualSmoke && !timingsOnly && !denoiseFixtures)
        {
            Write(directory/(name+(pipelines.diskOnly ? ".disks.f32" : ".shared.f32")),data.data(),
                pipelines.diskOnly ? data.size() : imageBytes);
            if (dynamic) Write(directory/(name+".ap.f32"),data.data()+imageBytes+auditBytes,apBytes);
            Write(directory/(name+".input.f32"),inputs.data(),sizeof(inputs));
            Write(directory/(name+".cloud-cbv"),&cloud,sizeof(cloud));
            if (pipelines.audit)
                Write(directory/(name+".disk-cbv"),celestialOptions.data(),sizeof(celestialOptions));
            if (useHistory)
                Write(directory/(name+".history.f32"),data.data()+regions.frameBytes,metadataSize);
        }
        if (useHistory && !benchmark)
        {
            UINT invalid=0;
            for (UINT i=0;i<count;++i)
            {
                float valid=0;
                std::memcpy(&valid,data.data()+regions.frameBytes+sizeof(Diagnostic)*i+36,sizeof(valid));
                invalid+=valid!=1;
            }
            historyCsv << name << ',' << frame << ',' << historyGeneration << ',' << historyReset << ','
                << phaseCode << ',' << traceSamples << ',' << !sparse << ',' << ticks[historyTicks] << ','
                << ticks[historyTicks+1] << ',' << frequency << ',' << historyBytes << ',' << historyAllocation << ','
                << historyAddress << ',' << previousUse << ',' << previousComplete << ',' << slot << ',' << inflight
                << ',' << submittedFence << ',' << (sparse ? "history-uav" : "none") << ",history-uav," << invalid << '\n';
            if (invalid) Fail("Invalid measured history output");
        }
        if (benchmarkCsv.is_open())
            benchmarkCsv << name << ',' << scene.benchmarkArm << ',' << scene.benchmarkBlock << ','
                << scene.benchmarkStep << ',' << scene.benchmarkMoving << ',' << traceSamples << ',' << phaseCode
                << ',' << ticks[historyTicks] << ',' << ticks[historyTicks+1] << ',' << ticks[wholeFrameTicks] << ','
                << ticks[wholeFrameTicks+1] << ',' << readbackBytes << ','
                << waitMs << ',' << bool(historyPoison) << ',' << historyAllocation << '\n';
        csv << name << ',' << width << ',' << height << ',' << scene.enabled << ',' << mixed << ','
            << scene.sources << ',' << time.sampledMs << ',' << time.session << ',' << time.timeEpoch << ',' << time.frame
            << ',' << mediumGeneration << ',' << state.sun.sunElevation*180/std::numbers::pi << ',' << scene.heightKm << ','
            << state.moon.illuminatedFraction << ','
            << cloud.lighting.x << ',' << cloud.lighting.y << ',' << cloudSteps << ',' << airSteps << ',' << memory;
        for (UINT index = 0; index < 10; ++index) csv << ',' << ticks[index];
        csv << ',' << frequency << ',' << std::chrono::duration<double,std::milli>(prepared-start).count()
            << ',' << std::chrono::duration<double,std::milli>(completed-prepared).count();
        if (dynamic)
        {
            const auto visual = scene.timeline.value_or(clouds::WeatherTimelineVisual{});
            csv << ',' << ticks[10] << ',' << ticks[11] << ',' << ticks[12] << ',' << ticks[13]
                << ',' << int(visual.kind) << ',' << int(visual.source) << ','
                << int(visual.target) << ',' << int(visual.outer) << ',' << visual.sourceMix << ',' << visual.outerMix
                << ',' << wind.displacement.x << ',' << wind.displacement.z << ',' << scene.paused << ',' << resized
                << ',' << physicalMie;
        }
        csv << ',' << ticks[mainTicks] << ',' << ticks[mainTicks+1] << ',' << diskAllocation
            << ',' << recordMs << ',' << submitMs;
        if (visualSmoke)
        {
            const auto visual=scene.timeline.value_or(clouds::WeatherTimelineVisual{});
            csv << ',' << visualSmoke << ',' << int(visual.kind) << ','
                << int(scene.timeline ? visual.source : scene.weather) << ',' << int(scene.timeline ? visual.target : scene.weather)
                << ',' << visual.sourceMix << ',' << wind.displacement.x << ',' << wind.displacement.z
                << ',' << state.moon.toMoon.y << ',' << (scene.groundMode==1 ? groundSteps : 0);
        }
        if (denoiseFixtures && denoise.fixture)
        {
            const float outer = cloud.transitionParams.x > 2.5f ? cloud.transitionAux.y : 0.0f;
            const float inner = cloud.transitionParams.x > 2.5f ? cloud.transitionAux.x : cloud.transitionParams.y;
            csv << ',' << cloud.transitionParams.x << ',' << (1.0f-outer)*(1.0f-inner)
                << ',' << (1.0f-outer)*inner << ',' << outer;
        }
        csv << '\n';
        if (viewCsv.is_open())
        {
            const UINT renderedSamples = groundCalibration ? 0u : traceSamples;
            viewCsv << name << ',' << width << ',' << height << ',' << phaseCode << ',' << renderedSamples
                << ',' << (renderedSamples ? DispatchGroupCount(renderedSamples,32) : 0) << ',' << auditMeasured << '\n';
        }
        if (groundCsv.is_open())
            groundCsv << name << ',' << width << ',' << height << ',' << mapWidth << ',' << mapWidth
                << ',' << GroundSquare.x << ',' << GroundSquare.y << ',' << GroundSquare.z << ',' << GroundSquare.w
                << ',' << scene.groundMode << ',' << groundSteps << ',' << refSteps << ',' << GroundSunCapM
                << ',' << scene.groundValidation << ',' << wind.displacement.x << ',' << wind.displacement.z
                << ',' << yaw << ',' << pitch << ',' << time.sampledMs
                << ',' << scene.sunElevation << ',' << scene.sunAzimuth << ',' << cloud.transitionParams.x
                << ',' << scene.enabled << ',' << scene.groundBlock << ',' << scene.groundRepeat
                << ',' << (scene.groundRepeat>=0 && scene.groundRepeat<2) << ',' << frequency
                << ',' << ticks[groundTick] << ',' << ticks[groundTick+1] << ',' << ticks[groundTick+2]
                << ',' << ticks[groundTick+3] << ',' << ticks[groundTick+4] << ',' << ticks[0] << ',' << ticks[1]
                << ',' << ticks[groundTick+5] << ',' << submittedFence << '\n';
        };
        if (queued)
        {
            outstanding.emplace_back(submittedFence,consume);
            frameLifetime.needsDrain = false;
            while (!outstanding.empty() && renderer.IsFenceComplete(outstanding.front().first))
            {
                outstanding.front().second();
                outstanding.pop_front();
            }
        }
        else
            consume();
    }
    if (queued)
    {
        if (!renderer.TryWaitForGpu())
            TerminalFailClosed("Dynamic cloud final readback ownership");
        lifetime.needsDrain = false;
        for (auto& ready : outstanding) ready.second();
    }
    if (!csv) Fail("Write cloud transport metadata");
}
