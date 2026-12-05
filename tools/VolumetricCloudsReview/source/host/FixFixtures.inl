UINT ReadFixPercent(const wchar_t* name, UINT maximum)
{
    wchar_t text[4]{};
    SetLastError(ERROR_SUCCESS);
    const DWORD length = GetEnvironmentVariableW(name,text,static_cast<DWORD>(std::size(text)));
    if (length==0 && GetLastError()==ERROR_ENVVAR_NOT_FOUND)
        return 0;
    if (length==0 || length>=std::size(text))
        throw std::invalid_argument("Invalid diversity percentage");
    UINT value=0;
    for (DWORD i=0; i<length; ++i)
    {
        if (text[i]<L'0' || text[i]>L'9')
            throw std::invalid_argument("Invalid diversity percentage");
        value=10*value+UINT(text[i]-L'0');
    }
    if (value>maximum)
        throw std::invalid_argument("Diversity percentage outside range");
    return value;
}

void UpdateFixCases(std::vector<SharedCloudCase>& scenes, UINT capture)
{
    using Weather = clouds::StaticWeatherMode;
    const auto make = [](const char* name, Weather weather, UINT minute, double pitch = 10.0) {
        SharedCloudCase shot{name,weather,40,.5,minute,3};
        shot.width = 800;
        shot.height = 450;
        shot.groundMode = 1;
        shot.groundYaw = 12.0;
        shot.diversityPitch = pitch;
        return shot;
    };
    auto partly = make("partly_a",Weather::Partly,750);
    auto alternate = partly;
    alternate.name = "partly_b";
    alternate.diversityWorldX = -10200;
    alternate.diversityWorldZ = 7000;
    if (capture == 6)
    {
        scenes.clear();
        const double degrees = 180.0 / std::numbers::pi;
        const auto boundary = [&](const char* tag, double angle, bool solar) {
            for (int i = -1; i <= 1; ++i)
            {
                auto shot = partly;
                shot.name = std::string(tag) + (i < 0 ? "_before" : i > 0 ? "_after" : "_on");
                shot.width = 97;
                shot.height = 73;
                const double angleOffset = angle + double(i) * 0.001;
                if (solar)
                {
                    shot.fixSunFixture = true;
                    shot.sunElevation = angleOffset;
                    shot.groundMode = 2;
                }
                else
                    shot.diversityPitch = angleOffset;
                scenes.push_back(shot);
            }
        };
        boundary("cap_enter", std::asin((6400.0-500.0)/48000.0)*degrees, false);
        boundary("cap_exit", std::asin((7450.0-500.0)/48000.0)*degrees, false);
        boundary("sun_horizon", 0.0, true);
        boundary("sun_low_enter", std::asin(390.0/24000.0)*degrees, true);
        boundary("sun_low_exit", std::asin(2610.0/24000.0)*degrees, true);
        boundary("sun_upper_enter", std::asin(6400.0/24000.0)*degrees, true);
        boundary("sun_upper_exit", std::asin(7450.0/24000.0)*degrees, true);
        auto empty = partly;
        empty.name = "empty_layer";
        empty.enabled = false;
        empty.width = 97;
        empty.height = 73;
        scenes.push_back(empty);
        return;
    }
    if (capture == 9)
    {
        scenes = {partly, alternate};
        for (auto& shot : scenes) shot.width = shot.height = 512;
        return;
    }
    auto sunset = make("sunset",Weather::Partly,1284,10.0);
    sunset.diversityAimSun = true;
    if (capture == 8)
    {
        scenes = {partly, alternate, sunset};
        for (auto& shot : scenes)
        {
            shot.width = 1600;
            shot.height = 900;
        }
        return;
    }
    auto anotherAngle = partly;
    anotherAngle.name = "partly_a_yaw";
    anotherAngle.groundYaw += 18.0;
    anotherAngle.diversityWorldX += 650;
    anotherAngle.diversityWorldZ += 350;
    auto ridges = make("stratocumulus",Weather::Partly,750);
    ridges.fixWeatherType = 0.14f;
    auto interrupted = partly;
    interrupted.name = "legacy_interrupted";
    interrupted.timeline = DiversityTransition();
    interrupted.timeline->kind = clouds::WeatherTimelineKind::LegacyInterrupted;
    scenes = {make("clear_a",Weather::Clear,670,20.0),partly,alternate,anotherAngle,ridges,
        make("overcast",Weather::Overcast,705),make("horizon",Weather::Partly,750,0.0),
        make("zenith",Weather::Partly,750,65.0),sunset,interrupted,
        make("rainsf_static",Weather::RainSF,900)};
}
