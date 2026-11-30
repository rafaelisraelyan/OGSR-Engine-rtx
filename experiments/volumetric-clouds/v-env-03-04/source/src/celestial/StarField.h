#pragma once

#include "LunarEphemeris.h"

namespace celestial
{
inline constexpr double StarElevationSpan = .75*std::numbers::pi;
inline constexpr unsigned StarCount = 2048;

struct UnifiedState
{
    const State sun;
    const MoonState moon;
    const double sidereal;
};

inline std::optional<UnifiedState> CaptureUnified(const State& sun)
{
    const auto moon = CaptureMoon(sun);
    if (!moon)
        return std::nullopt;
    return UnifiedState{sun, *moon, SiderealAngle(sun.time.sampledMs)};
}

struct Star { Vec3 equatorial; double relativeFlux; };

inline uint32_t MixBits(uint32_t value)
{
    value ^= value >> 16;
    value *= 0x7feb352du;
    value ^= value >> 15;
    value *= 0x846ca68bu;
    return value ^ (value >> 16);
}

inline Star ProceduralStar(unsigned i)
{
    const auto sample = [](uint32_t v) { return double(MixBits(v)) / 4294967296.0; };
    const double z = 1.0-2.0*(i+.1+.8*sample(3*i+1))/StarCount;
    const double phi = 2*std::numbers::pi*std::fmod(i*.61803398874989485+.016*sample(3*i+2), 1.0);
    const double horizontal = std::sqrt((1-z)*(1+z));
    const double magnitude = -1.2+8.7*std::sqrt(sample(3*i+3));
    return {{horizontal*std::cos(phi), horizontal*std::sin(phi), z}, std::pow(10.0, -.4*magnitude)};
}
} // namespace celestial
