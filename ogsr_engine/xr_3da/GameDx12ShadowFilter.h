#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string_view>

namespace game_shadow12
{
// Значения существующих solar modes используются диагностикой и WARP.
inline constexpr uint32_t FirstContinuousSunMode = 9;

inline uint32_t SunFilterMode(std::string_view name) noexcept
{
    constexpr std::string_view names[] = {"legacyauto", "point", "bilinear", "legacy",
        "receiverplane", "pcf3", "pcf5", "fr3", "pcf7", "subtexel3", "subtexel5", "subtexel7"};
    for (uint32_t i = 0; i < sizeof(names) / sizeof(names[0]); ++i)
        if (name == names[i])
            return i;
    return FirstContinuousSunMode;
}

inline uint32_t LocalFilterRadius(std::string_view name) noexcept
{
    if (name == "legacy")
        return 0;
    if (name == "subtexel5")
        return 2;
    if (name == "subtexel7")
        return 3;
    return 1;
}

// Четыре текселя: радиус 7x7 и последний тексель билинейной опоры.
// Расширение выполняется в плоскости проекции; угловая добавка 0.04 не
// гарантирует место при малых картах или широком конусе spot.
inline constexpr float LocalFilterGuardTexels = 4.0f;
inline constexpr float PointFaceBlendTexels = 2.0f;

inline float PointFaceBlendStart(uint32_t resolution) noexcept
{
    return (resolution - 2.0f * (LocalFilterGuardTexels + PointFaceBlendTexels)) /
        (resolution - 2.0f * LocalFilterGuardTexels);
}

inline bool GuardedLocalFov(float nominalFov, uint32_t minimumResolution, float& result,
    bool blendPointFaces = false) noexcept
{
    constexpr float pi = 3.14159265358979323846f;
    const float guard = LocalFilterGuardTexels + (blendPointFaces ? PointFaceBlendTexels : 0.0f);
    if (!std::isfinite(nominalFov) || nominalFov <= 0.0f || nominalFov >= pi ||
        minimumResolution <= 2 * guard)
        return false;
    const float tangent = std::tan(nominalFov * 0.5f) /
        (1.0f - 2.0f * guard / static_cast<float>(minimumResolution));
    result = 2.0f * std::atan(tangent);
    return std::isfinite(result) && result > 0.0f && result < pi;
}

// Политика безопасного ограничения receiver-plane градиента в ContinuousSunFilter и
// ContinuousLocalFilter (R02-1 / R05-1): предотвращает пробой глубины на тонкой
// листве и изогнутых силуэтах NPC без искажения фикстурных наклонов (res >= 8).
inline constexpr float ContinuousSunMinMaxGradient = 0.75f;
inline constexpr float ContinuousSunTexelSlopeBudget = 32.0f;
inline constexpr float ContinuousLocalMaxGradient = 2.0f;

inline float ContinuousSunGradientLimit(uint32_t resolution) noexcept
{
    if (resolution == 0)
        return ContinuousSunMinMaxGradient;
    const float texel = 1.0f / static_cast<float>(resolution);
    return (std::max)(ContinuousSunMinMaxGradient, ContinuousSunTexelSlopeBudget * texel);
}

inline float ContinuousSunDeltaLimit(uint32_t resolution, int radius) noexcept
{
    if (resolution == 0 || radius < 0)
        return 0.0f;
    const float texel = 1.0f / static_cast<float>(resolution);
    return (static_cast<float>(radius) + 1.5f) * ContinuousSunGradientLimit(resolution) * texel;
}

inline float ContinuousLocalDeltaLimit(uint32_t resolution, int radius) noexcept
{
    if (resolution == 0 || radius < 0)
        return 0.0f;
    const float texel = 1.0f / static_cast<float>(resolution);
    return (static_cast<float>(radius) + 1.5f) * ContinuousLocalMaxGradient * texel;
}

inline void ClampContinuousGradient(float gx, float gy, float maxGradient,
    float& outGx, float& outGy) noexcept
{
    const float lenSq = gx * gx + gy * gy;
    if (!std::isfinite(lenSq) || maxGradient <= 0.0f)
    {
        outGx = 0.0f;
        outGy = 0.0f;
        return;
    }
    if (lenSq > maxGradient * maxGradient)
    {
        const float scale = maxGradient / std::sqrt(lenSq);
        outGx = gx * scale;
        outGy = gy * scale;
        return;
    }
    outGx = gx;
    outGy = gy;
}

inline float ClampContinuousDepthOffset(float offsetU, float offsetV,
    float gx, float gy, float maxGradient, float maxDelta) noexcept
{
    float safeGx = 0.0f;
    float safeGy = 0.0f;
    ClampContinuousGradient(gx, gy, maxGradient, safeGx, safeGy);
    const float delta = offsetU * safeGx + offsetV * safeGy;
    if (!std::isfinite(delta) || maxDelta <= 0.0f)
        return 0.0f;
    return std::clamp(delta, -maxDelta, maxDelta);
}
}
