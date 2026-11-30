#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "CloudTypes.h"
#include "CloudSettings.h"
#include "WeatherTimeline.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

using namespace clouds;

namespace
{
int failures = 0;

void Check(bool ok, const char* label)
{
    if (!ok)
    {
        ++failures;
        std::printf("FAIL %s\n", label);
    }
}

void Near(double value, double expected, double tolerance, const char* label)
{
    if (!std::isfinite(value) || std::abs(value - expected) > tolerance)
    {
        ++failures;
        std::printf("FAIL %s actual=%.17g expected=%.17g\n", label, value, expected);
    }
}

void Phase(const CloudAdvection& clock, double x, double z, const char* label,
           double tolerance = 1e-9)
{
    const auto& wind = clock.Snapshot().displacement;
    Near(wind.x, x, tolerance, label);
    Near(wind.z, z, tolerance, label);
}

void CheckConstantAndChanges()
{
    const WindXZ wind = HorizontalWindVelocity(10.0, 0.0, 24.0);
    CloudAdvection hour;
    for (uint64_t frame = 1; frame <= 14400; ++frame)
        hour.Advance(frame, 0.25, wind, false);
    Phase(hour, 86400.0, 0.0, "24 m/s for one hour");
    Near(hour.Snapshot().timeSeconds, 3600.0, 0.0, "one-hour clock");

    const auto fixture = FixedCloudAdvection(3600.0, wind);
    Near(fixture.displacement.x, hour.Snapshot().displacement.x, 0.0,
         "constant wind partition and deterministic fixture");
    const uint64_t next = 14401;
    Check(!hour.Advance(next - 1, 10.0, {36.0, 0.0}, false), "duplicate ignored");
    Phase(hour, 86400.0, 0.0, "speed change before advance leaves phase");
    hour.Advance(next, 1.0, {36.0, 0.0}, false);
    Phase(hour, 86436.0, 0.0, "24 to 36 m/s after hour");
    hour.Advance(next + 1, 1.0, {-36.0, 0.0}, false);
    Phase(hour, 86400.0, 0.0, "reversal preserves displacement");
    hour.Advance(next + 2, 2.0, {}, false);
    Phase(hour, 86400.0, 0.0, "wind stop preserves displacement");
    hour.Advance(next + 3, 0.5, {0.0, 36.0}, false);
    Phase(hour, 86400.0, 18.0, "direction change to Z");
    const WindXZ normalized = HorizontalWindVelocity(3.0, 4.0, 25.0);
    Near(normalized.x, 15.0, 1e-12, "XZ normalization x");
    Near(normalized.z, 20.0, 1e-12, "XZ normalization z");
    Phase(CloudAdvection(FixedCloudAdvection(10.0, {})), 0.0, 0.0,
          "wind-off fixed scene");

    std::printf("one hour at 24 m/s: 86400 m; first 36 m/s step: 86436 m\n");
}

double SmoothWindError(uint64_t count)
{
    CloudAdvection clock;
    const double dt = 2.0 / static_cast<double>(count);
    for (uint64_t i = 0; i < count; ++i)
    {
        const double t = static_cast<double>(i) * dt;
        clock.Advance(i + 1, dt, {24.0 + 2.0 * t, 4.0 * t}, false);
    }
    const auto phase = clock.Snapshot().displacement;
    Near(phase.x, 52.0 - 2.0 * dt, 1e-11, "left sample speed change");
    Near(phase.z, 8.0 - 4.0 * dt, 1e-11, "left sample direction change");
    return std::hypot(phase.x - 52.0, phase.z - 8.0);
}

void CheckLifecycle()
{
    CloudAdvection clock(CloudAdvectionSample{4.0, {100.0, -7.0}});
    clock.Advance(1, 30.0, {8.0, 12.0}, true);
    Check(!clock.Advance(1, 30.0, {8.0, 12.0}, false),
          "held frame cannot replay as running");
    Phase(clock, 100.0, -7.0, "pause freezes phase");
    Near(clock.Snapshot().timeSeconds, 4.0, 0.0, "pause freezes time");
    clock.Advance(2, 0.25, {8.0, 12.0}, false);
    Phase(clock, 102.0, -4.0, "resume uses next delta only");
    clock.Advance(3, -40.0, {8.0, 12.0}, false);
    Phase(clock, 102.0, -4.0, "backward input ignored");
    clock.Advance(4, 0.0, {8.0, 12.0}, false);
    Phase(clock, 102.0, -4.0, "zero delta");
    CloudParams p;
    const auto before = BuildCloudConstants({}, p, 320, 200, clock.Snapshot(),
                                            CloudDebugMode::Final);
    const auto quality = GetCloudQualityProfile(CloudQuality::Reference);
    p.stepCount = quality.raySteps;
    p.shadowStepCount = quality.shadowSteps;
    const auto after = BuildCloudConstants({}, p, 160, 100, clock.Snapshot(),
                                           CloudDebugMode::Final);
    Check(before.windNoiseScale.x == after.windNoiseScale.x &&
              before.windNoiseScale.z == after.windNoiseScale.z,
          "quality, resize and repeat constants leave phase unchanged");
    Phase(clock, 102.0, -4.0, "builders never advance");
}

void CheckTransition()
{
    CloudParams a, b, c;
    ApplyOvercastPreset(a);
    ApplyStaticWeatherMode(StaticWeatherMode::RainSF, b);
    ApplyPartlyPreset(c);
    a.windSpeed = 11.0f;
    b.windSpeed = 79.0f;
    c.windSpeed = 0.0f;
    CloudAdvection clock;
    clock.Advance(1, 4.0, {24.0, 2.0}, false);
    const auto& phase = clock.Snapshot();
    const auto pair = BuildTransitionCloudConstants({}, a, a, b, 0.65f,
                                                     320, 200, phase, CloudDebugMode::Final);
    const auto triple = BuildThreeStateCloudConstants({}, c, a, b, c, 0.65f, 0.1f,
                                                      320, 200, phase, CloudDebugMode::Final);
    const auto samePhase = [&](const DirectX::XMFLOAT4& packed)
    {
        return packed.x == 96.0f && packed.y == 0.0f && packed.z == 8.0f;
    };
    Check(pair.transitionParams.x == 2.0f && triple.transitionParams.x == 3.0f,
          "pair and interrupt modes");
    Check(samePhase(pair.windNoiseScale) &&
              samePhase(pair.transitionSource.windNoiseScale) &&
              samePhase(pair.transitionTarget.windNoiseScale) &&
              samePhase(triple.windNoiseScale) &&
              samePhase(triple.transitionSource.windNoiseScale) &&
              samePhase(triple.transitionTarget.windNoiseScale) &&
              samePhase(triple.transitionOuter.windNoiseScale),
          "two and three states receive the same primary/shadow phase");
    Check(triple.transitionSource.windNoiseScale.w == a.noiseScale &&
              triple.transitionTarget.windNoiseScale.w == b.noiseScale &&
              triple.transitionOuter.windNoiseScale.w == c.noiseScale,
          "transition keeps each state's artistic scale");
    Phase(clock, 96.0, 8.0, "interruption retains phase");
}

void CheckPrecision()
{
    constexpr double big = 4e9;
    CloudAdvection clock(CloudAdvectionSample{1e9, {big, -big}});
    const float initialGpuX = static_cast<float>(clock.Snapshot().displacement.x);
    clock.Advance(1, 1.0 / 60.0, {24.0, -24.0}, false);
    Phase(clock, big + 0.4, -big - 0.4, "FP64 phase at large displacement", 1e-6);
    Near(clock.Snapshot().timeSeconds, 1e9 + 1.0 / 60.0, 1e-7, "FP64 long clock");
    const float packed = static_cast<float>(clock.Snapshot().displacement.x);
    Check(packed == initialGpuX, "existing shader ABI has a large-world FP32 limit");
    const double camera = big + 4096.0;
    const double origin = big;
    const float rebased = static_cast<float>(camera - origin) -
        static_cast<float>(clock.Snapshot().displacement.x - origin);
    Near(rebased, 4095.6, 0.001, "joint rebase preserves relative motion");
    std::printf("long-session phase %.9f m, time %.9f s, packed %.0f m, rebased %.6f m\n",
                clock.Snapshot().displacement.x, clock.Snapshot().timeSeconds, packed, rebased);
}
}

int main()
{
    CheckConstantAndChanges();
    const double coarse = SmoothWindError(8);
    const double fine = SmoothWindError(64);
    Near(fine * 8.0, coarse, 1e-11, "smooth wind: first-order convergence");
    std::printf("smooth wind integration error %.9g -> %.9g m\n", coarse, fine);
    CheckLifecycle();
    CheckTransition();
    CheckPrecision();
    std::printf("cloud advection: %d failures\n", failures);
    return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}

