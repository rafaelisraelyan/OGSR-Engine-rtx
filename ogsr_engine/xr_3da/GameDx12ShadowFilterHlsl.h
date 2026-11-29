#pragma once

// HLSL-фрагменты вставляются после SunPlaneTap и CompareLocalShadow.
// Не объявляют ресурсы и не меняют ABI; lifetime ресурсов остаётся у frame owner.
namespace game_shadow12
{
inline constexpr const char* ContinuousSunFilterHlsl = R"hlsl(
float ContinuousSunFilter(float2 uv, float compareDepth, float2 gradient, uint slice, int radius)
{
    const float resolution = (float)SunShadowResolution;
    const float2 pixel = uv * resolution - 0.5f;
    const int2 base = int2(floor(pixel));
    const float2 fraction = frac(pixel);
    float sum = 0.0f;
    [loop] for (int y = -radius; y <= radius + 1; ++y)
    {
        const float wy = y == -radius ? 1.0f - fraction.y : (y == radius + 1 ? fraction.y : 1.0f);
        [loop] for (int x = -radius; x <= radius + 1; ++x)
        {
            const float wx = x == -radius ? 1.0f - fraction.x : (x == radius + 1 ? fraction.x : 1.0f);
            const int2 texel = base + int2(x, y);
            const float2 center = (float2(texel) + 0.5f) / resolution;
            // Сравнение в центре текселя. Ограничиваем только диапазон D32,
            // в том числе для белой границы, сохраняя наклон плоскости.
            const float depth = saturate(compareDepth + dot(center - uv, gradient));
            sum += wx * wy * SunPlaneTap(texel, uv, depth, 0.0f, slice);
        }
    }
    const float width = (float)(2 * radius + 1);
    return sum / (width * width);
}
)hlsl";

// IX-Ray PCF5 reference adapted from pcf_filter.hlsli at
// https://github.com/ixray-team/ixray-1.6-stcop/blob/790e9fa79e3422d87a4cc5728db4b7caa17cbc1d/gamedata/shaders/d3d11/pcf_filter.hlsli
//
// The MIT License (MIT)
// Copyright (c) 2016 MJP
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in all
// copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
// SOFTWARE.
inline constexpr const char* IxRayPcf5Hlsl = R"hlsl(
void IxRayPcf5Axis(float fraction, out float3 weights, out float3 offsets)
{
    weights = float3(4.0f - 3.0f * fraction, 7.0f, 1.0f + 3.0f * fraction);
    offsets = float3((3.0f - 2.0f * fraction) / weights.x - 2.0f,
        (3.0f + fraction) / weights.y, fraction / weights.z + 2.0f);
}

float IxRayPcf5(float2 uv, float compareDepth, uint slice)
{
    const float resolution = (float)SunShadowResolution;
    const float2 pixel = uv * resolution - 0.5f;
    const float2 base = floor(pixel) + 0.5f;
    const float2 fraction = frac(pixel);
    float3 wx, wy, ox, oy;
    IxRayPcf5Axis(fraction.x, wx, ox);
    IxRayPcf5Axis(fraction.y, wy, oy);
    // Сравниваем ядра на одной карте с одинаковыми bias и белой границей OGSR.
    // Аппаратная билинейная пара использует общую глубину сравнения.
    float sum = 0.0f;
    [unroll] for (uint y = 0; y < 3; ++y)
    {
        [unroll] for (uint x = 0; x < 3; ++x)
        {
            const float2 tap = (base + float2(ox[x], oy[y])) / resolution;
            sum += wx[x] * wy[y] * SunShadow.SampleCmpLevelZero(SunShadowSampler,
                float3(tap, slice), compareDepth);
        }
    }
    return sum / 144.0f;
}
)hlsl";

inline constexpr const char* ContinuousLocalFilterHlsl = R"hlsl(
float ContinuousLocalFilter(float3 coords, float2 gradient, uint4 address, int radius)
{
    const float resolution = (float)address.z;
    const float maxGrad = 2.0f;
    const float maxDelta = ((float)radius + 1.5f) * maxGrad / resolution;
    const float gradLenSq = dot(gradient, gradient);
    const float2 safeGradient = isfinite(gradLenSq)
        ? (gradLenSq > maxGrad * maxGrad ? gradient * (maxGrad * rsqrt(gradLenSq)) : gradient)
        : 0.0f;
    const float2 pixel = coords.xy * resolution - 0.5f;
    const int2 base = int2(floor(pixel));
    const float2 fraction = frac(pixel);
    float sum = 0.0f;
    [loop] for (int y = -radius; y <= radius + 1; ++y)
    {
        const float wy = y == -radius ? 1.0f - fraction.y : (y == radius + 1 ? fraction.y : 1.0f);
        [loop] for (int x = -radius; x <= radius + 1; ++x)
        {
            const float wx = x == -radius ? 1.0f - fraction.x : (x == radius + 1 ? fraction.x : 1.0f);
            const int2 texel = clamp(base + int2(x, y), int2(0, 0), int2(address.z - 1, address.z - 1));
            const float2 center = (float2(texel) + 0.5f) / resolution;
            const float depth = LOCAL_SHADOW_PAGE(address.x).Load(int4(texel, address.y, 0));
            const float delta = clamp(dot(center - coords.xy, safeGradient), -maxDelta, maxDelta);
            sum += wx * wy * (coords.z + delta <= depth ? 1.0f : 0.0f);
        }
    }
    const float width = (float)(2 * radius + 1);
    return sum / (width * width);
}
)hlsl";
}
