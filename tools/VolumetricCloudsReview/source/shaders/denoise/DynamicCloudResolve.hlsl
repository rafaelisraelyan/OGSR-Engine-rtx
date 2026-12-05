#include "CloudSampling.hlsli"

struct HistorySample
{
    float4 L, T;
    float4 moments;
    uint4 state;      // возраст, generation, valid, номер кадра
    float4 layers;   // средние глубины и оптические толщины low/high
    float4 guide;    // конец луча, разброс low/high, масса истории
    float4 ray;      // направление текущего луча и вес предыдущих кадров
    float4 previousUV;
    uint4 diagnostic; // причины отказа, число taps, слои, резерв
};

struct FramePlane
{
    float4 radiance, transmission, solar, interval;
};

struct ResolvedSample
{
    float4 L, T, color, metrics;
    uint4 state;
    float4 previousUV, debug;
    uint4 diagnostic;
};

cbuffer ResolveOptions : register(b0)
{
    uint Width, Height, Mode, Generation;
    uint Reset, Panorama, Fault, Padding;
    float4 LowBounds, HighBounds;
};

cbuffer MotionOptions : register(b1)
{
    float4 PreviousRight, PreviousUp, PreviousForward;
    float4 CameraDelta, LowWindDelta, HighWindDelta;
    float4 PreviousLowBounds, Changes; // секунды, изменение погоды, света
    uint Reprojection, Policy, Ordinal, Stationary;
};

StructuredBuffer<MediumSample> Raw : register(t0);
StructuredBuffer<HistorySample> Previous : register(t1);
StructuredBuffer<FramePlane> Frame : register(t2);
RWStructuredBuffer<HistorySample> Next : register(u0);
RWStructuredBuffer<ResolvedSample> Result : register(u1);

static const float Pi = 3.14159265358979323846f;
static const float3 Luminance = float3(0.2126f, 0.7152f, 0.0722f);
static const uint ResetReason = 1u, OutOfView = 2u, Invalid = 4u, Geometry = 8u;
static const uint LayerMismatch = 16u, DepthMismatch = 32u, OpacityMismatch = 64u;
static const uint MixedMotion = 128u, EnvironmentChange = 256u, InvalidRaw = 512u;
static const float MinTau = 0.001f;

bool ValidSignal(float3 L, float3 T)
{
    return all(isfinite(L)) && all(L >= 0.0f) && all(isfinite(T)) && all(T >= 0.0f) && all(T <= 1.0f);
}

bool ValidRaw(MediumSample raw)
{
    return ValidSignal(raw.L.xyz, raw.T.xyz) && isfinite(raw.L.w) && raw.L.w >= 0.0f &&
        (raw.T.w == 0.0f || raw.T.w == 1.0f) && all(isfinite(raw.layers)) && all(raw.layers >= 0.0f) &&
        all(isfinite(raw.boundary)) && all(raw.boundary >= 0.0f);
}

uint LayerMask(float2 tau)
{
    return (tau.x > MinTau ? 1u : 0u) | (tau.y > MinTau ? 2u : 0u);
}

float2 Support(float4 bounds, float cameraHeight, float rayY, float endKm)
{
    float cap = min(bounds.z, endKm);
    const float2 heights = bounds.xy - cameraHeight;
    if (abs(rayY) < 1e-6f)
        return heights.x <= 0.0f && heights.y >= 0.0f ? float2(0, cap) : 0;
    const float2 ends = heights / rayY;
    return clamp(float2(min(ends.x, ends.y), max(ends.x, ends.y)), 0.0f, cap);
}

float2 SupportSpread(float3 ray, float endKm, float4 lowBounds)
{
    const float2 low = Support(lowBounds, lowBounds.w, ray.y, endKm);
    const float2 high = Support(HighBounds, lowBounds.w, ray.y, endKm);
    // Оценка неопределённости интервала, σ равномерной опоры. Это proxy,
    // поскольку r10 экспортирует только первый момент по оптической толщине.
    return float2(low.y - low.x, high.y - high.x) * 0.288675135f;
}

float2 PixelUV(uint2 pixel)
{
    return (float2(pixel) + 0.5f) / float2(Width, Height);
}

bool ProjectPrevious(float3 relative, out float2 uv)
{
    uv = -1.0f;
    if (!all(isfinite(relative)) || dot(relative, relative) <= 1e-12f)
        return false;
    if (Panorama != 0u)
    {
        // Точное соглашение CelestialDirection: азимут в XZ, от +X к +Z.
        const float h = length(relative.xz);
        const float azimuth = atan2(relative.z, relative.x);
        const float elevation = atan2(relative.y, h);
        uv = float2(frac(azimuth / (2.0f * Pi) + 0.5f), (Pi * 0.5f - elevation) / (Pi * 0.75f));
        return h > length(relative) * (0.25f / Height) && uv.y >= 0.0f && uv.y < 1.0f;
    }
    // Инверсия фактического упакованного базиса. Знаменатель определителя
    // сокращается в x/z и y/z, но его знак учитывается при проверке z.
    const float3 right = PreviousRight.xyz * PreviousRight.w;
    const float3 up = PreviousUp.xyz * PreviousUp.w;
    const float3 forward = PreviousForward.xyz;
    const float3 crossRU = cross(right, up);
    const float z = dot(relative, crossRU);
    const float determinant = dot(forward, crossRU);
    if (abs(determinant) <= 1e-8f || z / determinant <= 1e-5f)
        return false;
    uv = float2(dot(relative, cross(up, forward)), -dot(relative, cross(forward, right))) / z * 0.5f + 0.5f;
    return all(uv >= 0.0f) && all(uv < 1.0f);
}

float2 UvDifference(float2 a, float2 b)
{
    float2 d = a - b;
    if (Panorama != 0u)
        d.x -= round(d.x);
    return d;
}

bool TapIndex(int2 tap, out uint index)
{
    index = 0;
    if (Panorama != 0u)
    {
        if (tap.x < 0) tap.x += int(Width);
        if (tap.x >= int(Width)) tap.x -= int(Width);
    }
    if (any(tap < 0) || any(tap >= int2(Width, Height)))
        return false;
    index = uint(tap.y) * Width + uint(tap.x);
    return true;
}

bool ValidHistory(HistorySample sample)
{
    return sample.state.z == 1u && sample.state.y == Generation && sample.state.w == Ordinal - 1u &&
        sample.state.x > 0u && sample.state.x < 0x1000000u && ValidSignal(sample.L.xyz, sample.T.xyz) &&
        sample.L.w >= 0.0f && sample.L.w <= 1.0f && all(isfinite(sample.moments)) &&
        all(isfinite(sample.guide)) && all(sample.guide >= 0.0f) && sample.guide.w >= 1.0f &&
        sample.guide.w <= float(sample.state.x) && all(isfinite(sample.layers)) && all(isfinite(sample.ray.xyz));
}

HistorySample ReadHistory(uint index)
{
    HistorySample sample = Previous[index];
    if (Fault == 1u) sample.state.y ^= 0x80000000u;
    if (Fault == 2u) sample.state.x = 0xffffffffu;
    if (Fault == 4u) sample.L.x = asfloat(0x7fc00000u);
    return sample;
}

float CheckTap(HistorySample prior, HistorySample current, float2 expectedDepth, inout uint reason)
{
    if (!ValidHistory(prior))
    {
        reason |= Invalid;
        return 0;
    }
    if (prior.T.w != current.T.w || (current.T.w != 0.0f &&
        abs(prior.guide.x - current.guide.x) > max(0.04f, current.guide.x * 0.025f) + length(CameraDelta.xyz)))
    {
        reason |= Geometry;
        return 0;
    }
    const uint mask = LayerMask(current.layers.zw);
    if (mask != LayerMask(prior.layers.zw) && max(prior.layers.z + prior.layers.w, current.layers.z + current.layers.w) > .035f)
    {
        reason |= LayerMismatch;
        return 0;
    }
    const float2 opticalConfidence = saturate(1.0f - abs(exp(-prior.layers.zw) - exp(-current.layers.zw)) / .18f);
    const float transmittance = max(max(abs(prior.T.x - current.T.x), abs(prior.T.y - current.T.y)), abs(prior.T.z - current.T.z));
    const float cloudDifference = abs(prior.L.w - current.L.w);
    float weight = saturate(1.0f - max(cloudDifference, transmittance) / .16f);
    if (weight <= 0)
    {
        reason |= OpacityMismatch;
        return 0;
    }
    const float angularPixel = Panorama != 0u ? 2.0f * Pi / Width : 2.0f * PreviousUp.w / Height;
    const float2 spread = sqrt(prior.guide.yz * prior.guide.yz + current.guide.yz * current.guide.yz);
    const float2 tolerance = .025f + expectedDepth * angularPixel + min(spread * 0.6f, expectedDepth * 0.18f);
    const float2 compatibility = saturate(1.0f - abs(prior.layers.xy - expectedDepth) / max(tolerance, 1e-5f));
    const float2 previousLow = Support(PreviousLowBounds, PreviousLowBounds.w, prior.ray.y, prior.guide.x);
    const float2 previousHigh = Support(HighBounds, PreviousLowBounds.w, prior.ray.y, prior.guide.x);
    if (((mask & 1u) != 0u && (expectedDepth.x < previousLow.x - tolerance.x || expectedDepth.x > previousLow.y + tolerance.x)) ||
        ((mask & 2u) != 0u && (expectedDepth.y < previousHigh.x - tolerance.y || expectedDepth.y > previousHigh.y + tolerance.y)))
    {
        reason |= DepthMismatch;
        return 0;
    }
    if ((mask & 1u) != 0u) weight *= compatibility.x * opticalConfidence.x;
    if ((mask & 2u) != 0u) weight *= compatibility.y * opticalConfidence.y;
    if (weight <= 0)
        reason |= DepthMismatch;
    // Меняется и атмосфера между камерой, слоем и концом луча.
    const float endpoint = abs(prior.guide.x - current.guide.x) / max(0.2f, current.guide.x);
    return weight * saturate(1.0f - endpoint * 3.0f) * saturate((dot(prior.ray.xyz, current.ray.xyz) - .92f) / .08f);
}

float NeighbourhoodConfidence(uint2 pixel, HistorySample current, float4 priorL, float4 priorT)
{
    float2 minimum = float2(current.moments.x, current.L.w);
    float2 maximum = minimum;
    const int2 offsets[4] = {int2(-1, 0), int2(1, 0), int2(0, -1), int2(0, 1)};
    [unroll] for (uint i = 0; i < 4; ++i)
    {
        uint index;
        if (!TapIndex(int2(pixel) + offsets[i], index)) continue;
        const MediumSample tap = Raw[index];
        if (!ValidRaw(tap) || tap.T.w != current.T.w || LayerMask(tap.layers.zw) != LayerMask(current.layers.zw)) continue;
        if (tap.T.w != 0.0f && abs(tap.boundary.w - current.guide.x) > max(.04f, current.guide.x * .025f)) continue;
        const float2 signal = float2(dot(tap.L.xyz, Luminance), exp(-tap.L.w));
        minimum = min(minimum, signal);
        maximum = max(maximum, signal);
    }
    const float2 prior = float2(dot(priorL.xyz, Luminance), priorL.w);
    const float2 outside = max(0.0f, max(minimum - prior, prior - maximum));
    const float2 margin = float2(.001f + .15f * current.moments.x, .035f);
    const float3 spectral = abs(priorT.xyz - current.T.xyz);
    const float chroma = length(priorL.xyz - current.L.xyz) / max(.002f, length(current.L.xyz));
    // Ограничиваем общий вес пары L/T, без независимого изменения её компонент.
    return saturate(1.0f - max(outside.x / margin.x, outside.y / margin.y)) *
        saturate(1.0f - max(spectral.x, max(spectral.y, spectral.z)) * 3.0f) * saturate(1.0f - chroma * .5f);
}

[numthreads(8, 8, 1)]
void ResolveTemporal(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= Width || id.y >= Height) return;
    const uint index = id.y * Width + id.x;
    const MediumSample raw = Raw[index];
    HistorySample value = (HistorySample)0;
    value.state = uint4(0u, Generation, 0u, Ordinal);
    value.previousUV = -1.0f;
    uint reason = 0;
    if (!ValidRaw(raw))
    {
        value.diagnostic.x = InvalidRaw;
        Next[index] = value;
        return;
    }
    const float Y = dot(raw.L.xyz, Luminance);
    const float cloudT = exp(-raw.L.w);
    value.L = float4(raw.L.xyz, cloudT);
    value.T = raw.T;
    value.moments = float4(Y, Y * Y, cloudT, cloudT * cloudT);
    value.state = uint4(1u, Generation, 1u, Ordinal);
    value.layers = raw.layers;
    value.ray.xyz = normalize(Frame[4u * Width * Height + index].interval.xyz);
    value.guide = float4(raw.boundary.w, SupportSpread(value.ray.xyz, raw.boundary.w, LowBounds), 1.0f);
    const uint mask = LayerMask(raw.layers.zw);
    value.diagnostic.z = mask;
    if (Reset != 0u || Policy == 0u || Mode == 0u)
    {
        value.diagnostic.x = Reset != 0u ? ResetReason : 0u;
        Next[index] = value;
        return;
    }

    float4 L = 0, T = 0, moments = 0;
    float sum = 0, mass = 0, environment = 1.0f;
    uint age = 0;
    uint taps = 0;
    if (Stationary != 0u)
    {
        const HistorySample prior = ReadHistory(index);
        value.previousUV = PixelUV(id.xy).xyxy;
        if (ValidHistory(prior) && prior.T.w == value.T.w)
        {
            L = prior.L;
            T = prior.T;
            moments = prior.moments;
            mass = prior.guide.w;
            sum = 1.0f;
            age = prior.state.x;
            taps = 1u;
        }
        else reason = Invalid;
    }
    else
    {
        const float3 lowWind = Reprojection == 1u ? 0 : LowWindDelta.xyz;
        const float3 highWind = Reprojection == 1u ? 0 : HighWindDelta.xyz;
        const float3 ray = value.ray.xyz;
        const float3 base = CameraDelta.xyz;
        const float3 lowPoint = base + ray * raw.layers.x - lowWind;
        const float3 highPoint = base + ray * raw.layers.y - highWind;
        float2 uvLow = -1, uvHigh = -1, uv = -1;
        bool lowValid = false, highValid = false;
        if ((mask & 1u) != 0u) lowValid = ProjectPrevious(lowPoint, uvLow);
        if ((mask & 2u) != 0u) highValid = ProjectPrevious(highPoint, uvHigh);
        value.previousUV = float4(uvLow, uvHigh);
        const float highContribution = raw.layers.w / max(raw.layers.z + raw.layers.w, MinTau);
        const bool dominantLow = highContribution < .5f;
        bool inside = dominantLow ? lowValid : highValid;
        uv = dominantLow ? uvLow : uvHigh;
        if (mask == 0u)
        {
            const float distance = raw.T.w != 0.0f ? raw.boundary.w : max(8.0f, min(raw.boundary.w, 48.0f));
            inside = ProjectPrevious(base + ray * distance, uv);
        }
        const float ambiguity = mask == 3u ? min(highContribution, 1.0f - highContribution) * 2.0f : 0.0f;
        float agreement = 1.0f;
        if (Reprojection == 2u) agreement = 1.0f - .65f * ambiguity;
        if (Reprojection == 3u && ambiguity > .3f)
        {
            if (lowValid && highValid)
            {
                const float2 difference = UvDifference(uvHigh, uvLow);
                const float separation = length(difference * float2(Width, Height));
                agreement = 1.0f - ambiguity * saturate(separation / 1.75f);
                if (separation <= 1.0f)
                {
                    uv = uvLow + difference * highContribution;
                    if (Panorama != 0u) uv.x = frac(uv.x);
                }
                if (separation > 2.5f && ambiguity > .75f) agreement = 0.0f;
            }
            else agreement = 1.0f - ambiguity;
            if (agreement < .5f) reason |= MixedMotion;
        }
        environment = saturate(1.0f - Changes.y * 6.0f - Changes.z * 12.0f - abs(base.y) * 1.5f);
        if (environment <= 0.0f) reason |= EnvironmentChange;
        const float2 expectedDepth = float2(length(lowPoint), length(highPoint));
        if (inside && agreement > 0.0f && environment > 0.0f)
        {
            const float2 position = uv * float2(Width, Height) - 0.5f;
            const int2 pixel = int2(floor(position));
            const float2 fraction = frac(position);
            [unroll] for (uint i = 0; i < 4; ++i)
            {
                const int2 offset = int2(i & 1u, i >> 1u);
                uint tap;
                if (!TapIndex(pixel + offset, tap)) continue;
                const HistorySample prior = ReadHistory(tap);
                const float2 bilinear = lerp(1.0f - fraction, fraction, float2(offset));
                const float weight = bilinear.x * bilinear.y * CheckTap(prior, value, expectedDepth, reason);
                // Умножение NaN на нулевой вес оставляет NaN.
                if (weight <= 0.0f) continue;
                L += prior.L * weight;
                T += prior.T * weight;
                moments += prior.moments * weight;
                mass += prior.guide.w * weight;
                age = max(age, prior.state.x);
                sum += weight;
                ++taps;
            }
            const float movement = length(UvDifference(uv, PixelUV(id.xy)) * float2(Width, Height));
            environment *= agreement / (1.0f + movement * .08f);
        }
        else if (!inside) reason |= OutOfView;
    }
    if (sum > 1e-5f)
    {
        L /= sum;
        T /= sum;
        moments /= sum;
        const float step = max(Changes.x, 1.0f / 240.0f);
        const float fixedWeight = min(exp2(-step / .16f), float(age) / (float(age) + 1.0f));
        if (Policy == 1u)
            value.ray.w = fixedWeight * saturate(sum) * environment;
        else
        {
            float previousMass = mass / sum;
            if (Stationary == 0u)
            {
                const float confidence = saturate(sum) * environment * NeighbourhoodConfidence(id.xy, value, L, T);
                previousMass = confidence >= .1f ? min(previousMass, .28f / step) * confidence : 0;
            }
            value.guide.w = 1.0f + previousMass;
            value.ray.w = previousMass / value.guide.w;
        }
        if (value.ray.w > 0.0f)
        {
            value.state.x = age + 1u;
            value.L = lerp(value.L, L, value.ray.w);
            value.L.w = saturate(value.L.w);
            value.T.xyz = saturate(lerp(value.T.xyz, T.xyz, value.ray.w));
            value.moments = lerp(value.moments, moments, value.ray.w);
        }
    }
    value.diagnostic.xy = uint2(reason, taps);
    Next[index] = value;
}

[numthreads(8, 8, 1)]
void ResolveSpatial(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= Width || id.y >= Height) return;
    const uint index = id.y * Width + id.x;
    HistorySample value = Previous[index];
    if (value.state.z == 1u && value.ray.w < .45f && value.diagnostic.z != 0u)
    {
        float4 L = value.L, T = value.T;
        float sum = 1.0f;
        const int2 offsets[4] = {int2(-1, 0), int2(1, 0), int2(0, -1), int2(0, 1)};
        [unroll] for (uint i = 0; i < 4; ++i)
        {
            uint tap;
            if (!TapIndex(int2(id.xy) + offsets[i], tap)) continue;
            const HistorySample other = Previous[tap];
            if (other.state.z != 1u || other.T.w != value.T.w || other.diagnostic.z != value.diagnostic.z) continue;
            if (value.T.w != 0 && abs(other.guide.x - value.guide.x) > max(.04f, value.guide.x * .025f)) continue;
            const float edge = saturate(1.0f - abs(other.L.w - value.L.w) / .075f);
            const float2 depth = abs(other.layers.xy - value.layers.xy) / max(.05f, .20f * (value.guide.yz + other.guide.yz));
            const float layers = saturate(1.0f - max(depth.x, depth.y));
            const float weight = .20f * edge * edge * layers * (1.0f - value.ray.w);
            L += weight * other.L;
            T += weight * other.T;
            sum += weight;
        }
        value.L = L / sum;
        value.L.w = saturate(value.L.w);
        value.T.xyz = saturate(T.xyz / sum);
    }
    Next[index] = value;
}

[numthreads(8, 8, 1)]
void ComposeResolved(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= Width || id.y >= Height) return;
    const uint index = id.y * Width + id.x;
    const uint count = Width * Height;
    const MediumSample raw = Raw[index];
    const HistorySample estimate = Previous[index];
    ResolvedSample result = (ResolvedSample)0;
    result.L = estimate.L;
    result.T = estimate.T;
    const float3 boundary = all(isfinite(raw.boundary.xyz)) ? max(0, raw.boundary.xyz) : 0;
    if (estimate.state.z == 0u)
    {
        const FramePlane fresh = Frame[index];
        const float3 native = fresh.radiance.xyz + fresh.solar.xyz;
        if (ValidSignal(native, fresh.transmission.xyz))
        {
            result.T = fresh.transmission;
            const float cloudT = isfinite(fresh.solar.w) ? exp(-max(0, fresh.solar.w)) : 1.0f;
            result.L = float4(max(0, native - result.T.xyz * boundary), cloudT);
        }
        else
        {
            result.L = float4(0, 0, 0, 1);
            result.T = float4(1, 1, 1, 0);
        }
    }
    float3 color = result.L.xyz + result.T.xyz * boundary;
    if (Panorama != 0u)
        color += Frame[count + index].radiance.xyz + Frame[2u * count + index].radiance.xyz + Frame[3u * count + index].radiance.xyz;
    result.color = float4(color, 1.0f);
    result.metrics = float4(max(estimate.moments.yw - estimate.moments.xz * estimate.moments.xz, 0), estimate.layers.xy);
    result.state = estimate.state;
    result.previousUV = estimate.previousUV;
    result.debug = float4(estimate.ray.w, estimate.guide.w, estimate.guide.yz);
    result.diagnostic = estimate.diagnostic;
    Result[index] = result;
}
