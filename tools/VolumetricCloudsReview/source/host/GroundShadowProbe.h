#pragma once

// Координаты плоскости в метрах относительно исходного азимута +Z.
constexpr Float4 GroundSquare{-4000.0f,-1000.0f,8000.0f,0.0f};
constexpr float GroundSunCapM=24000.0f;
constexpr UINT GroundReferenceSteps=384;
constexpr UINT GroundProbeCount=8;
constexpr double GroundPitch=-12.0;
// Для ProbeGroundShadow Disk.z=0 сводит все восемь направлений к одной точке.
constexpr Float4 GroundFixWitnessDisk{1713.1417f,1729.1400f,0.0f,0.0f};

UINT ReadGroundShadowSteps()
{
    wchar_t text[8]{};
    SetLastError(ERROR_SUCCESS);
    const DWORD length = GetEnvironmentVariableW(L"OGSR_GROUND_STEPS",text,std::size(text));
    if (!length && GetLastError() == ERROR_ENVVAR_NOT_FOUND) return 0;
    if (length && length < std::size(text))
    {
        const std::wstring_view value(text,length);
        if (value==L"24") return 24;
        if (value==L"48") return 48;
        if (value==L"96") return 96;
        if (value==L"192") return 192;
    }
    Fail("OGSR_GROUND_STEPS must be one of 24, 48, 96, 192");
}

UINT ReadGroundShadowMap()
{
    wchar_t text[4]{};
    SetLastError(ERROR_SUCCESS);
    const DWORD length = GetEnvironmentVariableW(L"OGSR_GROUND_MAP",text,std::size(text));
    if (!length && GetLastError() == ERROR_ENVVAR_NOT_FOUND) return 0;
    if (length==2)
    {
        const std::wstring_view value(text,length);
        if (value==L"64") return 64;
        if (value==L"96") return 96;
    }
    Fail("OGSR_GROUND_MAP must be 64 or 96");
}

PerspectiveProjection GroundShadowProjection(UINT width, UINT height, double yaw, double pitch = GroundPitch)
{
    auto projection = FixedPerspective(width,height,1);
    const double radians = std::numbers::pi / 180.0;
    const double sinYaw = std::sin(yaw*radians), cosYaw = std::cos(yaw*radians);
    const double sinPitch = std::sin(pitch*radians), cosPitch = std::cos(pitch*radians);
    projection.right = {float(cosYaw),0,float(-sinYaw),projection.right.w};
    projection.up = {float(-sinYaw*sinPitch),float(cosPitch),float(-cosYaw*sinPitch),projection.up.w};
    projection.forward = {float(sinYaw*cosPitch),float(sinPitch),float(cosYaw*cosPitch),0};
    return projection;
}

std::vector<SharedCloudCase> GroundMovementCases(const SharedCloudCase& partly, const SharedCloudCase& overcast)
{
    std::vector<SharedCloudCase> movement;
    for (int frame=0; frame<6; ++frame)
    {
        auto wind = partly;
        wind.name="wind_"+std::to_string(frame);
        wind.groundWindSeconds=30.0*frame;
        movement.push_back(std::move(wind));
    }
    auto sun = partly;
    sun.name="sun_a";
    sun.sunAzimuth=68;
    sun.sunElevation=34;
    movement.push_back(sun);
    sun.name="sun_b";
    sun.sunAzimuth=111;
    sun.sunElevation=52;
    movement.push_back(sun);
    auto rotated = partly;
    rotated.name="rotate_a";
    rotated.groundYaw=-12;
    movement.push_back(rotated);
    rotated.name="rotate_b";
    rotated.groundYaw=12;
    movement.push_back(rotated);
    auto horizon = overcast;
    horizon.name="horizon";
    horizon.sunElevation=0;
    movement.push_back(horizon);
    return movement;
}

std::vector<SharedCloudCase> GroundShadowCases(GroundShadowRun run)
{
    using Weather = clouds::StaticWeatherMode;
    using Kind = clouds::WeatherTimelineKind;
    const SharedCloudCase clear{"clear",Weather::Clear,40,.5,620,3};
    const SharedCloudCase cloudOff{"cloud_off",Weather::Overcast,40,.5,620,3,false};
    const SharedCloudCase partly{"partly",Weather::Partly,40,.5,620,3};
    const SharedCloudCase overcast{"overcast",Weather::Overcast,40,.5,620,3};
    const SharedCloudCase rainsf{"rainsf",Weather::RainSF,31,.5,620,3};
    auto transition2 = overcast;
    transition2.name="transition2";
    transition2.timeline = clouds::WeatherTimelineVisual{Kind::TwoState,
        Weather::Overcast,Weather::RainSF,Weather::Clear,.35f,0};
    auto transition3 = transition2;
    transition3.name="transition3";
    transition3.timeline = clouds::WeatherTimelineVisual{Kind::ThreeState,
        Weather::Overcast,Weather::RainSF,Weather::Clear,.35f,.45f};

    std::vector<SharedCloudCase> result;
    if (run.fix01)
    {
        struct Arm { const char* label; UINT mode, mapWidth; };
        constexpr std::array arms{Arm{"off",0,96},Arm{"direct",1,96},Arm{"m96",2,96},Arm{"m192",2,192}};
        const auto append = [&](const SharedCloudCase& recipe, const Arm& arm, int block=-1, int repeat=-1) {
            auto scene = recipe;
            scene.width=256;
            scene.height=144;
            scene.groundFixScene=recipe.name;
            scene.groundMode=arm.mode;
            scene.groundFixMapWidth=arm.mapWidth;
            scene.groundBlock=block;
            scene.groundRepeat=repeat;
            if (block>=0) scene.name += "_b"+std::to_string(block)+"_r"+std::to_string(repeat);
            scene.name += std::string("_")+arm.label;
            result.push_back(std::move(scene));
        };
        if (run.mode==GroundGbv)
        {
            append(partly,arms.front());
            append(partly,arms.back());
        }
        else if (run.mode==GroundTiming)
        {
            for (const auto& recipe : {partly,overcast,rainsf,transition3})
                for (int block=0; block<2; ++block)
                    for (int repeat=0; repeat<10; ++repeat)
                        for (size_t arm=0; arm<arms.size(); ++arm)
                            append(recipe,arms[block==0 ? arm : arms.size()-1-arm],block,repeat);
        }
        else
        {
            for (const auto& recipe : {clear,cloudOff,partly,overcast,rainsf,transition2,transition3})
                for (const auto& arm : arms) append(recipe,arm);
            for (const auto& recipe : GroundMovementCases(partly,overcast))
                for (const auto& arm : arms) append(recipe,arm);
        }
        return result;
    }

    const auto push = [&](SharedCloudCase scene, UINT shadowMode, const std::string& suffix) {
        scene.name += suffix;
        scene.width = run.mode == GroundGbv ? 32u : 128u;
        scene.height = scene.width * 9 / 16;
        scene.groundMode = shadowMode;
        result.push_back(std::move(scene));
    };
    const auto pair = [&](const SharedCloudCase& scene) {
        push(scene,0,"_off");
        push(scene,2,"_on");
    };
    if (run.mode == GroundGbv)
    {
        pair(partly);
        return result;
    }
    if (run.mode == GroundTiming)
    {
        for (auto scene : {partly,overcast,rainsf,transition3})
            for (int block=0; block<2; ++block)
                for (int repeat=0; repeat<10; ++repeat)
                {
                    scene.groundBlock=block;
                    scene.groundRepeat=repeat;
                    const auto suffix="_b"+std::to_string(block)+"_r"+std::to_string(repeat);
                    const bool mapFirst=(block&1)!=0;
                    push(scene,mapFirst ? 2u : 0u,suffix+(mapFirst ? "_on" : "_off"));
                    push(scene,mapFirst ? 0u : 2u,suffix+(mapFirst ? "_off" : "_on"));
                }
        return result;
    }
    auto horizon = overcast;
    horizon.name="horizon";
    horizon.sunElevation=0;
    if (run.mode == GroundCalibration)
    {
        for (const UINT steps : {24u,48u,96u,192u})
            for (auto scene : {partly,overcast,rainsf,transition2,transition3})
            {
                scene.groundStepOverride=steps;
                push(scene,2,"_g"+std::to_string(steps));
            }
        auto layer = overcast;
        layer.name="layer";
        layer.groundValidation=1;
        auto weak = layer;
        weak.name="weak_layer";
        weak.groundValidation=2;
        auto empty = layer;
        empty.name="empty_layer";
        empty.groundValidation=3;
        for (const auto& scene : {cloudOff,horizon,layer,weak,empty}) push(scene,2,"");
        return result;
    }
    for (const auto& scene : {clear,cloudOff,partly,overcast,rainsf,transition2,transition3}) pair(scene);
    for (const auto& scene : {partly,overcast,rainsf,transition2,transition3}) push(scene,1,"_direct");
    for (const auto& scene : GroundMovementCases(partly,overcast)) push(scene,2,"_on");
    return result;
}

struct GroundFixParity
{
    std::string baselineScene;
    std::vector<char> baseline;

    void Record(std::ostream& out, const SharedCloudCase& scene, const std::string& name,
                const std::vector<char>& data, size_t count)
    {
        const size_t plane = count*sizeof(Diagnostic);
        if (data.size()<5*plane) Fail("FIX-01 parity readback planes not present");
        if (scene.groundMode==0)
        {
            baselineScene=scene.groundFixScene;
            baseline=data;
            return;
        }
        if (baselineScene!=scene.groundFixScene || baseline.size()!=data.size())
            Fail("FIX-01 parity needs the matched off scene");

        size_t viewMismatches=0, diagnosticMismatches=0, skyMismatches=0;
        size_t neutralMismatches=0, cloudOffMismatches=0;
        double solarOnly=0, solarScale=0;
        const auto relative = [](double actual, double expected, double scale) {
            if (!std::isfinite(actual) || !std::isfinite(expected) || !std::isfinite(scale))
                Fail("Non-finite FIX-01 solar diagnostic");
            return std::abs(actual-expected)/std::max(1.0e-5,scale);
        };
        for (size_t pixel=0; pixel<count; ++pixel)
        {
            const size_t offset=pixel*sizeof(Diagnostic);
            const auto* off=baseline.data()+offset;
            const auto* on=data.data()+offset;
            std::array<float,16> offView{}, onView{}, offGround{}, onGround{};
            std::memcpy(offView.data(),off,sizeof(offView));
            std::memcpy(onView.data(),on,sizeof(onView));
            std::memcpy(offGround.data(),off+2*plane,sizeof(offGround));
            std::memcpy(onGround.data(),on+2*plane,sizeof(onGround));
            const auto different = [](const char* left, const char* right, size_t word) {
                return std::memcmp(left+word*sizeof(float),right+word*sizeof(float),sizeof(float))!=0;
            };
            const bool hit=offView[7]!=0;
            neutralMismatches += offGround[7]!=1 || offGround[12]!=0;
            for (size_t word=0; word<16; ++word)
            {
                diagnosticMismatches += different(off+4*plane,on+4*plane,word);
                if (!scene.enabled) cloudOffMismatches += different(off,on,word);
                if (word>=3) viewMismatches += different(off,on,word);
                else if (!hit) skyMismatches += different(off,on,word);
            }
            for (size_t k=0; k<3; ++k)
            {
                const double attenuated=onGround[4+k];
                const double unattenuated=onGround[k];
                solarScale=std::max(solarScale,relative(attenuated,unattenuated*onGround[7],
                    std::max(std::abs(attenuated),std::abs(unattenuated))));
                if (hit)
                {
                    const double delta=attenuated-double(offGround[4+k]);
                    solarOnly=std::max(solarOnly,relative(double(onView[k])-double(offView[k]),delta,
                        std::max({std::abs(double(onView[k])),std::abs(double(offView[k])),std::abs(delta)})));
                }
            }
        }
        out << name << ',' << viewMismatches << ',' << diagnosticMismatches << ',' << skyMismatches << ','
            << neutralMismatches << ',' << cloudOffMismatches << ',' << solarOnly << ',' << solarScale << '\n';
    }
};
