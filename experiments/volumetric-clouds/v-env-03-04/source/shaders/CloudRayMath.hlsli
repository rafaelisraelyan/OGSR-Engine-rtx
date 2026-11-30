#ifndef OGSR_CLOUD_RAY_MATH
#define OGSR_CLOUD_RAY_MATH

#ifdef __cplusplus
#include <cmath>
using std::exp;
#define CLOUD_OUT_FLOAT float&
#define CLOUD_INOUT_FLOAT float&
#else
#define CLOUD_OUT_FLOAT out float
#define CLOUD_INOUT_FLOAT inout float
#endif

bool IntersectBoundedCloudSlab(float y, float dy, float cap,
                               float bottom, float top,
                               CLOUD_OUT_FLOAT t0, CLOUD_OUT_FLOAT t1)
{
    t0 = 0.0f;
    t1 = 0.0f;
    if (cap <= 0.0f || top <= bottom)
        return false;

    if (dy == 0.0f)
    {
        if (y < bottom || y > top)
            return false;
        t1 = cap;
        return true;
    }

    // Проверяем обе высоты относительно начала луча. Так малое
    // вертикальное смещение сохраняется и на большой абсолютной высоте.
    const bool rising = dy > 0.0f;
    const float speed = rising ? dy : -dy;
    const float entry = rising ? bottom - y : y - top;
    const float exit = rising ? top - y : y - bottom;
    const float travel = speed * cap;
    if (exit <= 0.0f || (entry > 0.0f && entry >= travel))
        return false;

    // Делим только для пересечений внутри доступного отрезка.
    if (entry > 0.0f)
        t0 = entry / speed;
    t1 = cap;
    if (exit < travel)
        t1 = exit / speed;
    return t1 > t0;
}

float AdvanceCloudOptics(float stepTau, CLOUD_INOUT_FLOAT viewTau,
                         CLOUD_INOUT_FLOAT transmittance)
{
    if (stepTau <= 0.0f)
        return 0.0f;

    viewTau += stepTau;
    const float nextT = exp(-viewTau);
    // Ряд для 1 - exp(-stepTau) сохраняет вес при stepTau << 1
    // и избегает вычитания двух почти равных transmittance.
    const float weight = stepTau < 0.015625f
        ? transmittance * stepTau * (1.0f - stepTau * (0.5f - stepTau / 6.0f))
        : transmittance - nextT;
    transmittance = nextT;
    return weight;
}

#undef CLOUD_OUT_FLOAT
#undef CLOUD_INOUT_FLOAT
#endif
