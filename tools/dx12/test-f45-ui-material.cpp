#include "GameDx12Ui.h"

#include <cstdio>

int main()
{
    using namespace gameui12;
    gamepass12::State state{};
    state.raster.FillMode = D3D11_FILL_SOLID;
    state.raster.CullMode = D3D11_CULL_BACK;
    state.raster.DepthClipEnable = TRUE;
    state.depth.DepthEnable = TRUE;
    state.depth.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    state.depth.DepthFunc = D3D11_COMPARISON_ALWAYS;
    auto& blend = state.blend.RenderTarget[0];
    blend.BlendEnable = TRUE;
    blend.SrcBlend = blend.SrcBlendAlpha = D3D11_BLEND_SRC_ALPHA;
    blend.DestBlend = blend.DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
    blend.BlendOp = blend.BlendOpAlpha = D3D11_BLEND_OP_ADD;
    blend.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    // Значения smp_base + UI профиль dx10SamplerStateCache.
    state.sampler = {D3D11_FILTER_ANISOTROPIC, D3D11_TEXTURE_ADDRESS_WRAP, D3D11_TEXTURE_ADDRESS_WRAP,
        D3D11_TEXTURE_ADDRESS_CLAMP, -3.0f, 16, D3D11_COMPARISON_NEVER, {0,0,0,0}, -FLT_MAX, FLT_MAX};
    state.alphaReference = 32;
    Pass result;
    const auto read = [&] { return ConvertScreenPass("stub_notransform_t", "hud_font", state, "ui\\font", result); };
    if (read() != PassStatus::Ready || result.pixel != Pixel::Font || result.alphaRef != 32 ||
        result.cull != Cull::CCW || result.src != D3D12_BLEND_SRC_ALPHA || result.dstAlpha != D3D12_BLEND_INV_SRC_ALPHA)
        return 1;
    const auto sampler = result.sampler.Static();
    if (sampler.Filter != D3D12_FILTER_ANISOTROPIC || sampler.MipLODBias != -3 ||
        sampler.MaxAnisotropy != 16 || sampler.AddressU != D3D12_TEXTURE_ADDRESS_MODE_WRAP ||
        sampler.AddressW != D3D12_TEXTURE_ADDRESS_MODE_CLAMP)
        return 2;
    state.sampler.MinLOD = 2;
    state.sampler.MaxLOD = 4;
    state.raster.FrontCounterClockwise = TRUE;
    if (read() != PassStatus::Ready || result.sampler.minLOD != 2 || result.sampler.maxLOD != 4 || result.cull != Cull::CW)
        return 3;
    state.sampler.AddressU = D3D11_TEXTURE_ADDRESS_BORDER;
    state.sampler.BorderColor[0] = .25f;
    if (read() != PassStatus::Sampler)
        return 4;
    state.sampler.BorderColor[0] = 0;
    state.alphaReference = 256;
    if (read() != PassStatus::Blend)
        return 5;
    state.alphaReference = 64;
    state.depth.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;
    if (read() != PassStatus::DepthStencil ||
        ConvertScreenPass("stub_notransform_t", "other", state, "ui\\font", result) != PassStatus::Shader)
        return 6;
    state.depth.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
    if (ConvertScreenPass("stub_default", "stub_default", state, "ui\\detector", result, Domain::World) != PassStatus::Ready ||
        !result.depthTest || !result.depthWrite || result.depth != D3D12_COMPARISON_FUNC_LESS_EQUAL ||
        ConvertScreenPass("stub_notransform_t", "stub_default", state, "ui\\detector", result, Domain::World) != PassStatus::Shader ||
        ConvertScreenPass("stub_default", "stub_default", state, "ui\\detector", result) != PassStatus::Shader)
        return 7;
    std::puts("PASS production TL/LIT conversion, sampler, alpha, raster, depth and rejected shader domains");
}
