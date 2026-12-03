#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>

namespace xrvideo
{
// Строка 0, видимый размер декодированной плоскости и знаковый шаг libtheora.
struct Plane
{
    const uint8_t* data = nullptr;
    int width = 0, height = 0, stride = 0;

    bool Covers(size_t w, size_t h) const noexcept
    {
        const auto step = stride < 0 ? -int64_t(stride) : int64_t(stride);
        return data && width > 0 && height > 0 && w && h && w <= size_t(width) &&
            h <= size_t(height) && uint64_t(step) >= uint64_t(width) &&
            h - 1 <= (uint64_t((std::numeric_limits<std::ptrdiff_t>::max)()) - (w - 1)) / uint64_t(step);
    }

    const uint8_t* Row(size_t y) const noexcept { return data + std::ptrdiff_t(y) * stride; }

    Plane Crop(size_t x, size_t y) const noexcept
    {
        return Covers(x + 1, y + 1) ? Plane{Row(y) + x, width - int(x), height - int(y), stride} : Plane{};
    }
};

inline uint8_t AlphaFromLuma(uint8_t value) noexcept
{
    constexpr float k = 0.256788f + 0.504129f + 0.097906f;
    if (value <= 16)
        return 0;
    if (value >= 235)
        return 255;
    return static_cast<uint8_t>(std::floor(float(value - 16) / k));
}

// RGBA8 memory layout: V, U, Y, sidecar alpha. Movie shader выполняет CSC.
// Пишем только видимый прямоугольник, шаг и объём задаёт владелец памяти.
inline bool Pack420(std::span<uint8_t> dst, size_t pitch, size_t width, size_t height,
    const Plane& y, const Plane& u, const Plane& v, const Plane* alpha = nullptr,
    size_t phaseX = 0, size_t phaseY = 0) noexcept
{
    if (!width || !height || width > pitch / 4 || height > dst.size() / pitch || phaseX > 1 || phaseY > 1)
        return false;
    const auto halfWidth = (width - 1 + phaseX) / 2 + 1;
    const auto halfHeight = (height - 1 + phaseY) / 2 + 1;
    if (!y.Covers(width, height) || !u.Covers(halfWidth, halfHeight) || !v.Covers(halfWidth, halfHeight) ||
        (alpha && !alpha->Covers(width, height)))
        return false;
    for (size_t row = 0; row < height; ++row)
    {
        const auto* Y = y.Row(row);
        const auto* U = u.Row((row + phaseY) / 2);
        const auto* V = v.Row((row + phaseY) / 2);
        const auto* A = alpha ? alpha->Row(row) : nullptr;
        auto* out = dst.data() + row * pitch;
        for (size_t x = 0; x < width; ++x, out += 4)
        {
            out[0] = V[(x + phaseX) / 2];
            out[1] = U[(x + phaseX) / 2];
            out[2] = Y[x];
            out[3] = A ? AlphaFromLuma(A[x]) : 255;
        }
    }
    return true;
}
}
