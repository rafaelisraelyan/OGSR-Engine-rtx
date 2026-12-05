#include "CloudRayMath.hlsli"
#include <array>
#include <cstdio>

struct SlabCase
{
    const char* name;
    float origin, direction, cap;
    bool intersects;
    float lo, hi;
};

int main()
{
    constexpr float bottom = 6400.0f;
    constexpr float top = 7450.0f;
    constexpr std::array cases{
        SlabCase{"zenith",500,1,48000,true,5900,6950},
        SlabCase{"cap clips far face",500,.13f,48000,true,5900/.13f,48000},
        SlabCase{"before cap",500,.12f,48000,false,0,0},
        SlabCase{"grazing below",500,1e-30f,48000,false,0,0},
        SlabCase{"grazing above",8500,-1e-30f,48000,false,0,0},
        SlabCase{"grazing inside",6700,1e-30f,48000,true,0,48000},
        SlabCase{"parallel below",500,0,48000,false,0,0},
        SlabCase{"parallel inside",6700,0,48000,true,0,48000},
        SlabCase{"nadir",8500,-1,48000,true,1050,2100},
        SlabCase{"outside pointing away",8500,1,48000,false,0,0},
        SlabCase{"empty cap",500,1,0,false,0,0},
    };
    for (const auto& test : cases)
    {
        float lo, hi;
        const bool intersects = IntersectBoundedCloudSlab(test.origin,test.direction,test.cap,bottom,top,lo,hi);
        const bool pass = intersects == test.intersects && std::isfinite(lo) && std::isfinite(hi) &&
            std::abs(lo-test.lo) <= .005f && std::abs(hi-test.hi) <= .005f && (intersects ? hi > lo : hi == lo);
        std::printf("%s: %s [%.6g, %.6g]\n",test.name,pass ? "PASS" : "FAIL",lo,hi);
        if (!pass) return 1;
    }
    float tau = 0.0f, transmission = 1.0f;
    float sum = 0.0f;
    for (const auto dt : { 1e-5f, .22f, .16f, .11f })
        sum += AdvanceCloudOptics(dt,tau,transmission);
    const float tolerance = 2e-6f;
    const bool pass = std::abs(transmission - std::exp(-tau)) <= tolerance &&
        std::abs(sum + transmission - 1.0f) <= tolerance;
    std::printf("shared optical attenuation: %s\n",pass ? "PASS" : "FAIL");
    return pass ? 0 : 1;
}
