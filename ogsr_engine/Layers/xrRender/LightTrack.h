// LightTrack.h: interface for the CLightTrack class.
//
//////////////////////////////////////////////////////////////////////

#pragma once

#ifdef OGSR_ENABLE_EXPERIMENTAL_DX12_GAME_BRIDGE
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <span>
#include <vector>

namespace dx12_sky_hemi
{
constexpr uint32_t kDefaultHemiSamples = 26;
constexpr uint32_t kDefaultFrameSkyHemiRayBudget = 64;
constexpr uint32_t kMaxAdaptiveFrameSkyHemiRayBudget = 256;
constexpr uint32_t kDefaultIncrementalRaysPerObject = 4;
constexpr float kHorizontalRayThreshold = 0.05f;
constexpr float kHorizontalRayLiftY = 0.08f;
constexpr float kMinLowLyingTraceOffset = 0.45f;
constexpr float kDefaultHemiSkyScale = 0.08f;
constexpr float kDefaultHemiLightFlow = 0.4f;

/// Явная валидность объектного полусферического освещения для разделения unknown и valid occluded (0).
enum class Dx12HemiValidity : uint32_t
{
    Unknown = 0u,
    Partial = 1u,
    Valid = 2u
};

/// Направленный 6-компонентный контракт hemi_cube (+X,+Y,+Z,-X,-Y,-Z), совместимый с R4 CROS_impl::CubeFaces.
struct Dx12HemiCube
{
    float faces[6]{};
    Dx12HemiValidity validity = Dx12HemiValidity::Unknown;
};

/// Кандидат на обновление оценки sky hemi в кадре DX12.
struct SkyHemiCandidate
{
    uint32_t candidateIndex = 0;
    uint32_t levelIndex = 0;
    float distance = 0.0f;
    uint32_t remainingRays = kDefaultHemiSamples;
    bool skinned = false;
    bool hasCompleted = false;
    bool moved = false;
    Dx12HemiValidity validity = Dx12HemiValidity::Unknown;
};

/// Запланированное обновление конкретного объекта и его бюджет лучей на текущий кадр.
struct SkyHemiScheduledItem
{
    uint32_t candidateIndex = 0;
    uint32_t raysBudget = 0;
};

/// Измеряемые метрики адаптивного планировщика лучей за кадр.
struct SkyHemiPlanMetrics
{
    uint32_t totalBudget = 0;
    uint32_t usedRays = 0;
    uint32_t scheduledObjects = 0;
    uint32_t unknownObjects = 0;
    uint32_t movedObjects = 0;
};

/// Накопление направленной полусферы по 6 граням (совместимо с R4 CROS_impl::accum_hemi).
inline void AccumulateDx12HemiFace(float faces[6], const float dir[3], float scale) noexcept
{
    if (dir[0] > 0.0f)
        faces[0] += dir[0] * scale;
    else
        faces[3] -= dir[0] * scale;

    if (dir[1] > 0.0f)
        faces[1] += dir[1] * scale;
    else
        faces[4] -= dir[1] * scale;

    if (dir[2] > 0.0f)
        faces[2] += dir[2] * scale;
    else
        faces[5] -= dir[2] * scale;
}

/// Оценка направленного hemi_cube[6] для произвольной мировой нормали (квадратичная выпуклая комбинация R4).
inline float EvaluateDx12HemiCubeForNormal(const float faces[6], const float normal[3]) noexcept
{
    const float lenSq = normal[0] * normal[0] + normal[1] * normal[1] + normal[2] * normal[2];
    if (!(lenSq > 1.0e-12f) || !std::isfinite(lenSq))
        return (std::max)(0.0f, faces[1]);
    const float invLenSq = 1.0f / lenSq;
    const float nx2 = (normal[0] * normal[0]) * invLenSq;
    const float ny2 = (normal[1] * normal[1]) * invLenSq;
    const float nz2 = (normal[2] * normal[2]) * invLenSq;
    const float hx = normal[0] >= 0.0f ? faces[0] : faces[3];
    const float hy = normal[1] >= 0.0f ? faces[1] : faces[4];
    const float hz = normal[2] >= 0.0f ? faces[2] : faces[5];
    const float value = nx2 * hx + ny2 * hy + nz2 * hz;
    return std::isfinite(value) ? (std::max)(0.0f, value) : 0.0f;
}

/// Временное сглаживание 6-компонентного hemi_cube (как R4 update_smooth) с мгновенным захватом на первом кадре.
inline void SmoothDx12HemiCube(
    const float target[6],
    float smooth[6],
    float dt,
    float ltSmooth,
    bool snap) noexcept
{
    if (snap)
    {
        for (uint32_t i = 0; i < 6; ++i)
            smooth[i] = std::isfinite(target[i]) ? (std::max)(0.0f, target[i]) : 0.0f;
        return;
    }
    const float factor = (std::clamp)(dt * ltSmooth, 0.0f, 1.0f);
    const float invFactor = 1.0f - factor;
    for (uint32_t i = 0; i < 6; ++i)
    {
        const float t = std::isfinite(target[i]) ? (std::max)(0.0f, target[i]) : 0.0f;
        const float s = std::isfinite(smooth[i]) ? (std::max)(0.0f, smooth[i]) : 0.0f;
        smooth[i] = t * factor + s * invFactor;
    }
}

/// Вычисляет 6-компонентный целевой hemi_cube из небесных лучей и локальных источников света с явной validity.
inline void EvaluateDx12HemiCube(
    bool traceHemiEnabled,
    uint32_t currentSamples,
    uint32_t totalSamples,
    std::span<const bool> rayOpen,
    std::span<const float[3]> rayDirs,
    const float localLightCube[6],
    bool hasLocalLight,
    float skyScale,
    float lightFlow,
    Dx12HemiCube& outCube) noexcept
{
    for (float& f : outCube.faces)
        f = 0.0f;

    const uint32_t validSamples = (std::min)(currentSamples,
        static_cast<uint32_t>((std::min)(rayOpen.size(), rayDirs.size())));

    if (!traceHemiEnabled)
    {
        outCube.validity = hasLocalLight ? Dx12HemiValidity::Valid : Dx12HemiValidity::Unknown;
    }
    else if (validSamples == 0)
    {
        outCube.validity = hasLocalLight ? Dx12HemiValidity::Partial : Dx12HemiValidity::Unknown;
    }
    else
    {
        const uint32_t denom = totalSamples != 0 ? totalSamples : validSamples;
        const float partialNormalization = validSamples < denom
            ? static_cast<float>(denom) / static_cast<float>(validSamples)
            : 1.0f;
        const float effectiveScale = skyScale * partialNormalization;
        for (uint32_t i = 0; i < validSamples; ++i)
        {
            if (rayOpen[i])
                AccumulateDx12HemiFace(outCube.faces, rayDirs[i], effectiveScale);
        }
        outCube.validity = validSamples >= denom ? Dx12HemiValidity::Valid : Dx12HemiValidity::Partial;
    }

    if (localLightCube)
    {
        const float flow = (std::clamp)(lightFlow, 0.0f, 1.0f);
        for (uint32_t i = 0; i < 6; ++i)
        {
            const float direct = (std::max)(0.0f, localLightCube[i]);
            const float opposite = (std::max)(0.0f, localLightCube[(i + 3u) % 6u]);
            outCube.faces[i] += direct * (1.0f - flow) + flow * opposite;
        }
    }
}

/// Адаптивный бюджет лучей за кадр в зависимости от количества новых и перемещённых объектов.
inline uint32_t ComputeAdaptiveDx12HemiRayBudget(
    std::span<const SkyHemiCandidate> candidates,
    uint32_t baseBudget = kDefaultFrameSkyHemiRayBudget,
    uint32_t maxBudget = kMaxAdaptiveFrameSkyHemiRayBudget) noexcept
{
    uint32_t urgentNewSkinned = 0;
    uint32_t movedOrPending = 0;
    for (const auto& c : candidates)
    {
        if (c.remainingRays == 0)
            continue;
        if (c.skinned && (!c.hasCompleted || c.validity == Dx12HemiValidity::Unknown))
            ++urgentNewSkinned;
        else if (c.moved || !c.hasCompleted)
            ++movedOrPending;
    }
    const uint32_t adaptive = baseBudget + urgentNewSkinned * 16u + movedOrPending * 4u;
    return (std::min)(adaptive, (std::max)(baseBudget, maxBudget));
}

/// Чистая политика нормализации оценки sky hemi для DX12.
/// При legacy=false возвращает нормализованную долю [0..1] без умножения на ps_r2_dhemi_sky_scale,
/// так как в R4 ps_r2_dhemi_sky_scale масштабирует сумму 26 ненормированных лучей, а не [0..1].
inline float EvaluateDx12SkyHemi(
    bool legacy,
    bool traceHemiEnabled,
    bool hasCompleted,
    uint32_t completedOpen,
    uint32_t currentSamples,
    uint32_t currentOpen,
    uint32_t totalSamples,
    float legacySkyScale) noexcept
{
    if (legacy)
    {
        return currentSamples != 0
            ? (static_cast<float>(currentOpen) / static_cast<float>(currentSamples)) * legacySkyScale
            : 0.0f;
    }
    if (!traceHemiEnabled)
        return 0.0f;
    if (hasCompleted && totalSamples != 0)
        return (std::clamp)(static_cast<float>(completedOpen) / static_cast<float>(totalSamples), 0.0f, 1.0f);
    if (currentSamples != 0)
        return (std::clamp)(static_cast<float>(currentOpen) / static_cast<float>(currentSamples), 0.0f, 1.0f);
    return 0.0f;
}

/// Вычисляет направление луча sky hemi. В не-legacy режиме строго горизонтальные лучи
/// (|y| < 0.05) слегка приподнимаются вверх (y = 0.08), чтобы лежащие тела и низкие
/// объекты на неровном грунте не врезались мгновенно в треугольник земли, сохраняя
/// при этом реальное перекрытие стенами и потолками в помещениях.
inline void ComputeDx12SkySampleDirection(float x, float y, float z, bool legacy, float outDir[3]) noexcept
{
    if (!legacy && std::abs(y) < kHorizontalRayThreshold)
        y = kHorizontalRayLiftY;
    const float lenSq = x * x + y * y + z * z;
    if (lenSq > 1.0e-12f && std::isfinite(lenSq))
    {
        const float invLen = 1.0f / std::sqrt(lenSq);
        outDir[0] = x * invLen;
        outDir[1] = y * invLen;
        outDir[2] = z * invLen;
        return;
    }
    outDir[0] = 0.0f;
    outDir[1] = 1.0f;
    outDir[2] = 0.0f;
}

/// Вычисляет безопасную мировую точку старта трассировки sky hemi.
/// Для стоящего NPC (world._42 у ног, center.y ~0.9м) даёт высоту груди (~1.2м),
/// а для лежащего тела или низкого объекта поднимает точку минимум на 0.45м над world._42,
/// выводя лучи над микрорельефом и травой, не пробивая потолки (~2м+).
inline void ComputeDx12SkyTracePosition(
    const float center[3],
    float radius,
    float worldY,
    float outPos[3]) noexcept
{
    outPos[0] = center[0];
    outPos[2] = center[2];
    const float safeRadius = (std::isfinite(radius) && radius > 0.0f) ? radius : 0.0f;
    const float sphereOffsetY = center[1] + 0.3f * safeRadius;
    const float lowLyingFloorY = (std::isfinite(worldY) && worldY <= center[1] + 0.25f)
        ? (worldY + kMinLowLyingTraceOffset)
        : sphereOffsetY;
    outPos[1] = (std::max)(sphereOffsetY, lowLyingFloorY);
}

/// Приоритетный планировщик прогрева и обновления sky hemi в пределах бюджета лучей за кадр:
/// 1) видимые skinned-объекты без завершённого замера (полным прогревом до 26 лучей,
///    сначала частично начатые и ближайшие);
/// 2) round-robin по оставшимся нуждающимся объектам до исчерпания бюджета.
inline void PlanDx12SkyHemiUpdates(
    std::span<const SkyHemiCandidate> candidates,
    uint32_t roundRobinCursor,
    uint32_t frameRayBudget,
    std::vector<SkyHemiScheduledItem>& outPlan,
    uint32_t& outNextCursor,
    uint32_t totalSamples = kDefaultHemiSamples,
    uint32_t incrementalRaysPerObject = kDefaultIncrementalRaysPerObject,
    SkyHemiPlanMetrics* outMetrics = nullptr) noexcept
{
    outPlan.clear();
    outNextCursor = roundRobinCursor;
    if (outMetrics)
        *outMetrics = {frameRayBudget, 0u, 0u, 0u, 0u};
    if (candidates.empty() || frameRayBudget == 0 || totalSamples == 0)
        return;

    std::vector<size_t> priority1;
    std::vector<size_t> priority2;
    priority1.reserve(candidates.size());
    priority2.reserve(candidates.size());

    for (size_t i = 0; i < candidates.size(); ++i)
    {
        const auto& c = candidates[i];
        if (outMetrics)
        {
            if (c.validity == Dx12HemiValidity::Unknown)
                ++outMetrics->unknownObjects;
            if (c.moved)
                ++outMetrics->movedObjects;
        }
        if (c.remainingRays == 0)
            continue;
        if (c.skinned && (!c.hasCompleted || c.moved || c.validity == Dx12HemiValidity::Unknown))
            priority1.push_back(i);
        else
            priority2.push_back(i);
    }

    std::sort(priority1.begin(), priority1.end(), [&](size_t aIdx, size_t bIdx)
    {
        const auto& a = candidates[aIdx];
        const auto& b = candidates[bIdx];
        const bool aUnknown = a.validity == Dx12HemiValidity::Unknown || !a.hasCompleted;
        const bool bUnknown = b.validity == Dx12HemiValidity::Unknown || !b.hasCompleted;
        if (aUnknown != bUnknown)
            return aUnknown > bUnknown;
        const bool aPartial = a.remainingRays < totalSamples;
        const bool bPartial = b.remainingRays < totalSamples;
        if (aPartial != bPartial)
            return aPartial > bPartial;
        if (a.distance != b.distance)
            return a.distance < b.distance;
        return a.levelIndex < b.levelIndex;
    });

    std::sort(priority2.begin(), priority2.end(), [&](size_t aIdx, size_t bIdx)
    {
        const auto& a = candidates[aIdx];
        const auto& b = candidates[bIdx];
        if (a.moved != b.moved)
            return a.moved > b.moved;
        const bool aAfter = a.levelIndex >= roundRobinCursor;
        const bool bAfter = b.levelIndex >= roundRobinCursor;
        if (aAfter != bAfter)
            return aAfter > bAfter;
        return a.levelIndex < b.levelIndex;
    });

    uint32_t budgetLeft = frameRayBudget;
    for (const size_t idx : priority1)
    {
        if (budgetLeft == 0)
            break;
        const auto& c = candidates[idx];
        const uint32_t wanted = (std::min)(c.remainingRays, totalSamples);
        const uint32_t rays = (std::min)(budgetLeft, wanted);
        if (rays == 0)
            continue;
        outPlan.push_back({c.candidateIndex, rays});
        budgetLeft -= rays;
    }

    const uint32_t safeIncremental = (std::max)(1u, incrementalRaysPerObject);
    for (const size_t idx : priority2)
    {
        if (budgetLeft == 0)
            break;
        const auto& c = candidates[idx];
        const uint32_t cap = (c.hasCompleted && !c.moved) ? safeIncremental : totalSamples;
        const uint32_t wanted = (std::min)(c.remainingRays, cap);
        const uint32_t rays = (std::min)(budgetLeft, wanted);
        if (rays == 0)
            continue;
        outPlan.push_back({c.candidateIndex, rays});
        budgetLeft -= rays;
        outNextCursor = c.levelIndex + 1;
    }

    if (outMetrics)
    {
        outMetrics->usedRays = frameRayBudget - budgetLeft;
        outMetrics->scheduledObjects = static_cast<uint32_t>(outPlan.size());
    }
}
}
#endif // OGSR_ENABLE_EXPERIMENTAL_DX12_GAME_BRIDGE

#ifndef OGSR_DX12_LIGHTTRACK_POLICY_ONLY

class light;

const float lt_inc = 4.f;
const float lt_dec = 2.f;
const int lt_hemisamples = 26;

class CROS_impl : public IRender_ObjectSpecific
{
public:
    enum CubeFaces
    {
        CUBE_FACE_POS_X,
        CUBE_FACE_POS_Y,
        CUBE_FACE_POS_Z,
        CUBE_FACE_NEG_X,
        CUBE_FACE_NEG_Y,
        CUBE_FACE_NEG_Z,
        NUM_FACES
    };

    struct Item
    {
        u32 frame_touched; // to track creation & removal
        light* source; //
        collide::ray_cache cache; //
        float test; // note range: (-1[no]..1[yes])
        float energy; //
    };
    struct Light
    {
        light* source;
        float energy;
        Fcolor color;
    };

private:
    // general
    u32 MODE;


    std::atomic<u32> dwFrame;
    std::atomic<u32> dwFrameSmooth;
    bool skip{};

    xr_vector<Item> track; // everything what touches
    xr_vector<Light> lights; //

    bool result[lt_hemisamples]{};
    collide::ray_cache cache[lt_hemisamples];
    collide::ray_cache cache_sun;
    s32 result_count;
    u32 result_iterator;
    s32 result_sun;

private:
    float hemi_cube[NUM_FACES];
    float hemi_cube_smooth[NUM_FACES];

    float hemi_value;
    float hemi_smooth;
    float sun_value;
    float sun_smooth;

#ifdef OGSR_ENABLE_EXPERIMENTAL_DX12_GAME_BRIDGE
    Fvector dx12SkyPosition{};
    bool dx12RayOpen[lt_hemisamples]{};
    float dx12RayDirs[lt_hemisamples][3]{};
    u32 dx12RayCount = 0;
    u32 dx12RayCursor = 0;
    u32 dx12DirtyRays = lt_hemisamples;
    u32 dx12SkySamples = 0;
    u32 dx12SkyOpen = 0;
    u32 dx12SkyCompletedOpen = 0;
    bool dx12SkyHasCompleted = false;
    bool dx12HasFirstSmooth = false;
    float dx12HemiTarget[NUM_FACES]{};
    float dx12HemiSmooth[NUM_FACES]{};
    dx12_sky_hemi::Dx12HemiValidity dx12Validity = dx12_sky_hemi::Dx12HemiValidity::Unknown;
#endif

    Fvector approximate;


    Fvector last_position;
    s32 ticks_to_update;
    s32 sky_rays_uptodate;

public:
    virtual float get_luminocity()
    {
        float result = _max(approximate.x, _max(approximate.y, approximate.z));
        clamp(result, 0.f, 1.f);
        return (result);

    }
    float get_luminocity_hemi() override { return hemi_smooth; }
    const float* get_luminocity_hemi_cube() override { return hemi_cube_smooth; }

    void update(IRenderable* O);
#ifdef OGSR_ENABLE_EXPERIMENTAL_DX12_GAME_BRIDGE
    bool NeedsDx12SkyHemi(const Fvector& position) const;
    bool HasDx12SkyMoved(const Fvector& position) const;
    float Dx12SkyHemi() const;
    void Dx12HemiCube(dx12_sky_hemi::Dx12HemiCube& outCube) const noexcept;
    dx12_sky_hemi::Dx12HemiValidity Dx12Validity() const noexcept { return dx12Validity; }
    bool Dx12SkyHasCompleted() const noexcept { return dx12SkyHasCompleted; }
    u32 Dx12SkyRemainingRays(const Fvector& position) const;
    void SampleDx12SkyHemi(const Fvector& position, IRenderable* renderable, const CObject& object, u32 raysBudget = 4);
#endif

    // that is for render only
    void update_smooth(IRenderable* O = nullptr);

    ICF float get_hemi()
    {
        return hemi_smooth;
    }
    ICF float get_sun()
    {
        return sun_smooth;
    }

    const float* get_hemi_cube()
    {
        return hemi_cube_smooth;
    }
    // end of render only

    CROS_impl();
    virtual ~CROS_impl(){};

private:
    void add(light* source);

    // Accumulates light from direction for corresponding faces
    static inline void accum_hemi(float* hemi_cube, const Fvector3& dir, const float scale);

    // Calculates sun part of ambient occlusion
    void calc_sun_value(const Fvector& position, const CObject* _object);

    // Calculates sky part of ambient occlusion
    void calc_sky_hemi_value(const Fvector& position, const CObject* _object);

    // prepares static or hemisphere lights for ambient occlusion calculations
    void prepare_lights(const Fvector& position, IRenderable* O);

    //	Updates only if makes a desizion that update is necessary
    void smart_update(IRenderable* O);
};
#endif // !OGSR_DX12_LIGHTTRACK_POLICY_ONLY
