#pragma once

#include "CelestialState.h"

#include <algorithm>

namespace celestial
{
inline constexpr double Radians = envsun::Radians;
inline constexpr double LunarRadiusKm = 1737.4;
inline constexpr double LunarDiffuseAlbedo = .18;
inline constexpr double EarthEquatorialKm = 6378.137;
inline constexpr double Latitude = 50.27*Radians;
inline constexpr double Longitude = 30.4*Radians;

inline double Length(Vec3 v) { return std::hypot(v.x, v.y, v.z); }
inline Vec3 Unit(Vec3 v) { return v*(1/Length(v)); }

inline double DaysFrom(uint64_t ms, std::chrono::sys_days date)
{
    const auto day = ms/envsun::DayMilliseconds;
    return double(day)-double((date-Epoch).count())+SecondsOfDay(ms)/envsun::DaySeconds;
}

inline double SiderealAngle(uint64_t gameMs)
{
    const double d = DaysFrom(gameMs, std::chrono::year{2000}/1/1)-.5;
    return std::remainder((280.46061837+360.98564736629*d)*Radians+Longitude, 2*std::numbers::pi);
}

inline Vec3 EquatorialToLocal(Vec3 v, double sidereal)
{
    const double c = std::cos(sidereal), s = std::sin(sidereal);
    const double cl = std::cos(Latitude), sl = std::sin(Latitude);
    const double meridian = v.x*c+v.y*s;
    return {-v.x*s+v.y*c, meridian*cl+v.z*sl, -meridian*sl+v.z*cl};
}

inline Vec3 EclipticToEquatorial(Vec3 ecliptic, double obliquity)
{
    const double c = std::cos(obliquity), s = std::sin(obliquity);
    return {ecliptic.x, c*ecliptic.y-s*ecliptic.z, s*ecliptic.y+c*ecliptic.z};
}

struct EllipsePoint { double longitude, distance; };
inline EllipsePoint OrbitalPlane(double m, double e)
{
    double eccentric = m;
    for (int i = 0; i < 5; ++i)
        eccentric -= (eccentric-e*std::sin(eccentric)-m)/(1-e*std::cos(eccentric));
    const double x = std::cos(eccentric)-e, y = std::sqrt(1-e*e)*std::sin(eccentric);
    return {std::atan2(y, x), std::hypot(x, y)};
}

struct LunarReference
{
    Vec3 moonFromObserverKm, sunFromObserverKm;
    double elongation; // Ориентированная разность эклиптических долгот для waxing/waning.
};

inline std::optional<LunarReference> EvaluateLunarReference(uint64_t time)
{
    const auto date = GregorianDate(time);
    if (!date || int(date->year()) < 1990 || int(date->year()) > 2050)
        return std::nullopt;
    // Усечённая модель элементов Schlyter на эпоху 1999-12-31 00:00.
    const double d = DaysFrom(time, std::chrono::year{1999}/12/31);
    const auto angle = [](double degrees) { return std::remainder(degrees,360.0)*Radians; };
    const double ms = angle(356.0470+.9856002585*d), ws = angle(282.9404+4.70935e-5*d);
    const auto earthOrbit = OrbitalPlane(ms, .016709-1.151e-9*d);
    const double solarLongitude = earthOrbit.longitude+ws;
    const double mm = angle(115.3654+13.0649929509*d), wm = angle(318.0634+.1643573223*d);
    const double node = angle(125.1228-.0529538083*d), inclination = 5.1454*Radians;
    const auto orbit = OrbitalPlane(mm, .054900);
    const double argument = orbit.longitude+wm;
    const double x = std::cos(argument), y = std::sin(argument)*std::cos(inclination);
    double longitude = node+std::atan2(y, x);
    double latitude = std::atan2(std::sin(argument)*std::sin(inclination), std::hypot(x,y));
    const double meanElongation = mm+wm+node-ms-ws, latitudeArgument = mm+wm;
    const double d2 = 2*meanElongation, f = latitudeArgument;
    longitude += Radians*(-1.274*std::sin(mm-d2)+.658*std::sin(d2)-.186*std::sin(ms)
        -.059*std::sin(2*mm-d2)-.057*std::sin(mm-d2+ms)+.053*std::sin(mm+d2)
        +.046*std::sin(d2-ms)+.041*std::sin(mm-ms)-.035*std::sin(meanElongation)
        -.031*std::sin(mm+ms)-.015*std::sin(2*f-d2)+.011*std::sin(mm-2*d2));
    latitude += Radians*(-.173*std::sin(f-d2)-.055*std::sin(mm-f-d2)-.046*std::sin(mm+f-d2)
        +.033*std::sin(f+d2)+.017*std::sin(2*mm+f));
    const double moonDistance = (60.2666*orbit.distance-.58*std::cos(mm-d2)-.46*std::cos(d2))*EarthEquatorialKm;
    const double obliquity = (23.4393-3.563e-7*d)*Radians;
    const double sidereal = SiderealAngle(time);
    const auto local = [&](double lon, double lat, double range) {
        const Vec3 direction{std::cos(lat)*std::cos(lon), std::cos(lat)*std::sin(lon), std::sin(lat)};
        return EquatorialToLocal(EclipticToEquatorial(direction, obliquity), sidereal)*range;
    };
    constexpr double e2 = .0066943799901413165;
    const double sinLat = std::sin(Latitude), cosLat = std::cos(Latitude);
    const double primeVertical = EarthEquatorialKm/std::sqrt(1-e2*sinLat*sinLat);
    const Vec3 observer{0, primeVertical*(1-e2*sinLat*sinLat), -primeVertical*e2*sinLat*cosLat};
    const Vec3 moon = local(longitude, latitude, moonDistance)-observer;
    const Vec3 sun = local(solarLongitude, 0, earthOrbit.distance*149597870.7)-observer;
    return LunarReference{moon, sun, std::remainder(longitude-solarLongitude, 2*std::numbers::pi)};
}

struct MoonState
{
    Vec3 toMoon, moonToSun;
    double distanceKm, angularRadius, phaseCosine, illuminatedFraction, lambertPhase;
};

inline MoonState MoonGeometry(Vec3 moonFromObserver, Vec3 sunFromObserver)
{
    const double distance = Length(moonFromObserver);
    const Vec3 toMoon = moonFromObserver*(1/distance);
    const Vec3 moonToSun = Unit(sunFromObserver-moonFromObserver);
    const double cosine = std::clamp(-toMoon.Dot(moonToSun), -1.0, 1.0);
    const double angle = std::acos(cosine);
    const double phase = std::max(0.0, (std::sin(angle)+(std::numbers::pi-angle)*cosine)/std::numbers::pi);
    return {toMoon, moonToSun, distance, std::asin(LunarRadiusKm/distance), cosine, (1+cosine)/2, phase};
}

inline std::optional<MoonState> CaptureMoon(const State& celestial)
{
    const auto ref = EvaluateLunarReference(celestial.time.sampledMs);
    if (!ref)
        return std::nullopt;
    // Локальная траектория остаётся эфемеридой, фаза game mode привязана к SUN-01.
    return MoonGeometry(ref->moonFromObserverKm, celestial.toSun*Length(ref->sunFromObserverKm));
}

inline Vec3 LunarIrradiance(Vec3 solarIrradiance, const MoonState& moon)
{
    const double r = LunarRadiusKm/moon.distanceKm;
    return solarIrradiance*(LunarDiffuseAlbedo*(2.0/3.0)*r*r*moon.lambertPhase);
}
} // namespace celestial
