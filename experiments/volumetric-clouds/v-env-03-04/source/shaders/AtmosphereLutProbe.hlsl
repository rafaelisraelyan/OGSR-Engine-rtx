// Отдельная экспериментальная программа. Эталон 02A остаётся самостоятельным entry location.
#include "AtmosphereProbe.hlsl"

cbuffer LutOptions : register(b1)
{
    uint LutWidth;
    uint LutHeight;
    uint LutModel;
    uint StoreTransmittance;
};
Texture2D<float4> TransmittanceLut : register(t1);
RWTexture2D<float4> WriteLut : register(u1);
SamplerState LutSampler : register(s0);

struct Chord
{
    float nearT;
    float farT;
    uint kind; // 0 — miss, 1 — chord, 2 — tangent
};

struct RayPoint
{
    float3 axis;
    float parameter;
};

RayPoint PointAt(float3 raw, float distance)
{
    RayPoint location;
    location.axis = raw;
    location.parameter = distance / sqrt(dot(raw, raw));
    return location;
}

Chord BoundaryChord(InputRay a, RayPoint location, float3 dir, float hBoundary)
{
    // dir — исходное packed направление, без предварительного normalize.
    // Параметр корня переводится в единицы длины через |dir|.
    const float3 p = location.axis * location.parameter;
    precise float aa = dot(dir, dir);
    precise float b = RadialDot(a, p, dir);
    precise float c = RadialDelta(a, p, hBoundary);
    precise float disc = b * b - aa * c;
    const float eps = 1.1920928955078125e-7f;
    const float r = a.planet.x;
    const float h = a.planet.z;
    const float bMagnitude = (r + h) * abs(dir.y) + dot(abs(p), abs(dir));
    const float cMagnitude = (h + hBoundary) * (2.0f * r + h + hBoundary) +
                             (2.0f * r + 2.0f * h) * abs(p.y) + dot(p, p);
    if (abs(disc) <= 16.0f * eps * (bMagnitude * bMagnitude + aa * cMagnitude) ||
        abs(c) <= 8.0f * eps * cMagnitude)
    {
        // Знак не надёжен после FP32-округления. Повторяем предикат на тех же входных битах.
        // Разность высот вычисляется до сложения с большим радиусом.
        const double initial = (double)h;
        const double boundary = (double)hBoundary;
        const double radius = (double)r;
        const double3 axis = (double3)location.axis, d64 = (double3)dir;
        const double t64 = (double)location.parameter;
        precise double3 p64 = axis * t64;
        precise double a64 = d64.x * d64.x + d64.y * d64.y + d64.z * d64.z;
        precise double originR = radius + initial;
        precise double targetR = radius + boundary;
        precise double radial = originR + p64.y;
        precise double b64 = radial * d64.y + p64.x * d64.x + p64.z * d64.z;
        precise double c64 = ((initial - boundary) + p64.y) *
                             (radial + targetR) +
                             p64.x * p64.x + p64.z * p64.z;
        // Перенос дискриминанта через векторное произведение осей. Для
        // коллинеарных направлений поправка точно нулевая вдоль всего луча.
        precise double b0 = originR * d64.y;
        precise double c0 = (initial - boundary) * (originR + targetR);
        precise double3 v = axis.yzx * d64.zxy - axis.zxy * d64.yzx;
        precise double qv = originR * (d64.z * v.x - d64.x * v.z);
        precise double vv = v.x * v.x + v.y * v.y + v.z * v.z;
        precise double d0 = b0 * b0 - a64 * c0;
        precise double discr = d0 - (t64 + t64) * qv - t64 * t64 * vv;
        b = (float)b64;
        c = (float)c64;
        disc = (float)discr;
    }

    Chord hit = (Chord)0;
    const float lengthDir = sqrt(aa);
    if (disc > 0.0f)
    {
        const float q = -b - (b < 0.0f ? -1.0f : 1.0f) * sqrt(disc);
        const float x = q / lengthDir;
        const float y = (c / q) * lengthDir;
        hit.nearT = min(x, y);
        hit.farT = max(x, y);
        hit.kind = 1;
    }
    else if (disc == 0.0f)
    {
        hit.nearT = hit.farT = -b / lengthDir;
        hit.kind = 2;
    }
    return hit;
}

struct BoundedPath
{
    Segment span;
    uint kind; // 1 — miss, 2 — top exit, 3 — ground, 4 — top tangent, 5 — cap
};

BoundedPath BoundedSegment(InputRay a, RayPoint p, float3 dir, float cap)
{
    BoundedPath path = (BoundedPath)0;
    path.kind = 1;
    const Chord top = BoundaryChord(a, p, dir, a.planet.y);
    if (top.kind == 2 && top.nearT >= 0.0f && top.nearT <= cap)
        path.kind = 4;
    const float start = max(0.0f, top.nearT);
    const float end = min(cap, top.farT);
    if (top.kind == 1 && end > start)
    {
        path.span.entry = start;
        path.span.exit = end;
        path.kind = cap < top.farT ? 5 : 2;
    }
    const Chord ground = BoundaryChord(a, p, dir, 0.0f);
    if (ground.kind == 1 && ground.farT > 0.0f && max(0.0f, ground.nearT) <= path.span.exit)
    {
        path.span.exit = max(path.span.entry, ground.nearT);
        path.span.ground = true;
        path.kind = 3;
    }
    if (ground.kind == 2 && ground.nearT >= 0.0f && ground.nearT <= path.span.exit)
        path.kind |= 8u;
    return path;
}

float ShellHeight(InputRay a, float rho2)
{
    const float r = a.planet.x;
    return rho2 / (sqrt(r * r + rho2) + r);
}

float HorizonDistance(InputRay a)
{
    return sqrt(a.planet.y * (2.0f * a.planet.x + a.planet.y));
}

float3 TailSample(InputRay a, float3 p, float distanceToTop)
{
    float3 tail = StoreTransmittance ? 1.0f : 0.0f;
    if (distanceToTop > 0.0f)
    {
        const float H = HorizonDistance(a);
        const float rho = min(sqrt(max(0.0f, RadialDelta(a, p, 0.0f))), H);
        const float h = ShellHeight(a, rho * rho);
        const float dMin = max(0.0f, a.planet.y - h);
        const float2 unit = saturate(float2((distanceToTop - dMin) / (rho + H - dMin), rho / H));
        const float2 size = float2(LutWidth, LutHeight);
        tail = TransmittanceLut.SampleLevel(LutSampler, (0.5f + unit * (size - 1.0f)) / size, 0).xyz;
    }
    return tail;
}

float3 ToTransmission(float3 tail)
{
    return StoreTransmittance ? tail : exp(-tail);
}

float3 LookupSegment(InputRay a, float3 raw, Segment span, out bool underflow)
{
    underflow = false;
    const float ds = span.exit - span.entry;
    float3 trans = 1.0f;
    if (ds > 0.0f)
    {
        // Выбираем общее продолжение к верхней сфере, не пересекающее поверхность.
        const RayPoint p0 = PointAt(raw, span.entry), p1 = PointAt(raw, span.exit);
        const bool reverse = BoundedSegment(a, p0, raw, 1e30f).span.ground;
        RayPoint begin = p0;
        RayPoint end = p1;
        if (reverse)
        {
            begin = p1;
            end = p0;
        }
        const float top = BoundaryChord(a, begin, reverse ? -raw : raw, a.planet.y).farT;
        const float3 full = TailSample(a, raw * begin.parameter, top);
        const float3 rest = TailSample(a, raw * end.parameter, top - ds);
        if (StoreTransmittance)
        {
            // Вариант A/B: пара недостоверна при обнулённом знаменателе.
            const float minNormal = 1.17549435e-38f;
            underflow = any(rest < minNormal);
            trans = saturate(full / max(rest, minNormal));
        }
        else
        {
            trans = exp(-max(0.0f, full - rest));
        }
    }
    return trans;
}

[numthreads(8, 8, 1)]
void BakeTransmittance(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= LutWidth || id.y >= LutHeight)
        return;
    InputRay a = Inputs[LutModel];
    const float H = HorizonDistance(a);
    const float rho = H * (float(id.y) / (LutHeight - 1));
    a.planet.z = ShellHeight(a, rho * rho);
    if (id.y == LutHeight - 1)
        a.planet.z = a.planet.y;
    const float dMin = a.planet.y - a.planet.z;
    const float distanceToTop = lerp(dMin, rho + H, float(id.x) / (LutWidth - 1));
    const float delta = dMin * (2.0f * a.planet.x + a.planet.y + a.planet.z);
    const float mu = distanceToTop > 0.0f
        ? clamp((delta - distanceToTop * distanceToTop) /
            (2.0f * (a.planet.x + a.planet.z) * distanceToTop), -1.0f, 1.0f)
        : 1.0f;
    const float3 d = float3(sqrt(max(0.0f, 1.0f - mu * mu)), mu, 0.0f);
    Segment top = (Segment)0;
    top.exit = distanceToTop;
    // Касательная граница таблицы принадлежит sky branch по построению.
    const float3 tau = SolarDepth(a, 0.0f, d, top);
    WriteLut[id.xy] = float4(StoreTransmittance ? exp(-tau) : tau, 0.0f);
}

void ScatterSpan(InputRay a, float3 d, float3 sun, float lo, float hi, bool denseAtStart,
                 float2 phase, bool useLut, inout PathSum state)
{
    if (hi <= lo)
        return;
    float previous = lo;
    [loop]
    for (uint i = 1; i <= ViewSteps; ++i)
    {
        const float edge = SampleEdge(lo, hi, float(i) / ViewSteps, denseAtStart);
        const float ds = edge - previous;
        const float t = 0.5f * (previous + edge);
        const float3 p = d * t;
        const float3 rho = Densities(a, p);
        const float3 dtau = Extinction(a, rho) * ds;
        const Segment light = BoundedSegment(a, PointAt(a.view.xyz, t), a.sun.xyz, 1e30f).span;
        if (!light.ground)
        {
            const float3 sigma = a.rayleigh.xyz * (rho.x * phase.x) +
                                 (a.mie.x * a.mie.y * rho.y * phase.y);
            const float3 solar = useLut ? ToTransmission(TailSample(a, p, light.exit))
                                        : exp(-SolarDepth(a, p, sun, light));
            state.light += exp(-(state.tau + 0.5f * dtau)) * solar * sigma * ds;
            state.litLength += ds;
        }
        state.tau += dtau;
        previous = edge;
    }
}

void ScatterRegion(InputRay a, float3 d, float3 sun, float lo, float hi,
                   float2 phase, bool useLut, inout PathSum state)
{
    const float pivot = clamp(-RadialDot(a, 0.0f, d) / dot(d, d), lo, hi);
    ScatterSpan(a, d, sun, lo, pivot, false, phase, useLut, state);
    ScatterSpan(a, d, sun, pivot, hi, true, phase, useLut, state);
}

// Невалидные и непредставимые CPU-входы получают закрытый sentinel в packing.
bool ValidRay(InputRay a)
{
    return a.planet.x > 0.0f && a.planet.z >= 0.0f &&
           dot(a.view.xyz, a.view.xyz) > 0.0f && dot(a.sun.xyz, a.sun.xyz) > 0.0f;
}

void Evaluate(uint lane, bool useLut, bool finiteOnly)
{
    if (lane >= Count)
        return;
    const uint index = Offset + lane;
    const InputRay a = Inputs[index];
    OutputRay outRay = (OutputRay)0;
    outRay.transmission.xyz = outRay.solar.xyz = 1.0f;
    if (!ValidRay(a))
    {
        Outputs[index] = outRay;
        return;
    }

    const float3 d = normalize(a.view.xyz), sun = normalize(a.sun.xyz);
    const RayPoint camera = (RayPoint)0;
    const BoundedPath path = BoundedSegment(a, camera, a.view.xyz, a.planet.w);
    const Segment view = path.span;
    outRay.interval = float4(view.entry, view.exit, 1.0f, float(path.kind));
    if (finiteOnly)
    {
        bool underflow;
        const float3 trans = LookupSegment(a, a.view.xyz, view, underflow);
        outRay.transmission = float4(trans, view.ground ? 1.0f : 0.0f);
        outRay.radiance.w = underflow ? 1.0f : 0.0f;
        Outputs[index] = outRay;
        return;
    }

    const Segment light = BoundedSegment(a, camera, a.sun.xyz, 1e30f).span;
    bool unusedUnderflow;
    const float3 solarT = useLut ? LookupSegment(a, a.sun.xyz, light, unusedUnderflow)
                                 : exp(-SolarDepth(a, 0.0f, sun, light));
    outRay.solar = float4(solarT, light.ground ? 0.0f : 1.0f);
    const float cosine = clamp(dot(d, sun), -1.0f, 1.0f);
    const float g = a.sun.w;
    const float x = (1.0f - g) * (1.0f - g) + 2.0f * g * (1.0f - cosine);
    const float2 phase = float2(3.0f * (1.0f + cosine * cosine) / (16.0f * Pi),
                               (1.0f - g * g) / (4.0f * Pi * x * sqrt(x)));
    PathSum state = (PathSum)0;
    if (view.exit > view.entry)
    {
        // Цилиндр задаёт границы квадратуры. Видимость каждого узла решает BoundedSegment.
        const float3 projected = d - sun * dot(d, sun);
        const float r = a.planet.x + a.planet.z;
        const float rSun = r * sun.y;
        const float c = RadialDelta(a, 0.0f, 0.0f) - rSun * rSun;
        float t0, t1;
        if (Roots(dot(projected, projected), r * projected.y, c, t0, t1))
        {
            t0 = clamp(t0, view.entry, view.exit);
            t1 = clamp(t1, view.entry, view.exit);
            ScatterRegion(a, d, sun, view.entry, t0, phase, useLut, state);
            ScatterRegion(a, d, sun, t0, t1, phase, useLut, state);
            ScatterRegion(a, d, sun, t1, view.exit, phase, useLut, state);
        }
        else
        {
            ScatterRegion(a, d, sun, view.entry, view.exit, phase, useLut, state);
        }
    }
    outRay.radiance = float4(a.irradiance.xyz * state.light, state.litLength);
    outRay.transmission = float4(exp(-state.tau), view.ground ? 1.0f : 0.0f);
    Outputs[index] = outRay;
}

[numthreads(32, 1, 1)]
void RobustDirect(uint3 id : SV_DispatchThreadID) { Evaluate(id.x, false, false); }

[numthreads(32, 1, 1)]
void LutScatter(uint3 id : SV_DispatchThreadID) { Evaluate(id.x, true, false); }

[numthreads(32, 1, 1)]
void LutFinite(uint3 id : SV_DispatchThreadID) { Evaluate(id.x, true, true); }
