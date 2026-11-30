#include "../shaders/CloudRayMath.hlsli"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>

namespace
{
int failures = 0;

void Expect(bool condition, const char* label)
{
    if (!condition)
    {
        std::printf("FAIL %s\n", label);
        ++failures;
    }
}

void ExpectNear(double actual, double expected, double tolerance, const char* label)
{
    if (!std::isfinite(actual) || std::abs(actual - expected) > tolerance)
    {
        std::printf("FAIL %s actual=%.12g expected=%.12g tolerance=%.4g\n",
                    label, actual, expected, tolerance);
        ++failures;
    }
}

struct Ray
{
    const char* label;
    float y, dy, bottom, top, cap;
    bool hit;
    double entry, exit;
};

void CheckRay(const Ray& ray)
{
    float t0, t1;
    const bool hit = IntersectBoundedCloudSlab(
        ray.y, ray.dy, ray.cap, ray.bottom, ray.top, t0, t1);
    Expect(hit == ray.hit && std::isfinite(t0) && std::isfinite(t1), ray.label);
    if (ray.hit)
    {
        Expect(t1 > t0 && t0 >= 0.0f && t1 <= ray.cap, ray.label);
        ExpectNear(t0, ray.entry, 0.02, ray.label);
        ExpectNear(t1, ray.exit, 0.02, ray.label);
    }
    std::printf("ray %-31s hit=%d [%g, %g] m\n", ray.label, hit, t0, t1);
}

void CheckTransport(const char* label, float sigma, float length, int steps)
{
    constexpr double source = 0.375;
    const float stepTau = sigma * (length / static_cast<float>(steps));
    float tau = 0.0f;
    float transmittance = 1.0f;
    float radiance = 0.0f;
    for (int i = 0; i < steps; ++i)
    {
        const float weight = AdvanceCloudOptics(stepTau, tau, transmittance);
        Expect(std::isfinite(weight) && weight >= 0.0f, label);
        radiance += weight * static_cast<float>(source);
    }
    const double expectedTau = double(sigma) * length;
    ExpectNear(transmittance, std::exp(-expectedTau), 2e-6, label);
    ExpectNear(radiance, -std::expm1(-expectedTau) * source, 2e-6, label);
    std::printf("transport %-25s tau=%.9g T=%.9g L=%.9g steps=%d\n",
                label, tau, transmittance, radiance, steps);
}

float Mix(float a, float b, float weight)
{
    return a + (b - a) * weight;
}
}

int main()
{
    const Ray rays[] = {
        {"parallel below", -1, 0, 0, 1000, 30000, false, 0, 0},
        {"parallel within", 20, 0, 0, 1000, 30000, true, 0, 30000},
        {"parallel on boundary", 1000, -0.0f, 0, 1000, 30000, true, 0, 30000},
        {"parallel above", 1001, 0, 0, 1000, 30000, false, 0, 0},
        {"near-horizontal entry", -0.05f, 5e-6f, 0, 1000, 30000, true, 10000, 30000},
        {"near-horizontal exit", -0.05f, 5e-6f, -1000, 0, 30000, true, 0, 10000},
        {"near-horizontal shadow exit", -0.05f, 5e-5f, -1000, 0, 6000, true, 0, 1000},
        {"near-horizontal descent entry", 0.05f, -5e-6f, -1000, 0, 30000, true, 10000, 30000},
        {"near-horizontal descent exit", 0.05f, -5e-6f, 0, 1000, 30000, true, 0, 10000},
        {"near miss within cap", -0.2f, 5e-6f, 0, 1000, 30000, false, 0, 0},
        {"near-horizontal away", 0.05f, 5e-6f, -1000, 0, 30000, false, 0, 0},
        {"unreachable tiny slope", -1, 1e-30f, 0, 1000, 30000, false, 0, 0},
        {"inside with tiny slope", 1, -1e-30f, 0, 1000, 30000, true, 0, 30000},
        {"inward on face", 1000, -1, 0, 1000, 30000, true, 0, 1000},
        {"outward on face", 1000, 1, 0, 1000, 30000, false, 0, 0},
        {"entry at cap only", -25, 0.25f, 0, 1000, 100, false, 0, 0},
        {"entry and exit", -1, 0.125f, 0, 4, 100, true, 8, 40},
        {"absolute height", 999.95f, 5e-6f, 1000, 2000, 30000, true,
            (1000.0 - double(999.95f)) / double(5e-6f), 30000},
    };
    for (const Ray& ray : rays)
        CheckRay(ray);

    constexpr float thin = 0.02f * 0.000099f;
    CheckTransport("zero", 0.0f, 30000, 64);
    CheckTransport("static thin primary", thin, 30000, 256);
    CheckTransport("static dense primary", 0.02f, 1000, 64);
    CheckTransport("static thin shadow", thin, 1000, 16);
    CheckTransport("ambient homogeneous", 0.002f, 1200, 128);

    // Используем разные extinction для состояний. Оптика перехода
    // получает смешанную sigma и единичный внешний множитель.
    constexpr float a = 0.008f * 0.000061f;
    constexpr float b = 0.024f * 0.000093f;
    constexpr float c = 0.013f * 0.000044f;
    for (float u : {0.0f, 0.000003f, 0.33f, 0.999997f, 1.0f})
    {
        const float sigmaTwo = Mix(a, b, u);
        const float sigmaThree = Mix(Mix(a, b, 0.65f), c, u);
        ExpectNear(sigmaTwo, double(a) * (1.0 - u) + double(b) * u,
                   5e-13, "two-state extinction once");
        ExpectNear(sigmaThree, (double(a) * 0.35 + double(b) * 0.65) *
                             (1.0 - u) + double(c) * u,
                   5e-13, "three-state extinction once");
        CheckTransport("two-state primary", sigmaTwo, 30000, 64);
        CheckTransport("three-state primary", sigmaThree, 30000, 192);
        CheckTransport("two-state shadow", sigmaTwo, 1000, 4);
        CheckTransport("three-state shadow", sigmaThree, 1000, 12);
    }

    for (float dt : {1e-12f, 1e-9f, 1e-6f, 1e-4f, 0.01f, 0.015625f})
    {
        constexpr float initialTau = 0.25f;
        float tau = initialTau;
        float transmittance = std::exp(-tau);
        const double expected = transmittance * -std::expm1(-double(dt));
        const float weight = AdvanceCloudOptics(dt, tau, transmittance);
        ExpectNear(weight, expected, expected * 5e-6, "thin step alpha");
        std::printf("single step tau=%.9g weight=%.9g expected=%.9g\n",
                    dt, weight, expected);
    }

    std::printf("ray math: %d failures\n", failures);
    return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}

