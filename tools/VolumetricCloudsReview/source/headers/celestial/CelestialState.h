#pragma once

#include "AtmosphereReference.h"
#include "EnvironmentSunTrajectory.h"

#include <chrono>
#include <optional>

namespace celestial
{
using atmosphere::Vec3;

enum class Discontinuity { None, FirstSample, Seek, Load, SessionChange };
enum class SolarSource { Sun01Dynamic, DirectionFixture };

struct TimeSample
{
    uint64_t absoluteMs, sampledMs, frame, session, timeEpoch;
    double timeFactor;
    bool paused;
    Discontinuity discontinuity;
};

struct LegacyLight
{
    Vec3 propagation, authoredColor;
};

struct State
{
    const TimeSample time;
    const SolarSource source;
    const Vec3 toSun;
    const double sunElevation;
    const std::optional<LegacyLight> preFx, postFx;
    const bool thunderboltDirectionOverride;

    Vec3 SunPropagation() const { return toSun * -1; }
};

inline constexpr std::chrono::sys_days Epoch = std::chrono::year{1}/1/1;
inline constexpr uint64_t LastDay = (std::chrono::sys_days(std::chrono::year{9999}/12/31)-Epoch).count();

inline std::optional<std::chrono::year_month_day> GregorianDate(uint64_t gameMs)
{
    const auto day = gameMs/envsun::DayMilliseconds;
    if (day > LastDay)
        return std::nullopt;
    return std::chrono::year_month_day(Epoch + std::chrono::days(day));
}

inline double SecondsOfDay(uint64_t gameMs)
{
    return (gameMs%envsun::DayMilliseconds)/1000.0;
}

inline std::optional<State> Capture(TimeSample time, SolarSource source, Vec3 toSun,
    std::optional<LegacyLight> preFx = {}, std::optional<LegacyLight> postFx = {}, bool directionOverride = false)
{
    const double length = std::hypot(toSun.x, toSun.y, toSun.z);
    if (!(length > 0.0) || !std::isfinite(length) || !std::isfinite(time.timeFactor) || time.timeFactor < 0.0 ||
        !GregorianDate(time.sampledMs) || !GregorianDate(time.absoluteMs) || (directionOverride && !postFx))
        return std::nullopt;
    toSun = {toSun.x/length, toSun.y/length, toSun.z/length};
    return State{time, source, toSun, std::atan2(toSun.y, std::hypot(toSun.x, toSun.z)), preFx, postFx, directionOverride};
}

inline std::optional<State> CaptureSun01(TimeSample time, std::optional<LegacyLight> preFx = {},
    std::optional<LegacyLight> postFx = {}, bool directionOverride = false)
{
    const auto angles = envsun::DynamicAngles(SecondsOfDay(time.sampledMs));
    const double horizontal = std::cos(angles.altitude);
    // Переход от X-Ray setHP для луча к геометрии направления наблюдатель → Солнце.
    const Vec3 toSun{horizontal*std::sin(angles.heading), std::sin(angles.altitude), -horizontal*std::cos(angles.heading)};
    return Capture(time, SolarSource::Sun01Dynamic, toSun, preFx, postFx, directionOverride);
}
} // namespace celestial
