#pragma once

namespace gameui12
{
// Обычные TL vertex shaders R4 прибавляют половину пикселя исходного
// viewport. hud_scope.vs использует координаты без этого смещения.
inline float ScaleScreenCoordinate(float position, float ratio, Pixel pixel) noexcept
{
    const float offset = pixel == Pixel::Scope ? 0.f : 0.5f;
    return (position + offset) * ratio - offset;
}

// hud_scope.ps. Преобразование аффинно, поэтому его можно выполнить до интерполяции TL.
inline bool TransformScopeUv(std::span<Vertex> vertices, float deviceAspect) noexcept
{
    constexpr float textureAspect = 1280.f / 800.f;
    const float denominator = deviceAspect * textureAspect;
    if (!std::isfinite(denominator) || denominator <= 0.f)
        return false;
    const float scale = 1.f / denominator;
    if (!std::isfinite(scale))
        return false;
    for (auto& vertex : vertices)
        vertex.u = vertex.u * scale + 0.5f * (1.f - scale);
    return true;
}

inline bool IsVertexColorPass(std::string_view vs, std::string_view ps, Domain domain) noexcept
{
    return domain == Domain::Screen && vs == "hud_crosshair" && ps == "simple_color";
}

inline PassStatus ConvertScreenPass(std::string_view vs, std::string_view ps, const gamepass12::State& state,
    const char* texture, Pass& result, Domain domain) noexcept
{
    Pass pass;
    if (domain == Domain::World)
    {
        if (vs != "stub_default" || ps != "stub_default")
            return PassStatus::Shader;
    }
    else if (IsVertexColorPass(vs, ps, domain))
        pass.pixel = Pixel::VertexColor;
    else if (vs == "stub_notransform_t" && ps == "hud_font")
        pass.pixel = Pixel::Font;
    else if (vs == "stub_notransform_t" && ps == "font2")
        pass.pixel = Pixel::InvertedAlpha;
    else if (vs == "stub_notransform_t" && ps == "stub_default_ma")
        pass.pixel = Pixel::MaskAlpha;
    else if (vs == "stub_notransform_t" && ps == "yuv2rgb")
        pass.pixel = Pixel::Movie;
    else if (vs == "hud_scope" && ps == "hud_scope")
        pass.pixel = Pixel::Scope;
    else if (ps == "stub_default" && vs == "stub_notransform_t_m2")
        pass.pixel = Pixel::Multiply2;
    else if (ps == "stub_default" && vs == "stub_notransform_t_m4")
        pass.pixel = Pixel::Multiply4;
    else if (ps != "stub_default" || vs != "stub_notransform_t")
        return PassStatus::Shader;
    const bool textured = pass.pixel != Pixel::VertexColor;
    if (textured ? (!texture || !*texture) : texture != nullptr)
        return PassStatus::Binding;
    pass.texture = texture;

    const auto& depth = state.depth;
    const auto harmlessStencil = [](const D3D11_DEPTH_STENCILOP_DESC& face)
    {
        return face.StencilFunc == D3D11_COMPARISON_ALWAYS && face.StencilFailOp == D3D11_STENCIL_OP_KEEP &&
            face.StencilPassOp == D3D11_STENCIL_OP_KEEP && face.StencilDepthFailOp == D3D11_STENCIL_OP_KEEP;
    };
    if ((domain == Domain::Screen && depth.DepthEnable &&
        (depth.DepthFunc != D3D11_COMPARISON_ALWAYS || depth.DepthWriteMask != D3D11_DEPTH_WRITE_MASK_ZERO)) ||
        (depth.StencilEnable && (!harmlessStencil(depth.FrontFace) || !harmlessStencil(depth.BackFace))))
        return PassStatus::DepthStencil;
    if (domain == Domain::World && depth.DepthEnable)
    {
        if (depth.DepthFunc < D3D11_COMPARISON_NEVER || depth.DepthFunc > D3D11_COMPARISON_ALWAYS ||
            (depth.DepthWriteMask != D3D11_DEPTH_WRITE_MASK_ZERO && depth.DepthWriteMask != D3D11_DEPTH_WRITE_MASK_ALL))
            return PassStatus::DepthStencil;
        pass.depthTest = true;
        pass.depthWrite = depth.DepthWriteMask == D3D11_DEPTH_WRITE_MASK_ALL;
        pass.depth = static_cast<D3D12_COMPARISON_FUNC>(depth.DepthFunc);
    }
    const auto& raster = state.raster;
    if (raster.FillMode != D3D11_FILL_SOLID || raster.DepthBias || raster.DepthBiasClamp ||
        raster.SlopeScaledDepthBias || raster.MultisampleEnable || raster.AntialiasedLineEnable ||
        raster.ScissorEnable || raster.CullMode < D3D11_CULL_NONE || raster.CullMode > D3D11_CULL_BACK)
        return PassStatus::Raster;
    if (raster.CullMode != D3D11_CULL_NONE)
        pass.cull = (raster.CullMode == D3D11_CULL_FRONT) != (raster.FrontCounterClockwise != FALSE)
            ? Cull::CW : Cull::CCW;

    if (state.alphaReference > UINT8_MAX)
        return PassStatus::Blend;
    // Эти pixel shaders не читают alpha_ref. Порог MaskAlpha находится в HLSL.
    pass.alphaRef = static_cast<uint8_t>(state.alphaReference);
    const auto& rt = state.blend.RenderTarget[0];
    if (state.blend.AlphaToCoverageEnable || rt.RenderTargetWriteMask > D3D11_COLOR_WRITE_ENABLE_ALL)
        return PassStatus::Blend;
    if (rt.BlendEnable)
    {
        const auto colorFactor = [](D3D11_BLEND b) { return b >= D3D11_BLEND_ZERO && b <= D3D11_BLEND_SRC_ALPHA_SAT; };
        const auto alphaFactor = [](D3D11_BLEND b)
        {
            return b == D3D11_BLEND_ZERO || b == D3D11_BLEND_ONE || b == D3D11_BLEND_SRC_ALPHA ||
                b == D3D11_BLEND_INV_SRC_ALPHA || b == D3D11_BLEND_DEST_ALPHA || b == D3D11_BLEND_INV_DEST_ALPHA;
        };
        if (rt.BlendOp != D3D11_BLEND_OP_ADD || rt.BlendOpAlpha != D3D11_BLEND_OP_ADD ||
            !colorFactor(rt.SrcBlend) || !colorFactor(rt.DestBlend) ||
            !alphaFactor(rt.SrcBlendAlpha) || !alphaFactor(rt.DestBlendAlpha))
            return PassStatus::Blend;
        pass.blend = true;
        pass.src = static_cast<D3D12_BLEND>(rt.SrcBlend);
        pass.dst = static_cast<D3D12_BLEND>(rt.DestBlend);
        pass.srcAlpha = static_cast<D3D12_BLEND>(rt.SrcBlendAlpha);
        pass.dstAlpha = static_cast<D3D12_BLEND>(rt.DestBlendAlpha);
    }
    pass.colorMask = rt.RenderTargetWriteMask;
    if (textured && !gamepass12::ConvertSampler(state.sampler, pass.sampler))
        return PassStatus::Sampler;
    result = pass;
    return PassStatus::Ready;
}
}
