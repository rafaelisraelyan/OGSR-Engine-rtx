#pragma once

#ifdef OGSR_ENABLE_EXPERIMENTAL_DX12_GAME_BRIDGE

#include <DirectXMath.h>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string_view>
#include <vector>

namespace gamewater12
{
// Диагностические режимы воды и луж (согласованы с GameDx12WaterHlsl.h и SceneViewMode).
inline constexpr uint32_t kViewModeWaterNormals = 11u;
inline constexpr uint32_t kViewModeWaterReflection = 12u;
inline constexpr uint32_t kViewModeWaterShadowVisibility = 45u;
inline constexpr uint32_t kViewModeWaterRefraction = 46u;
inline constexpr uint32_t kViewModeWaterGeometricNormal = 47u;
inline constexpr uint32_t kViewModeWaterLocalVisibility = 48u;
inline constexpr uint32_t kViewModeWaterSsrHitMiss = 49u;
inline constexpr uint32_t kViewModeWaterEnvFallback = 50u;
inline constexpr uint32_t kMaxSceneViewMode = 50u;

inline constexpr bool IsWaterViewMode(uint32_t viewMode) noexcept
{
    return viewMode == kViewModeWaterNormals ||
           viewMode == kViewModeWaterReflection ||
           viewMode == kViewModeWaterShadowVisibility ||
           viewMode == kViewModeWaterRefraction ||
           viewMode == kViewModeWaterGeometricNormal ||
           viewMode == kViewModeWaterLocalVisibility ||
           viewMode == kViewModeWaterSsrHitMiss ||
           viewMode == kViewModeWaterEnvFallback;
}

inline bool Enabled(const char* name) noexcept
{
    const char* value = std::getenv(name);
    return value != nullptr && std::strcmp(value, "1") == 0;
}

inline bool WaterEnabled() noexcept
{
    static const bool enabled = Enabled("OGSR_DX12_GAME_WATER");
    return enabled;
}

inline bool PuddlesEnabled() noexcept
{
    static const bool enabled = Enabled("OGSR_DX12_GAME_PUDDLES");
    return enabled;
}

inline constexpr char WaterNormal[] = "fx\\water_normal";
inline constexpr char WaterRainRipple[] = "fx\\water_sbumpvolume";
inline constexpr char WaterDistortion[] = "water\\water_dudv";

inline bool UsesLinearTexture(std::string_view name) noexcept
{
    return name == WaterNormal || name == WaterRainRipple || name == WaterDistortion;
}

struct Frame
{
    DirectX::XMFLOAT4 weather{}; // Время, смещение ветра по XZ, плотность дождя.
    DirectX::XMFLOAT3 sky{}; // Исходный sky_color из погодного миксера R4.
    float wetness = 0.0f;
    bool valid = false;
};

struct Puddle
{
    DirectX::XMFLOAT4X4 world;
    float height;
    float radius;
};

// Копия уже разобранных R4 данных активного уровня на потоке владельца.
std::vector<Puddle> CaptureLevelPuddles();
}

#endif
