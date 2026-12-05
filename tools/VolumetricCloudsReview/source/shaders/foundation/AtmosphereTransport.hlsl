// Все длины в км. Коэффициенты рассеяния и поглощения заданы в км^-1.
#include "AtmosphereLutProbe.hlsl"

cbuffer TransportOptions : register(b2)
{
    uint MsWidth;
    uint MsHeight;
    uint ZenithNodes;
    uint AzimuthNodes;
    uint RowOffset;
    uint GridPadding;
    float GroundAlbedo;
    float MinSeriesDenominator;
};
RWTexture2D<float4> WriteMultiple : register(u2);

float3 UnitSun(float mu)
{
    return float3(sqrt(max(0.0f, (1.0f - mu) * (1.0f + mu))), mu, 0.0f);
}

float2 PhasePair(float c, float g)
{
    c = clamp(c, -1.0f, 1.0f);
    const float hg = (1.0f - g) * (1.0f - g) + 2.0f * g * (1.0f - c);
    return float2(3.0f * (1.0f + c*c) / (16.0f * Pi),
                  (1.0f - g*g) / (4.0f * Pi * hg * sqrt(hg)));
}

float3 DirectIncident(InputRay a, RayPoint location, float3 sun)
{
    const BoundedPath light = BoundedSegment(a, location, sun, 1e30f);
    if (light.span.ground)
        return 0.0f;
    return exp(-TailSample(a, location.axis * location.parameter, light.span.exit));
}

float3 CellIntegral(float3 sigma, float ds)
{
    // Интеграл exp(-sigma*s) от 0 до ds. Ряд избегает вычитания близких FP32.
    const float3 x = sigma * ds;
    const float3 series = 1.0f + x * (-0.5f + x * (1.0f/6.0f - x/24.0f));
    const float3 ratio = (1.0f - exp(-x)) / max(x, 0.01f);
    return ds * float3(x.x < 0.01f ? series.x : ratio.x,
                       x.y < 0.01f ? series.y : ratio.y,
                       x.z < 0.01f ? series.z : ratio.z);
}

struct AngularIntegral
{
    float3 primaryAir;
    float3 primaryGround;
    float3 feedback;
    float3 lost;
    float3 tau;
};

void IntegratePrimarySpan(InputRay a, float3 raw, float3 sun, float2 phase,
                          float lo, float hi, bool denseAtStart, inout AngularIntegral sum)
{
    float previous = lo;
    [loop] for (uint i = 1; i <= ViewSteps && hi > lo; ++i)
    {
        const float edge = SampleEdge(lo, hi, float(i) / ViewSteps, denseAtStart);
        const float ds = edge - previous;
        const RayPoint location = PointAt(raw, 0.5f * (previous + edge));
        const float3 rho = Densities(a, location.axis * location.parameter);
        const float3 rayleigh = a.rayleigh.xyz * rho.x;
        const float3 mie = (a.mie.x * a.mie.y * rho.y).xxx;
        const float3 sigma = Extinction(a, rho);
        const float3 stepWeight = exp(-sum.tau) * CellIntegral(sigma, ds);
        sum.primaryAir += stepWeight * (rayleigh * phase.x + mie * phase.y) *
                          DirectIncident(a, location, sun);
        sum.feedback += stepWeight * (rayleigh + mie);
        sum.lost += stepWeight * sigma;
        sum.tau += sigma * ds;
        previous = edge;
    }
}

float3 GroundDirect(InputRay a, RayPoint location, float3 sun)
{
    // В точке поверхности путь к Солнцу решает знак N·sun. Переносим
    // начало на точно заданную высоту 0, избегая численного самопересечения.
    const float3 p = location.axis * location.parameter;
    const float mu = dot(normalize(float3(p.x, a.planet.x + a.planet.z + p.y, p.z)), sun);
    if (mu <= 0.0f)
        return 0.0f;
    a.planet.z = 0.0f;
    return GroundAlbedo * mu / Pi * DirectIncident(a, (RayPoint)0, UnitSun(mu));
}

AngularIntegral AngularPath(InputRay a, float3 raw, float3 sun)
{
    const float3 d = normalize(raw);
    const BoundedPath path = BoundedSegment(a, (RayPoint)0, raw, 1e30f);
    const float pivot = clamp(-RadialDot(a, 0.0f, d), path.span.entry, path.span.exit);
    const float2 phase = PhasePair(dot(d, sun), a.sun.w);
    AngularIntegral sum = (AngularIntegral)0;
    IntegratePrimarySpan(a, raw, sun, phase, path.span.entry, pivot, false, sum);
    IntegratePrimarySpan(a, raw, sun, phase, pivot, path.span.exit, true, sum);
    const float3 remaining = exp(-sum.tau);
    if (path.span.ground)
    {
        sum.primaryGround = remaining * GroundDirect(a, PointAt(raw, path.span.exit), sun);
        sum.feedback += remaining * GroundAlbedo;
    }
    sum.lost += remaining;
    return sum;
}

float ZenithHorizon(InputRay a)
{
    const float h = a.planet.z;
    return -sqrt(h * (2.0f * a.planet.x + h)) / (a.planet.x + h);
}

void WriteMultipleTexel(uint2 id, InputRay a, float sunMu, float3 ambientAir,
                        float3 ambientGround, float3 feedback, float closure)
{
    const float3 denominator = 1.0f - feedback;
    const bool valid = all(isfinite(feedback)) && all(feedback >= 0.0f) &&
        all(denominator >= MinSeriesDenominator) && all(isfinite(ambientAir + ambientGround)) &&
        all(ambientAir >= 0.0f) && all(ambientGround >= 0.0f);
    float3 psi = 0.0f;
    if (valid)
        psi = (ambientAir + ambientGround) / denominator;
    WriteMultiple[id] = float4(psi, valid ? 1.0f : 0.0f);
    OutputRay diagnostic;
    const float3 withIrradiance = psi * a.irradiance.xyz;
    diagnostic.radiance = float4(ambientAir, max(withIrradiance.x, max(withIrradiance.y, withIrradiance.z)));
    diagnostic.transmission = float4(ambientGround, 0.0f);
    diagnostic.solar = float4(feedback, 0.0f);
    diagnostic.interval = float4(a.planet.z, sunMu, closure, valid ? 1.0f : 0.0f);
    Outputs[id.y * MsWidth + id.x] = diagnostic;
}

void BakeMultipleTexel(uint3 id)
{
    id.y += RowOffset;
    if (id.x >= MsWidth || id.y >= MsHeight)
        return;
    InputRay a = Inputs[LutModel];
    const float u = 2.0f * (float(id.x) / (MsWidth - 1)) - 1.0f;
    const float v = float(id.y) / (MsHeight - 1);
    a.planet.z = a.planet.y * v*v;
    const float3 sun = UnitSun(u * abs(u));
    const float horizon = ZenithHorizon(a);
    float3 ambientAir = 0.0f, ambientGround = 0.0f, feedback = 0.0f;
    float closure = 0.0f;
    const uint halfNodes = ZenithNodes / 2;
    [loop] for (uint y = 0; y < ZenithNodes; ++y)
    {
        const float lo = y < halfNodes ? -1.0f : horizon;
        const float hi = y < halfNodes ? horizon : 1.0f;
        const float mu = lerp(lo, hi, (0.5f + float(y % halfNodes)) / halfNodes);
        const float weight = (hi - lo) / (2.0f * halfNodes * AzimuthNodes);
        [loop] for (uint x = 0; x < AzimuthNodes; ++x)
        {
            const float phi = 2.0f * Pi * (float(x) + 0.25f + 0.5f * (y & 1)) / AzimuthNodes;
            const float tangent = sqrt(max(0.0f, (1.0f - mu) * (1.0f + mu)));
            const AngularIntegral s = AngularPath(a, float3(tangent*cos(phi), mu, tangent*sin(phi)), sun);
            ambientAir += s.primaryAir * weight;
            ambientGround += s.primaryGround * weight;
            feedback += s.feedback * weight;
            closure = max(closure, max(abs(s.lost.x - 1), max(abs(s.lost.y - 1), abs(s.lost.z - 1))));
        }
    }
    WriteMultipleTexel(id.xy, a, sun.y, ambientAir, ambientGround, feedback, closure);
}

[numthreads(8, 4, 1)]
void BakeMultiple(uint3 id : SV_DispatchThreadID)
{
    BakeMultipleTexel(id);
}

// Один workgroup на тексель. Узлы и веса прежней квадратуры суммируются
// через группы, а одна команда вычисляет ровно одну строку LUT.
groupshared float3 RowAir[64];
groupshared float3 RowGround[64];
groupshared float3 RowFeedback[64];
groupshared float RowClosure[64];

[numthreads(64, 1, 1)]
void BakeMultipleRow(uint3 group : SV_GroupID, uint lane : SV_GroupIndex)
{
    const uint2 id = uint2(group.x, RowOffset);
    if (id.x >= MsWidth || id.y >= MsHeight)
        return;
    InputRay a = Inputs[LutModel];
    const float u = 2.0f * (float(id.x) / (MsWidth - 1)) - 1.0f;
    const float v = float(id.y) / (MsHeight - 1);
    a.planet.z = a.planet.y * v*v;
    const float3 sun = UnitSun(u * abs(u));
    const float horizon = ZenithHorizon(a);
    const uint halfNodes = ZenithNodes / 2;
    float3 air = 0.0f, ground = 0.0f, feedback = 0.0f;
    float closure = 0.0f;
    [loop] for (uint node = lane; node < ZenithNodes*AzimuthNodes; node += 64)
    {
        const uint y = node / AzimuthNodes;
        const uint x = node % AzimuthNodes;
        const float lo = y < halfNodes ? -1.0f : horizon;
        const float hi = y < halfNodes ? horizon : 1.0f;
        const float mu = lerp(lo, hi, (0.5f + float(y % halfNodes)) / halfNodes);
        const float weight = (hi - lo) / (2.0f * halfNodes * AzimuthNodes);
        const float phi = 2.0f * Pi * (float(x) + 0.25f + 0.5f * (y & 1)) / AzimuthNodes;
        const float tangent = sqrt(max(0.0f, (1.0f - mu) * (1.0f + mu)));
        const AngularIntegral s = AngularPath(a, float3(tangent*cos(phi), mu, tangent*sin(phi)), sun);
        air += s.primaryAir * weight;
        ground += s.primaryGround * weight;
        feedback += s.feedback * weight;
        closure = max(closure, max(abs(s.lost.x - 1), max(abs(s.lost.y - 1), abs(s.lost.z - 1))));
    }
    RowAir[lane] = air;
    RowGround[lane] = ground;
    RowFeedback[lane] = feedback;
    RowClosure[lane] = closure;
    GroupMemoryBarrierWithGroupSync();
    [unroll] for (uint stride = 32; stride > 0; stride >>= 1)
    {
        if (lane < stride)
        {
            RowAir[lane] += RowAir[lane + stride];
            RowGround[lane] += RowGround[lane + stride];
            RowFeedback[lane] += RowFeedback[lane + stride];
            RowClosure[lane] = max(RowClosure[lane], RowClosure[lane + stride]);
        }
        GroupMemoryBarrierWithGroupSync();
    }
    if (lane == 0)
        WriteMultipleTexel(id, a, sun.y, RowAir[0], RowGround[0], RowFeedback[0], RowClosure[0]);
}
