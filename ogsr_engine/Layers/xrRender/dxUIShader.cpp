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
std::shared_ptr<const xrvideo::CpuFrame> gameui12::ReadMovieFrame(CTexture& movie)
{
    return movie.NativeVideoFrame();
}

gameui12::PassStatus gameui12::ReadPass(IUIShader& shader, Pass& result, Domain domain)
{
    auto* native = smart_cast<dxUIShader*>(&shader);
    return native ? ReadPass(native->NativeShader(), result, domain) : PassStatus::Shader;
}

gameui12::PassStatus gameui12::ReadPass(const Shader* shader, Pass& result, Domain domain)
{
    if (!shader || !shader->E[0] || shader->E[0]->passes.empty())
        return PassStatus::Shader;
    const auto& p = shader->E[0]->passes[0];
    if (!p || !p->vs || !p->ps)
        return PassStatus::Shader;
    const std::string_view vs = p->vs->cName.c_str();
    const std::string_view ps = p->ps->cName.c_str();
    const auto active = [](const auto& shader) { return shader && xr_strcmp(shader->cName.c_str(), "null") != 0; };
    if (active(p->gs) || active(p->hs) || active(p->ds))
        return PassStatus::Shader;
    gamepass12::State state;
    const char* texture = nullptr;
    CTexture* textureOwner = nullptr;
    if (!gamepass12::Read(*p, ps == "stub_default_ma" ? "smp_rtlinear" : "smp_base",
        ::Render->ui_is_rendering, state, texture, &textureOwner))
        return PassStatus::Binding;
    const auto status = ConvertScreenPass(vs, ps, state, texture, result, domain);
    if (status == PassStatus::Ready && result.pixel == Pixel::Movie)
        result.movieTexture = textureOwner;
    return status;
}
#endif
