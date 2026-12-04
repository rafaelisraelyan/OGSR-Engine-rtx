#include "GameDx12Ui.h"

#include <cstdio>

int CheckForwardTargetPreservation()
{
    gamepass12::State state{};
    auto& color = state.blend.RenderTarget[0];
    color.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    color.BlendEnable = TRUE;
    color.SrcBlend = color.SrcBlendAlpha = D3D11_BLEND_ZERO;
    color.DestBlend = color.DestBlendAlpha = D3D11_BLEND_ONE;
    color.BlendOp = color.BlendOpAlpha = D3D11_BLEND_OP_ADD;
    if (!gamepass12::PreservesForwardTargets(state))
        return 41;
    auto mutation = state;
    mutation.blend.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
    if (gamepass12::PreservesForwardTargets(mutation))
        return 42;
    mutation = state;
    mutation.depth.DepthEnable = TRUE;
    mutation.depth.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
    if (gamepass12::PreservesForwardTargets(mutation))
        return 43;
    mutation = state;
    mutation.depth.StencilEnable = TRUE;
    mutation.depth.StencilWriteMask = 0xff;
    if (gamepass12::PreservesForwardTargets(mutation))
        return 44;
    // ResetDescription в R4 оставляет ненулевую маску с KEEP на обоих faces.
    mutation.depth.FrontFace = {D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_KEEP,
        D3D11_STENCIL_OP_KEEP, D3D11_COMPARISON_ALWAYS};
    mutation.depth.BackFace = mutation.depth.FrontFace;
    if (!gamepass12::PreservesForwardTargets(mutation))
        return 45;
    mutation.depth.BackFace.StencilDepthFailOp = D3D11_STENCIL_OP_REPLACE;
    if (gamepass12::PreservesForwardTargets(mutation))
        return 46;
    return 0;
}

int main()
{
    if (const int failure = CheckForwardTargetPreservation())
        return failure;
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

    // hud_scope.s: один TL pass, srcalpha/invsrcalpha, глубина отключена.
    state.depth.DepthEnable = FALSE;
    state.depth.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    state.alphaReference = 0;
    state.sampler.AddressU = D3D11_TEXTURE_ADDRESS_WRAP;
    if (ConvertScreenPass("hud_scope", "hud_scope", state, "wpn\\wpn_crosshair", result) != PassStatus::Ready ||
        result.pixel != Pixel::Scope || result.depthTest || result.depthWrite ||
        result.src != D3D12_BLEND_SRC_ALPHA || result.dst != D3D12_BLEND_INV_SRC_ALPHA ||
        ConvertScreenPass("hud_scope", "stub_default", state, "wpn\\wpn_crosshair", result) != PassStatus::Shader ||
        ConvertScreenPass("hud_scope", "hud_scope", state, "wpn\\wpn_crosshair", result, Domain::World) != PassStatus::Shader ||
        ConvertScreenPass("3dss_reticle", "3dss_reticle", state, "wpn\\wpn_crosshair", result) != PassStatus::Shader)
        return 8;
    constexpr float cameraHeightOverWidth = .5f; // Ширина render target не участвует в ogse_c_screen.y.
    Vertex a{-2.f, 10.f, 0.f, 0x14642ECB, 0.f, .25f};
    Vertex b{18.f, 10.f, 0.f, 0x14642ECB, 1.f, .25f};
    std::array strip{a, b};
    if (TransformScopeUv(strip, 0.f) || TransformScopeUv(strip, std::numeric_limits<float>::infinity()) ||
        strip[0].u != a.u || strip[1].u != b.u || !TransformScopeUv(strip, cameraHeightOverWidth))
        return 9;
    // По hud_scope.ps при aspect=.5: коэффициент 1.25, смещение -.125.
    // Середина и четверти проверяют перенос линейного преобразования до интерполяции.
    if (strip[0].u != -.125f || strip[1].u != 1.125f ||
        std::lerp(strip[0].u, strip[1].u, .5f) != .5f ||
        std::lerp(strip[0].u, strip[1].u, .25f) != .1875f ||
        strip[0].x != a.x || strip[1].y != b.y || strip[0].v != a.v || strip[0].argb != a.argb)
        return 10;
    // В штатном scopes.xml CUIStaticItem отдаёт TL координату -0.5
    // для начала экрана. Shader stock hud\default прибавляет 0.5.
    state.sampler.AddressU = state.sampler.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
    if (ConvertScreenPass("stub_notransform_t", "stub_default", state, "wpn\\wpn_crosshair", result) != PassStatus::Ready ||
        result.pixel != Pixel::Modulate || result.depthTest || result.depthWrite ||
        result.src != D3D12_BLEND_SRC_ALPHA || result.dst != D3D12_BLEND_INV_SRC_ALPHA || result.alphaRef != 0 ||
        result.sampler.Static().AddressU != D3D12_TEXTURE_ADDRESS_MODE_CLAMP ||
        result.sampler.Static().AddressV != D3D12_TEXTURE_ADDRESS_MODE_CLAMP)
        return 12;
    constexpr float ratio = 1.5f;
    for (const Pixel pixel : {Pixel::Modulate, Pixel::Font, Pixel::InvertedAlpha, Pixel::Multiply2,
            Pixel::Multiply4, Pixel::MaskAlpha, Pixel::Movie, Pixel::VertexColor})
    {
        if (ScaleScreenCoordinate(-.5f, ratio, pixel) != -.5f ||
            ScaleScreenCoordinate(1279.5f, ratio, pixel) != 1919.5f ||
            ScaleScreenCoordinate(71.25f, 1.f, pixel) != 71.25f ||
            ScaleScreenCoordinate(719.5f, .75f, pixel) != 539.5f)
            return 13;
    }
    if (ScaleScreenCoordinate(-.5f, ratio, Pixel::Scope) != -.75f ||
        ScaleScreenCoordinate(1279.5f, ratio, Pixel::Scope) != 1919.25f)
        return 14;
    // hud_crosshair.s: Color.bgra в VS, simple_color PS читает только цвет.
    state.sampler = {};
    if (ConvertScreenPass("hud_crosshair", "simple_color", state, nullptr, result) != PassStatus::Ready ||
        result.pixel != Pixel::VertexColor || result.texture || result.depthTest || result.depthWrite ||
        result.src != D3D12_BLEND_SRC_ALPHA || result.dst != D3D12_BLEND_INV_SRC_ALPHA ||
        ConvertScreenPass("hud_crosshair", "simple_color", state, "ui\\unexpected", result) != PassStatus::Binding ||
        ConvertScreenPass("hud_crosshair", "simple_color", state, nullptr, result, Domain::World) != PassStatus::Shader ||
        ConvertScreenPass("stub_notransform_t", "stub_default", state, nullptr, result) != PassStatus::Binding)
        return 15;
    std::puts("PASS stock scope TL viewport mapping with explicit hud_scope control");
    std::printf("PASS production TL/LIT conversion and HUD scope UV: %.4f, %.4f, %.4f\n",
        strip[0].u, std::lerp(strip[0].u, strip[1].u, .25f), strip[1].u);
}
