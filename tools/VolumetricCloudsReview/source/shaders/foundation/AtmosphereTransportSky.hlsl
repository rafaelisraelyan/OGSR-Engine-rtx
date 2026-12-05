#include "AtmosphereTransport.hlsl"

Texture2D<float4> Multiple : register(t2);
Texture2DArray<float4> Sky : register(t3);
RWTexture2DArray<float4> WriteSky : register(u3);

cbuffer SkyOptions : register(b3)
{
    uint SkyWidth;
    uint SkyHeight;
    uint FrameWidth;
    uint FrameHeight;
};

float3 MultipleIncident(InputRay a, float3 displacement, float3 sun)
{
    const float3 radial = float3(displacement.x, a.planet.x+a.planet.z+displacement.y, displacement.z);
    const float mu = clamp(dot(normalize(radial), sun), -1.0f, 1.0f);
    const float u = 0.5f + 0.5f * sign(mu) * sqrt(abs(mu));
    const float v = sqrt(saturate(Height(a, displacement) / a.planet.y));
    const float2 size = float2(MsWidth, MsHeight);
    return Multiple.SampleLevel(LutSampler, (0.5f+float2(u,v)*(size-1.0f))/size, 0).xyz;
}

struct TransportIntegral
{
    float3 tau;
    float3 single;
    float3 multiple;
};

void TransportSpan(InputRay a, float3 raw, float3 sun, float2 phase,
    float lo, float hi, bool denseAtStart, inout TransportIntegral sum)
{
    float previous = lo;
    [loop] for (uint i = 1; i <= ViewSteps && hi > lo; ++i)
    {
        const float edge = SampleEdge(lo, hi, float(i) / ViewSteps, denseAtStart);
        const float ds = edge - previous;
        const RayPoint location = PointAt(raw, 0.5f * (previous + edge));
        const float3 displacement = location.axis * location.parameter;
        const float3 rho = Densities(a, displacement);
        const float3 rayleigh = a.rayleigh.xyz * rho.x;
        const float3 mie = a.mie.x * a.mie.y * rho.y;
        const float3 sigma = Extinction(a, rho);
        const float3 stepWeight = exp(-sum.tau) * CellIntegral(sigma, ds);
        sum.single += stepWeight * (rayleigh * phase.x + mie * phase.y) * DirectIncident(a, location, sun);
        sum.multiple += stepWeight * (rayleigh + mie) * MultipleIncident(a, displacement, sun);
        sum.tau += sigma * ds;
        previous = edge;
    }
}

void TransportRegion(InputRay a, float3 raw, float3 sun, float2 phase,
    float lo, float hi, inout TransportIntegral sum)
{
    const float3 d = normalize(raw);
    const float pivot = clamp(-RadialDot(a, 0.0f, d), lo, hi);
    TransportSpan(a, raw, sun, phase, lo, pivot, false, sum);
    TransportSpan(a, raw, sun, phase, pivot, hi, true, sum);
}

OutputRay TraceSky(InputRay a, float3 raw, Segment span)
{
    const float3 d = normalize(raw), sun = normalize(a.sun.xyz);
    const float2 phase = PhasePair(dot(d, sun), a.sun.w);
    TransportIntegral sum = (TransportIntegral)0;
    if (span.exit > span.entry)
    {
        // Границы цилиндрической тени делят квадратуру. Прямой свет в
        // каждом узле классифицирует принятый BoundedSegment.
        const float3 projected = d - sun * dot(d, sun);
        const float r = a.planet.x + a.planet.z;
        const float rSun = r * sun.y;
        const float c = RadialDelta(a, 0.0f, 0.0f) - rSun * rSun;
        float t0, t1;
        if (Roots(dot(projected, projected), r * projected.y, c, t0, t1))
        {
            t0 = clamp(t0, span.entry, span.exit);
            t1 = clamp(t1, span.entry, span.exit);
            TransportRegion(a, raw, sun, phase, span.entry, t0, sum);
            TransportRegion(a, raw, sun, phase, t0, t1, sum);
            TransportRegion(a, raw, sun, phase, t1, span.exit, sum);
        }
        else
            TransportRegion(a, raw, sun, phase, span.entry, span.exit, sum);
    }
    const float3 transmission = exp(-sum.tau);
    float3 ground = 0.0f;
    if (span.ground)
        ground = transmission * GroundDirect(a, PointAt(raw, span.exit), sun);
    OutputRay value;
    value.radiance = float4(sum.single*a.irradiance.xyz, 0.0f);
    value.solar = float4(sum.multiple*a.irradiance.xyz, 0.0f);
    value.transmission = float4(transmission, span.ground ? 1.0f : 0.0f);
    value.interval = float4(ground*a.irradiance.xyz, 1.0f);
    return value;
}

float3 DirectionAt(float elevation, float azimuth)
{
    const float cosine = cos(elevation);
    return float3(cosine*cos(azimuth), sin(elevation), cosine*sin(azimuth));
}

float3 DirectionAtMu(float mu, float azimuth)
{
    const float tangent = sqrt(max(0.0f, (1.0f-mu)*(1.0f+mu)));
    return float3(tangent*cos(azimuth), mu, tangent*sin(azimuth));
}

[numthreads(8, 8, 1)]
void BakeSky(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= SkyWidth || id.y >= SkyHeight || id.z >= 2)
        return;
    InputRay a = Inputs[0];
    const float2 uv = (0.5f + float2(id.xy))/float2(SkyWidth, SkyHeight);
    const float horizon = ZenithHorizon(a);
    const float limit = id.z == 0 ? 1.0f : -1.0f;
    const float3 raw = DirectionAtMu(lerp(horizon, limit, uv.y*uv.y), Pi*uv.x*uv.x);
    const Segment span = BoundedSegment(a, (RayPoint)0, raw, 1e30f).span;
    OutputRay value = TraceSky(a, raw, span);
    value.interval.w = span.ground == (id.z == 1) ? 1.0f : 0.0f;
    WriteSky[uint3(id.xy, id.z*4)] = value.radiance;
    WriteSky[uint3(id.xy, id.z*4+1)] = value.solar;
    WriteSky[uint3(id.xy, id.z*4+2)] = value.transmission;
    WriteSky[uint3(id.xy, id.z*4+3)] = value.interval;
}

float3 ProbeDirection(InputRay a, uint lane)
{
    if (lane < FrameWidth*FrameHeight)
    {
        // Симметричный панорамный кадр с обеими ветками и одним экспонированием.
        const float azimuth = lerp(-Pi, Pi, (float(lane % FrameWidth)+0.5f)/FrameWidth);
        const float elevation = lerp(Pi/2, -Pi/3, (float(lane / FrameWidth)+0.5f)/FrameHeight);
        return DirectionAt(elevation, azimuth);
    }
    const uint i = lane-FrameWidth*FrameHeight;
    const float horizon = ZenithHorizon(a);
    if (i < 12)
    {
        const float side = i & 1 ? 1.0f : -1.0f;
        const float offset = exp2(float((i/2)%3)) * 0.000025f;
        return DirectionAtMu(horizon + side*offset, i < 6 ? 0.0f : Pi*0.8f);
    }
    if (i < 18)
        return DirectionAtMu(a.sun.y, (float(i)-14.0f)*0.001f);
    return DirectionAt(0.1f, i & 1 ? Pi-0.0001f : -Pi+0.0001f);
}

[numthreads(32, 1, 1)]
void DirectSky(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= Count)
        return;
    const InputRay a = Inputs[0];
    const float3 raw = ProbeDirection(a, id.x);
    const Segment span = BoundedSegment(a, (RayPoint)0, raw, 1e30f).span;
    Outputs[id.x] = TraceSky(a, raw, span);
}

[numthreads(32, 1, 1)]
void LookupSky(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= Count)
        return;
    const InputRay a = Inputs[0];
    const float3 raw = ProbeDirection(a, id.x);
    const bool ground = BoundedSegment(a, (RayPoint)0, raw, 1e30f).span.ground;
    const float azimuth = atan2(abs(raw.z), raw.x);
    const float horizon = ZenithHorizon(a);
    const float relative = (normalize(raw).y - horizon) / ((ground ? -1.0f : 1.0f) - horizon);
    const float2 uv = sqrt(saturate(float2(azimuth/Pi, relative)));
    const float layer = ground ? 4 : 0;
    OutputRay value;
    value.radiance = Sky.SampleLevel(LutSampler, float3(uv, layer), 0);
    value.solar = Sky.SampleLevel(LutSampler, float3(uv, layer+1), 0);
    value.transmission = Sky.SampleLevel(LutSampler, float3(uv, layer+2), 0);
    value.interval = Sky.SampleLevel(LutSampler, float3(uv, layer+3), 0);
    Outputs[Offset+id.x] = value;
}
