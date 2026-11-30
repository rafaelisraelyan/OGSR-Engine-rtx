#include "celestial/StarField.h"

#include <iostream>
#include <stdexcept>

using namespace celestial;
using namespace std::chrono;

int main()
{
    try
    {
        constexpr uint64_t midnight = uint64_t((sys_days(2012y/8/3)-Epoch).count())*envsun::DayMilliseconds;
        auto t = TimeSample{midnight, midnight, 1, 1, 1, 10, false, Discontinuity::FirstSample};
        const auto first = CaptureUnified(*CaptureSun01(t));
        if (!first)
            throw std::runtime_error("Unified snapshot missing");
        const double dayMotion = std::remainder(SiderealAngle(midnight+envsun::DayMilliseconds)-first->sidereal, 2*std::numbers::pi);
        if (std::abs(dayMotion/Radians-.98564736629) > 1e-7)
            throw std::runtime_error("Wrong sidereal residual after civil day");
        const double siderealReturn = SiderealAngle(midnight+86164090);
        if (std::abs(std::remainder(siderealReturn-first->sidereal,2*std::numbers::pi)) > 1e-7)
            throw std::runtime_error("Wrong sidereal rotation period");
        t.frame++;
        t.timeEpoch++;
        t.discontinuity = Discontinuity::Seek;
        const auto replay = CaptureUnified(*CaptureSun01(t));
        if (!replay || replay->sidereal != first->sidereal)
            throw std::runtime_error("Seek changed identical sampled rotation");
        double minFlux = 1.0, maxFlux = 0;
        for (unsigned i = 0; i < StarCount; ++i)
        {
            const auto star = ProceduralStar(i);
            const auto local = EquatorialToLocal(star.equatorial, first->sidereal);
            const auto same = EquatorialToLocal(ProceduralStar(i).equatorial, replay->sidereal);
            if (std::abs(Length(local)-1.0) > 1e-12 || Length(local-same) != 0.0 || !(star.relativeFlux > 0))
                throw std::runtime_error("Catalogue or rotation integrity");
            minFlux = std::min(minFlux, star.relativeFlux);
            maxFlux = std::max(maxFlux, star.relativeFlux);
        }
        if (maxFlux/minFlux < 1000)
            throw std::runtime_error("Procedural flux range");
        std::cout << "PASS sidereal period, civil-day residual and stable directions for " << StarCount << " stars\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
