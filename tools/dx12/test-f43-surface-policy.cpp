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
    ColorPacketRoute colorRoute;
    ShadowDepthTechnique shadowDepth;
    bool colorMaterialSupported;
};

constexpr bool MatchesLegacyTechniques()
{
    constexpr TechniqueExpectation expected[] = {
        {SurfaceMode::Auto, false, false, false, ColorPacketRoute::Immediate, ShadowDepthTechnique::None, true},
        {SurfaceMode::Opaque, false, false, false, ColorPacketRoute::Immediate, ShadowDepthTechnique::Opaque, true},
        {SurfaceMode::Cutout, false, false, true, ColorPacketRoute::Immediate, ShadowDepthTechnique::Cutout, true},
        {SurfaceMode::OverlayOpaque, true, false, false, ColorPacketRoute::Deferred, ShadowDepthTechnique::None, true},
        {SurfaceMode::OverlayCutout, true, false, true, ColorPacketRoute::Deferred, ShadowDepthTechnique::None, true},
        {SurfaceMode::OverlayBlend, true, true, false, ColorPacketRoute::Deferred, ShadowDepthTechnique::None, true},
        {SurfaceMode::OverlayMultiply, true, true, false, ColorPacketRoute::Deferred, ShadowDepthTechnique::None, true},
        {SurfaceMode::Translucent, false, true, false, ColorPacketRoute::Deferred, ShadowDepthTechnique::None, true},
        {SurfaceMode::Unsupported, false, false, false, ColorPacketRoute::Immediate, ShadowDepthTechnique::None, false},
    };
    for (const auto& entry : expected)
    {
        if (IsOverlay(entry.surface) != entry.overlay || IsBlended(entry.surface) != entry.blended ||
            IsCutout(entry.surface) != entry.alphaTest ||
            CastsSunShadow(entry.surface) != (entry.shadowDepth != ShadowDepthTechnique::None))
            return false;

        const auto passes = DescribeSurfacePasses(entry.surface);
        if (passes.colorRoute != entry.colorRoute || passes.shadowDepth != entry.shadowDepth ||
            passes.colorCutout != entry.alphaTest || passes.colorMaterialSupported != entry.colorMaterialSupported)
            return false;

        if (entry.surface != SurfaceMode::Auto &&
            (ResolveSurface(entry.surface, false) != entry.surface || ResolveSurface(entry.surface, true) != entry.surface))
            return false;

        const unsigned legacyPriority = entry.blended ? 1u : 0u;
        const bool translucent = entry.surface == SurfaceMode::Translucent;
        for (const auto transparency : {TransparentMaterial::None, TransparentMaterial::Water, TransparentMaterial::Glass})
            if (DeferredMaterialPriority(entry.surface, transparency, false) != legacyPriority ||
                DeferredMaterialPriority(entry.surface, transparency, true) !=
                    (translucent ? (transparency == TransparentMaterial::Water ? 2u : 3u) : legacyPriority))
                return false;
    }
    const auto resolvedOpaque = ResolveSurface(SurfaceMode::Auto, false);
    const auto resolvedCutout = ResolveSurface(SurfaceMode::Auto, true);
    const auto rawUnknown = DescribeSurfacePasses(static_cast<SurfaceMode>(255));
    return resolvedOpaque == SurfaceMode::Opaque && resolvedCutout == SurfaceMode::Cutout &&
        DescribeSurfacePasses(resolvedOpaque).shadowDepth == ShadowDepthTechnique::Opaque &&
        DescribeSurfacePasses(resolvedCutout).shadowDepth == ShadowDepthTechnique::Cutout &&
        rawUnknown.colorRoute == ColorPacketRoute::Immediate && rawUnknown.shadowDepth == ShadowDepthTechnique::None &&
        !rawUnknown.colorCutout;
}

static_assert(MatchesLegacyTechniques());

constexpr bool MatchesStockPassPairs()
{
    for (const auto shader : {"models_transparent", "models_xwindows", "models_xmonolith"})
    {
        const auto glass = ResolveStockMaterial(shader, true);
        if (glass.baseSurface != SurfaceMode::Translucent || !glass.distortion ||
            glass.transparency != ClassifySelectedTransparency(true, "model_env_lq") ||
            DynamicRegistrationSurface(glass) != SurfaceMode::Translucent ||
            DescribeSurfacePasses(glass.baseSurface).shadowDepth != ShadowDepthTechnique::None)
            return false;
    }
    const auto distortion = ResolveStockMaterial("models_xdistort", true);
    const auto anomaly = ResolveStockMaterial("models_xanomaly", true);
    if (!distortion.distortion || !anomaly.distortion ||
        distortion.transparency != TransparentMaterial::None || anomaly.transparency != TransparentMaterial::None ||
        DynamicRegistrationSurface(distortion) != SurfaceMode::WorldDistortionOnly ||
        DynamicRegistrationSurface(anomaly) != SurfaceMode::WorldDistortionOnly)
        return false;
    for (const auto shader : {"models_artefact", "models_artefact2", "models_model_fur", "unknown_shader"})
    {
        const auto candidate = ResolveStockMaterial(shader, true);
        if (candidate.baseSurface != SurfaceMode::Auto || candidate.distortion ||
            candidate.transparency != TransparentMaterial::None ||
            DynamicRegistrationSurface(candidate) != SurfaceMode::Auto)
            return false;
    }
    return ClassifySelectedTransparency(false, "model_env_lq") == TransparentMaterial::None &&
        ClassifySelectedTransparency(true, "particle_distort") == TransparentMaterial::None &&
        ResolveStockMaterial("models_xmonolith", false).transparency == TransparentMaterial::None;
}

static_assert(MatchesStockPassPairs());

bool MatchesLegacyBindingInputs()
{
    const bool transparency = TransparencyEnabled();
    return CanonicalShaderName("Models\\xWindows") == "models_xwindows" &&
        ClassifySurface("Models\\xMonolith") == SurfaceMode::Translucent &&
        ClassifyTransparentMaterial("Models\\xMonolith") ==
            (transparency ? TransparentMaterial::Glass : TransparentMaterial::None) &&
        SurfaceBaseTextureName("Models\\xMonolith", "glas\\glas_dirt") == "glas\\glas_dirt" &&
        ClassifyTransparentMaterial("Custom/Shader") == TransparentMaterial::None &&
        ClassifySurface("Models\\Model_ARef") == SurfaceMode::Cutout &&
        ClassifySurface("Models\\xWindows") == SurfaceMode::Translucent &&
        ClassifySurface("Models\\xDistort_Probe") == SurfaceMode::Unsupported &&
        ClassifySurface("Custom/Shader") == SurfaceMode::Auto &&
        ClassifySurface("Effects/Water") == (transparency ? SurfaceMode::Translucent : SurfaceMode::Auto) &&
        ClassifyTransparentMaterial("Effects/Water") ==
            (transparency ? TransparentMaterial::Water : TransparentMaterial::None) &&
        ClassifyTransparentMaterial("Models\\xWindows") ==
            (transparency ? TransparentMaterial::Glass : TransparentMaterial::None) &&
        SurfaceBaseTextureName("Effects/Water", "Base/Texture.DDS,Other") ==
            (transparency ? "water\\water_water" : "base\\texture") &&
        SurfaceBaseTextureName("Models\\xWindows", "Base/Texture.DDS,Other") == "base\\texture" &&
        UsesWallmarkClamp("Effects/WallmarkMult") && !UsesWallmarkClamp("Effects/Wallmark_Blood");
}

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
    if (!MatchesLegacyBindingInputs())
    {
        std::fputs("FAIL legacy shader, texture or transparency binding inputs\n", stderr);
        return 1;
    }
    std::puts("PASS legacy shader, texture and transparency binding inputs");
    if (!MatchesDeferredOrder(false) || !MatchesDeferredOrder(true))
    {
        std::fputs("FAIL legacy or water/glass deferred ordering\n", stderr);
        return 1;
    }
    std::puts("PASS stable decal order, depth ties and water before glass with transparency enabled");
}
