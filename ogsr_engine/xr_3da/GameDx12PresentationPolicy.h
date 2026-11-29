#pragma once

#include <charconv>
#include <cstdint>
#include <string_view>

namespace game_present12
{
inline uint32_t FpsLimit(const char* text, uint32_t fallback) noexcept
{
    if (!text || !*text)
        return fallback;
    const std::string_view value(text);
    uint32_t limit = 0;
    const auto end = value.data() + value.size();
    const auto parsed = std::from_chars(value.data(), end, limit);
    return parsed.ec == std::errc{} && parsed.ptr == end && limit <= 1'000'000u ? limit : fallback;
}

struct Pacing
{
    uint32_t syncInterval;
    uint32_t fpsLimit;
    bool tearing;
};

constexpr Pacing EffectivePacing(bool vsync, bool uncapped, uint32_t fpsLimit, bool tearingSupported,
    bool tearingAllowed, bool fullscreenKnown, bool fullscreen) noexcept
{
    const bool sync = vsync && !uncapped;
    return {sync ? 1u : 0u, uncapped ? 0u : fpsLimit,
        !sync && tearingSupported && tearingAllowed && fullscreenKnown && !fullscreen};
}
}
