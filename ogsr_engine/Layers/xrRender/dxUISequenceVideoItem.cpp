#include "stdafx.h"
#include "dxUISequenceVideoItem.h"
#ifdef OGSR_ENABLE_EXPERIMENTAL_DX12_GAME_BRIDGE
#include "../../xr_3da/GameDx12Ui.h"
#endif

dxUISequenceVideoItem::dxUISequenceVideoItem() { m_texture = nullptr; }

void dxUISequenceVideoItem::Copy(IUISequenceVideoItem& _in) { *this = *smart_cast<dxUISequenceVideoItem*>(&_in); }

void dxUISequenceVideoItem::CaptureTexture()
{
#ifdef OGSR_ENABLE_EXPERIMENTAL_DX12_GAME_BRIDGE
    CTexture* movie = nullptr;
    if (gameui12::CapturedMovieTexture(movie))
    {
        m_texture._set(movie && movie->pTheora ? movie : nullptr);
        return;
    }
#endif
    m_texture._set(RCache.get_ActiveTexture(0));
}
