#include "stdafx.h"
#include "xrtheora_stream.h"

#include <algorithm>
#include <iterator>

CTheoraStream::CTheoraStream()
{
    // clear self
    source = 0;
    d_frame = -1;
    tm_total = 0;
    // start up Ogg stream synchronization layer
    ogg_sync_init(&o_sync_state);
    // init supporting Theora structures needed in header parsing
    theora_comment_init(&t_comment);
    theora_info_init(&t_info);
    // clear struct
    Memory.mem_fill(&o_stream_state, 0, sizeof(o_stream_state));
    Memory.mem_fill(&o_page, 0, sizeof(o_page));
    Memory.mem_fill(&t_state, 0, sizeof(t_state));
    Memory.mem_fill(&t_yuv_buffer, 0, sizeof(t_yuv_buffer));
}

CTheoraStream::~CTheoraStream()
{
    ogg_sync_clear(&o_sync_state);
    ogg_stream_clear(&o_stream_state);
    theora_clear(&t_state);
    theora_comment_clear(&t_comment);
    theora_info_clear(&t_info);
    if (source)
        FS.r_close(source);
}

void CTheoraStream::Reset()
{
    source->seek(0);
    ogg_stream_reset(&o_stream_state);
    ogg_sync_reset(&o_sync_state);
    t_state.granulepos = -1;
    d_frame = -1;
    t_yuv_buffer = {};
    m_decodeFailed = false;
}

int CTheoraStream::ReadData()
{
    char* buffer = ogg_sync_buffer(&o_sync_state, 4096);
    if (!buffer)
        return 0;
    long bytes = 4096 > (size_t)source->elapsed() ? source->elapsed() : 4096;
    source->r(buffer, bytes);
    ogg_sync_wrote(&o_sync_state, bytes);
    return bytes;
}

bool CTheoraStream::ReadPage()
{
    for (;;)
    {
        const int result = ogg_sync_pageout(&o_sync_state, &o_page);
        if (result > 0)
            return true;
        if (result == 0 && !ReadData())
            return false;
    }
}

int CTheoraStream::ReadPacket(ogg_packet& packet)
{
    for (;;)
    {
        const int result = ogg_stream_packetout(&o_stream_state, &packet);
        if (result != 0)
            return result;
        if (!ReadPage())
            return 0;
        if (ogg_page_serialno(&o_page) == o_stream_state.serialno && ogg_stream_pagein(&o_stream_state, &o_page) < 0)
            return -1;
    }
}

BOOL CTheoraStream::ParseHeaders()
{
    ogg_packet packet{};
    bool found = false;
    while (ReadPage() && ogg_page_bos(&o_page))
    {
        ogg_stream_state candidate{};
        if (ogg_stream_init(&candidate, ogg_page_serialno(&o_page)) != 0)
            return FALSE;
        if (ogg_stream_pagein(&candidate, &o_page) == 0 && ogg_stream_packetout(&candidate, &packet) > 0 &&
            theora_decode_header(&t_info, &t_comment, &packet) == 0)
        {
            o_stream_state = candidate;
            found = true;
            break;
        }
        ogg_stream_clear(&candidate);
    }
    if (!found)
        return FALSE;
    for (int header = 1; header < 3; ++header)
        if (ReadPacket(packet) <= 0 || theora_decode_header(&t_info, &t_comment, &packet) != 0)
            return FALSE;

    if (!t_info.fps_numerator || !t_info.fps_denominator ||
        !t_info.frame_width || !t_info.frame_height ||
        t_info.offset_x > t_info.width || t_info.frame_width > t_info.width - t_info.offset_x ||
        t_info.offset_y > t_info.height || t_info.frame_height > t_info.height - t_info.offset_y ||
        t_info.width > 16384 || t_info.height > 16384 ||
        theora_decode_init(&t_state, &t_info))
        return FALSE;

    // Ключевые кадры кодека не обязаны идти через равные интервалы.
    uint64_t frameCount = 0;
    int result;
    while ((result = ReadPacket(packet)) > 0)
    {
        if (frameCount == UINT32_MAX || theora_packet_isheader(&packet))
            return FALSE;
        if (theora_packet_iskeyframe(&packet) > 0)
            m_keyframes.push_back(u32(frameCount));
        ++frameCount;
    }
    const auto milliseconds = uint64_t(1000) * t_info.fps_denominator;
    if (result < 0 || m_keyframes.empty() || m_keyframes.front() != 0 ||
        frameCount > (uint64_t(INT32_MAX - 1) * t_info.fps_numerator) / milliseconds)
        return FALSE;
    tm_total = u32((frameCount * milliseconds + t_info.fps_numerator - 1) / t_info.fps_numerator);

    Reset();
    return TRUE;
}

BOOL CTheoraStream::Decode(u32 tm_play)
{
    if (tm_play >= tm_total)
        return FALSE;
    const auto target = u32(uint64_t(tm_play) * t_info.fps_numerator / (uint64_t(1000) * t_info.fps_denominator));
    if (d_frame > target)
        Reset();
    if (m_decodeFailed || d_frame == target)
        return FALSE;

    const auto keyframe = *std::prev(std::upper_bound(m_keyframes.begin(), m_keyframes.end(), target));
    ogg_packet packet{};
    while (d_frame < target && ReadPacket(packet) > 0)
    {
        if (theora_packet_isheader(&packet))
            continue;
        if (++d_frame >= keyframe && theora_decode_packetin(&t_state, &packet) < 0)
            break;
        if (d_frame == target && theora_decode_YUVout(&t_state, &t_yuv_buffer) == 0)
            return TRUE;
    }
    m_decodeFailed = true;
    t_yuv_buffer = {};
    return FALSE;
}

BOOL CTheoraStream::Load(const char* fname)
{
    VERIFY(0 == source);
    // open source
    source = FS.rs_open(0, fname);
    return source && ParseHeaders();
}
