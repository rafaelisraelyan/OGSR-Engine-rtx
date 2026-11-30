#include "AtmosphereReference.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <stdexcept>

namespace
{
using atmosphere::Vec3;
using Input = std::array<float, 28>;
using Output = std::array<float, 16>;
constexpr std::array<int, 7> elevations{5, 0, -2, -3, -6, -7, -12};
constexpr std::array<unsigned, 4> steps{24, 48, 96, 192};
constexpr size_t ViewCount = 6, Count = elevations.size()*ViewCount;

template<class T>
T Read(const char* filename)
{
    T data{};
    std::ifstream input(filename, std::ios::binary);
    input.read(reinterpret_cast<char*>(data.data()), sizeof(data));
    if (!input || input.peek() != std::char_traits<char>::eof())
        throw std::runtime_error("Unexpected raw readback size");
    return data;
}

Vec3 Get(const Input& a, size_t i) { return {a[i], a[i+1], a[i+2]}; }
double Component(Vec3 v, size_t c) { return c == 0 ? v.x : c == 1 ? v.y : v.z; }
}

int main(int argc, char** argv)
{
    try
    {
        if (argc != 3)
            throw std::runtime_error("Expected packed input and raw output files");
        const auto input = Read<std::array<Input, Count>>(argv[1]);
        const auto output = Read<std::array<Output, 2*steps.size()*Count>>(argv[2]);
        bool passed = true;
        unsigned crossingCount = 0;
        std::array<double, steps.size()> maximumError{}, maximumCrossingError{};
        std::cout << std::setprecision(12) << "elevation,view,channel,reference,reference_coarse,lit_km,exit_km,";
        std::cout << "single24,single48,single96,single192,full24,full48,full96,full192,tau,loss,pass\n";
        for (size_t i = 0; i < input.size(); ++i)
        {
            const auto& a = input[i];
            auto medium = atmosphere::Earth();
            medium.radius = a[0];
            medium.thickness = a[1];
            medium.g = a[11];
            medium.rayleigh = Get(a, 12);
            medium.rayleighHeight = a[15];
            medium.mieExtinction = a[16];
            medium.mieAlbedo = a[17];
            medium.mieHeight = a[18];
            medium.ozone = Get(a, 20);
            medium.irradiance = Get(a, 24);
            const atmosphere::Ray view{a[2], Get(a, 4), Get(a, 8), a[3]};
            const auto coarse = atmosphere::Integrate(medium, view, 8.0);
            const auto fine = atmosphere::Integrate(medium, view, 2.0);
            const bool crosses = fine.litLength > 1e-7 && fine.litLength < fine.view.exit-1e-7;
            crossingCount += crosses;
            for (size_t c = 0; c < 3; ++c)
            {
                const auto reference = Component(fine.radiance, c);
                const auto previous = Component(coarse.radiance, c);
                bool valid = fine.valid && coarse.valid && std::abs(reference-previous) <= 2e-8+2e-5*reference;
                std::cout << elevations[i/ViewCount] << ',' << i%ViewCount << ',' << c << ',' << reference
                          << ',' << previous << ',' << fine.litLength << ',' << fine.view.exit;
                for (size_t pass = 0; pass < 2*steps.size(); ++pass)
                {
                    const auto& row = output[pass*Count+i];
                    valid &= std::all_of(row.begin(), row.end(), [](float x) { return std::isfinite(x) && x >= 0; });
                    valid &= row[15] == 1 && row[4+c] <= 1 && row[8+c] > 0 && row[12+c] > 0;
                    valid &= std::abs(row[3]-fine.view.exit) <= 5e-4;
                    valid &= row[7] == (fine.view.ground ? 0 : 1);
                    const auto expectedTau = -std::log(Component(fine.transmittance, c));
                    valid &= std::abs(row[8+c]-expectedTau) <= 2e-7+.025*expectedTau;
                    if (pass < steps.size())
                    {
                        const double error = std::abs(row[c]-reference);
                        maximumError[pass] = std::max(maximumError[pass], error);
                        if (crosses)
                            maximumCrossingError[pass] = std::max(maximumCrossingError[pass], error);
                        if (pass == steps.size()-1)
                            valid &= error <= 1e-5+.015*reference;
                    }
                    else
                        valid &= row[c] >= output[(pass-steps.size())*Count+i][c];
                    std::cout << ',' << row[c];
                }
                const auto& last = output[(steps.size()-1)*Count+i];
                std::cout << ',' << last[8+c] << ',' << last[12+c] << ',' << valid << '\n';
                passed &= valid;
            }
        }
        std::cerr << std::setprecision(12) << "shadow_crossings=" << crossingCount << '\n';
        for (size_t i = 0; i < steps.size(); ++i)
            std::cerr << "steps=" << steps[i] << " max_abs=" << maximumError[i]
                      << " crossing_max_abs=" << maximumCrossingError[i] << '\n';
        passed &= crossingCount >= 7 && maximumCrossingError.back() < maximumCrossingError.front();
        std::cerr << (passed ? "PASS" : "FAIL") << " twilight AP\n";
        return passed ? 0 : 1;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
