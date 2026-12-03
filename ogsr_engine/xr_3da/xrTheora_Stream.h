#pragma once

#include <theora/theora.h>
#include <vector>
#include "../xrCore/Stream_Reader.h"

class ENGINE_API CTheoraStream
{
    friend class CTheoraSurface;

    ogg_sync_state o_sync_state;
    ogg_page o_page;
    ogg_stream_state o_stream_state;
    theora_info t_info;
    theora_comment t_comment;
    theora_state t_state;

    CStreamReader* source;
    yuv_buffer t_yuv_buffer;

    ogg_int64_t d_frame;
    u32 tm_total;
    std::vector<u32> m_keyframes;
    bool m_decodeFailed = false;

protected:
    int ReadData();
    bool ReadPage();
    int ReadPacket(ogg_packet& packet);
    BOOL ParseHeaders();

public:
    CTheoraStream();
    virtual ~CTheoraStream();

    BOOL Load(const char* fname);

    void Reset();

    BOOL Decode(u32 tm_play);

    const yuv_buffer& CurrentFrame() const noexcept { return t_yuv_buffer; }
};
