#pragma once

#include <cstddef>
#include <cstdint>

namespace gameaux12
{
struct IndexWindow
{
    uint32_t firstIndex;
    uint32_t indexCount;
    uint32_t vertexCount;

    bool operator==(const IndexWindow&) const = default;
};

inline bool IndexWindowFits(const IndexWindow& window, size_t indexCapacity, size_t vertexCapacity) noexcept
{
    return window.firstIndex <= indexCapacity && window.indexCount <= indexCapacity - window.firstIndex &&
        window.vertexCount <= vertexCapacity && window.indexCount % 3 == 0 &&
        (window.indexCount == 0 || window.vertexCount != 0);
}
}
