#pragma once

#include "EnvironmentSunTrajectory.h"
#include "GameDx12BridgeCommandLine.h"
#include "GameDx12Lighting.h"

#include <charconv>
#include <string_view>

namespace gamesolar12
{
struct RateOption
{
    double value = 1.0;
    bool invalid = false;
};

inline RateOption ParseRate(const char* commandLine) noexcept
{
    const char* flag = nullptr;
    if (!GameDx12Bridge_HasExactCommandLineFlag(commandLine, "-SolarRate", &flag))
        return {};

    std::string_view value(flag + std::strcspn(flag, " \t"));
    const auto start = value.find_first_not_of(" \t");
    if (start == std::string_view::npos)
        return {1.0, true};
    value.remove_prefix(start);
    value = value.substr(0, value.find_first_of(" \t"));
    if (value.size() > 1 && value.front() == '"' && value.back() == '"')
        value = value.substr(1, value.size() - 2);
    double rate = 1.0;
    const auto end = value.data() + value.size();
    const auto parsed = std::from_chars(value.data(), end, rate, std::chars_format::fixed);
    const bool valid = parsed.ec == std::errc{} && parsed.ptr == end && std::isfinite(rate) &&
        (rate == 1.0 || rate == 0.5 || rate == 0.25);
    return valid ? RateOption{rate, false} : RateOption{1.0, true};
}

struct Phase
{
    double sourceSeconds = 0.0;
    double effectiveSeconds = 0.0;
    double rate = 1.0;
    const char* reset = nullptr;
};

// Владелец — DX12 bridge. Фаза вычисляется от абсолютной отметки, без суммы dt.
class PhaseClock
{
public:
    Phase Capture(uint64_t session, const envsun::ClockSample& source, double rate) noexcept
    {
        const bool timed = source.levelClock && std::isfinite(source.seconds) &&
            std::isfinite(source.gameRate) && source.gameRate >= 0.0f &&
            (source.mode == envsun::Mode::Dynamic || source.mode == envsun::Mode::Hourly);
        const double seconds = timed ? (source.gameMilliseconds % envsun::DayMilliseconds) / 1000.0
            : std::isfinite(source.seconds) ? envsun::WrapDay(source.seconds) : 0.0;
        Phase phase{seconds, seconds, timed ? rate : 1.0};
        if (m_session != session)
            phase.reset = m_session ? "level_or_save" : "first_capture";
        else if (m_previous.saveGeneration != source.saveGeneration)
            phase.reset = "save_loaded";
        else if (m_previous.mode != source.mode)
            phase.reset = "trajectory_mode_changed";
        else if (m_timed != timed)
            phase.reset = timed ? "level_clock_restored" : "level_clock_unavailable";
        else if (timed && source.gameMilliseconds < m_previous.gameMilliseconds)
            phase.reset = "time_backward";
        else if (timed)
        {
            // Допуск перекрывает целочисленный тик и округление часов X-Ray.
            const uint32_t elapsed = source.deviceMilliseconds - m_previous.deviceMilliseconds;
            const double limit = (static_cast<double>(elapsed) + 2.0) * (std::max)(source.gameRate, m_previous.gameRate) + 250.0;
            if (static_cast<double>(source.gameMilliseconds - m_previous.gameMilliseconds) > limit)
                phase.reset = "time_forward_jump";
        }
        if (phase.reset)
        {
            m_anchorMilliseconds = source.gameMilliseconds;
            m_anchorSeconds = seconds;
        }
        if (timed && rate != 1.0)
            phase.effectiveSeconds = envsun::WrapDay(m_anchorSeconds +
                static_cast<double>(source.gameMilliseconds - m_anchorMilliseconds) * (rate / 1000.0));

        m_session = session;
        m_timed = timed;
        m_previous = source;
        return phase;
    }

private:
    uint64_t m_session = 0;
    envsun::ClockSample m_previous;
    bool m_timed = false;
    uint64_t m_anchorMilliseconds = 0;
    double m_anchorSeconds = 0.0;
};

struct EnvironmentLight
{
    gamelight12::Vec3 direction;
    gamelight12::Vec3 color;
};

struct FrameState
{
    Phase phase;
    envsun::Mode mode = envsun::Mode::Descriptor;
    gamelight12::Vec3 liveDirection;
    gamelight12::Vec3 effectiveDirection;
    gamelight12::Vec3 color; // Цвет текущего дескриптора, до калибровки native DX12.
    double geometricAltitude = 0.0;
    bool geometryValid = false;
    bool directionValid = false;
    bool weatherDirectionOverride = false;
};

inline const char* ModeName(envsun::Mode mode) noexcept
{
    switch (mode)
    {
    case envsun::Mode::Dynamic: return "dynamic";
    case envsun::Mode::Hourly: return "hourly";
    case envsun::Mode::Editor: return "editor";
    default: return "descriptor";
    }
}

inline double Azimuth(const gamelight12::Vec3& ray) noexcept
{
    const double angle = std::atan2(-double{ray.x}, -double{ray.z}) / envsun::Radians;
    return angle < 0.0 ? angle + 360.0 : angle;
}

inline double Altitude(const gamelight12::Vec3& ray) noexcept
{
    return std::atan2(-double{ray.y}, std::hypot(double{ray.x}, double{ray.z})) / envsun::Radians;
}

template <class Position>
FrameState CaptureState(Phase phase, const envsun::ClockSample& source, const Position (&hourly)[24],
    const EnvironmentLight& live, const gamelight12::Vec3* fixed = nullptr) noexcept
{
    FrameState state;
    state.phase = phase;
    state.mode = source.mode;
    state.color = live.color;
    state.weatherDirectionOverride = source.weatherDirectionOverride;
    state.directionValid = gamelight12::NormalizeDirection(live.direction.x, live.direction.y, live.direction.z, state.liveDirection);
    state.effectiveDirection = state.liveDirection;
    if (!state.weatherDirectionOverride && std::isfinite(source.seconds) &&
        (source.mode == envsun::Mode::Dynamic || source.mode == envsun::Mode::Hourly))
    {
        const auto angles = source.mode == envsun::Mode::Dynamic ? envsun::DynamicAngles(phase.effectiveSeconds)
            : envsun::HourlyAngles(phase.effectiveSeconds, hourly);
        state.geometryValid = std::isfinite(angles.altitude) && std::isfinite(angles.heading);
        if (state.geometryValid)
        {
            state.geometricAltitude = angles.altitude / envsun::Radians;
            const double pitch = source.mode == envsun::Mode::Dynamic
                ? -(std::max)(angles.altitude, envsun::Radians) : -angles.altitude;
            const double horizontal = std::cos(pitch);
            state.directionValid = gamelight12::NormalizeDirection(
                static_cast<float>(-horizontal * std::sin(angles.heading)), static_cast<float>(std::sin(pitch)),
                static_cast<float>(horizontal * std::cos(angles.heading)), state.effectiveDirection);
        }
    }
    if (fixed && !state.weatherDirectionOverride && state.directionValid)
        state.effectiveDirection = *fixed; // Уже нормализован на кадре активации.
    state.directionValid = state.directionValid && state.effectiveDirection.y < 0.0f;
    return state;
}
}
