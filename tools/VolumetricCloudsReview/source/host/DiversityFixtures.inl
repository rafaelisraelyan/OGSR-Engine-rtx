// Фиксированные входы отдельного стенда для парных захватов.
clouds::WeatherTimelineVisual DiversityTransition()
{
    using Weather = clouds::StaticWeatherMode;
    return {clouds::WeatherTimelineKind::ThreeState,Weather::Overcast,Weather::RainSF,Weather::Clear,.35f,.45f};
}

float DiversityCoverage(SharedCloudCase const& scene)
{
    using Weather = clouds::StaticWeatherMode;
    using Kind = clouds::WeatherTimelineKind;
    const auto coverage = [](Weather weather) -> float {
        switch (weather)
        {
        case Weather::Clear: return 0.76f;
        case Weather::Partly: return 0.64f;
        case Weather::Overcast: return 0.35f;
        case Weather::RainSF: return 0.0f;
        default: return 0.0f;
        }
    };
    if (!scene.timeline)
        return coverage(scene.weather);
    const auto& timeline = *scene.timeline;
    const float lower = std::lerp(coverage(timeline.source),coverage(timeline.target),timeline.sourceMix);
    if (timeline.kind==Kind::ThreeState || timeline.kind==Kind::LegacyInterrupted)
        return std::lerp(lower,coverage(timeline.outer),timeline.outerMix);
    return lower;
}

void UpdateDiversityCases(std::vector<SharedCloudCase>& scenes, UINT capture, bool perspective)
{
    using Weather = clouds::StaticWeatherMode;
    using Kind = clouds::WeatherTimelineKind;
    if (capture==2)
    {
        if (perspective)
        {
            for (size_t frame=0; frame<scenes.size(); ++frame)
            {
                const double angle = .20*double(frame);
                scenes[frame].groundYaw = 11.0+angle;
                scenes[frame].diversityPitch = -6.0+.40*angle;
            }
        }
        return;
    }
    const auto makeScene = [&](const char* name, Weather weather, UINT minute, double pitch = -6.0) {
        SharedCloudCase shot{name,weather,40,.5,minute,3};
        shot.width = perspective ? 320u : 384u;
        shot.height = perspective ? 180u : 144u;
        shot.groundMode = perspective ? 1u : 0u;
        shot.groundYaw = 12.0;
        shot.diversityPitch = pitch;
        return shot;
    };
    const auto partly = makeScene("partly_a",Weather::Partly,750);
    auto transition = partly;
    transition.name = "interrupted";
    transition.timeline = DiversityTransition();
    if (capture==3 || capture==4)
    {
        scenes.assign(24,capture==3 ? partly : transition);
        return;
    }
    auto clear = makeScene("clear_a",Weather::Clear,670,20.0);
    auto alternateClear = clear;
    alternateClear.name = "clear_b";
    alternateClear.diversityWorldX = 8600;
    alternateClear.diversityWorldZ = 11200;
    // Панорама также должна получить другую область даже при неизменной проекции звёзд.
    auto alternatePartly = partly;
    alternatePartly.name = "partly_b";
    alternatePartly.diversityWorldX = -10200;
    alternatePartly.diversityWorldZ = 7000;
    auto zenith = partly;
    zenith.name = "zenith";
    zenith.diversityPitch = 65.0;
    auto rotated = partly;
    rotated.name = "partly_yaw";
    rotated.groundYaw += 12.0;
    auto lowWind = partly;
    lowWind.name = "partly_low_wind";
    lowWind.groundWindSeconds = 72.0;
    lowWind.diversityHighWindSeconds = -72.0;
    auto highWind = partly;
    highWind.name = "partly_high_wind";
    highWind.diversityHighWindSeconds = 72.0;
    auto groundOff = partly;
    groundOff.name = "partly_ground_off";
    groundOff.groundMode = 0;
    auto two = partly;
    two.name = "two_state";
    two.timeline = clouds::WeatherTimelineVisual{Kind::TwoState,
        Weather::Clear,Weather::Overcast,Weather::RainSF,.44f,0};
    auto sunset = makeScene("sunset",Weather::Partly,1284,10.0);
    sunset.diversityAimSun = true;
    const auto overcast = makeScene("overcast",Weather::Overcast,705);
    const auto horizon = makeScene("horizon",Weather::Partly,750,0.0);
    if (capture==5)
    {
        scenes = {clear,partly,overcast,sunset};
        for (auto& scene : scenes)
        {
            scene.width = 800;
            scene.height = 450;
        }
        return;
    }
    scenes = {clear,alternateClear,partly,alternatePartly,overcast,sunset,horizon,zenith,
        rotated,lowWind,highWind,two,transition};
    if (perspective)
        scenes.push_back(groundOff);
}
