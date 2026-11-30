#pragma once

namespace atmosphere
{
struct Vec3
{
    double x = 0, y = 0, z = 0;
    Vec3 operator+(Vec3 b) const { return {x + b.x, y + b.y, z + b.z}; }
    Vec3 operator-(Vec3 b) const { return {x - b.x, y - b.y, z - b.z}; }
    Vec3 operator*(double s) const { return {x * s, y * s, z * s}; }
    Vec3 operator*(Vec3 b) const { return {x * b.x, y * b.y, z * b.z}; }
    double Dot(Vec3 b) const { return x * b.x + y * b.y + z * b.z; }
};

struct Model
{
    double radius = 0;
    double thickness = 0;
    double rayleighHeight = 8;
    double mieHeight = 1.2;
    Vec3 rayleigh;
    Vec3 ozone;
    Vec3 irradiance;
    double mieExtinction = 0;
    double mieAlbedo = 0.9;
    double g = 0.8;
    bool homogeneous = false;
};

struct Ray
{
    double height = 0;
    Vec3 view{0, 1, 0};
    Vec3 sun{0, 1, 0};
    double cap = 1e8;
};

struct Interval
{
    double entry = 0;
    double exit = 0;
    bool ground = false;
};

struct Result
{
    Vec3 radiance;
    Vec3 transmittance{1, 1, 1};
    Vec3 solarTransmittance{1, 1, 1};
    Interval view;
    double litLength = 0;
    bool sunVisible = false;
    bool valid = false;
};

// Длины в км, коэффициенты в км^-1. Каналы соответствуют 680, 550 и 440 нм.
Model Earth();
Vec3 Direction(double elevationDegrees, double azimuthDegrees = 0);
double RayleighPhase(double cosine);
double MiePhase(double cosine, double g);

// FP64 квадратура Гаусса. Подразбиение панели предназначено для проверки сходимости.
Result Integrate(const Model& model, const Ray& ray, double panelKm = 24);
} // namespace atmosphere

