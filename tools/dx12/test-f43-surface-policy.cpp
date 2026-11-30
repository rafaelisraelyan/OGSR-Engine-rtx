#include "GameDx12DeferredPass.h"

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

struct DeferredDraw
{
    int id;
    SurfaceMode surface;
    TransparentMaterial transparency;
    float depth;
};

bool MatchesDeferredOrder(bool sortTransparency)
{
    std::vector<DeferredDraw> draws = {
        {0, SurfaceMode::OverlayBlend, TransparentMaterial::None, 10},
        {1, SurfaceMode::OverlayOpaque, TransparentMaterial::None, 200},
        {2, SurfaceMode::Translucent, TransparentMaterial::Water, 9},
        {3, SurfaceMode::Translucent, TransparentMaterial::Glass, 100},
        {4, SurfaceMode::OverlayCutout, TransparentMaterial::None, 500},
        {5, SurfaceMode::OverlayMultiply, TransparentMaterial::None, 10},
        {6, SurfaceMode::Translucent, TransparentMaterial::Water, 20},
        {7, SurfaceMode::Translucent, TransparentMaterial::None, 100},
    };
    SortDeferredDraws(draws, sortTransparency);
    constexpr int legacy[] = {1, 4, 3, 7, 6, 0, 5, 2};
    constexpr int waterAndGlass[] = {1, 4, 0, 5, 6, 2, 3, 7};
    const auto& expected = sortTransparency ? waterAndGlass : legacy;
    for (std::size_t i = 0; i < draws.size(); ++i)
    {
        if (draws[i].id != expected[i])
            return false;
    }
    return true;
}
}

int main()
{
    std::puts("PASS legacy surface techniques for all nine modes and both binary-alpha inputs");
    if (!MatchesDeferredOrder(false) || !MatchesDeferredOrder(true))
    {
        std::fputs("FAIL legacy or water/glass deferred ordering\n", stderr);
        return 1;
    }
    std::puts("PASS stable decal order, depth ties and water before glass with transparency enabled");
}
