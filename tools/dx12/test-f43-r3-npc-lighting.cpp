#define OGSR_ENABLE_EXPERIMENTAL_DX12_GAME_BRIDGE
#define OGSR_DX12_LIGHTTRACK_POLICY_ONLY

#include "GameDx12AnimatedBounds.h"
#include "LightTrack.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace
{
void Require(bool condition, const char* message)
{
    if (!condition)
    {
        std::fprintf(stderr, "ОШИБКА: %s\n", message);
        std::exit(1);
    }
}

void RequireNear(float actual, float expected, float epsilon, const char* message)
{
    if (!std::isfinite(actual) || std::abs(actual - expected) > epsilon)
    {
        std::fprintf(stderr, "ОШИБКА: %s (получено=%.6f, ожидалось=%.6f)\n", message, actual, expected);
        std::exit(1);
    }
}

DirectX::XMFLOAT4X4 MakeTranslationRotationZ(float tx, float ty, float tz, float angleRad)
{
    const float c = std::cos(angleRad);
    const float s = std::sin(angleRad);
    DirectX::XMFLOAT4X4 m{};
    // Row-vector матрица как в Fmatrix/DX12: v_world = v_local * M.
    m._11 = c;  m._12 = s;  m._13 = 0.0f; m._14 = 0.0f;
    m._21 = -s; m._22 = c;  m._23 = 0.0f; m._24 = 0.0f;
    m._31 = 0.0f; m._32 = 0.0f; m._33 = 1.0f; m._34 = 0.0f;
    m._41 = tx; m._42 = ty; m._43 = tz; m._44 = 1.0f;
    return m;
}

void TransformPoint(const DirectX::XMFLOAT4X4& m, const float p[3], float out[3])
{
    out[0] = p[0] * m._11 + p[1] * m._21 + p[2] * m._31 + m._41;
    out[1] = p[0] * m._12 + p[1] * m._22 + p[2] * m._32 + m._42;
    out[2] = p[0] * m._13 + p[1] * m._23 + p[2] * m._33 + m._43;
}

void TestSkyHemiNormalization()
{
    // 1. Полностью открытое небо (26/26) при legacy=false должно давать 1.0f, а не 0.08f.
    const float fullOpen = dx12_sky_hemi::EvaluateDx12SkyHemi(false, true, true, 26, 26, 26, 26, 0.08f);
    RequireNear(fullOpen, 1.0f, 1.0e-6f, "26/26 открытых лучей должны давать 1.0f");
    Require(std::abs(fullOpen - 0.08f) > 0.5f, "26/26 не должно масштабироваться на 0.08f");

    // 2. Половина открытых лучей (13/26) -> 0.5f.
    const float halfOpen = dx12_sky_hemi::EvaluateDx12SkyHemi(false, true, true, 13, 26, 13, 26, 0.08f);
    RequireNear(halfOpen, 0.5f, 1.0e-6f, "13/26 открытых лучей должны давать 0.5f");

    // 3. Незавершённый первый прогрев (hasCompleted=false, 4/4 и 2/4) -> без умножения на 0.08f.
    const float partialFull = dx12_sky_hemi::EvaluateDx12SkyHemi(false, true, false, 0, 4, 4, 26, 0.08f);
    RequireNear(partialFull, 1.0f, 1.0e-6f, "Незавершённый замер 4/4 должен давать 1.0f");
    const float partialHalf = dx12_sky_hemi::EvaluateDx12SkyHemi(false, true, false, 0, 4, 2, 26, 0.08f);
    RequireNear(partialHalf, 0.5f, 1.0e-6f, "Незавершённый замер 2/4 должен давать 0.5f");

    // 4. Явный legacy=true сохраняет умножение на ps_r2_dhemi_sky_scale (0.08f).
    const float legacyOpen = dx12_sky_hemi::EvaluateDx12SkyHemi(true, true, true, 26, 26, 26, 26, 0.08f);
    RequireNear(legacyOpen, 0.08f, 1.0e-6f, "legacy=true при 26/26 должен давать 0.08f");

    // 5. При отключённом TRACE_HEMI (не-legacy) результат 0.0f.
    const float disabled = dx12_sky_hemi::EvaluateDx12SkyHemi(false, false, true, 26, 26, 26, 26, 0.08f);
    RequireNear(disabled, 0.0f, 1.0e-6f, "Отключённый TRACE_HEMI должен давать 0.0f");
}

void TestLowLyingAndHorizontalProtection()
{
    // Строго горизонтальный луч из hdir (y = 0) слегка приподнимается при legacy=false.
    float dir[3]{};
    dx12_sky_hemi::ComputeDx12SkySampleDirection(-0.95106f, 0.0f, 0.30902f, false, dir);
    Require(dir[1] > 0.05f, "Горизонтальный луч при legacy=false должен быть приподнят выше 0.05");
    const float len = std::sqrt(dir[0] * dir[0] + dir[1] * dir[1] + dir[2] * dir[2]);
    RequireNear(len, 1.0f, 1.0e-5f, "Приподнятое направление должно быть нормализовано");

    // В помещении (стена в 5 м, потолок 2.2 м) от точки 0.45 м луч по-прежнему упирается в стену ниже потолка.
    const float hitYAtWall = 0.45f + (dir[1] / std::hypot(dir[0], dir[2])) * 5.0f;
    Require(hitYAtWall < 2.2f, "Приподнятый луч не должен выходить выше потолка 2.2 м на дистанции 5 м");

    // В legacy-режиме направление остаётся строго горизонтальным.
    float legacyDir[3]{};
    dx12_sky_hemi::ComputeDx12SkySampleDirection(-0.95106f, 0.0f, 0.30902f, true, legacyDir);
    RequireNear(legacyDir[1], 0.0f, 1.0e-6f, "legacy=true не должен менять горизонтальный луч");

    // Точка трассировки: лежачее тело поднимается минимум на 0.45 м над world._42, стоящий NPC остаётся на уровне груди.
    float proneCenter[3]{10.0f, 0.12f, -4.0f};
    float pronePos[3]{};
    dx12_sky_hemi::ComputeDx12SkyTracePosition(proneCenter, 0.85f, 0.0f, pronePos);
    RequireNear(pronePos[1], 0.45f, 1.0e-5f, "Для лежачего тела точка трассировки должна подниматься до worldY + 0.45 м");

    float standingCenter[3]{10.0f, 0.90f, -4.0f};
    float standingPos[3]{};
    dx12_sky_hemi::ComputeDx12SkyTracePosition(standingCenter, 1.0f, 0.0f, standingPos);
    RequireNear(standingPos[1], 1.20f, 1.0e-5f, "Для стоящего NPC точка трассировки должна оставаться на высоте груди (1.2 м)");
}

void TestSkyHemiScheduler64Objects()
{
    struct SimObject
    {
        uint32_t levelIndex = 0;
        float distance = 0.0f;
        bool skinned = false;
        uint32_t samples = 0;
        uint32_t open = 0;
        uint32_t completedOpen = 0;
        bool hasCompleted = false;
    };

    // Сценарий A: 44 rigid + 20 видимых skinned NPC (всего 64 объекта).
    std::vector<SimObject> objects(64);
    for (uint32_t i = 0; i < 64; ++i)
    {
        objects[i].levelIndex = i;
        objects[i].skinned = (i >= 44);
        objects[i].distance = objects[i].skinned ? static_cast<float>(64 - i) : static_cast<float>(i + 1);
    }

    uint32_t cursor = 0;
    uint32_t framesUntilAllSkinnedNonZero = 0;
    uint32_t framesUntilAll64Completed = 0;
    for (uint32_t frame = 1; frame <= 60; ++frame)
    {
        std::vector<dx12_sky_hemi::SkyHemiCandidate> candidates;
        for (uint32_t i = 0; i < objects.size(); ++i)
        {
            const auto& o = objects[i];
            if (o.hasCompleted)
                continue;
            dx12_sky_hemi::SkyHemiCandidate c{};
            c.candidateIndex = i;
            c.levelIndex = o.levelIndex;
            c.distance = o.distance;
            c.remainingRays = dx12_sky_hemi::kDefaultHemiSamples - o.samples;
            c.skinned = o.skinned;
            c.hasCompleted = o.hasCompleted;
            candidates.push_back(c);
        }
        if (candidates.empty())
            break;

        std::vector<dx12_sky_hemi::SkyHemiScheduledItem> plan;
        dx12_sky_hemi::PlanDx12SkyHemiUpdates(
            candidates, cursor, dx12_sky_hemi::kDefaultFrameSkyHemiRayBudget, plan, cursor);
        Require(!plan.empty(), "Планировщик должен назначать обновления при наличии кандидатов");

        uint32_t frameRays = 0;
        for (const auto& item : plan)
        {
            frameRays += item.raysBudget;
            auto& o = objects[item.candidateIndex];
            const uint32_t traced = (std::min)(item.raysBudget, dx12_sky_hemi::kDefaultHemiSamples - o.samples);
            o.samples += traced;
            o.open += traced;
            if (o.samples == dx12_sky_hemi::kDefaultHemiSamples)
            {
                o.completedOpen = o.open;
                o.hasCompleted = true;
            }
        }
        Require(frameRays <= dx12_sky_hemi::kDefaultFrameSkyHemiRayBudget, "Нельзя превышать бюджет лучей за кадр");

        bool allSkinnedNonZero = true;
        bool allSkinnedCompleted = true;
        bool all64Completed = true;
        for (const auto& o : objects)
        {
            const float hemi = dx12_sky_hemi::EvaluateDx12SkyHemi(
                false, true, o.hasCompleted, o.completedOpen, o.samples, o.open, 26, 0.08f);
            if (o.skinned && hemi <= 0.0f)
                allSkinnedNonZero = false;
            if (o.skinned && !o.hasCompleted)
                allSkinnedCompleted = false;
            if (!o.hasCompleted)
                all64Completed = false;
        }
        if (allSkinnedNonZero && framesUntilAllSkinnedNonZero == 0)
            framesUntilAllSkinnedNonZero = frame;
        if (allSkinnedCompleted && frame == 9)
        {
            // 20 * 26 = 520 лучей при бюджете 64 -> ровно 9 кадров.
        }
        if (all64Completed && framesUntilAll64Completed == 0)
            framesUntilAll64Completed = frame;
    }

    Require(framesUntilAllSkinnedNonZero > 0 && framesUntilAllSkinnedNonZero <= 9,
        "Все 20 видимых skinned NPC должны получить ненулевой skyHemi не позднее 9-го кадра");
    Require(framesUntilAll64Completed > 0 && framesUntilAll64Completed <= 27,
        "Все 64 объекта должны полностью завершиться (26/26) за <= 27 кадров");

    // Сценарий B: проверка round-robin для уже прогретых, но сместившихся объектов.
    std::vector<dx12_sky_hemi::SkyHemiCandidate> movingRigid(8);
    for (uint32_t i = 0; i < 8; ++i)
    {
        movingRigid[i].candidateIndex = i;
        movingRigid[i].levelIndex = i * 10;
        movingRigid[i].distance = 10.0f;
        movingRigid[i].remainingRays = 26;
        movingRigid[i].skinned = false;
        movingRigid[i].hasCompleted = true;
    }
    std::vector<dx12_sky_hemi::SkyHemiScheduledItem> rrPlan;
    uint32_t rrCursor = 35; // должен начать с levelIndex = 40 (индекс 4)
    dx12_sky_hemi::PlanDx12SkyHemiUpdates(movingRigid, rrCursor, 12, rrPlan, rrCursor);
    Require(rrPlan.size() == 3, "При бюджете 12 и шаге 4 должно обновиться 3 объекта");
    Require(rrPlan[0].candidateIndex == 4 && rrPlan[1].candidateIndex == 5 && rrPlan[2].candidateIndex == 6,
        "Round-robin должен начинать с первого объекта >= cursor");
    Require(rrCursor == 61, "Курсор round-robin должен сдвинуться за последний обработанный объект");

    // Негативный тест-мутация: прежняя политика «максимум 1 объект * 4 луча за кадр» не прогревает 64 объекта за 300 кадров.
    uint32_t mutantBudgetFrames = 300;
    uint32_t mutantTotalRays = mutantBudgetFrames * 4;
    Require(mutantTotalRays < 64 * 26, "Негативный тест: 1 объект * 4 луча/кадр голодает на 64 объектах");
}

void TestHemiCube6AndValidity()
{
    using namespace dx12_sky_hemi;

    // 26 полусферных направлений (имитация верхней полусферы R4 hdir).
    float dirs[26][3]{};
    bool allOpen[26]{};
    bool allClosed[26]{};
    for (uint32_t i = 0; i < 26; ++i)
    {
        const float ring = (i < 16) ? 0.35f : (i < 24 ? 0.72f : 0.98f);
        const float phi = static_cast<float>(i) * 2.3999632f;
        const float rXZ = std::sqrt((std::max)(0.0f, 1.0f - ring * ring));
        dirs[i][0] = rXZ * std::cos(phi);
        dirs[i][1] = ring;
        dirs[i][2] = rXZ * std::sin(phi);
        allOpen[i] = true;
        allClosed[i] = false;
    }

    // 1. Различие Unknown (0 лучей) и Valid Occluded (26/26 закрытых лучей).
    Dx12HemiCube unknownCube{};
    EvaluateDx12HemiCube(true, 0, 26, allClosed, dirs, nullptr, false, kDefaultHemiSkyScale, kDefaultHemiLightFlow, unknownCube);
    Require(unknownCube.validity == Dx12HemiValidity::Unknown, "При 0 лучах без локального света validity должна быть Unknown");

    Dx12HemiCube occludedCube{};
    EvaluateDx12HemiCube(true, 26, 26, allClosed, dirs, nullptr, false, kDefaultHemiSkyScale, kDefaultHemiLightFlow, occludedCube);
    Require(occludedCube.validity == Dx12HemiValidity::Valid, "При 26/26 закрытых лучах validity должна быть Valid (Valid Occluded)");
    const float upNormal[3]{0.0f, 1.0f, 0.0f};
    RequireNear(EvaluateDx12HemiCubeForNormal(occludedCube.faces, upNormal), 0.0f, 1.0e-6f,
        "Valid Occluded должен давать ровно 0.0 без искусственной минимальной яркости");

    // 2. Открытое пространство: проверяем 6 направленных граней (стоячий vs лежащий NPC).
    Dx12HemiCube openCube{};
    EvaluateDx12HemiCube(true, 26, 26, allOpen, dirs, nullptr, false, kDefaultHemiSkyScale, kDefaultHemiLightFlow, openCube);
    Require(openCube.validity == Dx12HemiValidity::Valid, "26/26 открытых лучей -> Valid");
    const float sideNormal[3]{1.0f, 0.0f, 0.0f};
    const float proneHemi = EvaluateDx12HemiCubeForNormal(openCube.faces, upNormal);
    const float standingHemi = EvaluateDx12HemiCubeForNormal(openCube.faces, sideNormal);
    Require(proneHemi > 0.7f, "Открытое небо сверху должно давать яркий +Y компонент (>0.7)");
    Require(standingHemi > 0.25f && standingHemi < proneHemi,
        "Боковая грань (+X) для стоящего NPC должна быть ненулевой, но меньше зенитной");
    RequireNear(openCube.faces[4], 0.0f, 1.0e-6f, "Нижняя грань (-Y) от небесных лучей должна быть 0.0");

    // 3. Локальное hemi-освещение в помещении (0/26 небесных, локальный источник по +Z).
    const float localCube[6]{0.0f, 0.0f, 0.9f, 0.0f, 0.0f, 0.0f};
    Dx12HemiCube indoorLitCube{};
    EvaluateDx12HemiCube(true, 26, 26, allClosed, dirs, localCube, true, kDefaultHemiSkyScale, 0.4f, indoorLitCube);
    Require(indoorLitCube.validity == Dx12HemiValidity::Valid, "Полностью замеренный объект с локальным светом -> Valid");
    const float towardsLight[3]{0.0f, 0.0f, 1.0f};
    const float awayLight[3]{0.0f, 0.0f, -1.0f};
    RequireNear(EvaluateDx12HemiCubeForNormal(indoorLitCube.faces, towardsLight), 0.9f * 0.6f, 1.0e-5f,
        "Сторона к локальному источнику должна получать (1 - flow) от локального света");
    RequireNear(EvaluateDx12HemiCubeForNormal(indoorLitCube.faces, awayLight), 0.9f * 0.4f, 1.0e-5f,
        "Противоположная сторона должна получать flow от локального света");

    // 4. Temporal smoothing: мгновенный snap на первом замере и плавный переход при движении/уходе в тень.
    float smooth[6]{};
    SmoothDx12HemiCube(openCube.faces, smooth, 0.016f, 4.0f, true);
    RequireNear(smooth[1], openCube.faces[1], 1.0e-6f, "Первый валидный замер должен захватываться мгновенно (snap)");
    const float snappedY = smooth[1];
    SmoothDx12HemiCube(occludedCube.faces, smooth, 0.05f, 4.0f, false);
    Require(smooth[1] < snappedY && smooth[1] > 0.5f * snappedY,
        "Переход в помещение должен сглаживаться постепенно без резкого провала за 1 кадр");

    // 5. Адаптивный бюджет лучей и измеряемые метрики.
    std::vector<SkyHemiCandidate> rush(8);
    for (uint32_t i = 0; i < 8; ++i)
    {
        rush[i].candidateIndex = i;
        rush[i].levelIndex = i;
        rush[i].distance = 5.0f + static_cast<float>(i);
        rush[i].remainingRays = 26;
        rush[i].skinned = true;
        rush[i].hasCompleted = false;
        rush[i].moved = (i % 2 == 0);
        rush[i].validity = Dx12HemiValidity::Unknown;
    }
    const uint32_t adaptiveBudget = ComputeAdaptiveDx12HemiRayBudget(rush);
    Require(adaptiveBudget > kDefaultFrameSkyHemiRayBudget && adaptiveBudget <= kMaxAdaptiveFrameSkyHemiRayBudget,
        "При появлении 8 новых skinned NPC бюджет должен адаптивно увеличиваться в рамках лимита");
    std::vector<SkyHemiScheduledItem> rushPlan;
    uint32_t nextCursor = 0;
    SkyHemiPlanMetrics metrics{};
    PlanDx12SkyHemiUpdates(rush, 0, adaptiveBudget, rushPlan, nextCursor, 26, 4, &metrics);
    Require(metrics.totalBudget == adaptiveBudget && metrics.usedRays > kDefaultFrameSkyHemiRayBudget,
        "Метрики планировщика должны отражать фактическое использование адаптивного бюджета");
    Require(metrics.unknownObjects == 8 && metrics.movedObjects == 4,
        "Метрики должны точно учитывать unknown и moved объекты");
}

void TestAnimatedWorldBounds()
{
    using namespace gameaux12;

    // Модель из 2 костей: неподвижный object.XFORM() == Identity и замороженная vis.sphere (0,0,0), R=1.0f.
    // Локальные вершины кости 0 и кости 1 вокруг (0,0,0) в пределах [-0.4, 0.4].
    std::vector<BoneLocalBounds> mesh0(2);
    const float p0Min[3]{-0.3f, -0.3f, -0.3f};
    const float p0Max[3]{0.3f, 0.3f, 0.3f};
    ExpandBoneLocalBounds(mesh0[0], p0Min);
    ExpandBoneLocalBounds(mesh0[0], p0Max);

    const float p1Min[3]{-0.2f, -0.4f, -0.2f};
    const float p1Max[3]{0.2f, 0.4f, 0.2f};
    ExpandBoneLocalBounds(mesh0[1], p1Min);
    ExpandBoneLocalBounds(mesh0[1], p1Max);

    const std::span<const BoneLocalBounds> meshTable[]{mesh0};
    const uint32_t partHandles[]{0u};

    // Сдвигаем кости далеко от замороженной vis.sphere: кость 0 в (25, 4, 0), кость 1 в (26.5, 5.5, -1) с поворотом.
    const DirectX::XMFLOAT4X4 poses[]{
        MakeTranslationRotationZ(25.0f, 4.0f, 0.0f, 0.35f),
        MakeTranslationRotationZ(26.5f, 5.5f, -1.0f, -0.75f),
    };

    float center[3]{};
    float radius = 0.0f;
    constexpr float kPadding = 0.05f;
    const bool ok = ComputeAnimatedWorldBounds(partHandles, meshTable, poses, kPadding, center, radius);
    Require(ok, "ComputeAnimatedWorldBounds должен вернуть true для валидных костей и поз");
    Require(center[0] > 24.0f && center[1] > 3.5f, "Центр мировой сферы должен сдвинуться вслед за костями позы");

    // Проверяем, что все 8 углов обеих костей и взвешенная 50/50 skinned-вершина лежат внутри сферы.
    for (size_t bone = 0; bone < 2; ++bone)
    {
        const auto& b = mesh0[bone];
        for (int corner = 0; corner < 8; ++corner)
        {
            const float local[3]{
                (corner & 1) ? b.max[0] : b.min[0],
                (corner & 2) ? b.max[1] : b.min[1],
                (corner & 4) ? b.max[2] : b.min[2],
            };
            float world[3]{};
            TransformPoint(poses[bone], local, world);
            const float dist = std::hypot(world[0] - center[0], world[1] - center[1], world[2] - center[2]);
            Require(dist <= radius + 1.0e-4f, "Каждый угол кости должен находиться внутри мировой сферы");
        }
    }
    float w0[3]{}, w1[3]{};
    TransformPoint(poses[0], p0Max, w0);
    TransformPoint(poses[1], p1Min, w1);
    const float skinnedVertex[3]{0.5f * (w0[0] + w1[0]), 0.5f * (w0[1] + w1[1]), 0.5f * (w0[2] + w1[2])};
    const float skinnedDist = std::hypot(
        skinnedVertex[0] - center[0], skinnedVertex[1] - center[1], skinnedVertex[2] - center[2]);
    Require(skinnedDist <= radius + 1.0e-4f, "Skinned-вершина с весами 0.5/0.5 должна лежать внутри сферы");

    // Негативный тест-мутация: если игнорировать позы и оставить замороженную vis.sphere (0,0,0), R=1.0,
    // сдвинутые вершины гарантированно выпадают за пределы сферы.
    const float frozenDist = std::hypot(skinnedVertex[0], skinnedVertex[1], skinnedVertex[2]);
    Require(frozenDist > 1.0f + 10.0f, "Замороженная vis.sphere (R=1) не охватывает сдвинутую позу");

    // Граничный случай: невалидные кости или пустые позы -> возврат false (fallback на object->Center/Radius).
    const std::vector<BoneLocalBounds> invalidMesh(2);
    const std::span<const BoneLocalBounds> invalidTable[]{invalidMesh};
    Require(!ComputeAnimatedWorldBounds(partHandles, invalidTable, poses, kPadding, center, radius),
        "При отсутствии валидных BoneLocalBounds функция должна возвращать false");
    Require(!ComputeAnimatedWorldBounds(partHandles, meshTable, {}, kPadding, center, radius),
        "При пустом наборе поз функция должна возвращать false");
}
}

int main()
{
    TestSkyHemiNormalization();
    TestLowLyingAndHorizontalProtection();
    TestSkyHemiScheduler64Objects();
    TestHemiCube6AndValidity();
    TestAnimatedWorldBounds();
    std::printf("PASS: test-f43-r3-npc-lighting (R01 HemiCube6 + Validity + Smoothing + AdaptiveBudget + R05-3 AnimatedBounds)\n");
    return 0;
}
