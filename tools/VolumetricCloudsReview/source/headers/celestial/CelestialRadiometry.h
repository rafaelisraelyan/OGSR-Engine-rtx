#pragma once

#include "AtmosphereReference.h"

#include <cmath>
#include <numbers>

namespace celestial
{
using atmosphere::Vec3;

inline constexpr double SolarAngularRadius = 0.00465;

inline double DiskProjectedSolidAngle(double radius)
{
    const double s = std::sin(radius);
    return std::numbers::pi*s*s;
}

inline Vec3 UniformDiskRadiance(Vec3 spectralIrradiance, double radius)
{
    return spectralIrradiance*(1.0/DiskProjectedSolidAngle(radius));
}

inline Vec3 SpectralToWorking(Vec3 s)
{
    // XYZ CIE 1931 × веса трёх спектральных узлов × linear sRGB D65.
    return {Vec3{.6602755581361228,-.05991479873437255,.07197782972909639}.Dot(s),
            Vec3{-.07074159446079459,.6709877830528778,-.07182223847834913}.Dot(s),
            Vec3{-.004557066620354298,-.07865262481501094,.6026506203810180}.Dot(s)};
}

inline Vec3 WorkingBackground(Vec3 spectralRadiance, Vec3 spectralTransmission, Vec3 spectralBackground)
{
    return SpectralToWorking(spectralRadiance+spectralTransmission*spectralBackground);
}
} // namespace celestial
