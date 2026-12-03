#include "../../ogsr_engine/xr_3da/xrTheoraPackedFrame.h"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <iostream>

using xrvideo::Plane;

void Check(bool condition, const char* label)
{
    if (!condition)
    {
        std::cerr << label << '\n';
        std::exit(1);
    }
}

int main()
{
    constexpr std::array<uint8_t, 16> y{1, 2, 3, 4, 11, 12, 13, 14, 21, 22, 23, 24, 31, 32, 33, 34};
    constexpr std::array<uint8_t, 6> u{101, 102, 99, 111, 112, 99};
    constexpr std::array<uint8_t, 6> v{201, 202, 99, 211, 212, 99};
    constexpr std::array<uint8_t, 16> a{0, 16, 17, 235, 126, 255, 16, 81, 235, 126, 0, 16, 17, 126, 81, 235};
    std::array<uint8_t, 53> dst;
    dst.fill(0xA5);
    auto active = std::span{dst}.subspan(1, 51);
    const Plane Y{y.data(), 4, 4, 4}, U{u.data(), 2, 2, 3}, V{v.data(), 2, 2, 3}, A{a.data(), 4, 4, 4};
    auto alpha = A.Crop(1, 1);
    Check(xrvideo::Pack420(active, 17, 3, 3, Y.Crop(1, 1), U, V, &alpha, 1, 1), "odd crop and padded pitch");
    constexpr std::array<std::array<uint8_t, 12>, 3> oracle{{
        {201, 101, 12, 255, 202, 102, 13, 0, 202, 102, 14, 75},
        {211, 111, 22, 128, 212, 112, 23, 0, 212, 112, 24, 0},
        {211, 111, 32, 128, 212, 112, 33, 75, 212, 112, 34, 255}
    }};
    for (size_t row = 0; row != oracle.size(); ++row)
    {
        Check(std::ranges::equal(active.subspan(row * 17, 12), oracle[row]), "source-packed VUY and source alpha row");
        Check(std::ranges::all_of(active.subspan(row * 17 + 12, 5), [](auto b) { return b == 0xA5; }), "padding canary");
    }
    Check(dst.front() == 0xA5 && dst.back() == 0xA5, "destination canary");
    auto rejected = dst;
    Check(!xrvideo::Pack420(active.first(50), 17, 3, 3, Y, U, V), "truncated destination");
    Check(!xrvideo::Pack420(active, 11, 3, 3, Y, U, V), "short destination pitch");
    Check(!xrvideo::Pack420(active, 0, 3, 3, Y, U, V), "zero destination pitch");
    const Plane shortAlpha{a.data(), 4, 4, 2};
    Check(!xrvideo::Pack420(active, 17, 3, 3, Y, U, V, &shortAlpha) && dst == rejected, "invalid sidecar preserves all bytes");
    const Plane reverseY{y.data() + 12, 4, 4, -4};
    Check(xrvideo::Pack420(active.first(4), 4, 1, 1, reverseY, U, V), "negative source stride and tight 1x1");
    Check(dst[1] == 201 && dst[2] == 101 && dst[3] == 31 && dst[4] == 255 && dst[5] == oracle[0][4],
        "opaque alpha and no adjacent overwrite");
    std::cout << "PASS theora pack odd crop, YUV420, signed source stride, alpha, bounded pitch and no-write rejection\n";
}
