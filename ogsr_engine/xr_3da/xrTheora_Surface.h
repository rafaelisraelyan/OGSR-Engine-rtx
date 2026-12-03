#pragma once

#include <span>

// refs
class CTheoraStream;

class ENGINE_API CTheoraSurface
{
    CTheoraStream* m_rgb;
    CTheoraStream* m_alpha;

    u32 tm_start{};
    u32 tm_play;
    u32 tm_total;
    BOOL ready;
    uint64_t m_playbackRevision = 0;
    uint64_t m_frameRevision = 0;
    bool m_rebaseClock = false;
    bool m_paused = false;

public:
    BOOL playing;
    BOOL looped;

protected:
    void Reset();

public:
    CTheoraSurface();
    virtual ~CTheoraSurface();

    BOOL Valid();
    BOOL Load(const char* fname);

    BOOL Update(u32 _time);
    bool CopyFrame(std::span<uint8_t> dst, size_t pitch) const noexcept;
    uint64_t PlaybackRevision() const noexcept { return m_playbackRevision; }
    uint64_t FrameRevision() const noexcept { return m_frameRevision; }
    u32 FrameTime() const noexcept;

    void Play(BOOL _looped, u32 _time);
    void PlayOnFirstUpdate(BOOL loop);
    void Pause(BOOL pause);
    void Stop()
    {
        playing = FALSE;
        m_paused = false;
        Reset();
    }
    BOOL IsPlaying() { return playing; }

    u32 Width(bool bRealSize) const;
    u32 Height(bool bRealSize) const;
};
