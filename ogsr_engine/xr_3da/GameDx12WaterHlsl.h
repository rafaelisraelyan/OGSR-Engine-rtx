#pragma once

#include "GameDx12WaterSurfaceHlsl.h"

#include <string>

// Модуль HLSL-шейдера воды и луж для нативного DX12 (R04).
// Вставляется после FrameCB, общих биндингов (t0..t5, b1, s0..s3), PSInput,
// функций солнечных теней (SafeDirection..SunVisibility) и SampleBaseColor/ApplyAlphaTest/ToDisplay.
// Cubemap и параметры отражения привязывает GameDx12WaterRecording к общей сигнатуре сцены.
namespace gamewater12
{
inline const std::string kWaterPixelShaderHlsl = std::string(kWaterSurfacePixelHlsl) + R"hlsl(
TextureCube WaterEnvironmentA : register(t18);
TextureCube WaterEnvironmentB : register(t19);
Texture2D<float4> WaterDistortion : register(t21);
cbuffer WaterEnvironmentCB : register(b9)
{
    float2 WaterEnvironmentRotation;
    float WaterEnvironmentBlend;
    uint WaterEnvironmentFlags;
};
float2 PuddleWaveUv(float2 uv, float2 position, float amplitude)
{
    // timers.z у R4/IX-Ray соответствует Device.fTimeGlobal / 10.
    const float angle = WaterWeather.x * 0.1f +
        dot(position, float2(0.2111f, 0.2333f) * amplitude);
    return uv + amplitude * float2(sin(angle), cos(angle));
}

float3 ReconstructOpaqueWorld(float2 uv, float depth)
{
    const float4 clipPosition = float4(uv * float2(2.0f, -2.0f) + float2(-1.0f, 1.0f), depth, 1.0f);
    const float4 world = mul(clipPosition, InverseViewProjection);
    return world.xyz / max(world.w, 1.0e-6f);
}

struct OpaqueDepthSample
{
    float2 uv;
    float depth;
};

OpaqueDepthSample ReadOpaqueDepth(float2 uv, float2 dimensions)
{
    const int2 pixel = clamp(int2(uv * dimensions), int2(0, 0), int2(dimensions) - 1);
    OpaqueDepthSample sample;
    sample.uv = (float2(pixel) + 0.5f) / dimensions;
    sample.depth = OpaqueDepth.Load(int3(pixel, 0));
    return sample;
}

// Мягкая 4-tap фильтрация крестом +-1.0 тексель подавляет 1-пиксельный алиасинг
// контрастных теней листвы на дне и в SSR без мыла и без смены mip-уровней OpaqueColor.
float3 SampleOpaqueColorFiltered(float2 uv, float2 dimensions)
{
    const float2 texel = 1.0f / max(dimensions, 1.0f);
    const float2 clampedUv = clamp(uv, texel * 0.5f, 1.0f - texel * 0.5f);
    const float3 center = OpaqueColor.SampleLevel(WallmarkSampler, clampedUv, 0).rgb;
    const float3 left = OpaqueColor.SampleLevel(WallmarkSampler, clampedUv - float2(texel.x, 0.0f), 0).rgb;
    const float3 right = OpaqueColor.SampleLevel(WallmarkSampler, clampedUv + float2(texel.x, 0.0f), 0).rgb;
    const float3 down = OpaqueColor.SampleLevel(WallmarkSampler, clampedUv - float2(0.0f, texel.y), 0).rgb;
    const float3 up = OpaqueColor.SampleLevel(WallmarkSampler, clampedUv + float2(0.0f, texel.y), 0).rgb;
    return center * 0.5f + (left + right + down + up) * 0.125f;
}

// SV_Position.z линейно интерполируется по экрану внутри треугольника.
// Экстраполяция задаёт глубину воды в центре каждого texel плашки.
float WaterPlaneDepth(float2 samplePixel, float3 waterPosition, float2 depthGradient)
{
    return waterPosition.z + dot(samplePixel - waterPosition.xy, depthGradient);
}

float WaterEyeDepth(float2 uv, float depth)
{
    const float4 clip = float4(uv * float2(2.0f, -2.0f) + float2(-1.0f, 1.0f), depth, 1.0f);
    // Деление на однородную w исходной перспективной проекции даёт view-space z.
    return rcp(max(mul(clip, InverseViewProjection).w, 1.0e-6f));
}

float2 WaterRefractionOffset(float4 waveUv, float2 wave, float2 rain, float2 dimensions, bool puddle)
{
    float2 carrier = wave;
    [branch]
    if (!puddle && (WaterEnvironmentFlags & 2u) != 0u)
    {
        const float2 a = WaterDistortion.Sample(BaseSampler, waveUv.xy).rg;
        const float2 b = WaterDistortion.Sample(BaseSampler, waveUv.zw).rg;
        // Штатная DuDv хранит RG вокруг нейтрали R4. Это вход смещения, отдельно от TBN.
        carrier = a + b - 2.0f * (127.0f / 255.0f) + rain;
    }
    // Связываем масштаб с шириной экрана, ограничиваем радиус в пикселях
    // и переводим каждую ось обратно в UV. Скат normal.z на амплитуду не влияет.
    const float radius = min((puddle ? 0.004f : 0.00625f) * dimensions.x, 16.0f);
    return carrier * (radius / max(1.0f, length(carrier))) / dimensions;
}

float3 SampleWaterTransmission(float2 uv, int2 size, float3 waterPosition, float2 depthGradient,
    OpaqueDepthSample original, float sourceEyeZ)
{
    const float2 texelPosition = uv * float2(size) - 0.5f;
    const int2 first = int2(floor(texelPosition));
    const float2 blend = frac(texelPosition);
    const int2 originalPixel = int2(waterPosition.xy);
    const float3 originalColor = OpaqueColor.Load(int3(originalPixel, 0)).rgb;
    const bool sourceSky = original.depth >= 1.0f;
    const float sourceClearance = sourceEyeZ - WaterEyeDepth(original.uv, waterPosition.z);
    const float similarityStart = max(0.06f, 0.01f * sourceEyeZ);
    float3 color = 0.0f;
    float totalWeight = 0.0f;
    [unroll]
    for (int y = 0; y < 2; ++y)
    {
        [unroll]
        for (int x = 0; x < 2; ++x)
        {
            const int2 pixel = clamp(first + int2(x, y), int2(0, 0), size - 1);
            const float depth = OpaqueDepth.Load(int3(pixel, 0));
            const float2 center = float2(pixel) + 0.5f;
            const float planeDepth = WaterPlaneDepth(center, waterPosition, depthGradient);
            // Сохраняем ограничение R4 по исходной точке воды и проверяем плоскость у выборки.
            const float waterDepth = max(waterPosition.z, planeDepth);
            if (depth < waterDepth)
                continue;
            const bool tapSky = depth >= 1.0f;
            if (tapSky != sourceSky)
                continue;
            float layerWeight = 1.0f;
            if (!tapSky)
            {
                const float2 tapUv = center / float2(size);
                const float tapEyeZ = WaterEyeDepth(tapUv, depth);
                const float tapClearance = tapEyeZ - WaterEyeDepth(tapUv, planeDepth);
                // Сравниваем слой относительно локальной плоскости воды.
                // Допуск в метрах увеличивается с расстоянием, веса меняются непрерывно.
                layerWeight = 1.0f - smoothstep(similarityStart, 3.0f * similarityStart,
                    abs(tapClearance - sourceClearance));
            }
            const float weight = layerWeight *
                (x ? blend.x : 1.0f - blend.x) * (y ? blend.y : 1.0f - blend.y);
            color += OpaqueColor.Load(int3(pixel, 0)).rgb * weight;
            totalWeight += weight;
        }
    }
    // Вес отклонённых taps возвращается исходному пикселю. Остатки чужого слоя
    // не усиливаются перенормировкой, и успешное смещение сохраняется внутри слоя.
    return color + originalColor * saturate(1.0f - totalWeight);
}

float3 WaterEnvironmentColor(float3 direction, bool puddle)
{
    if ((WaterEnvironmentFlags & 1u) == 0u)
        return 0.0f;

    float3 skyA, skyB, tint;
    if (puddle)
    {
        // water_puddles.ps использует другой адрес face и линейный clamp sampler.
        direction /= max(max(abs(direction.x), max(abs(direction.y), abs(direction.z))), 1.0e-6f);
        direction.y = 2.0f * direction.y - 1.0f;
        skyA = WaterEnvironmentA.Sample(WallmarkSampler, direction).rgb;
        skyB = WaterEnvironmentB.Sample(WallmarkSampler, direction).rgb;
        tint = WaterSky.rgb;
    }
    else
    {
        // SSFX_calc_sky: обратный weather yaw, затем высота и перспектива исходного skybox.
        const float cosine = WaterEnvironmentRotation.x;
        const float sine = WaterEnvironmentRotation.y;
        direction.xz = float2(direction.x * cosine - direction.z * sine,
                              direction.x * sine + direction.z * cosine);
        direction.y = (direction.y - max(cos(direction.x), cos(direction.z)) * 0.65f) * 2.1f + 0.35f;
        skyA = WaterEnvironmentA.SampleLevel(BaseSampler, direction, 0).rgb;
        skyB = WaterEnvironmentB.SampleLevel(BaseSampler, direction, 0).rgb;
        tint = saturate(WaterSky.bgr * 3.0f);
    }

    // R4 смешивает эти skybox-значения в display space. Native композитит с линейным SSR.
    const float3 display = saturate(lerp(skyA, skyB, WaterEnvironmentBlend) * tint);
    return lerp(display / 12.92f, pow((display + 0.055f) / 1.055f, 2.4f), step(0.04045f, display));
}
)hlsl"
R"hlsl(

// ssrState: 0 = skipped (fresnel/angle), 1 = miss (environment fallback), 2 = hit.
float3 WaterReflection(float3 position, float3 normal, float3 direction, float2 dimensions, float fresnel, bool puddle,
                       out float3 outSky, out uint outSsrState, out float outHitConfidence)
{
    // Отражение неба не модулируется прямой солнечной тенью: среда и прямая тень разделены по контракту.
    outSky = WaterEnvironmentColor(direction, puddle);
    outSsrState = 0u;
    outHitConfidence = 0.0f;
    float3 reflected = outSky;
    [branch]
    if (fresnel >= 0.04f && direction.y >= -0.07f)
    {
        outSsrState = 1u;
        const float3 origin = position + normal * 0.07f;
        float prevT = 0.0f;
        [loop]
        for (uint step = 1; step <= 8; ++step)
        {
            const float curT = 0.22f * step * step;
            const float3 rayPoint = origin + direction * curT;
            const float4 clipPoint = mul(float4(rayPoint, 1.0f), ViewProjection);
            if (clipPoint.w <= 0.0f)
                break;
            const float3 ndc = clipPoint.xyz / clipPoint.w;
            const float2 uv = ndc.xy * float2(0.5f, -0.5f) + 0.5f;
            if (any(uv <= 0.0f) || any(uv >= 1.0f) || ndc.z <= 0.0f || ndc.z >= 1.0f)
                break;
            const OpaqueDepthSample opaque = ReadOpaqueDepth(uv, dimensions);
            if (opaque.depth >= 1.0f || ndc.z < opaque.depth)
            {
                prevT = curT;
                continue;
            }
            const float3 offset = ReconstructOpaqueWorld(opaque.uv, opaque.depth) - origin;
            const float alongRay = dot(offset, direction);
            if (alongRay <= 0.15f)
            {
                prevT = curT;
                continue;
            }
            const float3 offRay = offset - direction * alongRay;
            const float tolerance = 0.08f + 0.14f * step;
            if (dot(offRay, offRay) < tolerance * tolerance && alongRay <= curT + tolerance)
            {
                // 3 шага бинарного уточнения между prevT и curT стабилизируют точку попадания.
                float lowT = prevT;
                float highT = curT;
                OpaqueDepthSample refinedOpaque = opaque;
                [unroll]
                for (uint refine = 0; refine < 3; ++refine)
                {
                    const float midT = 0.5f * (lowT + highT);
                    const float3 midPoint = origin + direction * midT;
                    const float4 midClip = mul(float4(midPoint, 1.0f), ViewProjection);
                    bool midHit = false;
                    OpaqueDepthSample midOpaque = refinedOpaque;
                    if (midClip.w > 0.0f)
                    {
                        const float3 midNdc = midClip.xyz / midClip.w;
                        const float2 midUv = midNdc.xy * float2(0.5f, -0.5f) + 0.5f;
                        if (all(midUv > 0.0f) && all(midUv < 1.0f) && midNdc.z > 0.0f && midNdc.z < 1.0f)
                        {
                            midOpaque = ReadOpaqueDepth(midUv, dimensions);
                            if (midOpaque.depth < 1.0f && midNdc.z >= midOpaque.depth)
                            {
                                const float3 midOffset = ReconstructOpaqueWorld(midOpaque.uv, midOpaque.depth) - origin;
                                const float midAlong = dot(midOffset, direction);
                                const float3 midOff = midOffset - direction * midAlong;
                                if (midAlong > 0.15f && dot(midOff, midOff) < tolerance * tolerance && midAlong <= midT + tolerance)
                                    midHit = true;
                            }
                        }
                    }
                    if (midHit)
                    {
                        highT = midT;
                        refinedOpaque = midOpaque;
                    }
                    else
                    {
                        lowT = midT;
                    }
                }
                const float2 edge = min(refinedOpaque.uv, 1.0f - refinedOpaque.uv);
                const float confidence = saturate(min(edge.x, edge.y) * 10.0f) * (1.0f - step / 9.0f);
                reflected = lerp(outSky, SampleOpaqueColorFiltered(refinedOpaque.uv, dimensions), confidence);
                outSsrState = 2u;
                outHitConfidence = confidence;
                break;
            }
            if (LegacyWaterSsr != 0)
                break;
            prevT = curT;
        }
    }
    return reflected;
}

float4 ShadeWater(PSInput input)
{
    uint width, height;
    OpaqueDepth.GetDimensions(width, height);
    const float2 dimensions = max(float2(width, height), 1.0f);
    const float2 screenUv = input.position.xy / dimensions;

    // Для солнечных и локальных теней используем строго невозмущённую геометрическую нормаль и плоский
    // градиент поверхности: волновая нормаль не должна искажать SunNormalOffset / ReceiverGradient.
    const float3 groundNormal = SafeDirection(input.normal);
    const float3 safeGround = dot(groundNormal, groundNormal) > 0.5f ? groundNormal : float3(0.0f, 1.0f, 0.0f);
    const float3 planeNormal = SunPlaneNormal(ddx_fine(input.world), ddy_fine(input.world));
    if (ViewMode == 47)
        return float4(safeGround * 0.5f + 0.5f, 1.0f);

    const bool puddle = (TextureMode & 256u) != 0u;
    const float2 position = input.world.xz;
    float4 waveUv = input.waterWaveUv;
    if (puddle)
    {
        const float2 base = position * 0.3f;
        const float2 drift = WaterWeather.yz * WaterWeather.x;
        waveUv = float4(PuddleWaveUv(base, position, 0.15f) + drift,
            PuddleWaveUv(base * 1.1f, position, 0.55f) - drift * 0.4f);
    }
    const float3 first = WaterNormal.Sample(BaseSampler, waveUv.xy).xyz;
    const float3 second = WaterNormal.Sample(BaseSampler, waveUv.zw).xyz;
    const OpaqueDepthSample opaque = ReadOpaqueDepth(screenUv, dimensions);
    const float3 opaqueWorld = opaque.depth >= 1.0f ? input.world : ReconstructOpaqueWorld(opaque.uv, opaque.depth);
    // Для перспективной матрицы clip.w совпадает с линейной глубиной R4.
    const float weatherDepth = mul(float4(opaqueWorld, 1.0f), ViewProjection).w;
    const float2 rain = WaterRainNormal(position, weatherDepth);
    // Вода R4 складывает два linear RGB с центрирующей поправкой. Лужи
    // сохраняют отдельную амплитуду и мировые UV до отдельной приёмки.
    float3 wave = puddle ? (first + second - 1.0f) * 0.5f : first + second - 0.9f;
    if (puddle)
        wave.z = max(abs(wave.z), 0.35f);
    wave.xy += rain;
    const float3 normal = WaterNormalInWorld(input, safeGround, SafeDirection(wave));
    if (ViewMode == 11)
        return float4(normal * 0.5f + 0.5f, 1.0f);

    const bool waterLit = (TextureMode & 4u) == 0u && LightingFlags.x != 0u;
    const float sunCosine = waterLit && LightingFlags.y != 0u
        ? saturate(dot(groundNormal, -SunDirection.xyz))
        : 0.0f;
    const float sunVis = waterLit && LightingFlags.y != 0u && LightingFlags.w != 0u
        ? SunVisibility(input.world, groundNormal, sunCosine, planeNormal)
        : 1.0f;
    if (ViewMode == 45 || ViewMode == 19)
        return float4(sunVis.xxx, 1.0f);
    if (ViewMode == 48)
        return float4(DebugLocalShadow(input.world, safeGround, planeNormal, 5), 1.0f);

    const float3 incident = SafeDirection(input.world - CameraPosition.xyz);
    const float3 reflection = reflect(incident, normal);
    const float fresnelBase = max(1.0f - saturate(dot(-incident, normal)), 0.0f);
    const float fresnel = 0.02f + 0.98f * (fresnelBase * fresnelBase * fresnelBase * fresnelBase * fresnelBase);
    float3 envSky = 0.0f;
    uint ssrState = 0u;
    float ssrConfidence = 0.0f;
    const float3 reflected = WaterReflection(input.world, normal, reflection, dimensions, fresnel, puddle,
        envSky, ssrState, ssrConfidence);
    if (ViewMode == 12)
        return float4(ToDisplay(reflected), 1.0f);
    if (ViewMode == 49)
        return ssrState == 2u ? float4(0.0f, ssrConfidence, 0.0f, 1.0f) :
               (ssrState == 1u ? float4(1.0f, 0.0f, 0.0f, 1.0f) : float4(0.0f, 0.0f, 1.0f, 1.0f));
    if (ViewMode == 50)
        return float4(ToDisplay(envSky), 1.0f);

    const float thickness = opaque.depth >= 1.0f ? 12.0f : distance(opaqueWorld, input.world);
    const float shore = saturate(thickness * (puddle ? 100.0f : 3.0f));
    float4 baseColor = float4(0.72f, 0.72f, 0.76f, 1.0f);
    const bool hasBaseTexture = (TextureMode & 1u) != 0u;
    if (hasBaseTexture)
    {
        const float2 colorBump = SafeDirection(float3(wave.xy * 0.2f, wave.z)).xy;
        baseColor = SampleBaseColor(puddle ? input.uv : position * 0.1f + colorBump);
    }
    const float visibility = 1.0f - DistanceFog(input.world);
    const float2 distortedUv = screenUv + WaterRefractionOffset(waveUv, wave.xy, rain, dimensions, puddle);
    const float2 waterDepthGradient = float2(ddx_fine(input.position.z), ddy_fine(input.position.z));
    const float edgeMask = saturate(min(min(screenUv.x, 1.0f - screenUv.x),
                                        min(screenUv.y, 1.0f - screenUv.y)) * 32.0f);
    const float transparency = hasBaseTexture && !puddle ? 1.0f - saturate(baseColor.a) : 1.0f;
    const float refractionWeight = shore * visibility * transparency * edgeMask;
    const float2 refractionUv = lerp(screenUv, distortedUv, refractionWeight);
    const float3 transmitted = SampleWaterTransmission(refractionUv, int2(width, height),
        input.position.xyz, waterDepthGradient, opaque, weatherDepth);
    if (ViewMode == 46)
        return float4(ToDisplay(transmitted), 1.0f);

    ApplyAlphaTest(baseColor.a);
    const float turbidity = puddle ? 0.005f : 1.0f - exp(-0.55f * thickness);
    const float3 baseWaterColor = lerp(float3(0.025f, 0.055f, 0.043f), baseColor.rgb,
                                       saturate(baseColor.a) * 0.35f);
    // Раздельные вклады: непрямое освещение (ambient + hemi) и прямое солнечное (SunVisibility).
    // Не затемняем повторно уже освещённый OpaqueColor (transmitted).
    const float3 ambientSky = max(0.0f, Ambient.rgb) + max(0.0f, HemiColor.rgb) * 0.35f;
    const float3 localWater = waterLit
        ? LocalLighting(safeGround, input.world, input.position.xy, planeNormal, false, true)
        : 0.0f;
    const float3 waterLight = waterLit
        ? ambientSky + localWater + SunColor.rgb * (sunCosine * sunVis * 0.45f)
        : float3(1.0f, 1.0f, 1.0f);
    const float3 waterColor = baseWaterColor * waterLight;

    // Прямой солнечный блик по уплощённой нормали подавляется в тени.
    const float3 sunDir = SafeDirection(-SunDirection.xyz);
    const float3 flatNormal = SafeDirection(float3(normal.x * 0.25f, max(normal.y, 0.25f), normal.z * 0.25f));
    const float3 halfVec = SafeDirection(-incident + sunDir);
    const float specAngle = saturate(dot(flatNormal, halfVec));
    const float specTerm = specAngle > 1.0e-4f ? pow(specAngle, 96.0f) : 0.0f;
    const float3 directSpecular = waterLit && LightingFlags.y != 0u && sunCosine > 0.0f
        ? SunColor.rgb * (specTerm * 0.65f * sunVis)
        : float3(0.0f, 0.0f, 0.0f);

    const float edge = puddle ? saturate((1.0f - max(abs(input.uv.x), abs(input.uv.y))) * 18.0f) : 1.0f;
    const float coverage = shore * edge * (puddle ? WaterSky.a * visibility : visibility * visibility);
    const float reflectionCoverage = (WaterEnvironmentFlags & 1u) != 0u ? 1.0f : ssrConfidence;
    // Коэффициент G_SSR_WATER_REFLECTION из штатного water.ps относится к воде.
#if OGSR_DX12_SCENE_HDR
    // В штатном R4 включён G_SSR_WATER_CHEAPFRESNEL. Вес меняется в
    // композиции воды, а критерии запуска SSR и путь луж остаются прежними.
    const float grazing = saturate(dot(reflection, incident));
    const float reflectionWeight = puddle ? fresnel : (grazing * grazing * grazing) * 0.5f;
#else
    const float reflectionWeight = fresnel * (puddle ? 1.0f : 0.5f);
#endif
    const float nonReflectiveWeight = 1.0f - reflectionWeight * reflectionCoverage;
    const float transmittedWeight = (1.0f - turbidity) * nonReflectiveWeight;
    const float3 waterSurface = waterColor * (turbidity * nonReflectiveWeight) +
        reflected * reflectionWeight + directSpecular;
    // Transmitted уже содержит туман скопированного кадра.
    const float3 composite = transmitted * transmittedWeight +
        lerp(FogColor.rgb * (1.0f - transmittedWeight), waterSurface, visibility);
    [branch]
    if (coverage >= 1.0f)
        return float4(ToSceneColor(composite), 1.0f);
    const float3 original = OpaqueColor.SampleLevel(WallmarkSampler, screenUv, 0).rgb;
    return float4(ToSceneColor(lerp(original, composite, coverage)), 1.0f);
}

float4 waterMain(PSInput input) : SV_Target
{
    return ShadeWater(input);
}
)hlsl";
}
