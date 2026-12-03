#include "GameDx12EnvironmentInput.h"
#include "GameDx12SolarState.h"
#include "GameDx12SolarProbeControl.h"
#include "GameDx12SunCascades.h"

#include <cstdio>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>

using gamelight12::Vec3;
using namespace gamesolar12;

namespace
{
struct Key { float x = 0.0f, y = -20.0f; };
const Key DefaultKeys[24]{};

void Check(bool ok, const char* reason)
{
    if (!ok)
        throw std::runtime_error(reason);
}

double Distance(Vec3 a, Vec3 b)
{
    return std::hypot(double{a.x} - b.x, double{a.y} - b.y, double{a.z} - b.z);
}

Vec3 LegacyRay(float seconds)
{
    constexpr float pi = std::numbers::pi_v<float>;
    constexpr float radians = pi / 180.f;
    const auto [declination, correction] = envsun::LegacyOrbit((360.f / 365.25f) * (180.f + seconds / 86400.f) * radians);
    const float decl = declination * radians;
    const float latitude = 50.27f * radians;
    float sha = (seconds / 3600.f - 12.f) * 15.f - 30.4f + correction;
    if (sha > 180.f) sha -= 360.f;
    if (sha < -180.f) sha += 360.f;
    const float zenith = std::acos(std::clamp(std::sin(latitude) * std::sin(decl) +
        std::cos(latitude) * std::cos(decl) * std::cos(sha * radians), -1.f, 1.f));
    const float cosine = (std::sin(decl) - std::sin(latitude) * std::cos(zenith)) / (std::sin(zenith) * std::cos(latitude));
    float heading = std::acos(std::clamp(cosine, -1.f, 1.f)) + pi;
    if (sha < 0) heading = 2 * pi - heading;
    const float pitch = -(std::max)(pi / 2 - zenith, radians);
    return {-std::cos(pitch) * std::sin(heading), std::sin(pitch), std::cos(pitch) * std::cos(heading)};
}

FrameState Dynamic(double time)
{
    const envsun::ClockSample source{envsun::Mode::Dynamic, static_cast<float>(time)};
    return CaptureState({time, time}, source, DefaultKeys, {LegacyRay(static_cast<float>(time)), {}});
}

void CheckDynamic()
{
    double maxLegacyDelta = 0.0, maxStep = 0.0;
    for (int second = 0; second < 86400; ++second)
    {
        const auto current = Dynamic(second);
        Check(current.directionValid && current.geometryValid, "dynamic finite, downward rays");
        Check(std::abs(Distance(current.effectiveDirection, {}) - 1.0) < 1e-7, "unit direction");
        if (second < 23 * 3600)
            maxLegacyDelta = (std::max)(maxLegacyDelta, Distance(current.effectiveDirection, current.liveDirection));
        const auto next = Dynamic(second + 1);
        maxStep = (std::max)(maxStep, Distance(current.effectiveDirection, next.effectiveDirection));
    }
    Check(maxLegacyDelta < 0.0005, "rate 1 agrees with R4 outside midnight closure, including meridians");
    Check(maxStep < 0.001, "one-second trajectory continuity across the full day");
    Check(Distance(Dynamic(86399.99).effectiveDirection, Dynamic(0.01).effectiveDirection) < 1e-5,
        "continuous at midnight");
    Check(Dynamic(5 * 3600).geometricAltitude < 0 && Dynamic(8 * 3600).geometricAltitude > 0 &&
        Dynamic(20 * 3600).geometricAltitude > 0 && Dynamic(23 * 3600).geometricAltitude < 0,
        "rise/set and below-horizon geometry");
    const auto dawn = Dynamic(7 * 3600).effectiveDirection;
    const auto dusk = Dynamic(21 * 3600).effectiveDirection;
    Check(dawn.x < 0 && dusk.x > 0 && Azimuth(dawn) < 180 && Azimuth(dusk) > 180,
        "the source rises on +X and sets on -X; rays have the opposite signs");
    Check(std::abs(Altitude(Dynamic(0).effectiveDirection) - 1) < 1e-6 &&
        Altitude(Dynamic(14 * 3600).effectiveDirection) > 60, "R4 effective altitude floor and midday height");
    std::printf("PASS dynamic R4 parity (max chord %.9f), 86400 continuity steps (max chord %.9f), rise/set, quadrants and midnight\n",
        maxLegacyDelta, maxStep);
}

void CheckHourly()
{
    Key keys[24]{};
    keys[23] = {359, -15};
    keys[0] = {1, -25};
    keys[1] = {3, -35};
    const envsun::ClockSample source{envsun::Mode::Hourly};
    const auto sample = [&](double time) { return CaptureState({time, time}, source, keys, {}); };
    const auto halfway = sample(23.5 * 3600);
    Check(halfway.directionValid && std::abs(halfway.effectiveDirection.x) < 1e-7 && halfway.effectiveDirection.z > 0 &&
        std::abs(halfway.geometricAltitude - 20) < 1e-6, "short heading path 359 -> 1 and signed pitch");
    Check(Distance(sample(86399.99).effectiveDirection, sample(0.01).effectiveDirection) < 1e-6,
        "hourly table closes across midnight");
    Check(Distance(sample(3599.99).effectiveDirection, sample(3600.01).effectiveDirection) < 1e-6,
        "hourly table is continuous across a key");
    keys[0].y = 5;
    Check(!sample(0).directionValid && sample(0).geometricAltitude < 0,
        "hourly keys retain authored pitch and reject upward light");
    std::puts("PASS hourly shortest angular interpolation, keys, signed pitch and midnight");
}

void CheckClock()
{
    const auto clock = [](uint64_t ms, uint32_t device, float gameRate = 12.0f)
    {
        return envsun::ClockSample{envsun::Mode::Dynamic, static_cast<float>(ms % envsun::DayMilliseconds) / 1000.f,
            ms, device, gameRate, true};
    };
    const uint64_t start = envsun::DayMilliseconds - 3000;
    for (const double rate : {1.0, 0.5, 0.25})
    {
        double expected = envsun::WrapDay(86397 + 12 * rate);
        for (const uint32_t frames : {20u, 60u, 144u})
        {
            PhaseClock phase;
            const auto first = phase.Capture(1, clock(start, 0), rate);
            Check(first.effectiveSeconds == first.sourceSeconds && std::string_view(first.reset) == "first_capture", "phase anchor");
            for (uint32_t frame = 1; frame <= frames; ++frame)
            {
                const uint32_t elapsed = frame * 1000 / frames;
                const auto current = phase.Capture(1, clock(start + 12u * elapsed, elapsed), rate);
                Check(!current.reset, "normal advancement and wrap");
                if (frame == frames)
                    Check(current.effectiveSeconds == expected && current.sourceSeconds == 9, "proportional phase, FPS independent");
            }
        }
        std::printf("PASS rate %.2f, 20/60/144 FPS, source=9.000 effective=%.3f\n", rate, expected);
    }

    PhaseClock phase;
    phase.Capture(1, clock(start, UINT32_MAX - 10), 0.5);
    Check(!phase.Capture(1, clock(start + 384, 21), 0.5).reset, "device-clock wrap");
    const auto forward = phase.Capture(1, clock(start + envsun::DayMilliseconds, 22), 0.5);
    Check(std::string_view(forward.reset) == "time_forward_jump" && forward.effectiveSeconds == forward.sourceSeconds, "whole-day time skip");
    const auto rewind = phase.Capture(1, clock(start, 23), 0.5);
    Check(std::string_view(rewind.reset) == "time_backward", "rewind");
    const auto reload = phase.Capture(2, clock(start, 23), 0.5);
    Check(std::string_view(reload.reset) == "level_or_save", "level/save session reset even with same time");
    auto manual = clock(start, 23);
    manual.levelClock = false;
    const auto fallback = phase.Capture(2, manual, 0.5);
    Check(fallback.rate == 1 && std::string_view(fallback.reset) == "level_clock_unavailable", "editor time falls back");
    Check(std::string_view(phase.Capture(2, clock(start, 23), 0.5).reset) == "level_clock_restored", "return from editor clock");
    phase.Capture(2, clock(start + 1200, 123), 0.5);
    auto saved = clock(start + 1200, 123);
    saved.saveGeneration = 1;
    const auto quickload = phase.Capture(2, saved, 0.5);
    Check(std::string_view(quickload.reset) == "save_loaded" && quickload.effectiveSeconds == quickload.sourceSeconds,
        "same-level quickload reanchors even when the game timestamp is identical");
    Check(!phase.Capture(2, saved, 0.5).reset, "save generation is edge-triggered");
    manual.mode = envsun::Mode::Descriptor;
    Check(phase.Capture(2, manual, 0.25).rate == 1, "descriptor sunlight follows weather");
    const auto broken = std::numeric_limits<float>::quiet_NaN();
    Check(!CaptureState({}, manual, DefaultKeys, {{broken, -1, 0}, {}}).directionValid, "reject non-finite live direction");
    std::puts("PASS time jumps, level reload, same-level quickload, device wrap, clock fallback and non-finite direction");
}

void CheckWeatherDirectionOverride()
{
    constexpr uint64_t startMs = 12 * 3600 * 1000;
    const Vec3 fixed{0, -1, 0};
    const EnvironmentLight flash{{3, -4, 0}, {0.25f, 0.75f, 1.50f}};
    const EnvironmentLight ordinary{{0, -1, 0}, {0.05f, 0.10f, 0.20f}};
    Key keys[24]{};
    keys[12] = {25, -20};
    keys[13] = {65, -50};
    for (const auto mode : {envsun::Mode::Dynamic, envsun::Mode::Hourly})
    {
        for (const double rate : {1.0, 0.5, 0.25})
        {
            PhaseClock clock, referenceClock;
            Vec3 initial;
            for (uint32_t frame = 0; frame <= 5; ++frame)
            {
                const auto seconds = 12 * 3600 + 12 * frame;
                envsun::ClockSample source{mode, static_cast<float>(seconds), startMs + 12000 * frame, 1000 * frame, 12, true};
                const auto referencePhase = referenceClock.Capture(1, source, rate);
                const auto reference = CaptureState(referencePhase, source, keys, ordinary);
                // Начало, продолжение и последний кадр фактической записи Thunderbolt.
                source.weatherDirectionOverride = frame >= 1 && frame <= 3;
                const auto phase = clock.Capture(1, source, rate);
                const auto& input = source.weatherDirectionOverride ? flash : ordinary;
                const auto state = CaptureState(phase, source, keys, input);
                const auto probe = CaptureState(phase, source, keys, input, &fixed);
                if (frame == 0)
                    initial = state.effectiveDirection;
                Check(phase.sourceSeconds == seconds && phase.effectiveSeconds == 12 * 3600 + rate * 12 * frame &&
                    phase.effectiveSeconds == referencePhase.effectiveSeconds && phase.rate == rate &&
                    (frame == 0 || !phase.reset), "weather override must not reset or pause solar phase");
                Check(state.directionValid && state.weatherDirectionOverride == source.weatherDirectionOverride &&
                    Distance(state.color, input.color) == 0 && Distance(probe.color, input.color) == 0,
                    "direction and raw color come from the same environment sample");
                if (source.weatherDirectionOverride)
                {
                    const Vec3 expected{0.6f, -0.8f, 0};
                    Check(!state.geometryValid && Distance(state.effectiveDirection, expected) < 1e-7 &&
                        Distance(probe.effectiveDirection, expected) < 1e-7 &&
                        Distance(state.liveDirection, state.effectiveDirection) == 0,
                        "authoritative weather ray is used for every written frame, including with a fixed probe");
                    Check(!CaptureState(phase, source, keys, {{0, 0, 0}, flash.color}).directionValid,
                        "invalid override cannot reuse the trajectory with flash brightness");
                }
                else
                {
                    Check(state.geometryValid && Distance(state.effectiveDirection, reference.effectiveDirection) == 0 &&
                        Distance(probe.effectiveDirection, fixed) == 0,
                        "resume current trajectory or prior fixed reference on the first non-override frame");
                    if (frame == 4)
                        Check(Distance(state.effectiveDirection, initial) > 1e-5, "resumed sun must have advanced during the effect");
                }
            }
            std::printf("PASS %s %.2f: override begin/active/last/end, coherent color, moving phase and fixed reference\n",
                ModeName(mode), rate);
        }
    }
}

void CheckEnvironmentInput()
{
    struct Descriptor
    {
        Vec3 ambient{0.25f, 0, 0.5f};
        Vec3 sky_color{0.125f, 0.25f, 0.5f};
        Vec3 fog_color{0.25f, 0.375f, 0.5f};
        float fog_near = 64.0f, fog_far = 192.0f;
        Vec3 hemi_color_unmodded{0.25f, 0.75f, 0.5f};
        Vec3 sun_dir{3, -4, 0};
        Vec3 sun_color{0.25f, 0.75f, 1.5f};
        float wind_direction = 1.0f, wind_velocity = 600.0f, rain_density = 0.5f;
    } descriptor;
    struct Environment
    {
        const Descriptor* CurrentEnv;
        bool USED_COP_WEATHER = true;
        float wetness_factor = 0.25f;
        envsun::ClockSample clock{envsun::Mode::Hourly, 43200};
        Key sun_hp[24]{};
        std::string weather = "test weather";
        const envsun::ClockSample& GetRenderSunClock() const noexcept { return clock; }
        float GetRenderTimeOfDay() const noexcept { return clock.seconds; }
        const std::string& GetWeather() const noexcept { return weather; }
    } owner{&descriptor};
    owner.clock.weatherDirectionOverride = true;
    owner.clock.saveGeneration = 5;
    const gameenv12::FrameIdentity identity{31, 7, 2, 51};
    uint32_t hemiReads = 0;
    const auto readHemi = [&]()
    {
        ++hemiReads;
        return std::optional<float>{1.5f};
    };
    const auto snapshot = gameenv12::Capture(&owner, identity, 8.0f, true, 2.0f, true, readHemi);
    const auto* mixed = snapshot.Resolve(identity);
    Check(mixed && mixed->lightingReady && mixed->hemi && hemiReads == 1, "valid copied environment");
    Check(Distance(mixed->ambient, {1.0f, 0.002f, 2.0f}) == 0 &&
        Distance(mixed->hemi->tint, descriptor.hemi_color_unmodded) == 0 && mixed->hemi->scale == 1.5f,
        "ambient and CoP hemi come from the same blend");
    Check(snapshot.timeOfDay == 43200 && std::string_view(snapshot.weatherName.data()) == "test_weather",
        "weather diagnostics use the same owner sample");
    Check(!snapshot.Resolve({32, 7, 2, 51}) && !snapshot.Resolve({31, 8, 2, 51}) &&
        !snapshot.Resolve({31, 7, 3, 51}) && !snapshot.Resolve({31, 7, 2, 52}), "stale environment identity");

    descriptor.sky_color = {};
    descriptor.fog_color = {};
    descriptor.fog_far = descriptor.fog_near;
    descriptor.sun_color = {};
    descriptor.sun_dir = {};
    owner.clock.weatherDirectionOverride = false;
    owner.clock.saveGeneration = 6;
    owner.wetness_factor = 0;
    owner.weather = "new weather";
    PhaseClock phase;
    const Vec3 fixed{0, -1, 0};
    const auto solar = CaptureState(phase.Capture(identity.session, mixed->clock, 1.0), mixed->clock,
        mixed->hourlySun, mixed->sun, &fixed);
    Check(mixed->clock.saveGeneration == 5 && solar.weatherDirectionOverride && solar.directionValid &&
        Distance(solar.effectiveDirection, {0.6f, -0.8f, 0}) < 1e-7 &&
        Distance(solar.color, {0.25f, 0.75f, 1.5f}) == 0, "copied WFX ray, color and original clock");
    Check(Distance(mixed->sky, {0.125f, 0.25f, 0.5f}) == 0 && mixed->deviceSeconds == 8.0f &&
        mixed->windDirection == 1.0f && mixed->windVelocity == 600.0f && mixed->rainDensity == 0.5f &&
        mixed->wetness == 0.25f && std::string_view(snapshot.weatherName.data()) == "test_weather",
        "owned water and weather fields survive changes in the owner");

    Check(Distance(mixed->fog.color, {0.25f, 0.375f, 0.5f}) == 0 &&
        mixed->fog.nearDistance == 64.0f && mixed->fog.inverseRange == 1.0f / 128.0f,
        "fog color and range share the authoritative weather sample");
    owner.USED_COP_WEATHER = false;
    owner.sun_hp[12] = {30, -40};
    const auto next = gameenv12::Capture(&owner, identity, 9.0f, true, 2.0f, false, readHemi);
    const auto* fallback = next.Resolve(identity);
    Check(fallback && fallback->hemi && Distance(fallback->hemi->tint, descriptor.sky_color) == 0 &&
        fallback->hourlySun[12].x == 30 && fallback->hourlySun[12].y == -40, "hourly keys and legacy sky tint");
    Check(fallback->fog.inverseRange == 0.0f, "degenerate fog range leaves the scene unattenuated");

    descriptor.ambient.x = std::numeric_limits<float>::quiet_NaN();
    const auto invalid = gameenv12::Capture(&owner, identity, 9.0f, true, 2.0f, false, readHemi);
    const auto* invalidMixed = invalid.Resolve(identity);
    Check(invalidMixed && !invalidMixed->lightingReady && hemiReads == 2,
        "invalid ambient stops lighting while leaving water inputs available");
    owner.CurrentEnv = nullptr;
    const auto missing = gameenv12::Capture(&owner, identity, 9.0f, true, 2.0f, true, readHemi);
    const auto unavailable = gameenv12::Capture(static_cast<const Environment*>(nullptr), identity, 9.0f,
        true, 2.0f, true, readHemi);
    Check(!missing.Resolve(identity) && !unavailable.Resolve(identity) && hemiReads == 2 &&
        std::string_view(missing.weatherName.data()) == "new_weather" && unavailable.timeOfDay == -1.0f,
        "absent mixer or environment does not fabricate inputs");
    std::puts("PASS shared environment values, weather ownership, frame identity, and missing or invalid inputs");
}

void CheckSharedDirection()
{
    using namespace DirectX;
    ProbeControl control;
    Check(control.Request() && !control.Start("console_open", 2) && control.Start(nullptr, 2), "queue and arm probe");
    const auto fixed = Dynamic(12 * 3600).effectiveDirection;
    const envsun::ClockSample source{envsun::Mode::Dynamic, 18 * 3600};
    const auto live = Dynamic(source.seconds).effectiveDirection;
    const Phase slowed{source.seconds, 16 * 3600, 0.5};
    const auto moving = CaptureState(slowed, source, DefaultKeys, {live, {}});
    const auto frozen = CaptureState(slowed, source, DefaultKeys, {live, {}}, &fixed);
    Check(Distance(frozen.effectiveDirection, fixed) == 0 && Distance(frozen.liveDirection, live) < 1e-7 &&
        Distance(moving.effectiveDirection, fixed) > 0.1, "fixed probe latches effective ray, moving keeps phase");
    Check(!control.Sample(false) && !control.Sample(true) && control.Sample(true), "only accepted presents consume probe budget");
    XMFLOAT4X4 camera;
    XMStoreFloat4x4(&camera, XMMatrixPerspectiveFovLH(1.25f, 16.f / 9.f, 0.3f, 500.f));
    const float origin[3]{};
    for (const auto state : {moving, frozen})
    {
        gamelight12::FrameSnapshot lighting;
        lighting.sunDirection = state.effectiveDirection;
        const auto& ray = lighting.sunDirection;
        game_shadow12::SunPlan plan;
        Check(game_shadow12::MakeSunPlan(camera, origin, {ray.x, ray.y, ray.z}, 3, 2048, 160, plan), "CSM plan from captured direction");
        for (uint32_t slice = 0; slice < plan.count; ++slice)
        {
            const auto matrix = XMLoadFloat4x4(&plan.cascades[slice].viewProjection);
            XMFLOAT3 projected;
            XMStoreFloat3(&projected, XMVector3TransformNormal(XMVectorSet(ray.x, ray.y, ray.z, 0), matrix));
            Check(std::abs(projected.x) < 1e-6f && std::abs(projected.y) < 1e-6f && projected.z > 0.0f,
                "caster/receiver depth grows along the lighting ray");
            Check(-ray.y > 0, "upward receiver faces the solar source");
        }
    }
    std::puts("PASS shared lighting/CSM axis, fixed/moving state and accepted-present gate");
}
}

int main(int argc, char** argv)
{
    try
    {
        if (argc == 2 && std::string_view(argv[1]) == "--environment-input")
        {
            CheckEnvironmentInput();
            CheckSharedDirection();
            return 0;
        }
        CheckEnvironmentInput();
        Check(ParseRate("engine.exe").value == 1 && ParseRate("engine.exe -SolarRate 1.0").value == 1 &&
            ParseRate("engine.exe -SolarRate 0.50").value == 0.5 && ParseRate("engine.exe \"-SolarRate\" \"0.25\"").value == 0.25 &&
            !ParseRate("engine.exe -OtherSolarRate 0.25").invalid && ParseRate("engine.exe -SolarRate nan").invalid &&
            ParseRate("engine.exe -SolarRate").invalid && ParseRate("engine.exe -SolarRate 0.5junk").invalid,
            "exact and locale-independent rate switch");
        std::puts("PASS rate command-line default, accepted and rejected values");
        CheckDynamic();
        CheckHourly();
        CheckClock();
        CheckWeatherDirectionOverride();
        CheckSharedDirection();
        return 0;
    }
    catch (const std::exception& failure)
    {
        std::fprintf(stderr, "FAIL %s\n", failure.what());
        return 1;
    }
}
