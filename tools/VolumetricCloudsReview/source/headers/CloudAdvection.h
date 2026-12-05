#pragma once

#include <cmath>
#include <cstdint>

namespace clouds
{
struct WindXZ
{
    double x = 0.0;
    double z = 0.0;
};

struct CloudAdvectionSample
{
    double timeSeconds = 0.0;
    WindXZ displacement;
};

inline WindXZ HorizontalWindVelocity(double x, double z, double metersPerSecond)
{
    const double length = std::hypot(x, z);
    if (!(length > 0.0) || !std::isfinite(length) ||
        !(metersPerSecond > 0.0) || !std::isfinite(metersPerSecond))
        return {};
    return { (x / length) * metersPerSecond, (z / length) * metersPerSecond };
}

// Standalone fixture: явно заданный постоянный ветер от t=0.
inline CloudAdvectionSample FixedCloudAdvection(double seconds, WindXZ velocity)
{
    return { seconds, { velocity.x * seconds, velocity.z * seconds } };
}

class CloudAdvection
{
public:
    explicit CloudAdvection(CloudAdvectionSample sample = {}) : sample_(sample) {}

    const CloudAdvectionSample& Snapshot() const { return sample_; }

    // Скорость постоянна на интервале одного кадра. Идентификаторы кадров
    // монотонны, в том числе во время паузы и при повторном чтении снимка.
    bool Advance(uint64_t frame, double deltaSeconds, WindXZ velocity, bool hold)
    {
        if (frame <= lastFrame_)
            return false;
        lastFrame_ = frame;
        if (hold || !(deltaSeconds > 0.0) || !std::isfinite(deltaSeconds))
            return true;
        sample_.timeSeconds += deltaSeconds;
        if (std::isfinite(velocity.x) && std::isfinite(velocity.z))
        {
            sample_.displacement.x += velocity.x * deltaSeconds;
            sample_.displacement.z += velocity.z * deltaSeconds;
        }
        return true;
    }

private:
    CloudAdvectionSample sample_;
    uint64_t lastFrame_ = 0;
};
} // namespace clouds

