#include "celestial/LunarEphemeris.h"

#include <iomanip>
#include <iostream>
#include <stdexcept>

namespace
{
using namespace celestial;
using namespace std::chrono;
constexpr uint64_t Start = uint64_t((sys_days(2012y/8/3)-Epoch).count())*envsun::DayMilliseconds;

void Check(bool valid, const char* message)
{
    if (!valid)
        throw std::runtime_error(message);
}

void Emit(uint64_t time, const char* sample, uint64_t offset)
{
    const auto ref = EvaluateLunarReference(time);
    Check(bool(ref), "Missing orbital reference");
    const auto moon = MoonGeometry(ref->moonFromObserverKm, ref->sunFromObserverKm);
    auto sampleState = TimeSample{time, time, offset+1, 1, 1, 10.0, false, Discontinuity::None};
    const auto sun = CaptureSun01(sampleState);
    const auto gameplay = CaptureMoon(*sun);
    Check(bool(gameplay), "Missing game Moon");
    sampleState.timeEpoch = 2;
    sampleState.timeFactor = .25;
    sampleState.discontinuity = Discontinuity::Load;
    const auto seekSun = CaptureSun01(sampleState);
    const auto seekMoon = CaptureMoon(*seekSun);
    Check(Length(seekMoon->toMoon-gameplay->toMoon) == 0 &&
          seekMoon->illuminatedFraction == gameplay->illuminatedFraction, "Seek/reload changed same sampled state");
    Check(moon.illuminatedFraction >= 0 && moon.illuminatedFraction <= 1 && moon.angularRadius > 0,
        "Invalid Moon geometry");
    const auto light = LunarIrradiance(atmosphere::Earth().irradiance, moon);
    Check(light.x >= 0 && light.x < 1e-5, "Lunar radiometry");
    std::cout << sample << ',' << offset << ',' << moon.toMoon.x << ',' << moon.toMoon.y << ',' << moon.toMoon.z
              << ',' << moon.moonToSun.x << ',' << moon.moonToSun.y << ',' << moon.moonToSun.z << ',' << moon.distanceKm
              << ',' << moon.illuminatedFraction << ',' << ref->elongation << ',' << gameplay->illuminatedFraction << ','
              << moon.lambertPhase << ',' << light.x << '\n';
}
}

int main()
{
    try
    {
        const auto full = MoonGeometry({0,0,380000}, {0,0,-149597870.7});
        const auto newMoon = MoonGeometry({0,0,380000}, {0,0,149597870.7});
        const auto quarter = MoonGeometry({0,0,380000}, {149597870.7,0,380000});
        Check(full.illuminatedFraction == 1 && full.lambertPhase == 1, "Full phase");
        Check(newMoon.illuminatedFraction == 0 && newMoon.lambertPhase < 1e-15, "New phase");
        Check(std::abs(quarter.lambertPhase-1.0/std::numbers::pi) < 1e-15 && quarter.illuminatedFraction == .5,
            "Quarter Lambert brightness");
        Check(!EvaluateLunarReference(0), "Date domain");
        const auto last = EvaluateLunarReference(Start+envsun::DayMilliseconds-1);
        const auto next = EvaluateLunarReference(Start+envsun::DayMilliseconds);
        Check(Length(Unit(last->moonFromObserverKm)-Unit(next->moonFromObserverKm)) < 1e-5, "Midnight continuity");

        std::cout << std::setprecision(15) << "sample,offset_minutes,x,y,z,sun_x,sun_y,sun_z,range_km,"
            "fraction,elongation,game_fraction,lambert,irradiance_680\n";
        for (uint64_t day = 0; day <= 31; ++day)
            Emit(Start+day*envsun::DayMilliseconds,"cycle",day*1440);
        for (uint64_t minutes = 0; minutes <= 1440; minutes += 10)
            Emit(Start+minutes*60000,"day",minutes);
        std::cerr << "PASS lunar geometry, Lambert response, midnight and seek/reload\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
