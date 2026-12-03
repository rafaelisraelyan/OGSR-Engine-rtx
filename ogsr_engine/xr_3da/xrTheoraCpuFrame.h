#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace xrvideo
{
struct Stamp
{
    uint64_t provider = 0;
    uint64_t playback = 0;
    uint64_t frame = 0;
    bool operator==(const Stamp&) const = default;
};

// Публикуется как shared_ptr<const CpuFrame>; bytes принадлежат снимку.
// Видимый прямоугольник может быть меньше legacy power-of-two текстуры.
struct CpuFrame
{
    Stamp stamp;
    uint32_t ptsMilliseconds = 0;
    uint32_t width = 0, height = 0;
    uint32_t visibleWidth = 0, visibleHeight = 0;
    size_t rowPitch = 0;
    std::vector<uint8_t> bytes; // RGBA8: V, U, Y, alpha.
};
}
