#pragma once

#include "GameDx12SolarState.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>
#include <optional>

namespace gameenv12
{
struct FrameIdentity
{
    uint64_t frame, session, epoch, sceneGeneration;
    constexpr bool operator==(const FrameIdentity&) const noexcept = default;
};

struct HemiInput
{
    gamelight12::Vec3 tint;
    float scale;
};

struct MixedInputs
{
    gamelight12::Vec3 ambient;
    gamelight12::Vec3 sky;
    gamelight12::FrameSnapshot::Fog fog;
    std::optional<HemiInput> hemi;
    gamesolar12::EnvironmentLight sun;
    envsun::ClockSample clock;
    struct SunKey { float x, y; };
    SunKey hourlySun[24]{};
    float deviceSeconds{}, windDirection{}, windVelocity{}, rainDensity{}, wetness{};
    bool lightingReady = false;
};

struct FrameInput
{
    FrameIdentity identity;
    std::optional<MixedInputs> mixed;
    std::array<char, 96> weatherName{};
    float timeOfDay = -1.0f;

    const MixedInputs* Resolve(FrameIdentity current) const noexcept
    {
        return identity == current && mixed ? &*mixed : nullptr;
    }
};

// На потоке владельца после смешивания погоды. Входы кадра хранят значения
// без ссылок на CEnvironment, CurrentEnv или строку имени погоды.
template<class Environment, class ReadHemiScale>
FrameInput Capture(const Environment* environment, FrameIdentity identity, float deviceSeconds,
    bool lighting, float ambientScale, bool measure, const ReadHemiScale& readHemiScale) noexcept
{
    FrameInput snapshot{identity};
    if (!environment)
        return snapshot;

    if (measure)
    {
        snapshot.timeOfDay = environment->GetRenderTimeOfDay();
        if (const char* weather = environment->GetWeather().c_str())
            for (size_t i = 0; i + 1 < snapshot.weatherName.size() && weather[i]; ++i)
                snapshot.weatherName[i] = static_cast<unsigned char>(weather[i]) > ' ' ? weather[i] : '_';
    }

    const auto* descriptor = environment->CurrentEnv;
    if (!descriptor)
        return snapshot;

    const auto color = [](const auto& value) { return gamelight12::Vec3{value.x, value.y, value.z}; };
    auto& mixed = snapshot.mixed.emplace();
    mixed.sky = color(descriptor->sky_color);
    mixed.deviceSeconds = deviceSeconds;
    mixed.windDirection = descriptor->wind_direction;
    mixed.windVelocity = descriptor->wind_velocity;
    mixed.rainDensity = descriptor->rain_density;
    mixed.wetness = environment->wetness_factor;
    mixed.clock = environment->GetRenderSunClock();

    const auto finite = [](const gamelight12::Vec3& value)
    {
        return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
    };
    const auto fogColor = color(descriptor->fog_color);
    const float fogRange = descriptor->fog_far - descriptor->fog_near;
    if (finite(fogColor) && std::isfinite(descriptor->fog_near) && std::isfinite(fogRange) && fogRange > 0.0f)
    {
        const float inverseRange = 1.0f / fogRange;
        if (std::isfinite(inverseRange))
            mixed.fog = {fogColor, descriptor->fog_near, inverseRange};
    }

    const auto authoredAmbient = color(descriptor->ambient);
    if (!lighting || !finite(authoredAmbient) || !std::isfinite(ambientScale))
        return snapshot;

    const float scale = (std::max)(0.f, ambientScale);
    const auto ambient = [scale](float value) { return (std::max)(value * 2.f, 0.001f) * scale; };
    mixed.ambient = {ambient(authoredAmbient.x), ambient(authoredAmbient.y), ambient(authoredAmbient.z)};
    if (!finite(mixed.ambient))
        return snapshot;

    if (const auto hemiScale = readHemiScale())
    {
        const auto tint = environment->USED_COP_WEATHER ? color(descriptor->hemi_color_unmodded) : mixed.sky;
        mixed.hemi = HemiInput{tint, *hemiScale};
    }
    mixed.sun = {color(descriptor->sun_dir), color(descriptor->sun_color)};
    // Почасовая таблица существует только для режима Hourly. WFX использует
    // направление дескриптора даже при активном почасовом режиме.
    if (mixed.clock.mode == envsun::Mode::Hourly && !mixed.clock.weatherDirectionOverride &&
        std::isfinite(mixed.clock.seconds))
        for (size_t i = 0; i < std::size(mixed.hourlySun); ++i)
            mixed.hourlySun[i] = {environment->sun_hp[i].x, environment->sun_hp[i].y};
    mixed.lightingReady = true;
    return snapshot;
}
}
