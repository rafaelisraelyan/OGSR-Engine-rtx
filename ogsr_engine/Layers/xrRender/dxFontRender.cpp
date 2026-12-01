#include "stdafx.h"
#include "dxFontRender.h"

#include "../../xr_3da/GameFont.h"

dxFontRender::dxFontRender() {}

dxFontRender::~dxFontRender()
{
    pShader.destroy();
    pGeom.destroy();
}

void dxFontRender::Initialize(LPCSTR cShader, LPCSTR cTexture)
{
    pShader.create(cShader, cTexture);
    pGeom.create(FVF::F_TL, RImplementation.Vertex.Buffer(), RImplementation.QuadIB);
}

extern ENGINE_API BOOL g_bRendering;
extern ENGINE_API Fvector2 g_current_font_scale;

void dxFontRender::OnRender(CGameFont& owner)
{
    VERIFY(g_bRendering);
    if (owner.strings.empty())
        return;

    if (pShader)
        RCache.set_Shader(pShader);
    if (!(owner.uFlags & CGameFont::fsValid))
    {
        CTexture* texture = RCache.get_ActiveTexture(0);
        owner.SetGlyphAtlasSize(static_cast<int>(texture->get_Width()), static_cast<int>(texture->get_Height()));
    }

    owner.VisitGlyphFragments(ps_r2_ls_flags_ext.test(R2FLAGEXT_FONT_SHADOWS), this,
        [](void* context, CGameFont& font, const CGameFont::GlyphFragment& fragment)
        {
            auto& geometry = static_cast<dxFontRender*>(context)->pGeom;
            u32 offset;
            auto* vertices = static_cast<FVF::TL*>(RImplementation.Vertex.Lock(fragment.maxGlyphs * 4, geometry.stride(), offset));
            auto* next = vertices;
            font.EmitGlyphQuads(fragment, g_current_font_scale, &next,
                [](void* target, const CGameFont::GlyphQuad& quad)
                {
                    auto& write = *static_cast<FVF::TL**>(target);
                    for (const auto& vertex : quad)
                    {
                        write->set(vertex.x, vertex.y, vertex.color, vertex.u, vertex.v);
                        ++write;
                    }
                });

            const auto count = static_cast<u32>(next - vertices);
            RImplementation.Vertex.Unlock(count, geometry.stride());
            if (count)
            {
                RCache.set_Geometry(geometry);
                RCache.Render(D3DPT_TRIANGLELIST, offset, 0, count, 0, count / 2);
            }
        });
}
