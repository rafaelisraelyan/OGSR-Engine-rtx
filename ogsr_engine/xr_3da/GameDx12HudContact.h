#pragma once

#include "GameDx12Hud.h"

namespace gamehud12
{
inline bool ContactShadowsEnabled() noexcept
{
    static const bool enabled = [] {
        const auto* flag = std::getenv("OGSR_DX12_GAME_HUD_CONTACT_SHADOWS");
        return Enabled() && flag && std::strcmp(flag, "1") == 0;
    }();
    return enabled;
}

// В HUD PSO t5 выбирает D32 prepass. В PSO воды тот же root-table
// slot по-прежнему указывает на world depth.
inline constexpr unsigned kContactDepthTableSize = 3;
inline constexpr unsigned kContactDepthTableOffset = 2;
inline constexpr char kContactShadowsHlsl[] = R"(
#if OGSR_DX12_HUD_CONTACT
static const uint HudContactRaySamples = 8u;
static const uint HudContactLocalLightLimit = 4u;

float HudContactVisibility(float3 position, float3 normal, float3 toLight, float distanceToLight, float2 screen)
{
    // Ограниченный префильтр по непрозрачной геометрии HUD. Все расстояния в метрах.
    const float end = min(0.18f, distanceToLight);
    const float start = 0.008f;
    if (end <= start)
        return 1.0f;
    uint width, height;
    OpaqueDepth.GetDimensions(width, height);
    const float2 size = float2(width, height);
    const int2 receiver = int2(screen);
    const float3 origin = position + normal * 0.002f;
    [loop] for (uint i = 0; i < HudContactRaySamples; ++i)
    {
        const float distance = lerp(start, end, (float(i) + 0.5f) / float(HudContactRaySamples));
        const float4 clipPos = mul(float4(origin + toLight * distance, 1.0f), ViewProjection);
        if (clipPos.w <= 1.0e-5f || clipPos.z < 0.0f || clipPos.z >= clipPos.w)
            continue;
        const float2 ndc = clipPos.xy / clipPos.w;
        const float2 uv = ndc * float2(0.5f, -0.5f) + 0.5f;
        if (any(uv < 0.0f) || any(uv >= 1.0f))
            continue;
        const int2 pixel = int2(uv * size);
        if (all(pixel == receiver))
            continue;
        const float stored = OpaqueDepth.Load(int3(pixel, 0));
        if (stored >= 1.0f)
            continue; // Clear depth означает отсутствие HUD coverage.
        const float2 texelUv = (float2(pixel) + 0.5f) / size;
        const float2 texelNdc = texelUv * float2(2.0f, -2.0f) + float2(-1.0f, 1.0f);
        const float4 caster = mul(float4(texelNdc, stored, 1.0f), InverseViewProjection);
        if (caster.w <= 1.0e-5f)
            continue;
        // Для perspective camera clip.w равен view-z, caster.w равен 1/view-z.
        const float separation = clipPos.w - rcp(caster.w);
        if (separation > 0.0015f && separation <= 0.024f)
            return 0.0f;
    }
    return 1.0f;
}
#endif
)";
}
