#include "AtmosphereTransportFixtures.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <stdexcept>

namespace
{
using namespace atmosphere;
constexpr double Pi = 3.141592653589793238462643;
constexpr Vec3 One{1, 1, 1};

double Length(Vec3 p) { return std::sqrt(p.Dot(p)); }
Vec3 Transmit(Vec3 tau) { return {std::exp(-tau.x), std::exp(-tau.y), std::exp(-tau.z)}; }
Vec3 Divide(Vec3 a, Vec3 b) { return {a.x/b.x, a.y/b.y, a.z/b.z}; }
double Norm(Vec3 a) { return std::max({std::abs(a.x), std::abs(a.y), std::abs(a.z)}); }

struct Boundary { double distance; bool ground; };

Boundary Trace(const Model& m, Vec3 origin, Vec3 direction)
{
    const double b = origin.Dot(direction);
    const double r = Length(origin);
    const double c = (r - m.radius)*(r + m.radius);
    const double ground = b*b - c;
    if (b < 0 && ground > 0)
        return {c / (-b + std::sqrt(ground)), true};
    const double top = m.radius + m.thickness;
    const double d = (top-r)*(top+r);
    const double root = std::sqrt(b*b + std::max(0.0, d));
    return {b > 0 ? d/(root+b) : root-b, false};
}

struct Sample { Vec3 rayleigh, mie, extinction; };
Sample Coefficients(const Model& m, Vec3 p)
{
    const double h = std::max(0.0, Length(p) - m.radius);
    const double rayleigh = m.homogeneous ? 1.0 : std::exp(-h / m.rayleighHeight);
    const double mie = m.homogeneous ? 1.0 : std::exp(-h / m.mieHeight);
    const double ozone = m.homogeneous ? 1.0 : std::max(0.0, 1.0 - std::abs(h-25)/15);
    const auto r = m.rayleigh*rayleigh;
    const auto e = One*(m.mieExtinction*mie);
    return {r, e*m.mieAlbedo, r+e+m.ozone*ozone};
}

template<class F> void Gauss(double a, double b, F f)
{
    constexpr double nodes[]{.1834346424956498, .5255324099163290, .7966664774136267, .9602898564975363};
    constexpr double weights[]{.3626837833783620, .3137066458778873, .2223810344533745, .1012285362903763};
    const double mid = (a+b)*.5, half = (b-a)*.5;
    for (int i = 0; i < 4; ++i)
    {
        f(mid-half*nodes[i], half*weights[i]);
        f(mid+half*nodes[i], half*weights[i]);
    }
}

Vec3 Depth(const Model& m, Vec3 p, Vec3 direction, double length)
{
    // FP64 аналитическая замена переменной и независимая квадратура
    // Гаусса–Лежандра. Узлы концентрируются у точки минимальной высоты.
    const double pivot = std::clamp(-p.Dot(direction), 0.0, length);
    Vec3 tau;
    for (const double end : {0.0, length})
    {
        const double span = end-pivot;
        if (span == 0)
            continue;
        for (int i = 0; i < 2; ++i)
            Gauss(i*.5, (i+1)*.5, [&](double u, double w)
            {
                tau = tau + Coefficients(m, p+direction*(pivot+span*u*u)).extinction*
                    (w*2*std::abs(span)*u);
            });
    }
    return tau;
}

Vec3 SunAt(const Model& m, Vec3 p, Vec3 sun)
{
    const auto boundary = Trace(m, p, sun);
    return boundary.ground ? Vec3{} : Transmit(Depth(m, p, sun, boundary.distance));
}

struct AlongRay { Vec3 air, ground, gain, loss; };

AlongRay Primary(const TransportFixture& fixture, Vec3 p, Vec3 d, Vec3 sun, int panels)
{
    const auto& m = fixture.medium;
    const auto path = Trace(m, p, d);
    const double pivot = std::clamp(-p.Dot(d), 0.0, path.distance);
    const double rPhase = RayleighPhase(d.Dot(sun)), mPhase = MiePhase(d.Dot(sun), m.g);
    AlongRay result;
    for (const double end : {0.0, path.distance})
    {
        const double span = end-pivot;
        if (!span)
            continue;
        for (int i = 0; i < panels; ++i)
            Gauss(double(i)/panels, double(i+1)/panels, [&](double u, double w)
            {
                const double t = pivot+span*u*u;
                const Vec3 q = p + d*t;
                const auto medium = Coefficients(m, q);
                const auto weight = Transmit(Depth(m, p, d, t))*(2*w*std::abs(span)*u);
                result.air = result.air + weight*(medium.rayleigh*rPhase+medium.mie*mPhase)*SunAt(m, q, sun);
                result.gain = result.gain + weight*(medium.rayleigh+medium.mie);
                result.loss = result.loss + weight*medium.extinction;
            });
    }
    const auto t = Transmit(Depth(m, p, d, path.distance));
    result.loss = result.loss + t;
    if (path.ground)
    {
        const Vec3 hit = p + d*path.distance;
        const Vec3 normal = hit*(1/Length(hit));
        const double mu = normal.Dot(sun);
        if (mu > 0)
            result.ground = t*SunAt(m, normal*m.radius, sun)*(fixture.groundAlbedo*mu/Pi);
        result.gain = result.gain + t*fixture.groundAlbedo;
    }
    return result;
}

struct Orders
{
    Vec3 air, ground, transfer, exactRayleigh, exactMie;
    double closure = 0;
};

Orders IntegrateOrders(const TransportFixture& fixture, double height, double sunMu, int rows, int columns, int panels)
{
    const auto& m = fixture.medium;
    const Vec3 p{0, m.radius+height, 0};
    const Vec3 sun{std::sqrt(1-sunMu*sunMu), sunMu, 0};
    const double horizon = -std::sqrt(height*(2*m.radius+height))/(m.radius+height);
    Orders value;
    for (const std::array<double,2> interval : {std::array<double,2>{-1, horizon}, {horizon, 1}})
        for (int i = 0; i < rows; ++i)
        {
            const double lo = interval[0]+(interval[1]-interval[0])*i/rows;
            const double hi = interval[0]+(interval[1]-interval[0])*(i+1)/rows;
            Gauss(lo, hi, [&](double mu, double w)
            {
                const double tangent = std::sqrt(std::max(0.0, 1-mu*mu));
                for (int j = 0; j < columns; ++j)
                {
                    const double phi = 2*Pi*(j+.5)/columns;
                    const Vec3 d{tangent*std::cos(phi), mu, tangent*std::sin(phi)};
                    const auto along = Primary(fixture, p, d, sun, panels);
                    const auto incoming = (along.air+along.ground)*(w/(2*columns));
                    value.air = value.air + along.air*(w/(2*columns));
                    value.ground = value.ground + along.ground*(w/(2*columns));
                    value.transfer = value.transfer + along.gain*(w/(2*columns));
                    // Выходной луч направлен к солнечному азимуту под углом 10°.
                    const double cosine = d.Dot(Direction(10));
                    value.exactRayleigh = value.exactRayleigh + incoming*(4*Pi*RayleighPhase(cosine));
                    value.exactMie = value.exactMie + incoming*(4*Pi*MiePhase(cosine, m.g));
                    value.closure = std::max(value.closure, Norm(along.loss-One));
                }
            });
        }
    return value;
}

void Triplet(Vec3 v) { std::cout << ',' << v.x << ',' << v.y << ',' << v.z; }
void Require(bool ok, const char* message) { if (!ok) throw std::runtime_error(message); }
}

int main(int argc, char** argv)
{
    try
    {
        std::cout << std::setprecision(12);
        if (argc == 2 && std::string(argv[1]) == "--ap")
        {
            const auto earth = Earth();
            std::cout << "index,length_km,l_r,l_g,l_b,t_r,t_g,t_b,exit,ground\n";
            const std::array<double,9> lengths{0,.000001,.00001,.001,.2,2,5,59,.1};
            for (size_t index = 0; index < lengths.size(); ++index)
            {
                const bool down = index+1 == lengths.size();
                const Ray ray{.002, {0,down ? -1.0 : 1.0,0}, Direction(5,90), lengths[index]};
                const auto result = Integrate(earth, ray, 8);
                Require(result.valid, "02A AP reference invalid");
                std::cout << index << ',' << lengths[index];
                Triplet(result.radiance);
                Triplet(result.transmittance);
                std::cout << ',' << result.view.exit << ',' << result.view.ground << '\n';
            }
            return 0;
        }
        std::cout << "case,height,mu,air_r,air_g,air_b,ground_r,ground_g,ground_b,f_r,f_g,f_b,psi_r,psi_g,psi_b,"
                     "p2_rayleigh_r,p2_rayleigh_g,p2_rayleigh_b,p2_mie_r,p2_mie_g,p2_mie_b,iso_delta_rayleigh,"
                     "iso_delta_mie,coarse_source_delta,coarse_f_delta,closure,series_remainder\n";
        for (const auto& fixture : TransportFixtures())
        {
            for (const auto& location : {std::array<double,2>{.125,.55}, {.125,0.0}, {.125,-.08}, {16.0,-.08}})
            {
                const auto [h, mu] = location;
                const auto coarse = IntegrateOrders(fixture, h, mu, 2, 24, 4);
                const auto exact = IntegrateOrders(fixture, h, mu, 4, 40, 6);
                const auto L2 = exact.air+exact.ground;
                const auto factor = exact.transfer;
                const auto full = Divide(L2, One-factor);
                Vec3 partial;
                auto term = L2;
                for (int order = 2; order <= 1024; ++order)
                {
                    partial = partial+term;
                    term = term*factor;
                }
                const double residual = Norm(partial-full);
                Require(Norm(factor) < 1, "Non-convergent reference series");
                Require(residual < 1e-11, "Series check");
                if (std::string(fixture.name) == "vacuum" || std::string(fixture.name) == "absorption")
                    Require(Norm(full) == 0 && Norm(factor) == 0, "Zero scattering control");
                if (std::string(fixture.name) == "zero_irradiance")
                    Require(Norm(full * fixture.medium.irradiance) == 0, "Zero irradiation control");
                if (fixture.groundAlbedo == 0)
                    Require(Norm(exact.ground) == 0, "Black ground control");
                std::cout << fixture.name << ',' << h << ',' << mu;
                Triplet(exact.air);
                Triplet(exact.ground);
                Triplet(factor);
                Triplet(full);
                Triplet(exact.exactRayleigh);
                Triplet(exact.exactMie);
                std::cout << ',' << Norm(exact.exactRayleigh-L2) << ',' << Norm(exact.exactMie-L2) << ','
                    << Norm(coarse.air+coarse.ground-L2) << ',' << Norm(coarse.transfer-factor) << ','
                    << exact.closure << ',' << residual << '\n';
            }
        }
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
