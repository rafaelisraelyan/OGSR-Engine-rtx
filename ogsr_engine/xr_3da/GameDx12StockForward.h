#pragma once

#include "GameDx12SelectedPass.h"

#include <string>
#include <string_view>

namespace gamestockforward12
{
enum class Family : uint8_t { None, LightmapEnvironment, Lightplanes, VertexColor };

inline Family Classify(std::string_view vs, std::string_view ps) noexcept
{
    if (vs == "lmapE" && ps == "lmapE")
        return Family::LightmapEnvironment;
    if (vs == "base_lplanes" && ps == "base_lplanes")
        return Family::Lightplanes;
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
    const auto dst = family == Family::Lightplanes ? D3D11_BLEND_ONE : D3D11_BLEND_INV_SRC_ALPHA;
    if (!d.DepthEnable || d.DepthWriteMask != D3D11_DEPTH_WRITE_MASK_ZERO ||
        d.DepthFunc != D3D11_COMPARISON_LESS_EQUAL ||
        (d.StencilEnable && (!keep(d.FrontFace) || !keep(d.BackFace))) ||
        r.FillMode != D3D11_FILL_SOLID || !r.DepthClipEnable || r.DepthBias || r.DepthBiasClamp != 0 ||
        r.SlopeScaledDepthBias != 0 || r.CullMode < D3D11_CULL_NONE || r.CullMode > D3D11_CULL_BACK ||
        state.blend.AlphaToCoverageEnable || state.blend.IndependentBlendEnable ||
        !b.BlendEnable || b.RenderTargetWriteMask != D3D11_COLOR_WRITE_ENABLE_ALL ||
        b.SrcBlend != D3D11_BLEND_SRC_ALPHA || b.DestBlend != dst ||
        b.BlendOp != D3D11_BLEND_OP_ADD || b.BlendOpAlpha != D3D11_BLEND_OP_ADD ||
        !alphaFactor(b.SrcBlendAlpha) || !alphaFactor(b.DestBlendAlpha) ||
        !gamepass12::ConvertSampler(state.sampler, key.base))
        return false;
    key.family = family;
    key.cull = static_cast<D3D12_CULL_MODE>(r.CullMode);
    key.frontCounterClockwise = r.FrontCounterClockwise != FALSE;
    key.srcAlpha = static_cast<D3D12_BLEND>(b.SrcBlendAlpha);
    key.dstAlpha = static_cast<D3D12_BLEND>(b.DestBlendAlpha);
    return true;
}

struct StaticWindow
{
    uint32_t firstVertex, vertexCount, firstIndex, indexCount, stride;
    bool operator==(const StaticWindow&) const = default;
};

struct Pass
{
    PipelineKey pipeline;
    StaticWindow window{};
    // Base хранится у SelectedSurface. Остальные имена получены из selected SPass.
    std::array<std::string, 3> lightmapHemiEnv;
};

struct Constants
{
    std::array<float, 16> viewProjection{};
    std::array<float, 4> camera{}, fogPlane{}, fogColor{}, ambient{}, hemi{}, sunColor{}, sunDirection{};
    std::array<uint32_t, 4> options{}; // bit 0: CS/CoP lightmap channel
};
static_assert(sizeof(Constants) == 48 * sizeof(uint32_t));
}
