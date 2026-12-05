// Снимок содержит те же FP32 параметры, которые получает transport. Смещения
// слоёв хранятся до упаковки и обёртки, разность вычисляется в FP64.
struct CloudMotionFrame
{
    Float4 camera{}, lowBounds{};
    PerspectiveProjection projection{};
    Float4 sun{}, moon{}, solarFlux{}, lunarFlux{};
    std::array<float, 5> weather{};
    clouds::WindXZ lowWind{}, highWind{};
    float frameSeconds = 0;
};

struct CloudMotionConstants
{
    Float4 previousRight, previousUp, previousForward;
    Float4 cameraDelta, lowWindDelta, highWindDelta;
    Float4 previousLowBounds, changes;
    UINT reprojection, policy, ordinal, stationary;
};
static_assert(sizeof(CloudMotionConstants) == 144);

std::array<float, 5> CloudMotionWeather(const SharedCloudCase& scene)
{
    std::array<float, 5> result{};
    if (scene.timeline)
    {
        const auto& weather = *scene.timeline;
        const float inner = 1.0f - weather.outerMix;
        result.at(size_t(weather.source)) += inner * (1.0f - weather.sourceMix);
        result.at(size_t(weather.target)) += inner * weather.sourceMix;
        result.at(size_t(weather.outer)) += weather.outerMix;
    }
    else if (scene.mixed)
    {
        result.at(size_t(scene.weather)) += .5f;
        result.at(size_t(clouds::StaticWeatherMode::RainSF)) += .5f;
    }
    else
        result.at(size_t(scene.weather)) = 1.0f;
    return result;
}

Float4 CloudMotionDistanceKm(Float4 a, Float4 b)
{
    return {(a.x - b.x) * .001f, (a.y - b.y) * .001f, (a.z - b.z) * .001f, 0};
}

Float4 CloudMotionWindKm(clouds::WindXZ a, clouds::WindXZ b)
{
    return {float((a.x - b.x) * .001), 0, float((a.z - b.z) * .001), 0};
}

float CloudMotionVectorChange(Float4 a, Float4 b)
{
    return std::hypot(a.x - b.x, a.y - b.y, a.z - b.z);
}

float CloudMotionLightChange(Float4 oldDirection, Float4 direction, Float4 oldFlux, Float4 flux)
{
    const float energy = std::max({flux.x, flux.y, flux.z, oldFlux.x, oldFlux.y, oldFlux.z});
    if (energy <= 1e-8f)
        return 0;
    return CloudMotionVectorChange(oldDirection, direction) +
        CloudMotionVectorChange(oldFlux, flux) / energy;
}

CloudMotionConstants MakeCloudMotionConstants(const CloudMotionFrame& current,
    const CloudMotionFrame& previous, UINT reprojection, UINT policy, UINT ordinal, bool stationary)
{
    float weather = 0;
    for (size_t i = 0; i < current.weather.size(); ++i)
        weather += std::abs(current.weather[i] - previous.weather[i]);
    const float radiance = CloudMotionLightChange(previous.sun, current.sun, previous.solarFlux, current.solarFlux) +
        CloudMotionLightChange(previous.moon, current.moon, previous.lunarFlux, current.lunarFlux);
    return {previous.projection.right, previous.projection.up, previous.projection.forward,
        CloudMotionDistanceKm(current.camera, previous.camera),
        CloudMotionWindKm(current.lowWind, previous.lowWind),
        CloudMotionWindKm(current.highWind, previous.highWind), previous.lowBounds,
        {current.frameSeconds, .5f * weather, radiance, 0}, reprojection, policy, ordinal, stationary};
}

// Одинаковые траектории для native, fresh и всех temporal arm. Погодные
// траектории намеренно ускорены для отдельного stress-контроля.
void ApplyCloudMotionFixture(SharedCloudCase& shot, UINT fixture, float seconds, UINT step)
{
    using Weather = clouds::StaticWeatherMode;
    using Kind = clouds::WeatherTimelineKind;
    const bool slowYaw = fixture == 1 || fixture == 7;
    const bool fastYaw = fixture == 2;
    const bool translate = fixture == 3 || fixture == 7 || fixture == 8;
    if (slowYaw || fastYaw)
        shot.groundYaw += (fastYaw ? 75.0 : 18.0) * seconds;
    if (translate)
    {
        shot.diversityWorldX += 12.0f * seconds;
        shot.diversityWorldZ += 18.0f * seconds;
        shot.heightKm += .008 * seconds;
        shot.diversityPitch = shot.diversityPitch.value_or(GroundPitch) + 4.0 * seconds;
    }
    if (fixture >= 4 && fixture <= 7)
    {
        shot.denoiseLowSeconds = fixture == 5 ? 0.0 : seconds;
        shot.denoiseHighSeconds = fixture == 4 ? 0.0 : seconds;
    }
    if (fixture == 8)
    {
        shot.diversityWorldX += 12.0f * seconds;
        shot.diversityWorldZ -= 40.0f * seconds;
    }
    if (fixture == 9 || fixture == 10)
    {
        const float progress = std::clamp(seconds * .8f + .08f, .08f, .92f);
        shot.timeline = fixture == 9 ?
            clouds::WeatherTimelineVisual{Kind::TwoState, Weather::Partly, Weather::Overcast, Weather::Clear, progress} :
            clouds::WeatherTimelineVisual{Kind::ThreeState, Weather::Overcast, Weather::RainSF, Weather::Clear,
                .4f, progress};
    }
    if (fixture == 11)
        shot.extraMs += UINT(std::round(seconds * 1000.0f));
    if (fixture == 12 && step >= 5)
    {
        ++shot.epoch;
        shot.groundYaw += 100;
        shot.diversityWorldX += 2000;
    }
    if (fixture == 13)
    {
        shot.denoiseFovScale = 1.0f + .12f * seconds;
        if (step >= 7)
        {
            shot.width += 2;
            shot.resizeProbe = step == 7;
        }
    }
    if (fixture == 14 && step == 5) shot.denoiseFault = 1;
    if (fixture == 14 && step == 7) shot.denoiseFault = 2;
    if (fixture == 14 && step == 9) shot.denoiseFault = 3;
    if (fixture == 14 && step == 11) shot.denoiseFault = 4;
}
