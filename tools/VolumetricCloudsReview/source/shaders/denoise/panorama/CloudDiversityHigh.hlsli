static const float DiversityHighBottom = 6400.0f;
static const float DiversityHighTop = 7450.0f;
static const float DiversityHighCap = 48000.0f;
static const uint DiversityHighPrimarySteps = 10;
static const uint DiversityHighLightSteps = 4;
static const uint DiversityHighGroundSteps = 12;

bool DiversitySuppressLow()
{
    return ((uint)VisualFlags.w & 3u) == 2u;
}

bool DiversityHighActive()
{
    return SharedCloudEnabled != 0 && ((uint)VisualFlags.w & 2u) != 0u && VisualFlags.z > 0.0f;
}

bool DiversityHighSpan(float3 origin, float3 axis, float cap, out float2 intervalM)
{
    intervalM = 0;
    [branch] if (!DiversityHighActive())
        return false;
    const uint infinityBits = 0x7f800000u;
    if (any((asuint(origin) & infinityBits) == infinityBits) ||
        any((asuint(axis) & infinityBits) == infinityBits) ||
        (asuint(cap) & infinityBits) == infinityBits || cap <= 0.0f)
        return false;
    float lo, hi;
    const bool intersects = IntersectBoundedCloudSlab(origin.y, axis.y, min(cap, DiversityHighCap),
        DiversityHighBottom, DiversityHighTop, lo, hi);
    intervalM = float2(lo, hi);
    return intersects && hi > lo;
}

float DiversityHighExtinction(float3 world)
{
    [branch] if (((uint)VisualFlags.w & 64u) != 0u)
        return 0.00033f;
    const float h = (world.y - DiversityHighBottom) / (DiversityHighTop - DiversityHighBottom);
    const float2 advected = world.xz - ReferenceMacro3.zw;
    // За один период шумовой текстуры высотный ветер проходит ровно 320 км.
    // Обе частоты по мировой сетке имеют целое число периодов на эту длину.
    const float2 xz = advected * (1.0f / 320000.0f);
    const float4 envelope = NoiseTexture.SampleLevel(NoiseSampler,
        float3(xz.x * 17.0f + 0.69f, xz.y * 19.0f + 0.33f, 0.86f), 0);
    const float2 streak = float2(dot(xz, float2(22.0f, 11.0f)), dot(xz, float2(-53.0f, 106.0f)));
    const float2 shear = float2(streak.x + envelope.g * 0.25f,
        streak.y + (envelope.b - 0.5f) * 0.74f + h * 0.31f);
    const float4 strands = NoiseTexture.SampleLevel(NoiseSampler,
        float3(shear.x + 0.43f, shear.y + 0.09f, 0.31f + 0.24f * h), 0);
    const float coverage = saturate(VisualFlags.z);
    const float region = smoothstep(0.65f - 0.40f * coverage, 0.84f - 0.36f * coverage,
        0.63f * envelope.r + 0.37f * envelope.b);
    const float fibres = smoothstep(0.57f - 0.16f * coverage, 0.77f - 0.15f * coverage,
        0.58f * strands.r + 0.29f * strands.b + 0.13f * strands.g);
    const float center = 0.47f + (envelope.g - 0.5f) * 0.23f;
    const float vertical = 1.0f - smoothstep(0.08f, 0.39f, abs(h - center));
    return 0.00052f * region * fibres * vertical * coverage;
}

uint DiversityHighStepCount(uint nominal)
{
    return ((uint)VisualFlags.w & 4u) != 0u ? nominal * 2u : nominal;
}

uint DiversityCameraSteps(float lengthKm, out float strideKm)
{
    const uint flags = (uint)VisualFlags.w;
    if ((flags & 512u) != 0u)
    {
        const uint count = DiversityHighStepCount(DiversityHighPrimarySteps);
        strideKm = lengthKm / count;
        return count;
    }
    // Сохраняем позиции предыдущих выборок при добавлении хвостовой ячейки.
    // Короткое пересечение получает минимум десять шагов.
    const float nominalKm = clamp(0.165f, lengthKm / 72.0f, lengthKm / 10.0f);
    const uint factor = DiversityHighStepCount((flags & 128u) != 0u ? 4u : 1u);
    strideKm = nominalKm / factor;
    return min((uint)ceil(lengthKm / strideKm),72u * factor);
}

float DiversityHighDepth(float3 origin, float3 axis, float cap, uint nominal, inout uint samples)
{
    float2 intervalM;
    if (!DiversityHighSpan(origin, axis, cap, intervalM))
        return 0.0f;
    const uint count = DiversityHighStepCount(nominal);
    const float ds = (intervalM.y - intervalM.x) / count;
    float tau = 0.0f;
    [loop] for (uint i = 0; i < count; ++i)
        tau += DiversityHighExtinction(origin + axis * (intervalM.x + (float(i) + 0.5f) * ds)) * ds;
    samples += count;
    return tau;
}
