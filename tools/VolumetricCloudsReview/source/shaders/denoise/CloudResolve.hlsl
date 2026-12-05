#include "CloudSampling.hlsli"

struct HistorySample
{
    float4 L, T;
    float4 moments;     // E[Y], E[Y²], E[cloud T], E[cloud T²]
    uint4 state;       // age, generation, valid, reset
};

struct FramePlane
{
    float4 radiance, transmission, solar, interval;
};

struct ResolvedSample
{
    float4 L, T, color, metrics;
    uint4 state;
};

cbuffer ResolveOptions : register(b0)
{
    uint Width, Height, Mode, Generation;
    uint Reset, Panorama, Fault, Padding;
    float4 LowBounds;   // низ/верх и cap в км, высота камеры в км
    float4 HighBounds;  // низ/верх и cap в км
};

StructuredBuffer<MediumSample> Raw : register(t0);
StructuredBuffer<HistorySample> Previous : register(t1);
StructuredBuffer<FramePlane> Frame : register(t2);
RWStructuredBuffer<HistorySample> Next : register(u0);
RWStructuredBuffer<ResolvedSample> Result : register(u1);

bool ValidSignal(float3 L, float3 T)
{
    return all(isfinite(L)) && all(L >= 0.0f) &&
        all(isfinite(T)) && all(T >= 0.0f) && all(T <= 1.0f);
}

float2 SignalVariance(float4 moments)
{
    return max(moments.yw - moments.xz * moments.xz, 0.0f);
}

[numthreads(8, 8, 1)]
void ResolveTemporal(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= Width || id.y >= Height)
        return;
    const uint index = id.y * Width + id.x;
    const MediumSample raw = Raw[index];
    HistorySample value = (HistorySample)0;
    value.state = uint4(0u, Generation, 0u, 1u);
    if (ValidSignal(raw.L.xyz, raw.T.xyz) && all(isfinite(raw.layers)) &&
        all(isfinite(raw.boundary)) && isfinite(raw.L.w) && raw.L.w >= 0.0f)
    {
        const float Y = dot(raw.L.xyz, float3(0.2126f, 0.7152f, 0.0722f));
        const float cloudT = exp(-raw.L.w);
        value.L = float4(raw.L.xyz, cloudT);
        value.T = raw.T;
        value.moments = float4(Y, Y * Y, cloudT, cloudT * cloudT);
        value.state = uint4(1u, Generation, 1u, 1u);
        [branch] if (Mode >= 2u && Reset == 0u)
        {
            HistorySample prior = Previous[index];
            if (Fault == 1u)
                prior.state.y ^= 0x80000000u;
            if (Fault == 2u)
                prior.state.x = 0xffffffffu;
            if (prior.state.y == Generation && prior.state.z == 1u && prior.state.x > 0u &&
                prior.state.x < 0x1000000u && ValidSignal(prior.L.xyz, prior.T.xyz) &&
                all(isfinite(prior.moments)) && isfinite(prior.L.w) &&
                prior.L.w >= 0.0f && prior.L.w <= 1.0f && prior.T.w == raw.T.w)
            {
                value.state.x = prior.state.x + 1u;
                value.state.w = 0u;
                const uint depth = Mode == 2u ? value.state.x : min(value.state.x, 8u);
                const float alpha = rcp(float(depth));
                value.L = lerp(prior.L, value.L, alpha);
                value.T = lerp(prior.T, value.T, alpha);
                value.moments = lerp(prior.moments, value.moments, alpha);
            }
        }
    }
    Next[index] = value;
}

uint LayerMask(float4 layers)
{
    return (layers.z > 0.001f ? 1u : 0u) | (layers.w > 0.001f ? 2u : 0u);
}

float DepthWeight(float4 center, float4 neighbor, uint layers)
{
    float weight = 1.0f;
    if ((layers & 1u) != 0u)
        weight *= saturate(1.0f - abs(center.x - neighbor.x) / max(0.10f, center.x * 0.06f));
    if ((layers & 2u) != 0u)
        weight *= saturate(1.0f - abs(center.y - neighbor.y) / max(0.15f, center.y * 0.05f));
    return weight;
}

float2 CloudSupport(float4 bounds, float rayY, float rayEnd)
{
    const float cap = min(rayEnd,bounds.z);
    const float2 heights = bounds.xy - LowBounds.w;
    if (abs(rayY) < 1e-6f)
        return heights.x <= 0.0f && heights.y >= 0.0f ? float2(0.0f,cap) : 0.0f;
    const float2 ends = heights / rayY;
    return clamp(float2(min(ends.x,ends.y),max(ends.x,ends.y)),0.0f,cap);
}

bool SupportsOverlap(float2 a, float2 b)
{
    return min(a.y,b.y) > max(a.x,b.x);
}

[numthreads(8, 8, 1)]
void ResolveSpatial(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= Width || id.y >= Height)
        return;
    const int2 pixel = int2(id.xy);
    const uint index = id.y * Width + id.x;
    const MediumSample center = Raw[index];
    HistorySample estimate = Previous[index];
    const uint layers = LayerMask(center.layers);
    if (estimate.state.z == 1u && layers != 0u)
    {
        const uint rayPlane = 4u * Width * Height;
        const float rayY = normalize(Frame[rayPlane + index].interval.xyz).y;
        const float2 lowSupport = CloudSupport(LowBounds,rayY,center.boundary.w);
        const float2 highSupport = CloudSupport(HighBounds,rayY,center.boundary.w);
        const float2 variance = SignalVariance(estimate.moments);
        const float alpha = Mode == 1u ? 0.40f : estimate.state.x < 4u ? 0.23f :
            0.45f * saturate(sqrt(variance.y) / 0.07f +
                sqrt(variance.x) / max(0.002f, 0.12f * estimate.moments.x));
        const float strength = layers == 3u ? alpha * 0.35f : alpha;
        float4 L = estimate.L, T = estimate.T;
        float sum = 1.0f;
        [unroll] for (int y = -1; y <= 1; ++y)
        {
            [unroll] for (int x = -1; x <= 1; ++x)
            {
                const int2 offset = int2(x,y);
                const int2 tap = pixel + offset;
                if ((x == 0 && y == 0) || any(tap < 0) || any(tap >= int2(Width, Height)))
                    continue;
                const uint neighborIndex = uint(tap.y) * Width + uint(tap.x);
                const MediumSample raw = Raw[neighborIndex];
                const HistorySample neighbor = Previous[neighborIndex];
                if (neighbor.state.z != 1u || raw.T.w != center.T.w || LayerMask(raw.layers) != layers)
                    continue;
                const float neighborY = normalize(Frame[rayPlane + neighborIndex].interval.xyz).y;
                if (((layers & 1u) != 0u && !SupportsOverlap(lowSupport,CloudSupport(LowBounds,neighborY,raw.boundary.w))) ||
                    ((layers & 2u) != 0u && !SupportsOverlap(highSupport,CloudSupport(HighBounds,neighborY,raw.boundary.w))))
                    continue;
                const float limit = center.T.w != 0.0f ? 0.065f : 0.12f;
                const float opacity = saturate(1.0f - abs(estimate.L.w - neighbor.L.w) / limit);
                const float endpoint = center.T.w == 0.0f ? 1.0f :
                    saturate(1.0f - abs(center.boundary.w - raw.boundary.w) / max(0.025f, center.boundary.w * 0.02f));
                const float weight = strength * (x == 0 || y == 0 ? 1.0f : 0.5f) *
                    endpoint * opacity * opacity * DepthWeight(center.layers, raw.layers, layers);
                L += weight * neighbor.L;
                T.xyz += weight * neighbor.T.xyz;
                sum += weight;
            }
        }
        estimate.L = L / sum;
        estimate.T.xyz = T.xyz / sum;
    }
    Next[index] = estimate;
}

[numthreads(8, 8, 1)]
void ComposeResolved(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= Width || id.y >= Height)
        return;
    const uint index = id.y * Width + id.x;
    const uint count = Width * Height;
    const MediumSample raw = Raw[index];
    const HistorySample estimate = Previous[index];
    float3 color = estimate.L.xyz + estimate.T.xyz * raw.boundary.xyz;
    if (Panorama != 0u)
    {
        // Эти лучи дисков и звёзд уже ослаблены вдоль собственных направлений.
        color += Frame[count + index].radiance.xyz + Frame[2u * count + index].radiance.xyz +
            Frame[3u * count + index].radiance.xyz;
    }
    ResolvedSample result;
    result.L = estimate.L;
    result.T = estimate.T;
    result.color = float4(color, 1.0f);
    result.metrics = float4(SignalVariance(estimate.moments), raw.layers.xy);
    result.state = estimate.state;
    Result[index] = result;
}
