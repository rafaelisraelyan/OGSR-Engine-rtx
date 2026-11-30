// Изолированный эталон переноса. Длины в км, коэффициенты в км^-1.
// RGB хранит три спектральные выборки без display transform.
struct InputRay
{
    float4 planet;    // радиус, толщина, начальная высота, distance cap
    float4 view;      // xyz, однородная среда
    float4 sun;       // xyz к Солнцу, HG g
    float4 rayleigh;  // xyz, масштаб высоты
    float4 mie;       // extinction, single-scatter albedo, масштаб высоты
    float4 ozone;     // xyz absorption at 25 km
    float4 irradiance;
};

struct OutputRay
{
    float4 radiance;        // L, длина освещённой части луча
    float4 transmission;    // T среды, луч заканчивается на поверхности
    float4 solar;           // T среды до конца солнечного отрезка, геом. видимость
    float4 interval;        // entry, exit, флаг валидного входа, резерв
};

StructuredBuffer<InputRay> Inputs : register(t0);
RWStructuredBuffer<OutputRay> Outputs : register(u0);
cbuffer Batch : register(b0)
{
    uint Offset;
    uint Count;
    uint ViewSteps;
    uint SunSteps;
};

static const float Pi = 3.14159265358979323846f;

float RadialDelta(InputRay a, float3 p, float boundaryHeight)
{
    // (r − R_b)(r + R_b), где p отсчитывается от камеры.
    // Даже h << ULP(R) входит в константу квадратичного уравнения.
    const float r2 = 2.0f * a.planet.x;
    const float h = a.planet.z;
    precise float delta = (h - boundaryHeight) * (r2 + h + boundaryHeight)
                          + (r2 + 2.0f * h) * p.y + dot(p, p);
    return delta;
}

float RadialDot(InputRay a, float3 p, float3 d)
{
    return (a.planet.x + a.planet.z) * d.y + dot(p, d);
}

bool Roots(float A, float B, float C, out float a, out float b)
{
    a = b = 0.0f;
    precise float bb = B * B;
    precise float ac = A * C;
    precise float d = bb - ac;
    // В пределах погрешности FP32 касание не перекрывает свет.
    const float tangentBand = 4.76837158203125e-7f * max(bb, ac);
    const bool hasChord = d > tangentBand && A > 0.0f;
    if (hasChord)
    {
        const float q = -B - (B < 0.0f ? -1.0f : 1.0f) * sqrt(d);
        const float x = q / A;
        const float y = C / q;
        a = min(x, y);
        b = max(x, y);
    }
    return hasChord;
}

struct Segment
{
    float entry;
    float exit;
    bool ground;
};

Segment RaySegment(InputRay a, float3 p, float3 d, float cap)
{
    Segment s = (Segment)0;
    const float b = RadialDot(a, p, d);
    const float norm2 = dot(d, d);
    float t0, t1;
    if (Roots(norm2, b, RadialDelta(a, p, a.planet.y), t0, t1))
    {
        t0 = max(0.0f, t0);
        t1 = min(cap, t1);
        if (t1 > t0)
        {
            s.entry = t0;
            s.exit = t1;
        }
    }
    if (Roots(norm2, b, RadialDelta(a, p, 0.0f), t0, t1) && t1 > 0.0f &&
        max(0.0f, t0) <= s.exit)
    {
        s.exit = max(s.entry, t0);
        s.ground = true;
    }
    return s;
}

float Height(InputRay a, float3 p)
{
    const float r = a.planet.x;
    const float delta = RadialDelta(a, p, 0.0f);
    return max(0.0f, delta / (sqrt(r * r + delta) + r));
}

float3 Densities(InputRay a, float3 p)
{
    float3 rho = 1.0f;
    if (a.view.w == 0.0f)
    {
        const float h = Height(a, p);
        rho = float3(exp(-h / a.rayleigh.w), exp(-h / a.mie.z),
                     max(0.0f, 1.0f - abs(h - 25.0f) / 15.0f));
    }
    return rho;
}

float3 Extinction(InputRay a, float3 rho)
{
    return a.rayleigh.xyz * rho.x + a.mie.x * rho.y + a.ozone.xyz * rho.z;
}

// Сетка сужается к ближайшей к планете точке каждого отрезка.
float SampleEdge(float a, float b, float u, bool denseAtStart)
{
    const float tail = 1.0f - u;
    return denseAtStart ? a + (b - a) * u * u : b - (b - a) * tail * tail;
}

float3 SolarDepthSpan(InputRay a, float3 p, float3 d, float lo, float hi,
                      bool denseAtStart)
{
    float3 tau = 0.0f;
    if (hi > lo)
    {
        float previous = lo;
        [loop]
        for (uint i = 1; i <= SunSteps; ++i)
        {
            const float edge = SampleEdge(lo, hi, float(i) / SunSteps, denseAtStart);
            const float t = 0.5f * (previous + edge);
            tau += Extinction(a, Densities(a, p + d * t)) * (edge - previous);
            previous = edge;
        }
    }
    return tau;
}

float3 SolarDepth(InputRay a, float3 p, float3 d, Segment s)
{
    const float pivot = clamp(-RadialDot(a, p, d) / dot(d, d), s.entry, s.exit);
    return SolarDepthSpan(a, p, d, s.entry, pivot, false) +
           SolarDepthSpan(a, p, d, pivot, s.exit, true);
}

struct PathSum
{
    float3 tau;
    float3 light;
    float litLength;
};

void ViewSpan(InputRay a, float3 d, float3 sun, float lo, float hi, bool denseAtStart,
              float2 phase, inout PathSum state)
{
    if (hi <= lo)
        return;
    float previous = lo;
    [loop]
    for (uint i = 1; i <= ViewSteps; ++i)
    {
        const float edge = SampleEdge(lo, hi, float(i) / ViewSteps, denseAtStart);
        const float ds = edge - previous;
        const float3 p = d * (0.5f * (previous + edge));
        const float3 rho = Densities(a, p);
        const float3 dtau = Extinction(a, rho) * ds;
        const Segment light = RaySegment(a, p, sun, 1e30f);
        if (!light.ground)
        {
            const float3 sigma = a.rayleigh.xyz * (rho.x * phase.x) +
                                 (a.mie.x * a.mie.y * rho.y * phase.y);
            const float3 sunTau = SolarDepth(a, p, sun, light);
            state.light += exp(-(state.tau + 0.5f * dtau + sunTau)) * sigma * ds;
            state.litLength += ds;
        }
        state.tau += dtau;
        previous = edge;
    }
}

void ViewRegion(InputRay a, float3 d, float3 sun, float lo, float hi,
                float2 phase, inout PathSum state)
{
    const float pivot = clamp(-RadialDot(a, 0.0f, d) / dot(d, d), lo, hi);
    ViewSpan(a, d, sun, lo, pivot, false, phase, state);
    ViewSpan(a, d, sun, pivot, hi, true, phase, state);
}

[numthreads(32, 1, 1)]
void AtmosphereProbe(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= Count)
        return;
    const uint index = Offset + id.x;
    const InputRay a = Inputs[index];
    OutputRay outRay = (OutputRay)0;
    outRay.transmission.xyz = 1.0f;
    outRay.solar.xyz = 1.0f;
    if (a.planet.x <= 0.0f || a.planet.y <= 0.0f || a.planet.z < 0.0f ||
        a.planet.w < 0.0f || dot(a.view.xyz, a.view.xyz) <= 0.0f ||
        dot(a.sun.xyz, a.sun.xyz) <= 0.0f)
    {
        Outputs[index] = outRay;
        return;
    }

    const float3 d = normalize(a.view.xyz), sun = normalize(a.sun.xyz);
    const Segment view = RaySegment(a, 0.0f, d, a.planet.w);
    const Segment light = RaySegment(a, 0.0f, sun, 1e30f);
    outRay.solar = float4(exp(-SolarDepth(a, 0.0f, sun, light)), light.ground ? 0.0f : 1.0f);
    outRay.interval = float4(view.entry, view.exit, 1.0f, 0.0f);

    const float cosine = clamp(dot(d, sun), -1.0f, 1.0f);
    const float g = a.sun.w;
    const float x = (1.0f - g) * (1.0f - g) + 2.0f * g * (1.0f - cosine);
    const float2 phase = float2(3.0f * (1.0f + cosine * cosine) / (16.0f * Pi),
                               (1.0f - g * g) / (4.0f * Pi * x * sqrt(x)));
    PathSum state = (PathSum)0;
    if (view.exit > view.entry)
    {
        // Границы цилиндра тени разбивают интеграл независимо от сетки.
        const float3 projected = d - sun * dot(d, sun);
        const float r = a.planet.x + a.planet.z;
        const float rSun = r * sun.y;
        const float c = RadialDelta(a, 0.0f, 0.0f) - rSun * rSun;
        float t0, t1;
        if (Roots(dot(projected, projected), r * projected.y, c, t0, t1))
        {
            t0 = clamp(t0, view.entry, view.exit);
            t1 = clamp(t1, view.entry, view.exit);
            ViewRegion(a, d, sun, view.entry, t0, phase, state);
            ViewRegion(a, d, sun, t0, t1, phase, state);
            ViewRegion(a, d, sun, t1, view.exit, phase, state);
        }
        else
        {
            ViewRegion(a, d, sun, view.entry, view.exit, phase, state);
        }
    }
    outRay.radiance = float4(a.irradiance.xyz * state.light, state.litLength);
    outRay.transmission = float4(exp(-state.tau), view.ground ? 1.0f : 0.0f);
    Outputs[index] = outRay;
}

