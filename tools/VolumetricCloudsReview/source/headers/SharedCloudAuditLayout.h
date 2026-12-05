#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <stdexcept>

struct SharedCloudAuditLayout
{
    uint32_t pixels, capacity, apOffset;
    uint64_t imageBytes, auditBytes, frameBytes, readbackBytes;
};

inline SharedCloudAuditLayout MakeSharedCloudAuditLayout(uint32_t width, uint32_t height,
    uint32_t airSteps, uint32_t cloudSteps, uint32_t apRecords, uint32_t timestamps)
{
    constexpr uint64_t recordBytes = 64;
    constexpr uint64_t exactFloatInteger = 1ull << 24;
    const uint64_t count = uint64_t(width) * height;
    // Шесть воздушных интервалов. Облака добавляют не более трёх
    // наборов шагов и одной дополнительной границы.
    const uint64_t capacity = 6ull * airSteps + 3ull * cloudSteps + 1;
    if (!count || !airSteps || !cloudSteps || count > exactFloatInteger || capacity > exactFloatInteger)
        throw std::range_error("Shared cloud dimensions or audit capacity cannot be represented");
    const uint64_t imageRecords = count * 6;
    const uint64_t auditRecords = 1 + 2 * capacity;
    const uint64_t apOffset = imageRecords + auditRecords;
    const uint64_t frameRecords = apOffset + apRecords;
    const uint64_t frameBytes = frameRecords * recordBytes;
    const uint64_t readbackBytes = frameBytes + uint64_t(timestamps) * sizeof(uint64_t);
    if (frameRecords > (std::numeric_limits<uint32_t>::max)() ||
        readbackBytes > (std::numeric_limits<std::size_t>::max)())
        throw std::range_error("Shared cloud buffer offsets cannot be represented");
    return {uint32_t(count), uint32_t(capacity), uint32_t(apOffset),
        imageRecords * recordBytes, auditRecords * recordBytes, frameBytes, readbackBytes};
}

inline uint32_t ValidateSharedCloudAudit(float lane, float records, float overflow,
    uint32_t expectedLane, uint32_t capacity)
{
    if (overflow != 0.0f)
        throw std::runtime_error("Shared cloud audit overflow");
    if (lane != float(expectedLane) || !(records >= 0.0f && records <= float(capacity)) ||
        records != std::trunc(records))
        throw std::runtime_error("Invalid shared cloud audit range");
    return uint32_t(records);
}
