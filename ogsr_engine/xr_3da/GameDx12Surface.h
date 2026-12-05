#pragma once

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>
#include <string_view>

namespace gameaux12
{
enum class SurfaceMode : uint8_t
{
    Auto,
    Opaque,
    Cutout,
    OverlayOpaque,
    OverlayCutout,
    OverlayBlend,
    OverlayMultiply,
    Translucent,
    Unsupported,
    HudSelflightOnly,
    WorldEmissiveOnly,
    WorldForwardOnly,
    WorldDistortionOnly,
};

inline constexpr bool IsOverlay(SurfaceMode surface)
{
    return surface == SurfaceMode::OverlayOpaque || surface == SurfaceMode::OverlayCutout ||
        surface == SurfaceMode::OverlayBlend || surface == SurfaceMode::OverlayMultiply;
}

inline constexpr bool IsBlended(SurfaceMode surface)
{
    return surface == SurfaceMode::OverlayBlend || surface == SurfaceMode::OverlayMultiply ||
        surface == SurfaceMode::Translucent;
}

inline constexpr bool IsCutout(SurfaceMode surface)
{
    return surface == SurfaceMode::Cutout || surface == SurfaceMode::OverlayCutout;
}

// Допуск в существующие списки солнечных и локальных кастеров.
inline constexpr bool CastsSunShadow(SurfaceMode surface)
{
    return surface == SurfaceMode::Opaque || surface == SurfaceMode::Cutout;
}

inline constexpr SurfaceMode ResolveSurface(SurfaceMode surface, bool binaryAlpha)
{
    if (surface == SurfaceMode::Auto)
        return binaryAlpha ? SurfaceMode::Cutout : SurfaceMode::Opaque;
    return surface;
}

enum class ColorPacketRoute : uint8_t
{
    Immediate,
    Deferred,
};

enum class ShadowDepthTechnique : uint8_t
{
    None,
    Opaque,
    Cutout,
};

struct SurfacePassPolicy
{
    ColorPacketRoute colorRoute;
    ShadowDepthTechnique shadowDepth;
    bool colorCutout;
    bool colorMaterialSupported;
};

inline constexpr SurfacePassPolicy DescribeSurfacePasses(SurfaceMode surface)
{
    const bool cutout = IsCutout(surface);
    auto shadowDepth = ShadowDepthTechnique::None;
    if (CastsSunShadow(surface))
        shadowDepth = cutout ? ShadowDepthTechnique::Cutout : ShadowDepthTechnique::Opaque;

    // Допуск материала при загрузке и маршрут уже зарегистрированной сетки — разные проверки.
    return {IsOverlay(surface) || IsBlended(surface) ? ColorPacketRoute::Deferred : ColorPacketRoute::Immediate,
        shadowDepth, cutout, surface != SurfaceMode::Unsupported && surface != SurfaceMode::HudSelflightOnly &&
            surface != SurfaceMode::WorldEmissiveOnly && surface != SurfaceMode::WorldForwardOnly &&
            surface != SurfaceMode::WorldDistortionOnly};
}

inline constexpr char MaterialLowerAscii(char value)
{
    return value >= 'A' && value <= 'Z' ? static_cast<char>(value - 'A' + 'a') : value;
}

inline std::string CanonicalShaderName(std::string_view shader)
{
    std::string name;
    name.reserve(shader.size());
    for (const char value : shader)
        name.push_back(value == '\\' || value == '/' ? '_' : MaterialLowerAscii(value));
    return name;
}

enum class TransparentMaterial : uint8_t
{
    None = 0,
    Water = 2,
    Glass = 3,
};

inline constexpr unsigned DeferredMaterialPriority(SurfaceMode surface, TransparentMaterial transparency,
    bool sortTransparency)
{
    if (sortTransparency && surface == SurfaceMode::Translucent)
        return static_cast<unsigned>(transparency == TransparentMaterial::None ? TransparentMaterial::Glass : transparency);
    return IsBlended(surface) ? 1u : 0u;
}

inline bool TransparencyEnabled()
{
    static const bool enabled = []
    {
        const char* value = std::getenv("OGSR_DX12_GAME_TRANSPARENCY");
        return value && std::strcmp(value, "1") == 0;
    }();
    return enabled;
}

// Текстуру s_base задают normal-проходы соответствующих .s R4.
// level.puddles загружается отдельной фазой и не является level visual.
inline constexpr std::string_view WaterBaseTexture(std::string_view canonicalShader)
{
    if (canonicalShader == "effects_water")
        return "water\\water_water";
    if (canonicalShader == "effects_waterstuden")
        return "water\\water_studen";
    if (canonicalShader == "effects_waterryaska" || canonicalShader == "effects_waterunderground")
        return "water\\water_ryaska1";
    return {};
}

// Привязка стекла определяется парой выбранных программ. Имена Lua-модулей
// используются при регистрации; состояние и текстуры читаются из выбранного SPass.
inline constexpr TransparentMaterial ClassifySelectedTransparency(bool matchingProgram, std::string_view pixelProgram)
{
    if (!matchingProgram)
        return TransparentMaterial::None;
    if (pixelProgram == "model_env_lq")
        return TransparentMaterial::Glass;
    if (pixelProgram == "water_regular" || pixelProgram == "water_studen" ||
        pixelProgram == "water_ryaska" || pixelProgram == "water_underground")
        return TransparentMaterial::Water;
    return TransparentMaterial::None;
}

enum class StockDynamicColor : uint8_t
{
    None,
    HudSelflight,
    WorldEmissive,
    Lightplanes,
    DistortionAssociated,
};

struct StockMaterialPasses
{
    SurfaceMode baseSurface = SurfaceMode::Auto;
    TransparentMaterial transparency = TransparentMaterial::None;
    std::string_view baseTexture;
    StockDynamicColor dynamicColor = StockDynamicColor::None;
    bool distortion = false;
};

// Обычный color pass и специальный distortion pass независимы. В частности,
// models_xmonolith использует model_env_lq в normal и particle_distort в l_special.
inline constexpr StockMaterialPasses ResolveStockMaterial(std::string_view canonical, bool enableTransparency)
{
    if (canonical == "models_transparent" || canonical == "models_xwindows" || canonical == "models_xmonolith")
        return {SurfaceMode::Translucent, enableTransparency ? ClassifySelectedTransparency(true, "model_env_lq") :
            TransparentMaterial::None, {}, StockDynamicColor::None, true};
    if (enableTransparency)
    {
        const auto waterTexture = WaterBaseTexture(canonical);
        if (!waterTexture.empty())
            return {SurfaceMode::Translucent, TransparentMaterial::Water, waterTexture};
        if (canonical == "effects_water_puddles")
            return {SurfaceMode::Unsupported};
    }

    if (canonical == "models_selflightl" || canonical == "models_selflight_det")
        return {SurfaceMode::Auto, TransparentMaterial::None, {}, StockDynamicColor::HudSelflight};
    if (canonical == "models_selflight")
        return {SurfaceMode::Auto, TransparentMaterial::None, {}, StockDynamicColor::WorldEmissive};
    if (canonical == "models_lightplanes")
        return {SurfaceMode::Auto, TransparentMaterial::None, {}, StockDynamicColor::Lightplanes};
    if (canonical == "models_xanomaly")
        return {SurfaceMode::Auto, TransparentMaterial::None, {}, StockDynamicColor::DistortionAssociated, true};
    if (canonical == "models_pautina" || canonical == "models_xdistort" || canonical == "models_xdistortcolor" ||
        canonical == "models_xdistortinv" || canonical == "models_xdistortcolorl" || canonical == "models_xdistortcolorlinv")
        return {SurfaceMode::Unsupported, TransparentMaterial::None, {}, StockDynamicColor::DistortionAssociated, true};
    if (canonical == "models_selflight_det_3_aref" || canonical.starts_with("models_xdistort"))
        return {SurfaceMode::Unsupported};

    if (canonical == "effects_wallmark" || canonical == "effects_wallmarkmult")
        return {SurfaceMode::OverlayMultiply};
    if (canonical == "effects_wallmarkblend" || canonical == "effects_wallmark_blood")
        return {SurfaceMode::OverlayBlend};
    if (canonical == "effects_wallmarkset")
        return {SurfaceMode::OverlayOpaque};
    if (canonical == "models_model" || canonical == "models_model_pn")
        return {SurfaceMode::Opaque};
    if (canonical == "models_model_aref" || canonical == "models_model_aref_pn" ||
        canonical == "details_blend" || canonical == "details_set")
        return {SurfaceMode::Cutout};

    // Для других deferred-материалов сведения о текущем VFS добавляет загрузчик.
    if ((canonical.starts_with("def_shaders_") || canonical.starts_with("flora_")) &&
        (canonical.ends_with("_aref") || canonical.find("_aref_") != std::string_view::npos))
        return {SurfaceMode::Cutout};
    return {};
}

inline constexpr SurfaceMode DynamicRegistrationSurface(const StockMaterialPasses& passes)
{
    switch (passes.dynamicColor)
    {
    case StockDynamicColor::HudSelflight: return SurfaceMode::HudSelflightOnly;
    case StockDynamicColor::WorldEmissive: return SurfaceMode::WorldEmissiveOnly;
    case StockDynamicColor::Lightplanes: return SurfaceMode::WorldForwardOnly;
    case StockDynamicColor::DistortionAssociated: return SurfaceMode::WorldDistortionOnly;
    case StockDynamicColor::None: return passes.baseSurface;
    }
    return SurfaceMode::Unsupported;
}

inline TransparentMaterial ClassifyTransparentMaterial(std::string_view shader)
{
    return ResolveStockMaterial(CanonicalShaderName(shader), TransparencyEnabled()).transparency;
}

inline SurfaceMode ClassifySurface(std::string_view shader)
{
    return ResolveStockMaterial(CanonicalShaderName(shader), TransparencyEnabled()).baseSurface;
}

inline bool UsesWallmarkClamp(std::string_view shader)
{
    const auto name = CanonicalShaderName(shader);
    return name == "effects_wallmark" || name == "effects_wallmarkmult" ||
           name == "effects_wallmarkblend" || name == "effects_wallmarkset";
}

inline constexpr const char* SurfaceModeName(SurfaceMode mode)
{
    switch (mode)
    {
    case SurfaceMode::Auto: return "auto";
    case SurfaceMode::Opaque: return "opaque";
    case SurfaceMode::Cutout: return "cutout";
    case SurfaceMode::OverlayOpaque: return "overlay_opaque";
    case SurfaceMode::OverlayCutout: return "overlay_cutout";
    case SurfaceMode::OverlayBlend: return "overlay_blend";
    case SurfaceMode::OverlayMultiply: return "overlay_multiply";
    case SurfaceMode::Translucent: return "translucent";
    case SurfaceMode::Unsupported: return "unsupported";
    case SurfaceMode::HudSelflightOnly: return "hud_selflight_only";
    case SurfaceMode::WorldEmissiveOnly: return "world_emissive_only";
    case SurfaceMode::WorldForwardOnly: return "world_forward_only";
    case SurfaceMode::WorldDistortionOnly: return "world_distortion_only";
    }
    return "unsupported";
}

inline std::string CanonicalBaseTextureName(std::string_view textures)
{
    // В базовом проходе blenders используют первый элемент L_textures.
    const auto first = textures.substr(0, textures.find(','));
    if (first.empty() || first.size() > 255)
        return {};

    std::string name;
    name.reserve(first.size());
    for (char value : first)
    {
        value = MaterialLowerAscii(value);
        if (value == '/')
            value = '\\';
        if (!((value >= 'a' && value <= 'z') || (value >= '0' && value <= '9') ||
              value == '_' || value == '-' || value == '.' || value == '\\' || value == '#'))
            return {};
        name.push_back(value);
    }

    // Как fix_texture_name, сводим исходные расширения к DDS-имени в VFS.
    if (name.ends_with(".dds") || name.ends_with(".tga") || name.ends_with(".bmp") ||
        name.ends_with(".ogm"))
        name.resize(name.size() - 4);

    const std::string_view path = name;
    size_t start = 0;
    for (;;)
    {
        const size_t end = path.find('\\', start);
        const auto component = path.substr(start, end - start);
        if (component.empty() || component == "." || component == ".." ||
            component.back() == '.')
            return {};
        if (end == path.npos)
            break;
        start = end + 1;
    }
    return name;
}

inline std::string SurfaceBaseTextureName(const StockMaterialPasses& material, std::string_view textures)
{
    return material.baseTexture.empty() ? CanonicalBaseTextureName(textures) : std::string(material.baseTexture);
}

inline std::string SurfaceBaseTextureName(std::string_view shader, std::string_view textures)
{
    return SurfaceBaseTextureName(ResolveStockMaterial(CanonicalShaderName(shader), TransparencyEnabled()), textures);
}
}
