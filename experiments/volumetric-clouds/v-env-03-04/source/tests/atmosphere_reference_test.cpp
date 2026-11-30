#include "AtmosphereReference.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>

using namespace atmosphere;
namespace
{
int failures = 0;
void Check(bool condition, const char* name)
{
    if (!condition)
    {
        ++failures;
        std::printf("FAIL %s\n", name);
    }
}

void Near(double a, double b, double eps, const char* name)
{
    Check(std::isfinite(a) && std::abs(a-b) <= eps, name);
}

void Near(Vec3 a, Vec3 b, double eps, const char* name)
{
    Near(a.x,b.x,eps,name);
    Near(a.y,b.y,eps,name);
    Near(a.z,b.z,eps,name);
}

void Limits()
{
    Model m = Earth();
    m.homogeneous = true;
    m.rayleigh = m.ozone = {};
    m.mieExtinction = 0;
    const Ray r{};
    auto a = Integrate(m, r);
    Check(a.valid && a.sunVisible && !a.view.ground, "vacuum geometry");
    Near(a.transmittance, {1,1,1}, 0, "vacuum T");
    Near(a.radiance, {}, 0, "vacuum L");

    m.ozone = {.02,.03,.04};
    a = Integrate(m,r);
    Near(a.transmittance, {std::exp(-1.2), std::exp(-1.8), std::exp(-2.4)},
         1e-13, "homogeneous Beer-Lambert");
    Near(a.radiance, {}, 0, "pure absorption");

    m.ozone = {};
    m.mieExtinction = .05;
    m.mieAlbedo = .6;
    a = Integrate(m,r);
    const double k = m.mieExtinction * m.mieAlbedo * MiePhase(1, m.g);
    const double expected = 60 * k * std::exp(-3.0);
    Near(a.radiance, m.irradiance * expected, 2e-12, "homogeneous collinear Mie radiance");
    std::printf("homogeneous collinear L/E %.12g, analytic %.12g\n", a.radiance.y / m.irradiance.y, expected);

    m.rayleigh = {.01,.02,.03};
    m.mieExtinction = 0;
    a = Integrate(m,r);
    const Vec3 exact{.6*std::exp(-.6),1.2*std::exp(-1.2),1.8*std::exp(-1.8)};
    Near(a.radiance, m.irradiance * exact * RayleighPhase(1), 2e-12,
         "homogeneous collinear Rayleigh radiance");
}

void Phases()
{
    // Независимая составная формула Симпсона по косинусу угла.
    constexpr int n = 524288;
    constexpr double twoPi = 6.2831853071795864769;
    double r = 0, a = 0;
    for (int i = 0; i <= n; ++i)
    {
        const double mu = 2.0*i/n - 1;
        const int w = (i == 0 || i == n) ? 1 : (i % 2 ? 4 : 2);
        r += w * RayleighPhase(mu);
        a += w * MiePhase(mu, .8);
    }
    r *= twoPi * 2 / (3*n);
    a *= twoPi * 2 / (3*n);
    Near(r, 1, 1e-9, "Rayleigh normalization");
    Near(a, 1, 1e-9, "HG normalization");
    std::printf("phase integrals %.12g %.12g\n",r,a);
}

void Geometry()
{
    const auto earth = Earth();
    auto a = Integrate(earth, {0,{0,0,1},{0,1,0}});
    Near(a.view.exit, std::sqrt(60.0*(12720+60)), 1e-8, "surface tangent forward");
    Check(!a.view.ground, "tangent contact is not solid interval");
    a = Integrate(earth, {0,{0,-1,0},{0,1,0}});
    Check(a.view.ground && a.view.exit == 0, "surface inward");
    a = Integrate(earth, {80,{0,-1,0},{0,1,0}});
    Near(a.view.entry,20,2e-8,"outside top entry");
    Near(a.view.exit,80,2e-8,"outside ground exit");
    Check(a.view.ground,"outside nadir stops at ground");
    a = Integrate(earth, {80,{0,-1,0},{0,1,0},30});
    Check(!a.view.ground,"capped path missed ground");
    Near(a.view.exit,30,1e-12,"distance cap");
    a = Integrate(earth, {80,{0,1,0},{0,1,0}});
    Check(a.view.exit == 0 && !a.view.ground,"above atmosphere outward");
    a = Integrate(earth, {60,{0,0,1},{0,1,0}});
    Check(a.view.exit == 0 && !a.view.ground,"top tangent");
    a = Integrate(earth, {.002, {0,1,0},Direction(-6)});
    Check(!a.sunVisible && a.solarTransmittance.x > 0 &&
          a.solarTransmittance.x < 1 && a.litLength > 0 && a.radiance.x > 0,
          "blocked camera and illuminated twilight samples");
    std::printf("-6 deg twilight Lr %.12g, illuminated length %.9g km\n",a.radiance.x,a.litLength);
    a = Integrate(earth, {.002,{0,1,0},Direction(-18)});
    Near(a.radiance,{},0,"deep night planet shadow");
    Check(!a.sunVisible,"deep night geometric visibility");
    Check(!Integrate(earth,{-.01,{0,1,0},{0,1,0}}).valid,"below surface invalid camera");
    Check(!Integrate(earth,{0,{},{0,1,0}}).valid,"zero direction invalid");
    Check(!Integrate(earth,{0,{0,1,0},{0,1,0},std::numeric_limits<double>::quiet_NaN()}).valid,
          "nonfinite cap rejected");
}

void ReciprocityAndConvergence()
{
    const auto m = Earth();
    const auto d = Direction(12);
    const double length = 45;
    const auto p = Vec3{0,m.radius+.002,0} + d*length;
    const double norm = std::hypot(p.x,p.y,p.z);
    const double reverseY = -p.Dot(d)/norm;
    const auto forward = Integrate(m,{.002,d,Direction(30),length});
    const auto backward = Integrate(m,{norm-m.radius,
        {std::sqrt(1-reverseY*reverseY),reverseY,0},Direction(30),length});
    Near(forward.transmittance,backward.transmittance,3e-11,"oblique T reciprocity");

    double maxRefineL = 0, maxRefineT = 0;
    for (int angle : {60,30,10,3,0,-3,-6,-12,-18})
        for (auto view : {Vec3{0,1,0}, Vec3{0,0,1}, Direction(6,180)})
        {
            const Ray r{.002,view,Direction(angle)};
            const auto a = Integrate(m,r,24);
            const auto b = Integrate(m,r,12);
            const auto c = b.radiance - a.radiance;
            const auto dT = b.transmittance - a.transmittance;
            maxRefineL = std::max({maxRefineL,std::abs(c.x),std::abs(c.y),std::abs(c.z)});
            maxRefineT = std::max({maxRefineT,std::abs(dT.x),std::abs(dT.y),std::abs(dT.z)});
            for (double x : {b.radiance.x,b.radiance.y,b.radiance.z})
                Check(x >= 0 && std::isfinite(x),"radiance finite and nonnegative");
            for (double x : {b.transmittance.x,b.transmittance.y,b.transmittance.z})
                Check(x >= 0 && x <= 1 && std::isfinite(x),"transmission bounded and finite");
        }
    std::printf("FP64 refinement 24 -> 12 km: max L %.9g, max T %.9g\n",maxRefineL,maxRefineT);
    Check(maxRefineL < 2e-8 && maxRefineT < 2e-8,"FP64 refinement check");
}
} // namespace

int main()
{
    Limits();
    Phases();
    Geometry();
    ReciprocityAndConvergence();
    std::printf("atmosphere reference: %d failures\n", failures);
    return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}

