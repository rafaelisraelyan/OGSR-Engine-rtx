#pragma once

#include <array>
#include <bit>
#include <cstdint>

namespace gamelight12
{
// Режим вершинной интерполяции: исходный HUD R4 использует abs(N), мир Native использует N².
inline constexpr uint32_t kR4HudHemi = 3u;

struct ObjectLightingBinding
{
    std::array<uint32_t, 8> drawConstants;
    uint32_t scalarBits;
    bool usesObjectHemi;
};

// Ноль в validity обозначает неизвестный результат захвата. При валидном
// кубе нулевые грани сохраняют directional-режим и исходный CPU/HLSL ABI.
inline constexpr ObjectLightingBinding PackObjectLighting(uint32_t poseOffset, bool twoSided,
    float scalar, const float* directional, uint32_t validity) noexcept
{
    const bool hasDirectional = !twoSided && validity != 0 && directional != nullptr;
    ObjectLightingBinding binding{{poseOffset}, std::bit_cast<uint32_t>(scalar),
        !twoSided && (hasDirectional || scalar > 0.0f)};
    if (hasDirectional)
    {
        for (uint32_t face = 0; face < 6; ++face)
            binding.drawConstants[face + 1] = std::bit_cast<uint32_t>(directional[face]);
        binding.drawConstants[7] = validity;
    }
    return binding;
}
}
