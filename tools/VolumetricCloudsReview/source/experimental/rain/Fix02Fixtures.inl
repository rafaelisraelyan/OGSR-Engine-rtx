void ApplyFixRain(FixRain rain, clouds::CloudParams& params)
{
    if (rain == FixRain::Original) return;
    const bool deep = rain == FixRain::Convective;
    params.stormFront = true;
    params.layerBottom = deep ? 590.0f : 480.0f;
    params.layerTop = deep ? 7900.0f : rain == FixRain::Frontal ? 4100.0f : 4600.0f;
    params.density = deep ? .87f : rain == FixRain::Frontal ? .78f : .69f;
    params.extinction = deep ? .0025f : rain == FixRain::Frontal ? .0022f : .0023f;
    params.maxDistance = deep ? 22000.0f : 18000.0f;
    params.sunShadowDistance = deep ? 24000.0f : 18000.0f;
}

void SetFixRainStates(clouds::CloudFrameConstants& cloud, const SharedCloudCase& scene)
{
    if (scene.fixRain == FixRain::Original) return;
    using Weather = clouds::StaticWeatherMode;
    const float marker = 3.0f + float(scene.fixRain);
    const auto set = [&](auto& state) {
        state.stormFrontParams2.w = marker;
        state.stormFrontParams2.z = state.layerShape.x;
    };
    if (cloud.transitionParams.x <= 1.5f)
    {
        set(cloud);
        return;
    }
    const auto& blend = *scene.timeline;
    if (blend.source == Weather::RainSF) set(cloud.transitionSource);
    if (blend.target == Weather::RainSF) set(cloud.transitionTarget);
    if (blend.outer == Weather::RainSF && cloud.transitionParams.x > 2.5f) set(cloud.transitionOuter);

    // Пересчитываем те же опоры после записи фактической высоты дождевого состояния.
    const auto slab = [](const auto& state) {
        const float margin = std::max(state.weatherC.z,0.0f);
        const float top = state.layerShape.x + margin;
        return DirectX::XMFLOAT2(state.morphology.w-margin,
            state.stormFrontParams2.w>.5f ? std::max(top,state.stormFrontParams2.z) : top);
    };
    const auto a = slab(cloud.transitionSource);
    const auto b = slab(cloud.transitionTarget);
    const bool three = cloud.transitionParams.x > 2.5f;
    const float mix = three ? cloud.transitionAux.x : cloud.transitionParams.y;
    auto support = clouds::BlendCloudSupport(a,b,mix);
    auto sampling = clouds::LerpCloudBounds(a,b,mix);
    if (three)
    {
        const auto c = slab(cloud.transitionOuter);
        support = clouds::BlendCloudSupport(support,c,cloud.transitionParams.y);
        sampling = clouds::LerpCloudBounds(sampling,c,cloud.transitionParams.y);
    }
    cloud.transitionParams.z = support.x;
    cloud.transitionParams.w = support.y;
    cloud.transitionSamplingBounds.x = sampling.x;
    cloud.transitionSamplingBounds.y = sampling.y;
}

void UpdateFix02Cases(std::vector<SharedCloudCase>& scenes, UINT capture)
{
    using Weather = clouds::StaticWeatherMode;
    using Kind = clouds::WeatherTimelineKind;
    scenes.clear();
    for (const auto [rain, label] : {std::pair{FixRain::Frontal,"frontal"},
            std::pair{FixRain::Convective,"convective"},std::pair{FixRain::Broken,"broken"}})
    {
        SharedCloudCase shot{label,Weather::RainSF,40,.5,900,3};
        shot.fixRain = rain;
        shot.groundYaw = 12;
        shot.diversityPitch = rain == FixRain::Convective ? 16 : 8;
        shot.width = capture==12 ? 1600 : 800;
        shot.height = capture==12 ? 900 : 450;
        shot.groundMode = 1;
        const auto suffix = [&](std::string_view value) { return std::string(label)+"_"+std::string(value); };
        if (capture != 11)
        {
            shot.name=suffix("a");
            auto first=shot;
            scenes.push_back(shot);
            shot.name=suffix("b");
            shot.groundYaw+=37;
            shot.diversityWorldX=-4400;
            shot.diversityWorldZ=3200;
            shot.groundWindSeconds=118;
            scenes.push_back(shot);
            if (capture==10)
            {
                first.fixRain=FixRain::Original;
                first.name=suffix("original_a");
                scenes.push_back(first);
                shot.fixRain=FixRain::Original;
                shot.name=suffix("original_b");
                scenes.push_back(shot);
            }
            continue;
        }
        // Один ход захватывает двухсостоянийный переход, прерывание и новое назначение.
        shot.weather=Weather::Partly;
        for (UINT frame=0; frame<15; ++frame)
        {
            shot.name=suffix(std::to_string(100+frame));
            shot.groundWindSeconds=(frame==8 ? 7 : frame)*36.0;
            shot.timeline = frame<8
                ? clouds::WeatherTimelineVisual{Kind::TwoState,Weather::Partly,Weather::RainSF,Weather::Overcast,
                      float(frame)/8.0f,0.0f}
                : clouds::WeatherTimelineVisual{Kind::ThreeState,Weather::Partly,Weather::RainSF,Weather::Overcast,
                      .875f,float(frame-8)/6.0f};
            // На точных концах существующий builder возвращает только обычное состояние.
            if (frame==0 || frame==14) shot.fixRain=FixRain::Original;
            else shot.fixRain=rain;
            scenes.push_back(shot);
        }
        shot.weather=Weather::Overcast;
        for (UINT frame=0; frame<3; ++frame)
        {
            shot.name=suffix("overcast_"+std::to_string(frame));
            shot.groundWindSeconds=frame*54.0;
            shot.fixRain=frame==0 ? FixRain::Original : rain;
            shot.timeline=clouds::WeatherTimelineVisual{Kind::TwoState,Weather::Overcast,
                Weather::RainSF,Weather::Clear,.5f*float(frame),0.0f};
            scenes.push_back(shot);
        }
    }
}
