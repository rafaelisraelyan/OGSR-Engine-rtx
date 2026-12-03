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
#include <tuple>

namespace
{
gameui12::PassStatus ReportNativeUiPass(const char* producer, const char* vs, const char* ps,
    gameui12::Domain domain, gameui12::PassStatus status)
{
    if (status == gameui12::PassStatus::Ready || Device.dwFrame % 120 != 0)
        return status;
    using Rejection = std::tuple<std::string, std::string, std::string, gameui12::Domain, gameui12::PassStatus>;
    static thread_local std::vector<Rejection> reports;
    static thread_local u32 frame = 0;
    if (frame != Device.dwFrame)
    {
        reports.clear();
        frame = Device.dwFrame;
    }
    const Rejection report{producer, vs, ps, domain, status};
    if (std::ranges::find(reports, report) == reports.end())
    {
        reports.push_back(report);
        constexpr const char* names[]{"ready", "shader", "binding", "depth_stencil", "raster", "blend", "sampler"};
        Msg("ph_dx12_ui_pass: frame=%u domain=%s producer=%s vs='%s' ps='%s' reason=%s",
            Device.dwFrame, domain == gameui12::Domain::Screen ? "screen" : "item",
            producer, vs, ps, names[static_cast<unsigned>(status)]);
    }
    return status;
}

gameui12::PassStatus ReadNativeUiPass(const Shader* shader, gameui12::Pass& result, gameui12::Domain domain,
    const char* producer);
}
std::shared_ptr<const xrvideo::CpuFrame> gameui12::ReadMovieFrame(CTexture& movie)
{
    return movie.NativeVideoFrame();
}

gameui12::PassStatus gameui12::ReadPass(IUIShader& shader, Pass& result, Domain domain)
{
    auto* native = smart_cast<dxUIShader*>(&shader);
    return native ? ReadNativeUiPass(native->NativeShader(), result, domain, "primitive") :
        ReportNativeUiPass("primitive", "", "", domain, PassStatus::Shader);
}

gameui12::PassStatus gameui12::ReadPass(const Shader* shader, Pass& result, Domain domain)
{
    return ReadNativeUiPass(shader, result, domain, "font");
}

namespace
{
gameui12::PassStatus ReadNativeUiPass(const Shader* shader, gameui12::Pass& result, gameui12::Domain domain,
    const char* producer)
{
    using namespace gameui12;
    if (!shader || !shader->E[0] || shader->E[0]->passes.empty())
        return ReportNativeUiPass(producer, "", "", domain, PassStatus::Shader);
    const auto& p = shader->E[0]->passes[0];
    if (!p || !p->vs || !p->ps)
        return ReportNativeUiPass(producer, "", "", domain, PassStatus::Shader);
    const auto* vsName = p->vs->cName.c_str();
    const auto* psName = p->ps->cName.c_str();
    const std::string_view vs = vsName;
    const std::string_view ps = psName;
    const auto report = [&](PassStatus status) { return ReportNativeUiPass(producer, vsName, psName, domain, status); };
    const auto active = [](const auto& shader) { return shader && xr_strcmp(shader->cName.c_str(), "null") != 0; };
    if (active(p->gs) || active(p->hs) || active(p->ds))
        return report(PassStatus::Shader);
    gamepass12::State state;
    const char* texture = nullptr;
    CTexture* textureOwner = nullptr;
    const bool bindingsReady = IsVertexColorPass(vs, ps, domain)
        ? gamepass12::ReadUntextured(*p, state)
        : gamepass12::Read(*p, ps == "stub_default_ma" ? "smp_rtlinear" : "smp_base",
            ::Render->ui_is_rendering, state, texture, &textureOwner);
    if (!bindingsReady)
        return report(PassStatus::Binding);
    const auto status = ConvertScreenPass(vs, ps, state, texture, result, domain);
    if (status == PassStatus::Ready && result.pixel == Pixel::Movie)
        result.movieTexture = textureOwner;
    return report(status);
}
}
#endif
