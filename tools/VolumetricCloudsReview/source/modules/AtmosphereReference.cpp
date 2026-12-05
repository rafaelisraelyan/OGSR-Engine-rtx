#include "AtmosphereReference.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

namespace atmosphere
{
namespace
{
constexpr double pi = 3.14159265358979323846;

double Length(Vec3 a) { return std::hypot(a.x, a.y, a.z); }
Vec3 Cross(Vec3 a, Vec3 b)
{
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

bool Nonnegative(Vec3 a)
{
    return a.x >= 0 && a.y >= 0 && a.z >= 0 &&
           std::isfinite(a.x) && std::isfinite(a.y) && std::isfinite(a.z);
}

bool Chord(Vec3 p, Vec3 d, double radius, double& lo, double& hi)
{
    // Подход через расстояние от центра сферы до прямой.
    const double impact = Length(Cross(p, d));
    if (impact >= radius)
        return false;
    const double center = -p.Dot(d);
    const double half = std::sqrt((radius - impact) * (radius + impact));
    lo = center - half;
    hi = center + half;
    return true;
}

Interval Segment(const Model& m, Vec3 p, Vec3 d, double cap)
{
    Interval air;
    double a, b;
    if (Chord(p, d, m.radius + m.thickness, a, b))
    {
        a = std::max(a, 0.0);
        b = std::min(b, cap);
        if (b > a)
        {
            air.entry = a;
            air.exit = b;
        }
    }
    if (Chord(p, d, m.radius, a, b) && b > 0 && a <= cap)
    {
        const double stop = std::max(0.0, a);
        if (stop <= air.exit)
        {
            air.ground = true;
            air.exit = std::max(air.entry, stop);
        }
    }
    return air;
}

struct Medium
{
    Vec3 rayleigh;
    double mieDensity;
    Vec3 extinction;
};

Medium Sample(const Model& m, Vec3 p)
{
    const double h = std::max(0.0, Length(p) - m.radius);
    const double r = m.homogeneous ? 1 : std::exp(-h / m.rayleighHeight);
    const double a = m.homogeneous ? 1 : std::exp(-h / m.mieHeight);
    const double o = m.homogeneous ? 1 : std::max(0.0, 1.0 - std::abs(h - 25.0) / 15.0);
    const Vec3 rayleigh = m.rayleigh * r;
    const double aerosol = m.mieExtinction * a;
    return {rayleigh, a, rayleigh + Vec3{aerosol, aerosol, aerosol} + m.ozone * o};
}

// Симметричная 16-точечная квадратура Гаусса–Лежандра на каждой панели.
template<class Function>
Vec3 Quadrature(double a, double b, double panel, Function f)
{
    constexpr double x[] = {.09501250983763744, .28160355077925891, .45801677765722739,
        .61787624440264375, .75540440835500303, .86563120238783174, .94457502307323258,
        .98940093499164993};
    constexpr double w[] = {.18945061045506850, .18260341504492359, .16915651939500254,
        .14959598881657673, .12462897125553387, .09515851168249278, .06225352393864789,
        .02715245941175409};
    if (!(b > a))
        return {};
    const int n = std::max(1, static_cast<int>(std::ceil((b - a) / panel)));
    const double half = (b - a) / (2 * n);
    Vec3 value;
    for (int i = 0; i < n; ++i)
    {
        const double mid = a + (2 * i + 1) * half;
        for (int j = 0; j < 8; ++j)
            value = value + (f(mid - half * x[j]) + f(mid + half * x[j])) * w[j];
    }
    return value * half;
}

void AddKnot(std::vector<double>& knots, double t, Interval s)
{
    if (t > s.entry && t < s.exit)
        knots.push_back(t);
}

std::vector<double> ProfileKnots(const Model& m, Vec3 p, Vec3 d, Interval s)
{
    std::vector<double> knots{s.entry, s.exit};
    if (!m.homogeneous && m.ozone.Dot(m.ozone) != 0)
        for (const double h : {10.0, 25.0, 40.0})
        {
            double a, b;
            if (Chord(p, d, m.radius + h, a, b))
            {
                AddKnot(knots, a, s);
                AddKnot(knots, b, s);
            }
        }
    return knots;
}

Vec3 Transmission(const Model& m, Vec3 p, Vec3 d, Interval s, double panel)
{
    if (!(s.exit > s.entry))
        return {1, 1, 1};
    auto knots = ProfileKnots(m, p, d, s);
    std::sort(knots.begin(), knots.end());
    Vec3 tau;
    for (size_t j = 1; j < knots.size(); ++j)
        tau = tau + Quadrature(knots[j - 1], knots[j], panel,
            [&](double t) { return Sample(m, p + d * t).extinction; });
    return {std::exp(-tau.x), std::exp(-tau.y), std::exp(-tau.z)};
}

void SplitShadow(const Model& m, Vec3 p, Vec3 d, Vec3 sun, Interval s,
                 std::vector<double>& knots)
{
    // 2D круг в плоскости, перпендикулярной солнечным лучам.
    const Vec3 q = p - sun * p.Dot(sun);
    const Vec3 v = d - sun * d.Dot(sun);
    const double speed = Length(v);
    double a, b;
    if (speed > 1e-12 && Chord(q, v * (1 / speed), m.radius, a, b))
    {
        AddKnot(knots, a / speed, s);
        AddKnot(knots, b / speed, s);
    }
}
} // namespace

Model Earth()
{
    Model m;
    m.radius = 6360;
    m.thickness = 60;
    m.rayleigh = {0.00124062 / std::pow(.680, 4),
                  0.00124062 / std::pow(.550, 4),
                  0.00124062 / std::pow(.440, 4)};
    m.mieExtinction = .005328 / m.mieHeight;
    constexpr double ozoneNumberDensityTimesKm = 300 * 2.687e20 / 15000 * 1000;
    m.ozone = Vec3{1.209e-25, 3.5e-25, 1.582e-26} * ozoneNumberDensityTimesKm;
    m.irradiance = {1.474, 1.8504, 1.91198};
    return m;
}

Vec3 Direction(double elevationDegrees, double azimuthDegrees)
{
    const double elevation = elevationDegrees * (pi / 180);
    const double azimuth = azimuthDegrees * (pi / 180);
    return {std::cos(elevation) * std::sin(azimuth), std::sin(elevation),
            std::cos(elevation) * std::cos(azimuth)};
}

double RayleighPhase(double cosine) { return 3 * (1 + cosine * cosine) / (16 * pi); }

double MiePhase(double cosine, double g)
{
    // Устойчивая форма 1 + g² − 2gμ для положительного g и μ≈1.
    const double s = (1 - g) * (1 - g) + 2 * g * (1 - cosine);
    return (1 - g * g) / (4 * pi * s * std::sqrt(s));
}

Result Integrate(const Model& m, const Ray& ray, double panelKm)
{
    Result result;
    const double vl = Length(ray.view), sl = Length(ray.sun);
    if (!(m.radius > 0 && m.thickness > 0 && m.rayleighHeight > 0 &&
          m.mieHeight > 0 && panelKm >= .25 && m.mieExtinction >= 0 &&
          m.mieAlbedo >= 0 && m.mieAlbedo <= 1 && m.g >= 0 && m.g < 1 &&
          ray.height >= 0 && ray.cap >= 0 && vl > 0 && sl > 0) ||
        !std::isfinite(m.radius + m.thickness + m.rayleighHeight + m.mieHeight +
                       panelKm + m.mieExtinction + ray.height + ray.cap + vl + sl) ||
        !Nonnegative(m.rayleigh) || !Nonnegative(m.ozone) || !Nonnegative(m.irradiance))
        return result;
    result.valid = true;
    const Vec3 p{0, m.radius + ray.height, 0};
    const Vec3 d = ray.view * (1 / vl), sun = ray.sun * (1 / sl);
    const double infinity = std::numeric_limits<double>::infinity();
    const Interval solar = Segment(m, p, sun, infinity);
    result.solarTransmittance = Transmission(m, p, sun, solar, panelKm);
    result.sunVisible = !solar.ground;
    const Interval s = result.view = Segment(m, p, d, ray.cap);
    result.transmittance = Transmission(m, p, d, s, panelKm);
    if (!(s.exit > s.entry))
        return result;

    auto knots = ProfileKnots(m, p, d, s);
    SplitShadow(m, p, d, sun, s, knots);
    std::sort(knots.begin(), knots.end());
    const double cosine = std::clamp(d.Dot(sun), -1.0, 1.0);
    const double rPhase = RayleighPhase(cosine);
    const double aPhase = MiePhase(cosine, m.g) * m.mieAlbedo * m.mieExtinction;
    for (size_t j = 1; j < knots.size(); ++j)
    {
        const double a = knots[j - 1], b = knots[j];
        if (!(b > a) || Segment(m, p + d * ((a + b) * .5), sun, infinity).ground)
            continue;
        result.litLength += b - a;
        result.radiance = result.radiance + Quadrature(a, b, panelKm, [&](double t)
        {
            const Vec3 q = p + d * t;
            const Interval light = Segment(m, q, sun, infinity);
            if (light.ground)
                return Vec3{};
            const auto medium = Sample(m, q);
            const double mie = medium.mieDensity * aPhase;
            return m.irradiance * (medium.rayleigh * rPhase + Vec3{mie, mie, mie}) *
                Transmission(m, p, d, {s.entry, t, false}, panelKm) *
                Transmission(m, q, sun, light, panelKm);
        });
    }
    return result;
}
} // namespace atmosphere

