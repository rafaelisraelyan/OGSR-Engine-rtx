#include "AtmosphereTransportSky.hlsl"

cbuffer ApOptions : register(b4)
{
    float4 FogExtinction;
    float4 FogSource;
    float4 BaseEmission;
};
static const float FirstDepth = 0.025f;
static const float LastDepth = 48.0f;

struct ApIntegral
{
    float3 tau;
    float3 light;
};

float3 StableLoss(float3 x)
{
    const float3 series = x * (1.0f + x * (-0.5f + x * (1.0f/6.0f - x/24.0f)));
    const float3 ordinary = 1.0f-exp(-x);
    return float3(x.x < 0.01f ? series.x : ordinary.x,
                  x.y < 0.01f ? series.y : ordinary.y,
                  x.z < 0.01f ? series.z : ordinary.z);
}

void ApSpan(InputRay a, float3 raw, float3 sun, float2 phase, float lo, float hi,
            bool denseAtStart, inout ApIntegral sum)
{
    float previous = lo;
    [loop] for (uint i = 1; i <= ViewSteps && hi > lo; ++i)
    {
        const float edge = SampleEdge(lo, hi, float(i)/ViewSteps, denseAtStart);
        const float ds = edge-previous;
        const RayPoint location = PointAt(raw, 0.5f*(edge+previous));
        const float3 displacement = location.axis*location.parameter;
        const float3 rho = Densities(a, displacement);
        const float3 rayleigh = a.rayleigh.xyz*rho.x;
        const float3 mie = a.mie.x*a.mie.y*rho.y;
        const float3 sigma = Extinction(a, rho) + FogExtinction.xyz;
        float3 source = BaseEmission.xyz + FogSource.xyz;
        if (any(rayleigh+mie > 0.0f))
        {
            const float3 primary = (rayleigh*phase.x+mie*phase.y)*DirectIncident(a, location, sun);
            const float3 higher = BaseEmission.w == 0.0f
                ? (rayleigh+mie)*MultipleIncident(a, displacement, sun) : 0.0f;
            source += (primary+higher)*a.irradiance.xyz;
        }
        // Обе среды участвуют в одном экспоненциальном затухании каждого узла.
        sum.light += exp(-sum.tau)*CellIntegral(sigma, ds)*source;
        sum.tau += sigma*ds;
        previous = edge;
    }
}

OutputRay ApOutput(ApIntegral value, float exit, bool blocked, float status)
{
    OutputRay outRay;
    outRay.radiance = float4(value.light, exit);
    outRay.transmission = float4(exp(-value.tau), blocked ? 0.0f : 1.0f);
    outRay.solar = float4(value.tau, 0.0f);
    outRay.interval = float4(StableLoss(value.tau), status);
    return outRay;
}

void ApRegion(InputRay a, float3 raw, float3 direction, float3 sun, float2 phase,
              float lo, float hi, inout ApIntegral sum)
{
    const float pivot = clamp(-RadialDot(a, 0.0f, direction), lo, hi);
    ApSpan(a, raw, sun, phase, lo, pivot, false, sum);
    ApSpan(a, raw, sun, phase, pivot, hi, true, sum);
}

OutputRay EvaluateAp(InputRay origin, float3 raw, float lengthKm)
{
    ApIntegral sum = (ApIntegral)0;
    if (!ValidRay(origin) || origin.planet.z > origin.planet.y || !(lengthKm >= 0.0f) ||
        !isfinite(lengthKm) || any(FogExtinction.xyz < 0.0f) || any(FogSource.xyz < 0.0f) ||
        !all(isfinite(FogExtinction.xyz)) || !all(isfinite(FogSource.xyz)) ||
        any(BaseEmission.xyz < 0.0f) || !all(isfinite(BaseEmission.xyz)))
        return ApOutput(sum, 0.0f, true, 2.0f);
    if (lengthKm == 0.0f)
        return ApOutput(sum, 0.0f, false, 1.0f);
    const float3 direction = normalize(raw), sun = normalize(origin.sun.xyz);
    const float2 phase = PhasePair(dot(direction, sun), origin.sun.w);
    const Segment span = BoundedSegment(origin, (RayPoint)0, raw, lengthKm).span;
    // Границы ночной половины цилиндра отделяют скачок прямого источника.
    const float alignment = dot(direction, sun);
    const float3 projected = direction-sun*alignment;
    const float radius = origin.planet.x+origin.planet.z;
    const float radialSun = radius*sun.y;
    const float c = RadialDelta(origin, 0.0f, 0.0f)-radialSun*radialSun;
    float t0, t1;
    float begin = span.entry;
    if (Roots(dot(projected, projected), radius*projected.y, c, t0, t1))
    {
        if (begin < t0 && t0 < span.exit && radialSun+t0*alignment < 0.0f)
        {
            ApRegion(origin, raw, direction, sun, phase, begin, t0, sum);
            begin = t0;
        }
        if (begin < t1 && t1 < span.exit && radialSun+t1*alignment < 0.0f)
        {
            ApRegion(origin, raw, direction, sun, phase, begin, t1, sum);
            begin = t1;
        }
    }
    ApRegion(origin, raw, direction, sun, phase, begin, span.exit, sum);
    return ApOutput(sum, span.exit, span.ground, 1.0f);
}

float SliceDepth(uint slice)
{
    if (slice == 0)
        return 0.0f;
    return FirstDepth*exp2(log2(LastDepth/FirstDepth)*float(slice-1)/(SkyWidth-2));
}

float3 ApDirection(uint row)
{
    const float u = (float(row)+0.5f)/SkyHeight;
    return DirectionAt(lerp(0.012f, 0.42f, u), lerp(-1.2f, 1.2f, u));
}

[numthreads(8, 8, 1)]
void BakeAp(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= SkyWidth || id.y >= SkyHeight)
        return;
    const OutputRay v = EvaluateAp(Inputs[0], ApDirection(id.y), SliceDepth(id.x));
    WriteSky[uint3(id.xy, 0)] = v.radiance;
    WriteSky[uint3(id.xy, 1)] = float4(v.solar.xyz, v.interval.w * v.transmission.w);
}

OutputRay AtlasAp(InputRay a, uint row, float depth)
{
    const float3 direction = ApDirection(row);
    if (depth <= FirstDepth || depth > LastDepth)
        return EvaluateAp(a, direction, depth);
    const float knot = 1.0f+(SkyWidth-2)*log2(depth/FirstDepth)/log2(LastDepth/FirstDepth);
    const uint i = min(uint(knot), SkyWidth-2);
    const float t = saturate((depth-SliceDepth(i))/(SliceDepth(i+1)-SliceDepth(i)));
    const float4 first = Sky.Load(int4(i, row, 1, 0));
    const float4 second = Sky.Load(int4(i+1, row, 1, 0));
    if (first.w != 1.0f || second.w != 1.0f)
        return EvaluateAp(a, direction, depth);
    const float3 left = Sky.Load(int4(i, row, 0, 0)).xyz;
    const float3 right = Sky.Load(int4(i+1, row, 0, 0)).xyz;
    const float3 delta = second.xyz-first.xyz;
    const float3 weight = StableLoss(t*delta)/max(StableLoss(delta), 1.17549435e-38f);
    const float3 ratio = float3(delta.x > 1e-8f ? weight.x : t,
                               delta.y > 1e-8f ? weight.y : t,
                               delta.z > 1e-8f ? weight.z : t);
    ApIntegral value;
    value.tau = lerp(first.xyz, second.xyz, t);
    value.light = lerp(left, right, ratio);
    return ApOutput(value, min(depth, BoundedSegment(a, (RayPoint)0, direction, depth).span.exit), false, 1.0f);
}

float3 Background(uint pixelX, uint pixelY)
{
    return (pixelX / 8 + pixelY / 8) % 2 ? float3(.4f,.16f,.055f) : float3(.13f,.19f,.26f);
}

OutputRay ApFrame(uint lane, bool useAtlas)
{
    const InputRay a = Inputs[0];
    const uint x = lane % FrameWidth, y = lane / FrameWidth;
    const uint row = x*SkyHeight/FrameWidth;
    if (y < FrameHeight/4)
        return EvaluateAp(a, ApDirection(row), 1e30f);
    const float depth = y < FrameHeight/2 ? 0.02f + 2.0f*float(x)/FrameWidth :
        0.9f + 39.0f*float(x)/FrameWidth;
    OutputRay value;
    if (useAtlas)
        value = AtlasAp(a, row, depth);
    else
        value = EvaluateAp(a, ApDirection(row), depth);
    value.radiance.xyz += value.transmission.xyz*Background(x, y);
    return value;
}

[numthreads(32, 1, 1)]
void DirectAp(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= Count)
        return;
    const uint pixels = FrameWidth*FrameHeight;
    if (id.x < pixels)
    {
        Outputs[id.x] = ApFrame(id.x, false);
        return;
    }
    const InputRay a = Inputs[1+id.x-pixels];
    Outputs[id.x] = EvaluateAp(a, a.view.xyz, a.planet.w);
}

[numthreads(32, 1, 1)]
void TwilightAp(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= Count)
        return;
    const InputRay a = Inputs[id.x];
    Outputs[Offset+id.x] = EvaluateAp(a, a.view.xyz, a.planet.w);
}

[numthreads(32, 1, 1)]
void LookupAp(uint3 id : SV_DispatchThreadID)
{
    if (id.x < FrameWidth*FrameHeight)
        Outputs[Offset+id.x] = ApFrame(id.x, true);
}

[numthreads(1, 1, 1)]
void ComposeAp(uint3 id : SV_DispatchThreadID)
{
    const InputRay a = Inputs[0];
    const float3 d = float3(0.0f,1.0f,0.0f);
    const OutputRay front = EvaluateAp(a, d, 2.0f);
    const OutputRay full = EvaluateAp(a, d, 5.0f);
    InputRay shifted = a;
    shifted.planet.z += 2.0f;
    const OutputRay back = EvaluateAp(shifted, d, 3.0f);
    const float3 B = float3(.23f,.31f,.43f);
    const float3 P = float3(.7f,.2f,.09f);
    const float3 E = float3(.11f,.05f,.13f);
    const float coverage = .35f;
    const float3 behind = back.radiance.xyz + back.transmission.xyz*B;
    const float3 ordered = front.radiance.xyz + front.transmission.xyz*back.radiance.xyz;
    const float3 t = front.transmission.xyz*back.transmission.xyz;
    OutputRay proof = (OutputRay)0;
    proof.radiance = float4(ordered, 1.0f);
    proof.transmission = float4(t, 1.0f);
    proof.solar = float4(full.radiance.xyz, 1.0f);
    proof.interval = float4(full.transmission.xyz, 1.0f);
    Outputs[Offset] = proof;
    proof.radiance.xyz = front.radiance.xyz + front.transmission.xyz*(coverage*P+(1.0f-coverage)*behind);
    proof.transmission.xyz = full.radiance.xyz + full.transmission.xyz*B + front.transmission.xyz*E;
    proof.solar.xyz = full.radiance.xyz + full.transmission.xyz*B;
    proof.interval.xyz = behind;
    Outputs[Offset+1] = proof;
}
