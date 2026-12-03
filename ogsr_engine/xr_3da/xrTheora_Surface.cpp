#include "stdafx.h"
#include "xrtheora_surface.h"
#include "xrtheora_stream.h"
#include "xrTheoraPackedFrame.h"

CTheoraSurface::CTheoraSurface()
{
    ready = FALSE;
    // streams
    m_rgb = 0;
    m_alpha = 0;
    // timing
    tm_play = 0;
    tm_total = 0;
    // controls
    playing = FALSE;
    looped = FALSE;
}

CTheoraSurface::~CTheoraSurface()
{
    xr_delete(m_rgb);
    xr_delete(m_alpha);
}

void CTheoraSurface::Reset()
{
    if (m_rgb)
        m_rgb->Reset();
    if (m_alpha)
        m_alpha->Reset();
    tm_play = 0;
    ++m_playbackRevision;
    m_frameRevision = 0;
}

BOOL CTheoraSurface::Valid() { return ready; }

void CTheoraSurface::Play(BOOL _looped, u32 _time)
{
    Reset();
    playing = TRUE;
    looped = _looped;
    tm_start = _time;
    m_rebaseClock = false;
    m_paused = false;
}

void CTheoraSurface::PlayOnFirstUpdate(BOOL loop)
{
    Play(loop, 0);
    m_rebaseClock = true;
}

void CTheoraSurface::Pause(BOOL pause)
{
    if (pause && playing)
    {
        playing = FALSE;
        m_paused = true;
    }
    else if (!pause && m_paused)
    {
        playing = TRUE;
        m_paused = false;
        m_rebaseClock = true;
    }
}

BOOL CTheoraSurface::Update(u32 _time)
{
    if (!ready || !playing)
        return FALSE;

    if (m_rebaseClock)
    {
        tm_start = _time - tm_play;
        m_rebaseClock = false;
    }
    const auto elapsed = int32_t(_time - tm_start);
    u32 next = elapsed > 0 ? u32(elapsed) : 0;
    if (next >= tm_total)
    {
        if (!looped)
        {
            Stop();
            return FALSE;
        }
        next %= tm_total;
        tm_start = _time - next;
        Reset();
    }
    else if (next < tm_play)
        Reset();

    tm_play = next;
    BOOL redraw = m_rgb->Decode(tm_play);
    if (m_alpha)
        redraw |= m_alpha->Decode(tm_play);
    if (!m_rgb->CurrentFrame().y || (m_alpha && !m_alpha->CurrentFrame().y))
    {
        if (m_frameRevision)
            ++m_playbackRevision;
        m_frameRevision = 0;
        return FALSE;
    }
    if (redraw)
        ++m_frameRevision;
    return redraw;
}

BOOL CTheoraSurface::Load(const char* fname)
{
    VERIFY(FALSE == ready);
    m_rgb = xr_new<CTheoraStream>();
    BOOL res = m_rgb->Load(fname);
    if (res)
    {
        string_path alpha, ext{};
        strcpy_s(alpha, fname);
        pstr pext = strext(alpha);
        if (pext)
        {
            strcpy_s(ext, pext);
            *pext = 0;
        }
        strconcat(sizeof(alpha), alpha, alpha, "#alpha", ext);
        if (FS.exist(alpha))
        {
            m_alpha = xr_new<CTheoraStream>();
            if (!m_alpha->Load(alpha))
                res = FALSE;
        }
    }
    if (res)
    {
        const auto& rgb = m_rgb->t_info;
        res = rgb.pixelformat == OC_PF_420 && (!m_alpha ||
            (m_rgb->tm_total == m_alpha->tm_total && rgb.frame_width == m_alpha->t_info.frame_width &&
                rgb.frame_height == m_alpha->t_info.frame_height));
    }
    if (res)
    {
        tm_total = m_rgb->tm_total;
        // reset playback
        Reset();
        // open SDL video
        ready = TRUE;
    }
    else
    {
        xr_delete(m_rgb);
        xr_delete(m_alpha);
    }
    if (res)
    {
        R_ASSERT(Device.m_pRender);
    }
    return res;
}

u32 CTheoraSurface::Width(bool bRealSize) const
{
    //	return				m_rgb->t_info.frame_width;

    if (bRealSize)
        return m_rgb->t_info.frame_width;
    else
        return btwPow2_Ceil((u32)m_rgb->t_info.frame_width);
}

u32 CTheoraSurface::Height(bool bRealSize) const
{
    //	return				m_rgb->t_info.frame_height;

    if (bRealSize)
        return m_rgb->t_info.frame_height;
    else
        return btwPow2_Ceil((u32)m_rgb->t_info.frame_height);
    ;
}

bool CTheoraSurface::CopyFrame(std::span<uint8_t> dst, size_t pitch) const noexcept
{
    if (!ready || !m_frameRevision)
        return false;
    const auto& rgb = m_rgb->t_info;
    const auto& planes = m_rgb->CurrentFrame();
    const auto x = rgb.offset_x, y = rgb.offset_y;
    const auto Y = xrvideo::Plane{planes.y, planes.y_width, planes.y_height, planes.y_stride}.Crop(x, y);
    const auto U = xrvideo::Plane{planes.u, planes.uv_width, planes.uv_height, planes.uv_stride}.Crop(x / 2, y / 2);
    const auto V = xrvideo::Plane{planes.v, planes.uv_width, planes.uv_height, planes.uv_stride}.Crop(x / 2, y / 2);
    xrvideo::Plane A;
    if (m_alpha)
    {
        const auto& alpha = m_alpha->CurrentFrame();
        const auto& info = m_alpha->t_info;
        A = xrvideo::Plane{alpha.y, alpha.y_width, alpha.y_height, alpha.y_stride}.Crop(info.offset_x, info.offset_y);
    }
    return xrvideo::Pack420(dst, pitch, rgb.frame_width, rgb.frame_height, Y, U, V,
        m_alpha ? &A : nullptr, x % 2, y % 2);
}

u32 CTheoraSurface::FrameTime() const noexcept
{
    if (!m_frameRevision)
        return 0;
    const auto& info = m_rgb->t_info;
    return u32(uint64_t(m_rgb->d_frame) * 1000 * info.fps_denominator / info.fps_numerator);
}
