#pragma once

#include <d3d11.h>
#include <d3d12.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

struct SPass;
class CTexture;

namespace gamepass12
{
// Значения текущего compiled R4 pass. D3D11 interface pointers остаются у R4.
struct State
{
    D3D11_RASTERIZER_DESC raster{};
    D3D11_DEPTH_STENCIL_DESC depth{};
    D3D11_BLEND_DESC blend{};
    D3D11_SAMPLER_DESC sampler{};
    uint32_t alphaReference = 0;
    uint32_t stencilReference = UINT32_MAX;
};

// Для stock dumb/dumb: нулевой вклад в цвет и отсутствие побочных
// изменений depth/stencil. Даже отключённая запись цвета не отменяет
// проверку depth/stencil.
inline bool PreservesForwardTargets(const State& state) noexcept
{
    const auto& depth = state.depth;
    const auto keepsStencil = [](const D3D11_DEPTH_STENCILOP_DESC& face)
    {
        return face.StencilFailOp == D3D11_STENCIL_OP_KEEP &&
            face.StencilDepthFailOp == D3D11_STENCIL_OP_KEEP && face.StencilPassOp == D3D11_STENCIL_OP_KEEP;
    };
    if ((depth.DepthEnable && depth.DepthWriteMask != D3D11_DEPTH_WRITE_MASK_ZERO) ||
        (depth.StencilEnable && depth.StencilWriteMask != 0 &&
            (!keepsStencil(depth.FrontFace) || !keepsStencil(depth.BackFace))) ||
        state.blend.IndependentBlendEnable)
        return false;
    const auto& color = state.blend.RenderTarget[0];
    const auto rgbMask = D3D11_COLOR_WRITE_ENABLE_RED | D3D11_COLOR_WRITE_ENABLE_GREEN |
        D3D11_COLOR_WRITE_ENABLE_BLUE;
    const bool preservesRgb = !(color.RenderTargetWriteMask & rgbMask) ||
        (color.SrcBlend == D3D11_BLEND_ZERO && color.DestBlend == D3D11_BLEND_ONE &&
            color.BlendOp == D3D11_BLEND_OP_ADD);
    const bool preservesAlpha = !(color.RenderTargetWriteMask & D3D11_COLOR_WRITE_ENABLE_ALPHA) ||
        (color.SrcBlendAlpha == D3D11_BLEND_ZERO && color.DestBlendAlpha == D3D11_BLEND_ONE &&
            color.BlendOpAlpha == D3D11_BLEND_OP_ADD);
    return color.RenderTargetWriteMask == 0 || (color.BlendEnable && preservesRgb && preservesAlpha);
}

// На owner thread, пока ShaderElement держит выбранный SPass.
bool Read(const SPass& selected, const char* samplerName, bool ui, State& result, const char*& texture,
    CTexture** textureOwner = nullptr, const char* textureBinding = "s_base");
bool ReadUntextured(const SPass& selected, State& result);

struct Sampler
{
    D3D12_FILTER filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
    std::array<D3D12_TEXTURE_ADDRESS_MODE, 3> address{
        D3D12_TEXTURE_ADDRESS_MODE_CLAMP, D3D12_TEXTURE_ADDRESS_MODE_CLAMP, D3D12_TEXTURE_ADDRESS_MODE_CLAMP};
    float bias = 0, minLOD = 0, maxLOD = D3D12_FLOAT32_MAX;
    uint32_t anisotropy = 1;
    D3D12_COMPARISON_FUNC comparison = D3D12_COMPARISON_FUNC_NEVER;
    D3D12_STATIC_BORDER_COLOR border = D3D12_STATIC_BORDER_COLOR_TRANSPARENT_BLACK;
    bool operator==(const Sampler&) const = default;

    D3D12_STATIC_SAMPLER_DESC Static() const noexcept
    {
        return {filter, address[0], address[1], address[2], bias, anisotropy, comparison, border,
            minLOD, maxLOD, 0, 0, D3D12_SHADER_VISIBILITY_PIXEL};
    }
};

inline bool ConvertSampler(const D3D11_SAMPLER_DESC& source, Sampler& output) noexcept
{
    const auto filter = static_cast<unsigned>(source.Filter);
    // Только regular Sample, включая все point/linear комбинации и aniso.
    if ((filter & ~0x15u) && filter != D3D11_FILTER_ANISOTROPIC)
        return false;
    if (!std::isfinite(source.MipLODBias) || !std::isfinite(source.MinLOD) ||
        !std::isfinite(source.MaxLOD) || source.MinLOD > source.MaxLOD ||
        source.MaxLOD < 0 || source.MipLODBias < D3D12_MIP_LOD_BIAS_MIN ||
        source.MipLODBias > D3D12_MIP_LOD_BIAS_MAX ||
        source.ComparisonFunc < D3D11_COMPARISON_NEVER || source.ComparisonFunc > D3D11_COMPARISON_ALWAYS)
        return false;
    if (filter == D3D11_FILTER_ANISOTROPIC && (!source.MaxAnisotropy || source.MaxAnisotropy > 16))
        return false;
    Sampler result;
    result.filter = static_cast<D3D12_FILTER>(filter);
    result.bias = source.MipLODBias;
    // В Texture2D нет уровней с отрицательным номером.
    result.minLOD = (std::max)(source.MinLOD, 0.0f);
    result.maxLOD = source.MaxLOD;
    result.anisotropy = filter == D3D11_FILTER_ANISOTROPIC ? source.MaxAnisotropy : 1;
    result.comparison = static_cast<D3D12_COMPARISON_FUNC>(source.ComparisonFunc);
    const D3D11_TEXTURE_ADDRESS_MODE address[]{source.AddressU, source.AddressV, source.AddressW};
    bool needsBorder = false;
    for (size_t i = 0; i < result.address.size(); ++i)
    {
        if (address[i] < D3D11_TEXTURE_ADDRESS_WRAP || address[i] > D3D11_TEXTURE_ADDRESS_MIRROR_ONCE)
            return false;
        result.address[i] = static_cast<D3D12_TEXTURE_ADDRESS_MODE>(address[i]);
        needsBorder |= address[i] == D3D11_TEXTURE_ADDRESS_BORDER;
    }
    if (needsBorder)
    {
        const auto* b = source.BorderColor;
        if (b[0] == 0 && b[1] == 0 && b[2] == 0 && (b[3] == 0 || b[3] == 1))
            result.border = b[3] == 0 ? D3D12_STATIC_BORDER_COLOR_TRANSPARENT_BLACK : D3D12_STATIC_BORDER_COLOR_OPAQUE_BLACK;
        else if (b[0] == 1 && b[1] == 1 && b[2] == 1 && b[3] == 1)
            result.border = D3D12_STATIC_BORDER_COLOR_OPAQUE_WHITE;
        else
            return false;
    }
    output = result;
    return true;
}
}
