#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "GameDx12SelectedPass.h"

class IRenderVisual;

namespace gamehud12
{
enum class MaterialVariant : uint8_t { Unsupported, Flat, FlatAlpha, Bump, BumpAlpha };

inline constexpr uint32_t kPackedHudBump = 1u << 22;
inline constexpr uint32_t kHudParallax = 1u << 23;
inline constexpr uint32_t kHudFlatAlpha = 1u << 24;

inline constexpr bool IsBump(MaterialVariant variant) noexcept
{
    return variant == MaterialVariant::Bump || variant == MaterialVariant::BumpAlpha;
}

inline constexpr bool IsAlphaTested(MaterialVariant variant) noexcept
{
    return variant == MaterialVariant::FlatAlpha || variant == MaterialVariant::BumpAlpha;
}

inline MaterialVariant ClassifyMaterial(std::string_view vs, std::string_view ps) noexcept
{
    if (vs.size() > 2 && vs[vs.size() - 2] == '_' && vs.back() >= '0' && vs.back() <= '4')
        vs.remove_suffix(2);
    if (vs == "deffer_model_hud_flat")
    {
        if (ps == "deffer_base_hud_flat") return MaterialVariant::Flat;
        if (ps == "deffer_base_hud_aref_flat") return MaterialVariant::FlatAlpha;
    }
    if (vs == "deffer_model_hud_bump" || vs == "deffer_model_hud_bump-hq" || vs == "deffer_model_hud_bump_d-hq")
    {
        if (ps == "deffer_base_hud_bump" || ps == "deffer_base_hud_bump-hq") return MaterialVariant::Bump;
        if (ps == "deffer_base_hud_aref_bump" || ps == "deffer_base_hud_aref_bump-hq") return MaterialVariant::BumpAlpha;
    }
    return MaterialVariant::Unsupported;
}

inline bool AcceptsMaterialState(const gamepass12::State& state) noexcept
{
    const auto& depth = state.depth;
    const auto& raster = state.raster;
    const auto& blend = state.blend.RenderTarget[0];
    const auto& sampler = state.sampler;
    return depth.DepthEnable && depth.DepthWriteMask == D3D11_DEPTH_WRITE_MASK_ALL &&
        depth.DepthFunc == D3D11_COMPARISON_LESS_EQUAL &&
        raster.FillMode == D3D11_FILL_SOLID && raster.DepthClipEnable && !raster.FrontCounterClockwise &&
        !raster.DepthBias && !raster.DepthBiasClamp && !raster.SlopeScaledDepthBias &&
        !raster.ScissorEnable && !raster.MultisampleEnable &&
        (raster.CullMode == D3D11_CULL_BACK || raster.CullMode == D3D11_CULL_NONE) &&
        !blend.BlendEnable && blend.RenderTargetWriteMask == D3D11_COLOR_WRITE_ENABLE_ALL &&
        !state.blend.IndependentBlendEnable && !state.blend.AlphaToCoverageEnable &&
        sampler.Filter == D3D11_FILTER_ANISOTROPIC && sampler.AddressU == D3D11_TEXTURE_ADDRESS_WRAP &&
        sampler.AddressV == D3D11_TEXTURE_ADDRESS_WRAP && sampler.AddressW == D3D11_TEXTURE_ADDRESS_WRAP &&
        std::isfinite(sampler.MipLODBias) && sampler.MinLOD <= 0.0f && sampler.MaxLOD == D3D11_FLOAT32_MAX;
}

inline uint32_t PackTangentDirection(float x, float y, float z) noexcept
{
    const float lengthSquared = x*x + y*y + z*z;
    if (!std::isfinite(lengthSquared) || lengthSquared <= 1.0e-12f)
        return 0;
    const float inverseLength = 1.0f / std::sqrt(lengthSquared);
    const auto pack = [inverseLength](float component)
    {
        return static_cast<uint32_t>(std::lround((1.0f + std::clamp(component * inverseLength, -1.0f, 1.0f)) * 127.5f));
    };
    return pack(x) | (pack(y) << 8) | (pack(z) << 16) | 0xff000000u;
}

struct MaterialSource
{
    uint32_t childOrdinal = UINT32_MAX;
    MaterialVariant variant = MaterialVariant::Unsupported;
    std::string base, bump, bumpX;
    float material = 0.0f;
    float mipBias = 0.0f;
    float alphaThreshold = 0.0f;
    bool simpleParallax = false;
    D3D11_CULL_MODE cull = D3D11_CULL_BACK;
};

struct MaterialPart
{
    uint32_t mesh;
    MaterialSource source;
};

struct EnvironmentLighting
{
    std::array<std::string, 2> cubes;
    float blend = 0.0f;
    float roughnessPower = 0.5f;
    float parallaxHeight = 0.0f;
};
}

void GameDx12CaptureHudMaterialSources(IRenderVisual& visual, uint64_t visible,
    std::vector<gamehud12::MaterialSource>& sources);
gamehud12::EnvironmentLighting GameDx12CaptureHudEnvironmentLighting();
