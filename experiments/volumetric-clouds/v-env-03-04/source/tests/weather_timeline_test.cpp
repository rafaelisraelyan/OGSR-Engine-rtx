#include "WeatherTimeline.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <initializer_list>

namespace
{
int g_failures = 0;

void Expect(bool condition, const char* message)
{
    if (!condition)
    {
        std::printf("FAIL: %s\n", message);
        ++g_failures;
    }
}

void ExpectNear(float actual, float expected, const char* message,
                float tolerance = 1.0e-5f)
{
    if (!std::isfinite(actual) || std::fabs(actual - expected) > tolerance)
    {
        std::printf("FAIL: %s (actual %.9g expected %.9g)\n",
                    message, actual, expected);
        ++g_failures;
    }
}

clouds::WeatherTimelinePlan MakePlan(
    std::initializer_list<clouds::StaticWeatherMode> modes, float duration)
{
    clouds::WeatherTimelinePlan plan;
    plan.modes.assign(modes.begin(), modes.end());
    plan.segmentDuration = duration;
    return plan;
}

constexpr float kBoundsTolerance = 1e-4f;
constexpr float kOpticalTolerance = 2e-6f;
constexpr float kEpsilonMix = 1e-7f;

clouds::CloudParams Layer(float bottom, float top)
{
    clouds::CloudParams params;
    params.layerBottom = bottom;
    params.layerTop = top;
    params.weatherHeightVariation = 0.0f;
    return params;
}

clouds::CloudFrameConstants StaticFrame(const clouds::CloudParams& params)
{
    return clouds::BuildCloudConstants(
        {}, params, 80, 50, clouds::CloudAdvectionSample{17.0, {}}, clouds::CloudDebugMode::Final,
        clouds::CloudDensityModel::Legacy, clouds::ReferenceStage::Height,
        {}, 42);
}

clouds::CloudFrameConstants Pair(const clouds::CloudParams& a,
                                 const clouds::CloudParams& b, float mix)
{
    return clouds::BuildTransitionCloudConstants(
        {}, clouds::LerpCloudParams(a, b, mix), a, b, mix, 80, 50, clouds::CloudAdvectionSample{17.0, {}},
        clouds::CloudDebugMode::Final, clouds::CloudDensityModel::Legacy,
        clouds::ReferenceStage::Height, {}, 42);
}

void ExpectBounds(const clouds::CloudFrameConstants& frame, float bottom,
                  float top, const char* message)
{
    ExpectNear(frame.transitionParams.z, bottom, message, kBoundsTolerance);
    ExpectNear(frame.transitionParams.w, top, message, kBoundsTolerance);
}

float ClippedLength(DirectX::XMFLOAT2 bounds, DirectX::XMFLOAT2 slab,
                    float originY, float dy, float cap)
{
    // Эталон пересечения в координатах высоты для вертикальных лучей.
    const float rayEnd = originY + dy * cap;
    const float start = std::max({ bounds.x, slab.x, std::min(originY, rayEnd) });
    const float end = std::min({ bounds.y, slab.y, std::max(originY, rayEnd) });
    return std::max(end - start, 0.0f);
}

void TestTransitionBounds()
{
    using namespace clouds;
    const CloudParams low = Layer(1000.0f, 2000.0f);
    const CloudParams overlap = Layer(1500.0f, 2500.0f);
    const CloudParams high = Layer(4000.0f, 5000.0f);
    CloudParams sf = Layer(3000.0f, 4000.0f);
    sf.stormFront = true;

    const auto separated = Pair(low, high, 0.25f);
    ExpectBounds(separated, 650.0f, 5350.0f, "separated layer support");
    ExpectNear(separated.transitionSamplingBounds.x, 1400.0f,
               "separated layer sampling bottom", kBoundsTolerance);
    ExpectNear(separated.transitionSamplingBounds.y, 3100.0f,
               "separated layer sampling top", kBoundsTolerance);
    ExpectBounds(Pair(low, overlap, 0.75f), 650.0f, 2850.0f,
                 "partial overlap support");
    ExpectBounds(Pair(low, high, 0.0f), 650.0f, 2350.0f, "zero target weight");
    ExpectBounds(Pair(low, high, 1.0f), 3650.0f, 5350.0f, "zero source weight");
    for (float epsilon : { kEpsilonMix, 1.0e-5f })
    {
        ExpectBounds(Pair(low, high, epsilon), 650.0f, 5350.0f,
                     "epsilon target is included");
        ExpectBounds(Pair(low, high, 1.0f - epsilon), 650.0f, 5350.0f,
                     "epsilon source is included");
    }
    const auto reverse = Pair(high, low, 0.75f);
    ExpectBounds(reverse, separated.transitionParams.z, separated.transitionParams.w,
                 "reverse has the same support");
    ExpectNear(reverse.transitionSamplingBounds.x, separated.transitionSamplingBounds.x,
               "reverse sampling bottom", kBoundsTolerance);
    ExpectNear(reverse.transitionSamplingBounds.y, separated.transitionSamplingBounds.y,
               "reverse sampling top", kBoundsTolerance);

    CloudParams overcast, rain;
    ApplyStaticWeatherMode(StaticWeatherMode::Overcast, overcast);
    ApplyStaticWeatherMode(StaticWeatherMode::RainSF, rain);
    const auto overcastToRain = Pair(overcast, rain, 0.25f);
    const auto rainToOvercast = Pair(rain, overcast, 0.75f);
    ExpectBounds(rainToOvercast, overcastToRain.transitionParams.z,
                 overcastToRain.transitionParams.w, "Overcast/RainSF forward/reverse");
    ExpectNear(rainToOvercast.transitionSamplingBounds.y,
               overcastToRain.transitionSamplingBounds.y,
               "Overcast/RainSF reference grid is symmetric", kBoundsTolerance);
    Expect(overcastToRain.transitionSource.stormFrontParams2.w == 0.0f &&
               overcastToRain.transitionTarget.stormFrontParams2.w == 1.0f &&
               rainToOvercast.transitionSource.stormFrontParams2.w == 1.0f &&
               rainToOvercast.transitionTarget.stormFrontParams2.w == 0.0f,
           "Overcast and RainSF use their own density states in both directions");

    const auto three = [&](float inner, float outer)
    {
        return BuildThreeStateCloudConstants(
            {}, low, low, high, sf, inner, outer, 80, 50, clouds::CloudAdvectionSample{17.0, {}},
            CloudDebugMode::Final);
    };
    const auto mixed = three(0.25f, kEpsilonMix);
    ExpectBounds(mixed, 650.0f, 7000.0f, "three states include SF top cap");
    ExpectNear(mixed.layerShape.w, 1.0f, "three-state sigma uses unit multiplier");
    ExpectBounds(three(0.0f, 0.0f), 650.0f, 2350.0f, "zero inner target and outer");
    ExpectBounds(three(1.0f, 0.0f), 3650.0f, 5350.0f, "zero inner source and outer");
    ExpectBounds(three(1.0f, 0.25f), 2650.0f, 7000.0f, "zero inner source only");
    ExpectBounds(three(0.25f, 1.0f), 2650.0f, 7000.0f, "outer endpoint only");
    ExpectBounds(three(kEpsilonMix, 1.0f - kEpsilonMix), 650.0f, 7000.0f,
                 "nested small nonzero weights keep all bounds");

    // Аналитический fixture V-MATH-01. После взвешивания sigma=0.003 / м
    // на всём первом слое. Второй слой расширяет охват, но прозрачен.
    const DirectX::XMFLOAT2 a{ 1000.0f, 2000.0f };
    const DirectX::XMFLOAT2 b{ 2000.0f, 3000.0f };
    const auto support = BlendCloudSupport(a, b, 0.5f);
    const auto oldBounds = LerpCloudBounds(a, b, 0.5f);
    const float viewTau = 0.003f * ClippedLength(support, a, 0.0f, 1.0f, 4000.0f);
    const float sunTau = 0.003f * ClippedLength(support, a, 3500.0f, -1.0f, 4000.0f);
    const float oldTau = 0.003f * ClippedLength(oldBounds, a, 0.0f, 1.0f, 4000.0f);
    ExpectNear(viewTau, 3.0f, "primary full optical depth", kOpticalTolerance);
    ExpectNear(sunTau, 3.0f, "shadow full optical depth", kOpticalTolerance);
    ExpectNear(std::exp(-viewTau), 0.0497870684f, "corrected transmittance", kOpticalTolerance);
    ExpectNear(std::exp(-oldTau), 0.2231301601f, "old clipped transmittance", kOpticalTolerance);
    std::printf("V-MATH-02A oracle: view tau=%.9g sun tau=%.9g T=%.9g old T=%.9g\n",
                viewTau, sunTau, std::exp(-viewTau), std::exp(-oldTau));
}

void TestInterruptedLegacy()
{
    using namespace clouds;
    CloudParams clear, partly, rain;
    ApplyStaticWeatherMode(StaticWeatherMode::Clear, clear);
    ApplyStaticWeatherMode(StaticWeatherMode::Partly, partly);
    ApplyStaticWeatherMode(StaticWeatherMode::RainSF, rain);
    auto plan = MakePlan({ StaticWeatherMode::Clear, StaticWeatherMode::Partly }, 1.0f);
    plan.hasInterrupt = true;
    plan.interruptPhase = 0.5f;
    plan.interruptTarget = StaticWeatherMode::RainSF;
    plan.interruptDuration = 1.0f;

    const auto before = EvaluateWeatherTimeline(plan, 0.5f - 1e-6f);
    const auto start = EvaluateWeatherTimeline(plan, 0.5f);
    Expect(before.kind == WeatherTimelineKind::Legacy, "legacy before interrupt");
    Expect(start.kind == WeatherTimelineKind::LegacyInterrupted, "legacy interrupted");
    const auto startBlend = ResolveLegacyInterrupt(start, clear, partly, rain);
    Expect(!startBlend.blendDensity, "exact interrupt start uses original static path");
    const auto actualStatic = StaticFrame(startBlend.common);
    const auto legacyStatic = StaticFrame(LerpCloudParams(clear, partly, start.sourceMix));
    const auto actualDensity = MakeCloudDensityState(actualStatic);
    const auto legacyDensity = MakeCloudDensityState(legacyStatic);
    Expect(std::memcmp(&actualDensity, &legacyDensity, sizeof(actualDensity)) == 0,
           "interrupt start preserves the interpolated legacy field");
    ExpectNear(before.sourceMix, start.sourceMix, "legacy time approaches interrupt", kOpticalTolerance);

    const auto mid = EvaluateWeatherTimeline(plan, 1.0f);
    const auto midBlend = ResolveLegacyInterrupt(mid, clear, partly, rain);
    Expect(midBlend.blendDensity, "legacy interruption into RainSF uses density blend at mid");
    const auto frame = BuildTransitionCloudConstants(
        {}, midBlend.common, midBlend.current, rain, mid.outerMix, 80, 50, clouds::CloudAdvectionSample{17.0, {}},
        CloudDebugMode::Final, CloudDensityModel::Legacy, ReferenceStage::Height,
        {}, 42);
    Expect(frame.transitionParams.x == 2.0f && frame.transitionParams.y == 0.5f,
           "interrupted legacy has two states with the outer mix");
    Expect(std::memcmp(&frame.transitionSource, &legacyDensity, sizeof(legacyDensity)) == 0,
           "transition source is the actual legacy snapshot");
    Expect(frame.transitionTarget.stormFrontParams2.w == 1.0f,
           "RainSF target uses SF density before endpoint");
    Expect(frame.layerShape.w == 1.0f, "two-state sigma uses unit multiplier");
    Expect(frame.cameraPositionTime.w == actualStatic.cameraPositionTime.w &&
               frame.referenceDebug.z == actualStatic.referenceDebug.z &&
               frame.referenceDebug.w == actualStatic.referenceDebug.w &&
               frame.transitionSource.windNoiseScale.x == actualStatic.windNoiseScale.x,
           "cloud time, seed phase and source wind remain continuous");

    auto nearStart = start;
    nearStart.outerMix = kEpsilonMix;
    auto nearEnd = start;
    nearEnd.outerMix = 1.0f - kEpsilonMix;
    const auto epsilonStart = ResolveLegacyInterrupt(nearStart, clear, partly, rain);
    const auto epsilonEnd = ResolveLegacyInterrupt(nearEnd, clear, partly, rain);
    Expect(epsilonStart.blendDensity,
           "epsilon start uses density blend");
    Expect(epsilonEnd.blendDensity,
           "epsilon end uses density blend");
    ExpectNear(epsilonStart.common.sunIntensity, startBlend.common.sunIntensity,
               "light is continuous when interruption starts", kOpticalTolerance);
    ExpectNear(epsilonEnd.common.sunIntensity, rain.sunIntensity,
               "light approaches exact RainSF at the endpoint", kOpticalTolerance);
    const auto end = EvaluateWeatherTimeline(plan, 1.5f);
    const auto endBlend = ResolveLegacyInterrupt(end, clear, partly, rain);
    Expect(!endBlend.blendDensity && endBlend.common.stormFront,
           "exact interrupt endpoint uses original static RainSF");
    Expect(!ResolveLegacyInterrupt(mid, clear, partly, clear).blendDensity,
           "legacy-only interrupted transition stays on legacy path");
}
} // namespace

int main()
{
    using namespace clouds;
    TestTransitionBounds();
    TestInterruptedLegacy();

    // Uninterrupted canonical scenario A: four segments of 0.5 s.
    {
        WeatherTimelinePlan plan = MakePlan(
            { StaticWeatherMode::Clear, StaticWeatherMode::Partly,
              StaticWeatherMode::Overcast, StaticWeatherMode::RainSF,
              StaticWeatherMode::Partly }, 0.5f);
        Expect(WeatherTimelinePlanValid(plan), "scenario A plan is valid");
        ExpectNear(WeatherTimelineBaseEnd(plan), 2.0f,
                   "scenario A base end");
        ExpectNear(WeatherTimelineEffectiveEnd(plan), 2.0f,
                   "scenario A effective end without interrupt");
        ExpectNear(WeatherTimelineClampTime(plan, 99.0f), 2.0f,
                   "scenario A clamps past the end");

        const WeatherTimelineVisual start =
            EvaluateWeatherTimeline(plan, 0.0f);
        Expect(start.kind == WeatherTimelineKind::Legacy,
               "scenario A starts in the legacy path");
        Expect(start.source == StaticWeatherMode::Clear &&
                   start.target == StaticWeatherMode::Partly,
               "scenario A first segment modes");
        ExpectNear(start.sourceMix, 0.0f, "scenario A first mix");

        const WeatherTimelineVisual end =
            EvaluateWeatherTimeline(plan, 2.0f);
        Expect(end.kind == WeatherTimelineKind::TwoState,
               "scenario A final SF segment uses two-state");
        Expect(end.source == StaticWeatherMode::RainSF &&
                   end.target == StaticWeatherMode::Partly,
               "scenario A final segment modes");
        ExpectNear(end.sourceMix, 1.0f, "scenario A final mix");
    }

    // Canonical live i65: 65% of 0.5 s, then 0.5 s to Partly.
    {
        WeatherTimelinePlan plan = MakePlan(
            { StaticWeatherMode::Overcast, StaticWeatherMode::RainSF }, 0.5f);
        plan.hasInterrupt = true;
        plan.interruptSegment = 0;
        plan.interruptPhase = 0.65f;
        plan.interruptTarget = StaticWeatherMode::Partly;
        plan.interruptDuration = 0.5f;

        Expect(WeatherTimelineInterruptValid(plan), "i65 interrupt is valid");
        ExpectNear(WeatherTimelineBaseEnd(plan), 0.5f, "i65 base end");
        ExpectNear(WeatherTimelineInterruptStart(plan), 0.325f,
                   "i65 interrupt start");
        ExpectNear(WeatherTimelineEffectiveEnd(plan), 0.825f,
                   "i65 effective end extends the sequence");

        const WeatherTimelineVisual before =
            EvaluateWeatherTimeline(plan, 0.324999f);
        ExpectNear(before.outerMix, 0.0f, "i65 pre-interrupt outer mix");
        const float baseMix = WeatherTimelineCurve(0.65f);
        ExpectNear(before.sourceMix, baseMix, "i65 pre-interrupt inner mix");

        const WeatherTimelineVisual start =
            EvaluateWeatherTimeline(plan, 0.325f);
        ExpectNear(start.outerMix, 0.0f, "i65 interrupt starts at zero");
        ExpectNear(start.sourceMix, baseMix, "i65 start preserves inner mix");

        const WeatherTimelineVisual middle =
            EvaluateWeatherTimeline(plan, 0.575f);
        ExpectNear(middle.outerMix, 0.5f, "i65 midpoint outer mix");
        ExpectNear(middle.sourceMix, baseMix, "i65 midpoint inner mix");

        const WeatherTimelineVisual end =
            EvaluateWeatherTimeline(plan, 0.825f);
        ExpectNear(end.outerMix, 1.0f, "i65 reaches the new target");
        Expect(end.outerMix == 1.0f, "i65 outer mix is exactly one at end");
        Expect(end.kind == WeatherTimelineKind::ThreeState,
               "i65 target uses the three-state contract");

        const WeatherTimelineVisual after =
            EvaluateWeatherTimeline(plan, 5.0f);
        ExpectNear(after.outerMix, 1.0f,
                   "i65 stays at the new target after the end");
        ExpectNear(WeatherTimelineClampTime(plan, 5.0f), 0.825f,
                   "i65 clamps to the extended end");
    }

    // i35 returns to the source and still completes without a jump.
    {
        WeatherTimelinePlan plan = MakePlan(
            { StaticWeatherMode::Overcast, StaticWeatherMode::RainSF }, 1.0f);
        plan.hasInterrupt = true;
        plan.interruptSegment = 0;
        plan.interruptPhase = 0.35f;
        plan.interruptTarget = StaticWeatherMode::Overcast;
        plan.interruptDuration = 1.0f;

        ExpectNear(WeatherTimelineInterruptStart(plan), 0.35f,
                   "i35 interrupt start");
        ExpectNear(WeatherTimelineEffectiveEnd(plan), 1.35f,
                   "i35 effective end extends the sequence");

        const WeatherTimelineVisual pre =
            EvaluateWeatherTimeline(plan, 0.349999f);
        Expect(pre.kind == WeatherTimelineKind::TwoState,
               "i35 pre state is two-state");
        const WeatherTimelineVisual post =
            EvaluateWeatherTimeline(plan, 0.350001f);
        Expect(post.kind == WeatherTimelineKind::TwoState,
               "i35 post state is two-state");
        ExpectNear(post.outerMix, 0.0f, "i35 post starts at the current mix");

        const WeatherTimelineVisual end =
            EvaluateWeatherTimeline(plan, 1.35f);
        ExpectNear(end.outerMix, 1.0f, "i35 reaches source again");
        ExpectNear(end.sourceMix, 0.0f, "i35 final source mix is zero");
    }

    // Late interrupt in the last segment of a four-mode timeline.
    {
        WeatherTimelinePlan plan = MakePlan(
            { StaticWeatherMode::Clear, StaticWeatherMode::Partly,
              StaticWeatherMode::Overcast, StaticWeatherMode::RainSF }, 0.5f);
        plan.hasInterrupt = true;
        plan.interruptSegment = 2;
        plan.interruptPhase = 0.65f;
        plan.interruptTarget = StaticWeatherMode::Partly;
        plan.interruptDuration = 0.5f;

        ExpectNear(WeatherTimelineBaseEnd(plan), 1.5f,
                   "late interrupt base end");
        ExpectNear(WeatherTimelineInterruptStart(plan), 1.325f,
                   "late interrupt start");
        ExpectNear(WeatherTimelineEffectiveEnd(plan), 1.825f,
                   "late interrupt extends past the original total");
        Expect(WeatherTimelineEffectiveEnd(plan) >
                   WeatherTimelineBaseEnd(plan),
               "late interrupt effective end exceeds base end");

        const WeatherTimelineVisual end =
            EvaluateWeatherTimeline(plan, 1.825f);
        ExpectNear(end.outerMix, 1.0f,
                   "late interrupt reaches the new target");
        Expect(end.source == StaticWeatherMode::Overcast &&
                   end.target == StaticWeatherMode::RainSF &&
                   end.outer == StaticWeatherMode::Partly,
               "late interrupt keeps source/target/outer modes");
    }

    // Invalid plans are safe: zero is returned for duration, invalid
    // interrupts are ignored, and non-finite timestamps clamp to zero.
    {
        WeatherTimelinePlan oneMode = MakePlan(
            { StaticWeatherMode::Clear }, 1.0f);
        Expect(!WeatherTimelinePlanValid(oneMode),
               "one-mode plan is invalid");
        ExpectNear(WeatherTimelineEffectiveEnd(oneMode), 0.0f,
                   "invalid plan effective end is zero");
        Expect(EvaluateWeatherTimeline(oneMode, 1.0f).kind ==
                   WeatherTimelineKind::Invalid,
               "invalid plan evaluates as invalid");

        WeatherTimelinePlan zeroDuration = MakePlan(
            { StaticWeatherMode::Clear, StaticWeatherMode::Partly }, 0.0f);
        Expect(!WeatherTimelinePlanValid(zeroDuration),
               "zero-duration plan is invalid");
        ExpectNear(WeatherTimelineEffectiveEnd(zeroDuration), 0.0f,
                   "zero-duration effective end is zero");

        WeatherTimelinePlan badSegment = MakePlan(
            { StaticWeatherMode::Clear, StaticWeatherMode::Partly }, 1.0f);
        badSegment.hasInterrupt = true;
        badSegment.interruptSegment = 2;
        badSegment.interruptPhase = 0.5f;
        badSegment.interruptDuration = 1.0f;
        Expect(!WeatherTimelineInterruptValid(badSegment),
               "out-of-range interrupt segment is invalid");
        ExpectNear(WeatherTimelineEffectiveEnd(badSegment), 1.0f,
                   "invalid interrupt leaves the base end");

        WeatherTimelinePlan zeroInterrupt = MakePlan(
            { StaticWeatherMode::Clear, StaticWeatherMode::Partly }, 1.0f);
        zeroInterrupt.hasInterrupt = true;
        zeroInterrupt.interruptPhase = 0.5f;
        zeroInterrupt.interruptDuration = 0.0f;
        Expect(!WeatherTimelineInterruptValid(zeroInterrupt),
               "zero interrupt duration is invalid");
        ExpectNear(WeatherTimelineEffectiveEnd(zeroInterrupt), 1.0f,
                   "zero interrupt duration leaves the base end");

        WeatherTimelinePlan valid = MakePlan(
            { StaticWeatherMode::Clear, StaticWeatherMode::Partly }, 1.0f);
        const float nan = std::nanf("");
        ExpectNear(WeatherTimelineClampTime(valid, nan), 0.0f,
                   "non-finite time clamps to zero");
        ExpectNear(WeatherTimelineClampTime(valid, -3.0f), 0.0f,
                   "negative time clamps to zero");
    }

    if (g_failures != 0)
    {
        std::printf("WEATHER TIMELINE TESTS: FAIL (%d)\n", g_failures);
        return 1;
    }

    std::printf("WEATHER TIMELINE TESTS: PASS\n");
    return 0;
}
