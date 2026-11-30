#include "GameDx12Surface.h"

#include <cstdio>

using namespace gameaux12;

namespace
{
struct TechniqueExpectation
{
    SurfaceMode surface;
    bool overlay;
    bool blended;
    bool alphaTest;
    bool castsShadow;
};

constexpr bool MatchesLegacyTechniques()
{
    constexpr TechniqueExpectation expected[] = {
        {SurfaceMode::Auto, false, false, false, false},
        {SurfaceMode::Opaque, false, false, false, true},
        {SurfaceMode::Cutout, false, false, true, true},
        {SurfaceMode::OverlayOpaque, true, false, false, false},
        {SurfaceMode::OverlayCutout, true, false, true, false},
        {SurfaceMode::OverlayBlend, true, true, false, false},
        {SurfaceMode::OverlayMultiply, true, true, false, false},
        {SurfaceMode::Translucent, false, true, false, false},
        {SurfaceMode::Unsupported, false, false, false, false},
    };
    for (const auto& entry : expected)
    {
        if (IsOverlay(entry.surface) != entry.overlay || IsBlended(entry.surface) != entry.blended ||
            IsCutout(entry.surface) != entry.alphaTest || CastsSunShadow(entry.surface) != entry.castsShadow)
            return false;
        if (entry.surface != SurfaceMode::Auto &&
            (ResolveSurface(entry.surface, false) != entry.surface || ResolveSurface(entry.surface, true) != entry.surface))
            return false;
    }
    return ResolveSurface(SurfaceMode::Auto, false) == SurfaceMode::Opaque &&
        ResolveSurface(SurfaceMode::Auto, true) == SurfaceMode::Cutout;
}

static_assert(MatchesLegacyTechniques());
}

int main()
{
    std::puts("PASS legacy surface techniques for all nine modes and both binary-alpha inputs");
}
