#pragma once

#include "AtmosphereReference.h"

#include <vector>

namespace atmosphere
{
struct TransportFixture
{
    const char* name;
    Model medium;
    double groundAlbedo;
};

inline std::vector<TransportFixture> TransportFixtures()
{
    const auto earth = Earth();
    auto vacuum = earth;
    vacuum.rayleigh = vacuum.ozone = {};
    vacuum.mieExtinction = 0;
    auto zero = earth;
    zero.irradiance = {};
    auto absorption = vacuum;
    absorption.mieExtinction = .05;
    absorption.mieAlbedo = 0;
    auto rayleigh = earth;
    rayleigh.mieExtinction = 0;
    rayleigh.ozone = {};
    auto aerosol = earth;
    aerosol.mieExtinction *= 3;
    auto thick = earth;
    thick.rayleigh = thick.rayleigh * 3;
    thick.ozone = thick.ozone * 3;
    thick.mieExtinction *= 3;
    return {{"vacuum", vacuum, 0}, {"zero_irradiance", zero, .2},
            {"absorption", absorption, 0}, {"rayleigh", rayleigh, 0},
            {"earth_black", earth, 0}, {"earth_ground", earth, .2},
            {"aerosol3", aerosol, .2}, {"thick", thick, .2},
            {"vacuum_mirror_limit", vacuum, 1}};
}

inline std::vector<TransportFixture> LutReadinessFixtures()
{
    const char* names[]{"mie_1", "mie_15", "mie_2", "mie_25", "mie_3"};
    std::vector<TransportFixture> fixtures;
    for (int i = 0; i < 5; ++i)
    {
        auto medium = Earth();
        medium.mieExtinction *= 1.0 + 0.5 * i;
        fixtures.push_back({names[i], medium, .2});
    }
    return fixtures;
}
} // namespace atmosphere
