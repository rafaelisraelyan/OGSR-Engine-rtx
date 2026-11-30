#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numbers>

namespace envsun
{
inline constexpr uint32_t DayMilliseconds = 86400000;
inline constexpr double DaySeconds = DayMilliseconds / 1000.0;
inline constexpr double Radians = std::numbers::pi / 180.0;

enum class Mode { Descriptor, Dynamic, Hourly, Editor };

struct ClockSample
{
    Mode mode = Mode::Descriptor;
    float seconds = 0.0f;
    uint64_t gameMilliseconds = 0;
    uint32_t deviceMilliseconds = 0;
    float gameRate = 0.0f;
    bool levelClock = false;
    bool weatherDirectionOverride = false; // Относится к тому же дескриптору, что и отметка времени.
    uint32_t saveGeneration = 0;
};

template <class T>
struct OrbitTerms
{
    T declination;
    T correction;
};

// Коэффициенты оригинального динамического солнца R4.
template <class T>
OrbitTerms<T> LegacyOrbit(T g) noexcept
{
    const T c1 = std::cos(g), s1 = std::sin(g);
    const T c2 = std::cos(2 * g), s2 = std::sin(2 * g);
    const T c3 = std::cos(3 * g), s3 = std::sin(3 * g);
    return {
        0.396372f - 22.91327f * c1 + 4.02543f * s1 - 0.387205f * c2 + 0.051967f * s2 - 0.154527f * c3 + 0.084798f * s3,
        0.004297f + 0.107029f * c1 - 1.837877f * s1 - 0.837378f * c2 - 2.340475f * s2};
}

inline double WrapDay(double seconds) noexcept
{
    const double wrapped = std::fmod(seconds, DaySeconds);
    return wrapped < 0.0 ? wrapped + DaySeconds : wrapped;
}

struct Angles
{
    double heading; // Heading луча по Fvector::setHP.
    double altitude; // Геометрическая высота источника; в радианах.
};

inline Angles DynamicAngles(double seconds) noexcept
{
    const double time = WrapDay(seconds);
    // R4 обнуляет дробную фазу дня в полночь. Замыкаем её в последний час,
    // когда оригинальный динамический свет уже погашен, с непрерывной производной.
    const double closing = (std::max)(0.0, time / 3600.0 - 23.0);
    const double fraction = time / DaySeconds - closing * closing * (3.0 - 2.0 * closing);
    const auto orbit = LegacyOrbit((360.0 / 365.25) * (180.0 + fraction) * Radians);
    const double hour = (time / 240.0 - 180.0 - 30.4 + orbit.correction) * Radians;
    const double latitude = 50.27 * Radians;
    const double declination = orbit.declination * Radians;
    const double c = std::cos(declination) * std::cos(hour);
    // Компоненты той же проекции R4 сохраняют квадрант при смене знака часового угла.
    const double rayX = std::cos(declination) * std::sin(hour);
    const double rayZ = std::sin(latitude) * c - std::cos(latitude) * std::sin(declination);
    const double up = std::sin(latitude) * std::sin(declination) + std::cos(latitude) * c;
    return {std::atan2(-rayX, rayZ), std::atan2(up, std::hypot(rayX, rayZ))};
}

template <class Position>
Angles HourlyAngles(double seconds, const Position (&positions)[24]) noexcept
{
    const double hour = WrapDay(seconds) / 3600.0;
    const auto index = static_cast<unsigned>(hour);
    const auto& from = positions[index];
    const auto& to = positions[(index + 1) % 24];
    const double weight = hour - index;
    // Имена ключей LTX исторические: x поступает в heading, y в pitch.
    const double heading = from.x + weight * std::remainder(double{to.x} - from.x, 360.0);
    return {heading * Radians, -std::lerp(double{from.y}, double{to.y}, weight) * Radians};
}
}
