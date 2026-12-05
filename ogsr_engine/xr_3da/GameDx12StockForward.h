#pragma once

#include "GameDx12Distortion.h"

#include <string>
#include <string_view>

namespace gamestockforward12
{
enum class Family : uint8_t
{
    None, LightmapEnvironment, Lightplanes, VertexColor, DynamicLightplanes, DistortionColor, DistortionAlpha,
    StaticGlass, DynamicGlass
};

inline constexpr bool IsDistortionColor(Family family) noexcept
{
    return family == Family::DistortionColor || family == Family::DistortionAlpha;
}

inline constexpr bool IsGlass(Family family) noexcept
{
    return family == Family::StaticGlass || family == Family::DynamicGlass;
}

inline constexpr uint32_t TextureCount(Family family) noexcept
{
    if (family == Family::LightmapEnvironment)
        return 4;
    return IsGlass(family) ? 2 : 1;
}

inline constexpr bool IsDynamic(Family family) noexcept
{
    return family == Family::DynamicLightplanes || family == Family::DynamicGlass || IsDistortionColor(family);
}

inline constexpr bool IsLightplanes(Family family) noexcept
{
    return family == Family::Lightplanes || family == Family::DynamicLightplanes;
}

inline Family Classify(std::string_view vs, std::string_view ps) noexcept
{
    if (vs == "lmapE" && ps == "lmapE")
        return Family::LightmapEnvironment;
    if (ps == "base_lplanes")
    {
        if (vs == "base_lplanes")
            return Family::Lightplanes;
        constexpr std::string_view model = "model_def_lplanes";
        if (vs == model || (vs.size() == model.size() + 2 && vs.starts_with(model) &&
            vs[model.size()] == '_' && vs.back() >= '0' && vs.back() <= '4'))
            return Family::DynamicLightplanes;
    }
    gamedistortion12::Program program;
    if (gamedistortion12::ClassifyVertex(vs, program) && program != gamedistortion12::Program::Particle)
    {
        if (ps == "particle_hard") return Family::DistortionColor;
        if (ps == "particle_alphaonly") return Family::DistortionAlpha;
    }
    if (vs == "vert" && ps == "vert")
        return Family::VertexColor;
    return Family::None;
}

struct PipelineKey
{
    Family family = Family::None;
    bool packedLightmap = false;
    gamepass12::Sampler base, lightmap;
    D3D12_CULL_MODE cull = D3D12_CULL_MODE_BACK;
    bool frontCounterClockwise = false;
    bool sourceColor = false, depthWrite = false;
    D3D12_BLEND srcAlpha = D3D12_BLEND_ONE;
    D3D12_BLEND dstAlpha = D3D12_BLEND_ZERO;
    bool operator==(const PipelineKey&) const = default;
};

inline bool ReadPipelineKey(Family family, const gamepass12::State& state, PipelineKey& key) noexcept
{
    if (family == Family::None)
        return false;
    const auto& d = state.depth;
    const auto& r = state.raster;
    const auto& b = state.blend.RenderTarget[0];
    const auto keep = [](const D3D11_DEPTH_STENCILOP_DESC& f)
    {
        return f.StencilFunc == D3D11_COMPARISON_ALWAYS && f.StencilFailOp == D3D11_STENCIL_OP_KEEP &&
            f.StencilDepthFailOp == D3D11_STENCIL_OP_KEEP && f.StencilPassOp == D3D11_STENCIL_OP_KEEP;
    };
    const auto alphaFactor = [](D3D11_BLEND factor)
    {
        return factor == D3D11_BLEND_ZERO || factor == D3D11_BLEND_ONE ||
            factor == D3D11_BLEND_SRC_ALPHA || factor == D3D11_BLEND_INV_SRC_ALPHA ||
            factor == D3D11_BLEND_DEST_ALPHA || factor == D3D11_BLEND_INV_DEST_ALPHA;
    };
    const bool distortion = IsDistortionColor(family);
    const auto dst = IsLightplanes(family) ? D3D11_BLEND_ONE : D3D11_BLEND_INV_SRC_ALPHA;
    if (!d.DepthEnable || (!distortion && d.DepthWriteMask != D3D11_DEPTH_WRITE_MASK_ZERO) ||
        d.DepthFunc != D3D11_COMPARISON_LESS_EQUAL ||
        (d.StencilEnable && (!keep(d.FrontFace) || !keep(d.BackFace))) ||
        r.FillMode != D3D11_FILL_SOLID || !r.DepthClipEnable || r.DepthBias || r.DepthBiasClamp != 0 ||
        r.SlopeScaledDepthBias != 0 || r.CullMode < D3D11_CULL_NONE || r.CullMode > D3D11_CULL_BACK ||
        (IsDynamic(family) && (r.ScissorEnable || r.MultisampleEnable || r.AntialiasedLineEnable)) ||
        state.blend.AlphaToCoverageEnable || state.blend.IndependentBlendEnable ||
        !b.BlendEnable || b.RenderTargetWriteMask != D3D11_COLOR_WRITE_ENABLE_ALL ||
        (b.SrcBlend != D3D11_BLEND_SRC_ALPHA && (!distortion || b.SrcBlend != D3D11_BLEND_SRC_COLOR)) ||
        b.DestBlend != dst || ((distortion || IsGlass(family)) && state.alphaReference != 0) ||
        b.BlendOp != D3D11_BLEND_OP_ADD || b.BlendOpAlpha != D3D11_BLEND_OP_ADD ||
        !alphaFactor(b.SrcBlendAlpha) || !alphaFactor(b.DestBlendAlpha) ||
        !gamepass12::ConvertSampler(state.sampler, key.base))
        return false;
    key.family = family;
    key.cull = static_cast<D3D12_CULL_MODE>(r.CullMode);
    key.frontCounterClockwise = r.FrontCounterClockwise != FALSE;
    key.sourceColor = b.SrcBlend == D3D11_BLEND_SRC_COLOR;
    key.depthWrite = d.DepthWriteMask == D3D11_DEPTH_WRITE_MASK_ALL;
    key.srcAlpha = static_cast<D3D12_BLEND>(b.SrcBlendAlpha);
    key.dstAlpha = static_cast<D3D12_BLEND>(b.DestBlendAlpha);
    return true;
}

struct StaticWindow
{
    uint32_t firstVertex, vertexCount, firstIndex, indexCount, stride;
    uint32_t ordinal = 0;
    bool operator==(const StaticWindow&) const = default;
};

struct Pass
{
    PipelineKey pipeline;
    StaticWindow window{};
    gamedistortion12::Program distortionVertex = gamedistortion12::Program::Particle;
    // Base хранится у SelectedSurface. Остальные имена получены из selected SPass.
    std::array<std::string, 3> lightmapHemiEnv;
    std::array<float, 2> glassLight{}; // Масштабы L_material.x/y из R4.
    std::array<float, 4> glassHeightPlane{};
};

struct Constants
{
    std::array<float, 16> viewProjection{};
    std::array<float, 4> camera{}, fogPlane{}, fogColor{}, ambient{}, hemi{}, sunColor{}, sunDirection{};
    std::array<uint32_t, 4> options{}; // bit 0: CS/CoP lightmap channel
    std::array<float, 4> glassLight{}, glassHeightPlane{};
};
static_assert(sizeof(Constants) == 56 * sizeof(uint32_t));
}
