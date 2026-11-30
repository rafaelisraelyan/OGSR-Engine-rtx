#include "celestial/CelestialRadiometry.h"
#include "celestial/CelestialState.h"

#include <array>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace
{
using namespace celestial;
using namespace std::chrono;

void Check(bool condition, const char* message)
{
    if (!condition)
        throw std::runtime_error(message);
}

bool Near(Vec3 a, Vec3 b, double tolerance = 1e-12)
{
    const Vec3 d = a-b;
    return std::hypot(d.x, d.y, d.z) <= tolerance;
}
}

int main()
{
    try
    {
        constexpr uint64_t midnight = uint64_t((sys_days(2024y/3/1)-Epoch).count())*envsun::DayMilliseconds;
        Check(GregorianDate(midnight-1) == 2024y/2/29, "leap day at midnight minus 1 ms");
        Check(GregorianDate(midnight) == 2024y/3/1, "Gregorian midnight");
        Check(!GregorianDate(std::numeric_limits<uint64_t>::max()), "reject unrepresentable calendar");
        TimeSample time{midnight+12, midnight-1, 123, 4, 7, 10, false, Discontinuity::None};
        const auto before = CaptureSun01(time);
        Check(before && before->time.absoluteMs != before->time.sampledMs, "independent sampled timestamp");
        Check(std::abs(SecondsOfDay(time.sampledMs)-86399.999) < 1e-10, "millisecond precision");
        time.sampledMs = midnight;
        const auto after = CaptureSun01(time);
        Check(after && Near(before->toSun, after->toSun, 1e-6), "SUN-01 wraps continuously");
        time.timeFactor = .25;
        time.paused = true;
        time.frame++;
        const auto paused = CaptureSun01(time);
        Check(paused && Near(after->toSun, paused->toSun), "pause and factor preserve a sampled time");
        time.timeEpoch++;
        time.discontinuity = Discontinuity::Load;
        const LegacyLight flash{{1, -.1, 0}, {1.2, 1.4, 1.7}};
        const LegacyLight beforeFlash{{0, -1, 0}, {.92, .71, .1}};
        const auto withFx = CaptureSun01(time, beforeFlash, flash, true);
        Check(withFx && Near(after->toSun, withFx->toSun) && withFx->thunderboltDirectionOverride &&
            Near(flash.authoredColor, withFx->postFx->authoredColor) &&
            Near(beforeFlash.propagation, withFx->preFx->propagation), "seek and WFX preserve celestial geometry");
        Check(!Capture(time, SolarSource::DirectionFixture, {}), "reject zero direction");
        const auto zenith = Capture(time, SolarSource::DirectionFixture, {0, 1, 0});
        Check(zenith && Near(zenith->SunPropagation(), {0, -1, 0}), "propagation sign");

        const Vec3 sun = atmosphere::Earth().irradiance;
        const double s = DiskProjectedSolidAngle(SolarAngularRadius);
        const Vec3 radiance = UniformDiskRadiance(sun, SolarAngularRadius);
        const double cap = 4*std::numbers::pi*std::pow(std::sin(SolarAngularRadius/2), 2);
        Check(s > 0 && cap > s && Near(radiance*s, sun), "projected irradiance normalization");
        double quadrature = 0;
        constexpr int n = 1024;
        for (int i = 0; i < n; ++i)
        {
            const double angle = SolarAngularRadius*(i+.5)/n;
            quadrature += 2*std::numbers::pi*std::sin(angle)*std::cos(angle)*SolarAngularRadius/n;
        }
        Check(std::abs(quadrature/s-1.0) < 1e-10, "disk quadrature");

        const Vec3 white{1, 1, 1};
        const Vec3 coloredReflectance{.91, .18, .07};
        const Vec3 coloredTransmission{.4, .7, .21};
        const Vec3 neutralTransmission{.2, .2, .2};
        const Vec3 colored = sun*coloredReflectance;
        Check(Near(SpectralToWorking(sun), white), "solar white anchor");
        Check(Near(SpectralToWorking(sun*.18), white*.18), "neutral daylight surface");
        Check(Near(WorkingBackground({}, white, colored), SpectralToWorking(colored)), "vacuum identity");
        Check(Near(WorkingBackground({}, neutralTransmission, colored), SpectralToWorking(colored)*.2), "neutral attenuation");
        Check(!Near(WorkingBackground({}, coloredTransmission, colored),
            SpectralToWorking(sun*coloredTransmission)*SpectralToWorking(colored), .01), "tinted transport does not commute");
        for (double scale : std::array{0.0, 1e-7, .18, 1.0, 10.0, 50000.0})
            Check(Near(SpectralToWorking(sun*scale), white*scale, 1e-10), "unclamped linear HDR ramp");
        Check(SpectralToWorking({0, 0, 1}).y < 0.0, "signed scene-linear working color");
        std::cout << "PASS time provenance, SUN-01 geometry, radiometry and three-channel color\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
