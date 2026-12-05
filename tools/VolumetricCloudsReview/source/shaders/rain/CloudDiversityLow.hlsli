#ifndef OGSR_CLOUD_DIVERSITY_LOW_INCLUDED
#define OGSR_CLOUD_DIVERSITY_LOW_INCLUDED

bool DiversityLowShapeEnabled()
{
    return ((uint)VisualFlags.w & 1u) != 0u;
}

float4 DiversityOrganization(float2 advected)
{
    return NoiseTexture.SampleLevel(NoiseSampler,
        float3(advected * (1.0f / 56000.0f) + float2(0.13f, 0.73f), 0.41f), 0);
}

float DiversityLowDensity(float3 world, float3 offset, float scale, float bottom, float top,
    float4 weather, float4 biases, float globalCoverage, float multiplier, out CloudDensityDebug dbg)
{
    const float h = (world.y - bottom) / max(top - bottom, 1.0f);
    const float2 advected = world.xz - offset.xz;
    const float4 region = DiversityOrganization(advected);
    const bool organize = ((uint)VisualFlags.w & 256u) == 0u;
    const float system = organize ? smoothstep(0.24f, 0.73f, 0.61f * region.r + 0.39f * region.b) : 0.5f;
    const float type = saturate(0.5f + (weather.g - 0.5f) * 1.75f + biases.y
        + (region.g - 0.5f) * 0.31f);
    const float3 weights = CloudTypeWeights(type);
    const float coverage = saturate(0.09f + 0.76f * globalCoverage + biases.x
        + (weather.r - 0.5f) * 0.55f);

    // Слабый наклон меняет положение сердцевины с высотой в мировых метрах.
    const float bend = h * (1.0f - h);
    const float2 shear = (region.ga - 0.5f) * (world.y - bottom) * 0.58f
        + (region.br - 0.5f) * (2600.0f * bend);
    const float flank = smoothstep(0.14f, 0.59f, h) * (1.0f - smoothstep(0.70f, 1.0f, h));
    const float3 p = float3(advected.x + shear.x, world.y - bottom, advected.y + shear.y);
    const float4 large = NoiseTexture.SampleLevel(NoiseSampler,
        p * float3(1.0f / 24600.0f, 1.0f / 10900.0f, 1.0f / 24600.0f)
        + float3(0.31f, 0.21f, 0.57f), 0);
    const float3 ridges = float3(dot(p.xz, float2(0.80f, 0.60f)), p.y,
        dot(p.xz, float2(-0.60f, 0.80f)));
    const float4 medium = NoiseTexture.SampleLevel(NoiseSampler,
        lerp(p * float3(1.0f / 7600.0f, 1.0f / 6600.0f, 1.0f / 7600.0f),
            ridges * float3(1.0f / 11300.0f, 1.0f / 6100.0f, 1.0f / 4900.0f),
            saturate(weights.y + weights.z)) + large.gba * 0.16f + float3(0.53f, 0.02f, 0.31f), 0);
    const float4 detail = NoiseTexture.SampleLevel(NoiseSampler,
        p * (1.0f / 3250.0f) + medium.gba * 0.045f + float3(0.17f, 0.61f, 0.29f), 0);
    const float bulk = dot(large.rb, float2(0.36f, 0.64f));
    const float lobes = dot(medium.rb, float2(0.40f, 0.60f));
    const float fine = dot(detail.rb, float2(0.57f, 0.43f));

    // Область системы задаёт вероятность крупных масс. Мелкие массы
    // и выступы получают свою пороговую геометрию в том же объёме.
    const float rise = smoothstep(0.20f, 0.80f, h);
    const float coreShape = lerp(0.87f, 0.66f, flank) * bulk + lerp(0.13f, 0.34f, flank) * lobes;
    const float coreCut = 0.62f - 0.19f * coverage - 0.14f * system + 0.11f * rise;
    const float core = smoothstep(coreCut, coreCut + 0.16f, coreShape);
    const float lobeCut = 0.72f - 0.24f * coverage - 0.045f * system + 0.12f * rise;
    const float satellite = smoothstep(lobeCut, lobeCut + 0.19f, 0.74f * lobes + 0.26f * fine);
    const float wisps = smoothstep(0.67f - 0.12f * coverage, 0.78f - 0.12f * coverage, fine)
        * smoothstep(0.34f, 0.62f, lobes) * 0.25f;
    const float towerBase = 0.12f + (large.g - 0.5f) * 0.21f + (medium.a - 0.5f) * 0.067f;
    const float towerTop = clamp(0.61f + (bulk - 0.33f) * 0.94f + (system - 0.5f) * 0.23f + (lobes - 0.5f) * 0.12f, 0.48f, 0.98f);
    const float cumulus = max(core, max(satellite * (1.0f - 0.59f * rise), wisps * (1.0f - rise)))
        * smoothstep(towerBase, towerBase + 0.17f, h) * (1.0f - smoothstep(towerTop - 0.23f, towerTop, h));

    const float ridgeSignal = 0.58f * lobes + 0.32f * bulk + 0.10f * fine;
    const float ridgeCut = 0.60f - 0.28f * coverage - 0.065f * system;
    const float ridgeBase = 0.19f + (large.g - 0.5f) * 0.33f;
    const float ridgeTop = 0.65f + (bulk - 0.5f) * 0.44f;
    const float stratocumulus = smoothstep(ridgeCut, ridgeCut + 0.22f, ridgeSignal)
        * smoothstep(ridgeBase, ridgeBase + 0.18f, h) * (1.0f - smoothstep(ridgeTop - 0.21f, ridgeTop, h));

    const float deckBase = 0.13f + (large.g - 0.5f) * 0.50f + (lobes - 0.5f) * 0.16f;
    const float deckTop = 0.72f + (bulk - 0.5f) * 0.52f;
    const float deckCut = 0.64f - 0.38f * coverage - 0.035f * system;
    const float overcast = smoothstep(deckCut, deckCut + 0.28f, ridgeSignal)
        * smoothstep(deckBase - 0.07f, deckBase + 0.20f, h) * (1.0f - smoothstep(deckTop - 0.26f, deckTop, h));

    const float shape = dot(weights, float3(cumulus, stratocumulus, overcast));
    const float peripheral = shape * (1.0f - smoothstep(0.16f, 0.72f, shape));
    const float eroded = max(0.0f, shape - peripheral * (1.0f - lerp(fine,lobes,0.25f)) * 0.48f);
    const float occupancy = smoothstep(0.06f, 0.42f, weather.r + 0.26f * coverage);
    const float coreDensity = lerp(0.82f, 1.40f, smoothstep(0.29f, 0.82f, shape));
    dbg = (CloudDensityDebug)0;
    dbg.height = saturate(h);
    dbg.profile = shape;
    dbg.shaped = eroded;
    dbg.macroR = system;
    dbg.midG = lobes;
    dbg.weatherR = weather.r;
    dbg.typeValue = type;
    dbg.coverage = coverage;
    return saturate(eroded * coreDensity * occupancy * multiplier * lerp(0.78f, 1.22f, weather.b));
}

#endif
