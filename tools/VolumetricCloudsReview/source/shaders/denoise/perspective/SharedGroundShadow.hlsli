// Perspective standalone: b4 занят параметрами карты вместо дисков.
// Disk = (minX, minZ, extent, receiverY) в метрах.
// MoonDisk = (width, height, mode, steps), MoonLighting = (cap, referenceSteps, fixture, flat).
static const uint GroundValid = 0;
static const uint GroundCloudOff = 1;
static const uint GroundInvalid = 2;
static const uint GroundHorizon = 3;
static const uint GroundNoSlab = 4;
static const uint GroundCapped = 5;
static const uint GroundOutside = 6;
static const uint GroundDisabled = 7;
static const uint GroundSky = 8;

struct GroundShadow
{
    float tau, transmission;
    uint samples, status;
};

struct GroundShadowPair
{
    GroundShadow value, reference;
};

GroundShadow ClearGroundShadow(uint status)
{
    GroundShadow result;
    result.tau = 0.0f;
    result.transmission = 1.0f;
    result.samples = 0;
    result.status = status;
    return result;
}

uint GroundCloudSegment(float3 receiver, float3 toSun, float cap, out float2 segment)
{
    segment = 0.0f;
    if (SharedCloudEnabled == 0)
        return GroundCloudOff;
    const float lower = VolumeBottom();
    const float upper = VolumeTop();
    if (!all(isfinite(receiver)) || !all(isfinite(toSun)) || !isfinite(lower) || !isfinite(upper) ||
        !isfinite(cap) || cap <= 0.0f || MoonLighting.w != 1.0f)
        return GroundInvalid;
    if (toSun.y <= 0.0f)
        return GroundHorizon;
    if (upper <= lower || receiver.y >= upper)
        return GroundNoSlab;
    // У ограниченного луча не достраиваем тень из неизвестного хвоста слоя.
    const bool complete = upper - receiver.y <= cap * toSun.y;
    if (!complete && ((uint)VisualFlags.w & 3u) == 0u)
        return GroundCapped;
    float lo, hi;
    if (!IntersectBoundedCloudSlab(receiver.y, toSun.y, cap, lower, upper, lo, hi))
        return GroundNoSlab;
    segment = float2(lo, hi);
    return GroundValid;
}

bool GroundStepsValid(float steps)
{
    return steps >= 1.0f && steps <= 512.0f && steps == floor(steps);
}

GroundShadowPair TraceGroundShadow(float3 receiver, float3 toSun, float steps, float referenceSteps)
{
    float2 segment;
    const float cap = MoonLighting.x;
    const uint status = GroundCloudSegment(receiver, toSun, cap, segment);
    GroundShadowPair pair;
    pair.value = ClearGroundShadow(steps == 0.0f ? GroundDisabled : status);
    pair.reference = ClearGroundShadow(referenceSteps == 0.0f ? GroundDisabled : status);
    if (status != GroundValid && status != GroundNoSlab)
        return pair;

    // Сохраняем одну точку вызова плотности для обеих сеток.
    const float fixture = MoonLighting.z;
    [loop] for (uint arm = 0; arm < 2; ++arm)
    {
        const float requested = arm == 0 ? steps : referenceSteps;
        if (requested == 0.0f)
            continue;
        GroundShadow traced = ClearGroundShadow(GroundInvalid);
        if (GroundStepsValid(requested) && fixture >= 0.0f && fixture <= 3.0f && fixture == floor(fixture))
        {
            const int nominal = (int)requested;
            precise float tau = 0.0f;
#ifdef OGSR_SHARED_CLOUD_TRANSITION
            const TransitionMarch march = BuildTransitionMarch(segment, nominal, receiver.y, toSun.y, cap);
            const int count = march.counts.x + march.counts.y + march.counts.z;
#else
            const int count = nominal;
            const float stride = (segment.y - segment.x) / nominal;
#endif
            uint samples = 0;
            const int lowCount = status == GroundValid && !DiversitySuppressLow() ? count : 0;
            [loop] for (int i = 0; i < lowCount; ++i)
            {
#ifdef OGSR_SHARED_CLOUD_TRANSITION
                float lengthM;
                const float t = TransitionSample(march, i, 0.5f, lengthM);
#else
                const float lengthM = stride;
                const float t = segment.x + (float(i) + 0.5f) * stride;
#endif
                if (lengthM > 0.0f)
                {
                    float sigma;
                    [branch] if (fixture == 0.0f)
                        sigma = SharedCloudExtinction(receiver + toSun * t);
                    else
                        sigma = fixture == 1.0f ? 0.001f : fixture == 2.0f ? 0.0000001f : 0.0f;
                    tau += sigma * lengthM;
                    ++samples;
                }
            }
            // Пропускание относится к доступному отрезку, ограниченному cap.
            if (fixture == 0.0f && ((uint)VisualFlags.w & 16u) == 0u)
                tau += DiversityHighDepth(receiver, toSun, cap, DiversityHighGroundSteps, samples);
            if (samples == 0)
                traced = ClearGroundShadow(GroundNoSlab);
            else if (isfinite(tau) && tau >= 0.0f)
            {
                traced.tau = tau;
                traced.transmission = exp(-tau);
                traced.samples = samples;
                traced.status = GroundValid;
            }
        }
        if (arm == 0)
            pair.value = traced;
        else
            pair.reference = traced;
    }
    return pair;
}

bool GroundMapDimensions(out uint2 dimensions)
{
    dimensions = 0;
    if (!all(isfinite(Disk)) || Disk.z <= 0.0f || MoonLighting.w != 1.0f ||
        !all(MoonDisk.xy >= 2.0f) || !all(MoonDisk.xy <= float(Count)) || any(MoonDisk.xy != floor(MoonDisk.xy)))
        return false;
    dimensions = (uint2)MoonDisk.xy;
    return dimensions.x <= Count / dimensions.y;
}

float3 GroundReceiver(float2 uv)
{
    const float2 xz = Disk.xy + uv * Disk.z;
    return float3(xz.x, Disk.w, xz.y);
}

OutputRay GroundTraceRecord(float3 receiver, float3 toSun)
{
    const GroundShadowPair pair = TraceGroundShadow(receiver, toSun, MoonDisk.w, MoonLighting.y);
    OutputRay output;
    output.radiance = float4(pair.value.tau, pair.value.transmission, pair.reference.tau, pair.reference.transmission);
    output.transmission = float4(pair.value.samples, pair.reference.samples, pair.value.status, pair.reference.status);
    output.solar = float4(receiver, 0.0f);
    output.interval = float4(toSun, 0.0f);
    return output;
}

[numthreads(32,1,1)]
void ProbeGroundShadow(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= 8 || id.x >= Count)
        return;
    const float2 uv = (float2(id.x % 4, id.x / 4) + 1.0f) / float2(5.0f, 3.0f);
    Outputs[3 * Count + id.x] = GroundTraceRecord(GroundReceiver(uv), normalize(Inputs[0].sun.xyz));
}

[numthreads(32,1,1)]
void BuildGroundShadow(uint3 id : SV_DispatchThreadID)
{
    uint2 dimensions;
    if (!GroundMapDimensions(dimensions) || id.x >= dimensions.x * dimensions.y)
        return;
    const uint2 pixel = uint2(id.x % dimensions.x, id.x / dimensions.x);
    const float2 uv = (float2(pixel) + 0.5f) / float2(dimensions);
    Outputs[Count + id.x] = GroundTraceRecord(GroundReceiver(uv), normalize(Inputs[0].sun.xyz));
}

OutputRay GroundMapCell(uint2 cell, uint width)
{
    return Outputs[Count + cell.y * width + cell.x];
}

GroundShadow LookupGroundShadow(float3 receiver)
{
    uint2 dimensions;
    if (!GroundMapDimensions(dimensions))
        return ClearGroundShadow(GroundInvalid);
    const float2 cell = (receiver.xz - Disk.xy) / Disk.z * float2(dimensions) - 0.5f;
    if (!all(cell >= 0.0f) || !all(cell <= float2(dimensions - 1)))
        return ClearGroundShadow(GroundOutside);
    const uint2 lower = (uint2)floor(cell);
    const uint2 upper = min(lower + 1, dimensions - 1);
    const float2 weight = cell - float2(lower);
    const OutputRay a = GroundMapCell(lower, dimensions.x);
    const OutputRay b = GroundMapCell(uint2(upper.x, lower.y), dimensions.x);
    const OutputRay c = GroundMapCell(uint2(lower.x, upper.y), dimensions.x);
    const OutputRay d = GroundMapCell(upper, dimensions.x);
    const float status = max(max(a.transmission.z, b.transmission.z), max(c.transmission.z, d.transmission.z));
    if (status != float(GroundValid))
        return ClearGroundShadow((uint)status);
    const float tau = lerp(lerp(a.radiance.x, b.radiance.x, weight.x), lerp(c.radiance.x, d.radiance.x, weight.x), weight.y);
    if (!isfinite(tau) || tau < 0.0f)
        return ClearGroundShadow(GroundInvalid);
    GroundShadow result = ClearGroundShadow(GroundValid);
    result.tau = tau;
    result.transmission = exp(-tau);
    return result;
}

bool GroundFlatHit(float3 viewRay, out float3 receiver)
{
    receiver = 0.0f;
    const float3 camera = CameraPosition();
    if (viewRay.y >= 0.0f || camera.y < Disk.w || MoonLighting.w != 1.0f)
        return false;
    const float distance = (Disk.w - camera.y) / viewRay.y;
    receiver = camera + viewRay * distance;
    receiver.y = Disk.w;
    return all(isfinite(receiver));
}

OutputRay EmptyGroundDiagnostic(bool ground, uint status)
{
    OutputRay output = (OutputRay)0;
    output.radiance.w = ground ? 1.0f : 0.0f;
    output.transmission.w = 1.0f;
    output.solar.w = float(status);
    output.interval.z = 1.0f;
    return output;
}

float3 AttenuateGroundSolar(InputRay solar, RayPoint sphericalHit, float3 viewRay, float3 toSun,
                            float3 unattenuated, float3 viewT, out OutputRay diagnostic)
{
    const float3 p = sphericalHit.axis * sphericalHit.parameter;
    const float mu = dot(normalize(float3(p.x, solar.planet.x + solar.planet.z + p.y, p.z)), toSun);
    float3 receiver;
    const bool flat = GroundFlatHit(viewRay, receiver);
    GroundShadow applied = ClearGroundShadow(!flat ? GroundInvalid : mu <= 0.0f ? GroundHorizon : GroundDisabled);
    GroundShadow reference = ClearGroundShadow(GroundDisabled);
    if (flat && mu > 0.0f)
    {
        const float mode = MoonDisk.z;
        if (mode == 2.0f)
            applied = LookupGroundShadow(receiver);
        else if (mode != 0.0f && mode != 1.0f && mode != 3.0f)
            applied = ClearGroundShadow(GroundInvalid);

        const float directSteps = mode == 1.0f ? MoonDisk.w : mode == 3.0f ? MoonLighting.y : 0.0f;
        [branch] if (directSteps > 0.0f || MoonLighting.y > 0.0f)
        {
            const GroundShadowPair trace = TraceGroundShadow(receiver, toSun, directSteps, MoonLighting.y);
            reference = trace.reference;
            if (directSteps > 0.0f)
                applied = trace.value;
        }
    }
    float3 attenuated = unattenuated;
    if (applied.status == GroundValid && applied.transmission < 1.0f)
        attenuated = unattenuated * applied.transmission;
    diagnostic.radiance = float4(unattenuated * viewT, 1.0f);
    diagnostic.transmission = float4(attenuated * viewT, applied.transmission);
    diagnostic.solar = float4(receiver, float(applied.status));
    diagnostic.interval = float4(applied.tau, reference.tau, reference.transmission, mu);
    return attenuated;
}
