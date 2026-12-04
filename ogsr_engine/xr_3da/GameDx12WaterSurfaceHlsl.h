#pragma once

namespace gamewater12
{
// Дождь по штатному screenspace_common_ripples.h (SCREEN SPACE SHADERS, ascii1457).
// Порядок каналов карты: огибающая, normal Y, normal X, фазовый сдвиг.
inline constexpr char kWaterSurfacePixelHlsl[] = R"hlsl(
Texture2D WaterRainRipple : register(t20);
SamplerState WaterRainSampler : register(s5);

float2 WaterRippleLayer(float4 texel, float frequency)
{
    const float age = frac(texel.w + WaterWeather.x * frequency);
    const float oscillation = clamp((age + texel.x - 1.0f) * 15.0f, 0.0f, 4.0f);
    const float envelope = saturate(0.7f - age) * texel.x * (1.0f - smoothstep(0.0f, 4.0f, oscillation));
    return (texel.yz * 2.0f - 1.0f) * (envelope * sin(oscillation * 3.14159265f) * 1.25f);
}

float2 WaterRainNormal(float2 position, float viewDepth)
{
    const float2 uv = position * 0.13f;
    const float2 gradX = ddx_fine(uv);
    const float2 gradY = ddy_fine(uv);
    const float falloff = saturate(1.0f - viewDepth / 15.0f);
    if (WaterWeather.w <= 0.0f || falloff <= 0.0f)
        return 0.0f;
    const float speed = clamp(WaterWeather.w * 1.6f, 0.65f, 1.0f);
    const float2 ripple =
        WaterRippleLayer(WaterRainRipple.SampleGrad(WaterRainSampler, uv, gradX, gradY), speed * 1.05f) +
        WaterRippleLayer(WaterRainRipple.SampleGrad(WaterRainSampler, uv * 0.61f + float2(0.5f, 0.25f), gradX * 0.61f, gradY * 0.61f), speed * 1.31f) +
        WaterRippleLayer(WaterRainRipple.SampleGrad(WaterRainSampler, uv * 0.87f + float2(0.31f, 0.5f), gradX * 0.87f, gradY * 0.87f), speed * 1.58f);
    return clamp(ripple * falloff, -1.0f, 1.0f);
}

float3 WaterNormalInWorld(PSInput input, float3 surfaceNormal, float3 wave)
{
    float3 tangent = input.waterTangent;
    float3 binormal = input.waterBinormal;
    const float3 dPdx = ddx_fine(input.world);
    const float3 dPdy = ddy_fine(input.world);
    const float2 dUVdx = ddx_fine(input.uv);
    const float2 dUVdy = ddy_fine(input.uv);
    if (dot(tangent, tangent) <= 1.0e-6f || dot(binormal, binormal) <= 1.0e-6f)
    {
        // У aux-вершин опубликованы UV и нормаль. Восстанавливаем ориентацию
        // по производным, сохраняя знак отражённых UV.
        const float orientation = dUVdx.x * dUVdy.y - dUVdx.y * dUVdy.x;
        const float3 derivative = (dPdx * dUVdy.y - dPdy * dUVdx.y) * sign(orientation);
        tangent = SafeDirection(derivative - surfaceNormal * dot(derivative, surfaceNormal));
        if (dot(tangent, tangent) > 0.5f)
        {
            const float3 second = (dPdy * dUVdx.x - dPdx * dUVdy.x) * sign(orientation);
            binormal = cross(surfaceNormal, tangent) * (dot(cross(surfaceNormal, tangent), second) < 0.0f ? -1.0f : 1.0f);
        }
        else
        {
            const float3 axis = abs(surfaceNormal.x) < 0.99f ? float3(-1, 0, 0) : float3(0, 0, 1);
            tangent = SafeDirection(axis - surfaceNormal * dot(axis, surfaceNormal));
            binormal = cross(surfaceNormal, tangent);
        }
    }
    const float3 normal = SafeDirection(tangent * wave.x + binormal * wave.y + surfaceNormal * wave.z);
    return dot(normal, normal) > 0.5f ? normal : surfaceNormal;
}
)hlsl";
}
