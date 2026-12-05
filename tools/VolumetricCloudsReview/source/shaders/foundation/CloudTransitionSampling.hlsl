#ifndef OGSR_CLOUD_TRANSITION_SAMPLING
#define OGSR_CLOUD_TRANSITION_SAMPLING

#include "CloudRayMath.hlsli"

struct TransitionMarch
{
    float2 support;
    float2 center;
    float3 spacing;
    int3 counts;
};

TransitionMarch BuildTransitionMarch(float2 support, int steps, float y,
                                     float dy, float distanceCap)
{
    TransitionMarch march;
    march.support = support;
    march.center = support;
    if (TransitionParams.x > 1.5)
    {
        float start, end;
        if (IntersectBoundedCloudSlab(y, dy, distanceCap,
                                      TransitionSamplingBounds.x,
                                      TransitionSamplingBounds.y, start, end))
        {
            const float2 center = clamp(float2(start, end), support.x, support.y);
            if (center.y > center.x)
                march.center = center;
        }
    }

    // Центральная сетка зависит от интерполированных bounds, как до изменения.
    // Добавочные ячейки привязаны к краям этой сетки и несут только свою длину.
    // В каждой из трёх частей не больше исходного числа шагов.
    const float centerStep = (march.center.y - march.center.x) / float(steps);
    const float leftLength = march.center.x - support.x;
    const float rightLength = support.y - march.center.y;
    const float leftStep = max(centerStep, leftLength / float(steps));
    const float rightStep = max(centerStep, rightLength / float(steps));
    march.spacing = float3(leftStep, centerStep, rightStep);
    march.counts = int3(min(steps, (int)ceil(leftLength / leftStep)),
                       steps, min(steps, (int)ceil(rightLength / rightStep)));
    return march;
}

float TransitionSample(TransitionMarch march, int step, float jitter,
                       out float stepLength)
{
    float start, end;
    if (step < march.counts.x)
    {
        const int remaining = march.counts.x - step;
        start = (step == 0) ? march.support.x :
            march.center.x - float(remaining) * march.spacing.x;
        end = march.center.x - float(remaining - 1) * march.spacing.x;
    }
    else
    {
        step -= march.counts.x;
        if (step < march.counts.y)
        {
            stepLength = march.spacing.y;
            return march.center.x + (float(step) + jitter) * stepLength;
        }
        step -= march.counts.y;
        start = march.center.y + float(step) * march.spacing.z;
        end = (step + 1 == march.counts.z) ? march.support.y :
            march.center.y + float(step + 1) * march.spacing.z;
    }

    stepLength = max(end - start, 0.0);
    return start + jitter * stepLength;
}

#endif
