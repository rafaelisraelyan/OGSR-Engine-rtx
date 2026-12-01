#include "stdafx.h"
#include "dxUIShader.h"

void dxUIShader::Copy(IUIShader& _in) { *this = *smart_cast<dxUIShader*>(&_in); }

void dxUIShader::create(LPCSTR sh, LPCSTR tex, bool no_cache)
{
    if (no_cache)
    {
        hShader.create(sh, tex);
    }
    else
    {
        hShader = GetCachedShader(sh, tex);
    }
}

//void dxUIShader::destroy() { hShader.destroy(); }

#ifdef OGSR_ENABLE_EXPERIMENTAL_DX12_GAME_BRIDGE
#include "../../xr_3da/GameDx12Ui.h"
#include "../xrRenderDX10/dx10StateUtils.h"

bool gameui12::ReadPass(IUIShader& shader, Pass& result)
{
    auto* native = smart_cast<dxUIShader*>(&shader);
    return native && ReadPass(native->NativeShader(), result);
}

bool gameui12::ReadPass(const Shader* shader, Pass& result)
{
    if (!shader || !shader->E[0] || shader->E[0]->passes.empty())
        return false;
    const auto& p = shader->E[0]->passes[0];
    if (!p || !p->state || !p->vs || !p->ps || !p->T)
        return false;
    const std::string_view vs = p->vs->cName.c_str();
    const std::string_view ps = p->ps->cName.c_str();
    Pass pass;
    if (vs == "stub_notransform_t" && ps == "hud_font")
        pass.pixel = Pixel::Font;
    else if (vs == "stub_notransform_t" && ps == "font2")
        pass.pixel = Pixel::InvertedAlpha;
    else if (vs == "stub_notransform_t" && ps == "stub_default_ma")
        pass.pixel = Pixel::MaskAlpha;
    else if (ps == "stub_default" && vs == "stub_notransform_t_m2")
        pass.pixel = Pixel::Multiply2;
    else if (ps == "stub_default" && vs == "stub_notransform_t_m4")
        pass.pixel = Pixel::Multiply4;
    else if (ps != "stub_default" || vs != "stub_notransform_t")
        return false;
    for (const auto& [slot, texture] : *p->T)
        if (slot == CTexture::rstPixel && texture)
            pass.texture = texture->GetName();
    const auto& state = p->state->state_code;
    D3D_DEPTH_STENCIL_DESC depth{};
    dx10StateUtils::ResetDescription(depth);
    state.UpdateDesc(depth);
    const auto harmlessStencil = [](const D3D11_DEPTH_STENCILOP_DESC& face)
    {
        return face.StencilFunc == D3D_COMPARISON_ALWAYS && face.StencilFailOp == D3D_STENCIL_OP_KEEP &&
            face.StencilPassOp == D3D_STENCIL_OP_KEEP && face.StencilDepthFailOp == D3D_STENCIL_OP_KEEP;
    };
    if ((depth.DepthEnable && (depth.DepthFunc != D3D_COMPARISON_ALWAYS || depth.DepthWriteMask != D3D_DEPTH_WRITE_MASK_ZERO)) ||
        (depth.StencilEnable && (!harmlessStencil(depth.FrontFace) || !harmlessStencil(depth.BackFace))))
        return false;
    D3D_BLEND_DESC blend{};
    dx10StateUtils::ResetDescription(blend);
    state.UpdateDesc(blend);
    const auto& rt = blend.RenderTarget[0];
    if (blend.AlphaToCoverageEnable || rt.BlendOp != D3D_BLEND_OP_ADD || rt.BlendOpAlpha != D3D_BLEND_OP_ADD)
        return false;
    const auto convertAlpha = [](D3D_BLEND value)
    {
        switch (value)
        {
        case D3D_BLEND_SRC_COLOR: return D3D12_BLEND_SRC_ALPHA;
        case D3D_BLEND_INV_SRC_COLOR: return D3D12_BLEND_INV_SRC_ALPHA;
        case D3D_BLEND_DEST_COLOR: return D3D12_BLEND_DEST_ALPHA;
        case D3D_BLEND_INV_DEST_COLOR: return D3D12_BLEND_INV_DEST_ALPHA;
        default: return static_cast<D3D12_BLEND>(value);
        }
    };
    pass.blend = !!rt.BlendEnable;
    pass.src = static_cast<D3D12_BLEND>(rt.SrcBlend);
    pass.dst = static_cast<D3D12_BLEND>(rt.DestBlend);
    pass.srcAlpha = convertAlpha(rt.SrcBlendAlpha);
    pass.dstAlpha = convertAlpha(rt.DestBlendAlpha);
    pass.colorMask = rt.RenderTargetWriteMask;
    D3D_SAMPLER_DESC samplers[D3D_COMMONSHADER_SAMPLER_SLOT_COUNT]{};
    bool used[D3D_COMMONSHADER_SAMPLER_SLOT_COUNT]{};
    for (auto& s : samplers)
        dx10StateUtils::ResetDescription(s);
    state.UpdateDesc(samplers, used, CTexture::rstPixel);
    const auto& s = samplers[0];
    if (!pass.texture || !used[0] || s.AddressU != s.AddressV ||
        (s.AddressU != D3D_TEXTURE_ADDRESS_CLAMP && s.AddressU != D3D_TEXTURE_ADDRESS_WRAP) ||
        (s.Filter != D3D11_FILTER_MIN_MAG_MIP_POINT && s.Filter != D3D11_FILTER_MIN_MAG_MIP_LINEAR &&
            s.Filter != D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT && s.Filter != D3D11_FILTER_ANISOTROPIC))
        return false;
    pass.clamp = s.AddressU == D3D_TEXTURE_ADDRESS_CLAMP;
    pass.filter = static_cast<uint8_t>(s.Filter);
    result = pass;
    return true;
}
#endif
