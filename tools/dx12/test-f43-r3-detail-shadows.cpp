#ifndef OGSR_ENABLE_EXPERIMENTAL_DX12_GAME_BRIDGE
#define OGSR_ENABLE_EXPERIMENTAL_DX12_GAME_BRIDGE
#endif

#include "GameDx12DetailGeometryPolicy.h"
#include "GameDx12DetailShadowDraws.h"
#include "GameDx12DetailShadowStreaming.h"
#include "GameDx12LevelDetails.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

#ifdef TEST_LEVEL_DETAILS_RUNTIME
#include "stdafx.h"
#include "DetailFormat.h"
#include "GameMtlLib.h"
#include "IGame_Level.h"
#include "Render.h"
#include "cl_intersect.h"
#endif

namespace
{
void Check(bool ok, const char* message)
{
    if (!ok)
    {
        std::fprintf(stderr, "FAIL: %s\n", message);
        std::exit(1);
    }
}

void TestPriorityDecodingAndPartialReadiness()
{
    using namespace gameaux12;

    // Слот 0 далеко (distSq = 400), слот 2 ближе (distSq = 100), слот 5 самый близкий (distSq = 4).
    const std::array<uint32_t, 3> requested{0u, 2u, 5u};
    const std::array<uint32_t, 3> masks{1u, 1u, 1u};
    std::array<DetailShadowSlotDistance, 3> candidates{
        DetailShadowSlotDistance{0u, 400.f},
        DetailShadowSlotDistance{2u, 100.f},
        DetailShadowSlotDistance{5u, 4.f},
    };
    SortDetailShadowSlotsByDistance(candidates);
    const std::array<uint32_t, 3> decodeOrder{candidates[0].id, candidates[1].id, candidates[2].id};
    Check(decodeOrder[0] == 5u && decodeOrder[1] == 2u && decodeOrder[2] == 0u,
        "closest slot must be first in decodeOrder");

    std::unordered_map<uint32_t, size_t> cache;
    size_t cachedBytes = 0;
    std::vector<uint32_t> decodedOrder;
    const auto cost = [](size_t v) { return v; };
    const auto decode = [&](uint32_t id)
    {
        decodedOrder.push_back(id);
        return size_t{10};
    };
    const auto retain = [](uint32_t) { return false; };

    // При decodeSlots=0 ни один слот не готов -> renderable == false, readyMask == 0.
    {
        std::array<DetailShadowCascadeEvidence, 1> ev{};
        uint32_t readyMask = 0;
        const auto update = UpdateDetailShadowCache(requested, decodeOrder, {100, 20, 120, 0},
            cache, cachedBytes, cost, decode, retain);
        const uint32_t completeMask = MeasureDetailShadowCoverage(
            requested, masks, cache, update.deniedFrom, update.deniedIds, ev, &readyMask);
        Check(update.pending == 3 && update.denied == 0 && completeMask == 0 && readyMask == 0 &&
            !ev[0].renderable && ev[0].readySlots == 0 && ev[0].pendingSlots == 3 &&
            ev[0].reason == DetailShadowCoverageReason::Pending,
            "zero ready slots must not be renderable");
    }

    // Шаг 1: decodeSlots=1 -> декодируется ближайший слот 5, каскад уже renderable, но ещё не complete!
    {
        std::array<DetailShadowCascadeEvidence, 1> ev{};
        uint32_t readyMask = 0;
        const auto update = UpdateDetailShadowCache(requested, decodeOrder, {100, 20, 120, 1},
            cache, cachedBytes, cost, decode, retain);
        const uint32_t completeMask = MeasureDetailShadowCoverage(
            requested, masks, cache, update.deniedFrom, update.deniedIds, ev, &readyMask);
        Check(decodedOrder == std::vector<uint32_t>{5u}, "first decode must pick closest slot 5");
        Check(update.pending == 2 && update.denied == 0 && cache.contains(5u) && !cache.contains(0u),
            "closest slot cached while far slots remain pending");
        Check(completeMask == 0 && readyMask == 1 && ev[0].renderable &&
            ev[0].readySlots == 1 && ev[0].pendingSlots == 2 &&
            ev[0].reason == DetailShadowCoverageReason::Pending,
            "partial readiness must set readyMask while keeping completeMask honest");
    }

    // Шаг 2: decodeSlots=1 -> декодируется слот 2, остаётся 1 pending-слот (0).
    {
        std::array<DetailShadowCascadeEvidence, 1> ev{};
        uint32_t readyMask = 0;
        const auto update = UpdateDetailShadowCache(requested, decodeOrder, {100, 20, 120, 1},
            cache, cachedBytes, cost, decode, retain);
        const uint32_t completeMask = MeasureDetailShadowCoverage(
            requested, masks, cache, update.deniedFrom, update.deniedIds, ev, &readyMask);
        Check(decodedOrder == (std::vector<uint32_t>{5u, 2u}), "second decode must pick slot 2");
        Check(completeMask == 0 && readyMask == 1 && ev[0].readySlots == 2 && ev[0].pendingSlots == 1 &&
            ev[0].reason == DetailShadowCoverageReason::Pending,
            "one pending slot must keep readyMask active and completeMask clear");
    }

    // Шаг 3: decodeSlots=1 -> декодируется последний слот 0 -> полная пространственная готовность.
    {
        std::array<DetailShadowCascadeEvidence, 1> ev{};
        uint32_t readyMask = 0;
        const auto update = UpdateDetailShadowCache(requested, decodeOrder, {100, 20, 120, 1},
            cache, cachedBytes, cost, decode, retain);
        const uint32_t completeMask = MeasureDetailShadowCoverage(
            requested, masks, cache, update.deniedFrom, update.deniedIds, ev, &readyMask);
        Check(decodedOrder == (std::vector<uint32_t>{5u, 2u, 0u}), "final decode must pick slot 0");
        Check(completeMask == 1 && readyMask == 1 && ev[0].readySlots == 3 && ev[0].pendingSlots == 0 &&
            ev[0].reason == DetailShadowCoverageReason::Complete,
            "all slots ready must complete cascade");
    }

    // Проверка denied при нехватке бюджета: уже резидентные остаются, недостающие отмечаются denied.
    {
        cache.clear();
        cachedBytes = 0;
        std::array<DetailShadowCascadeEvidence, 1> ev{};
        uint32_t readyMask = 0;
        const auto update = UpdateDetailShadowCache(requested, decodeOrder, {15, 10, 25, 4},
            cache, cachedBytes, cost, decode, retain);
        const uint32_t completeMask = MeasureDetailShadowCoverage(
            requested, masks, cache, update.deniedFrom, update.deniedIds, ev, &readyMask);
        Check(cache.contains(5u) && !cache.contains(2u) && !cache.contains(0u),
            "budget must admit closest slot 5 before denying farther slots");
        Check(update.denied == 2 && ev[0].deniedSlots == 2 && ev[0].readySlots == 1 &&
            completeMask == 0 && readyMask == 1 && ev[0].reason == DetailShadowCoverageReason::Denied,
            "denied slots must prevent false completeMask while reporting denied reason");
    }

    std::puts("PASS: DetailShadowStreaming priority decode, partial readiness and denied accounting");
}

void TestDetailShadowCasterPolicy()
{
    using namespace gameaux12;

    const DetailShadowCasterPolicy defaultPolicy{};
    Check(defaultPolicy.minHeight == 0.0f && defaultPolicy.maxCascades == 4u,
        "default caster policy must remain backward-compatible");

    const DetailShadowCasterPolicy bushPolicy = BushDetailShadowCasterPolicy();
    Check(bushPolicy.minHeight == 0.35f && bushPolicy.maxCascades == 2u,
        "bush policy defaults");

    constexpr float grassHeight = 0.15f;
    constexpr float bushHeight = 0.80f;

    Check(!AllowDetailShadowCaster(grassHeight, 1.0f, bushPolicy),
        "small grass (0.15m) must be filtered out at minHeight=0.35m");
    Check(!AllowDetailShadowCaster(grassHeight, 1.5f, bushPolicy),
        "scaled grass (0.225m) must still be filtered out at minHeight=0.35m");
    Check(AllowDetailShadowCaster(bushHeight, 1.0f, bushPolicy),
        "bush (0.80m) must pass at minHeight=0.35m");
    Check(AllowDetailShadowCaster(grassHeight, 1.0f, defaultPolicy),
        "grass passes when minHeight=0");

    // Мутация: порог 0.90м ошибочно пропускает куст 0.80м -> оракул фиксирует пропуск куста.
    const DetailShadowCasterPolicy mutatedPolicy{0.90f, 2u};
    Check(!AllowDetailShadowCaster(bushHeight, 1.0f, mutatedPolicy),
        "mutation check: 0.80m bush must be rejected when threshold raised to 0.90m");

    // Проверка чтения env-переменных.
    _putenv_s("OGSR_DX12_GAME_DETAIL_SHADOW_PROFILE", "");
    _putenv_s("OGSR_DX12_GAME_DETAIL_SHADOW_MIN_HEIGHT", "");
    _putenv_s("OGSR_DX12_GAME_DETAIL_SHADOW_MAX_CASCADES", "");
    const auto unsetPolicy = ReadDetailShadowCasterPolicyFromEnv();
    Check(unsetPolicy.minHeight == 0.0f && unsetPolicy.maxCascades == 4u,
        "unset env must yield safe compatible defaults");

    _putenv_s("OGSR_DX12_GAME_DETAIL_SHADOW_PROFILE", "bushes");
    const auto profilePolicy = ReadDetailShadowCasterPolicyFromEnv();
    Check(std::abs(profilePolicy.minHeight - 0.35f) < 1e-5f && profilePolicy.maxCascades == 2u,
        "bushes profile env must configure 0.35m and 2 cascades");

    _putenv_s("OGSR_DX12_GAME_DETAIL_SHADOW_MIN_HEIGHT", "0.50");
    _putenv_s("OGSR_DX12_GAME_DETAIL_SHADOW_MAX_CASCADES", "1");
    const auto overridePolicy = ReadDetailShadowCasterPolicyFromEnv();
    Check(std::abs(overridePolicy.minHeight - 0.50f) < 1e-5f && overridePolicy.maxCascades == 1u,
        "explicit env vars must override profile");

    _putenv_s("OGSR_DX12_GAME_DETAIL_SHADOW_PROFILE", "");
    _putenv_s("OGSR_DX12_GAME_DETAIL_SHADOW_MIN_HEIGHT", "");
    _putenv_s("OGSR_DX12_GAME_DETAIL_SHADOW_MAX_CASCADES", "");

    std::puts("PASS: DetailShadowCasterPolicy height filtering, env overrides and bush-skip mutation");
}

#ifdef TEST_LEVEL_DETAILS_RUNTIME
void AppendBytes(std::vector<uint8_t>& out, const void* data, size_t size)
{
    const auto* ptr = static_cast<const uint8_t*>(data);
    out.insert(out.end(), ptr, ptr + size);
}

template<class T>
void AppendPod(std::vector<uint8_t>& out, const T& value)
{
    AppendBytes(out, &value, sizeof(value));
}

void AppendChunk(std::vector<uint8_t>& out, uint32_t id, std::span<const uint8_t> payload)
{
    AppendPod(out, id);
    const uint32_t size = static_cast<uint32_t>(payload.size());
    AppendPod(out, size);
    AppendBytes(out, payload.data(), payload.size());
}

std::vector<uint8_t> BuildModelPayload(float height, const char* texture)
{
    std::vector<uint8_t> buf;
    const char shader[] = "details\\still";
    AppendBytes(buf, shader, sizeof(shader));
    AppendBytes(buf, texture, std::strlen(texture) + 1);
    const uint32_t flags = 0;
    const float minScale = 1.0f;
    const float maxScale = 1.0f;
    const uint32_t vertexCount = 3;
    const uint32_t indexCount = 3;
    AppendPod(buf, flags);
    AppendPod(buf, minScale);
    AppendPod(buf, maxScale);
    AppendPod(buf, vertexCount);
    AppendPod(buf, indexCount);
    struct DiskV { float p[3]; float uv[2]; };
    const DiskV verts[3]{
        {{-0.2f, 0.0f, 0.0f}, {0.f, 1.f}},
        {{ 0.2f, 0.0f, 0.0f}, {1.f, 1.f}},
        {{ 0.0f, height, 0.0f}, {0.5f, 0.f}},
    };
    AppendBytes(buf, verts, sizeof(verts));
    const uint16_t indices[3]{0, 1, 2};
    AppendBytes(buf, indices, sizeof(indices));
    return buf;
}

// Формирует синтетический level.details v3 размером width x 1 слот с заданными моделями.
std::vector<uint8_t> BuildSyntheticDetails(uint32_t width, int32_t offsetX,
    std::span<const uint32_t> occupiedSlotIndices, uint8_t modelMask = 0x3)
{
    std::vector<uint8_t> headerBuf;
    DetailHeader hdr{};
    hdr.version = DETAIL_VERSION;
    hdr.object_count = 2;
    hdr.offs_x = offsetX;
    hdr.offs_z = 0;
    hdr.size_x = width;
    hdr.size_z = 1;
    AppendPod(headerBuf, hdr);

    std::vector<uint8_t> modelsBuf;
    const auto grass = BuildModelPayload(0.15f, "detail\\grass_short");
    const auto bush = BuildModelPayload(0.80f, "detail\\bush_tall");
    AppendChunk(modelsBuf, 0, grass);
    AppendChunk(modelsBuf, 1, bush);

    std::vector<DetailSlot> slots(width);
    for (auto& s : slots)
    {
        std::memset(&s, 0, sizeof(s));
        s.w_id(0, DetailSlot::ID_Empty);
        s.w_id(1, DetailSlot::ID_Empty);
        s.w_id(2, DetailSlot::ID_Empty);
        s.w_id(3, DetailSlot::ID_Empty);
    }
    for (const uint32_t idx : occupiedSlotIndices)
    {
        auto& s = slots[idx];
        s.y_base = 1000; // 1000 * 0.2 - 200 = 0.0f
        s.y_height = 20; // 2.0m
        s.c_hemi = 15;
        if (modelMask & 1u)
        {
            s.w_id(0, 0);
            s.palette[0] = {15, 15, 15, 15};
        }
        if (modelMask & 2u)
        {
            s.w_id(1, 1);
            s.palette[1] = {15, 15, 15, 15};
        }
    }
    std::vector<uint8_t> slotsBuf(slots.size() * sizeof(DetailSlot));
    std::memcpy(slotsBuf.data(), slots.data(), slotsBuf.size());

    std::vector<uint8_t> file;
    AppendChunk(file, 0, headerBuf);
    AppendChunk(file, 1, modelsBuf);
    AppendChunk(file, 2, slotsBuf);
    return file;
}

void SetupFlatTerrainSurface()
{
    XRC.SetFlatGround(-1000.f, 1000.f, 0.f);
    psDeviceFlags.set(rsDetails, TRUE);
    dm_current_fade = 40.0f;
    ps_current_detail_density = 0.6f;
    ps_current_detail_scale = 1.0f;
    ps_no_scale_on_fade = FALSE;
    ps_r__LOD = 1.0f;
    ps_r__ssaDISCARD = 0.5f;
    ps_r2_no_details_radius = 0.0f;
    ps_ssfx_terrain_grass_slope = 1.0f;
    ps_ssfx_terrain_grass_align = FALSE;
    Device.dwWidth = 1920;
    Device.dwHeight = 1080;
    Device.fFOV = 90.0f;
}

void TestLevelDetailsUnifiedCacheAndStreaming()
{
    using namespace gameaux12;
    SetupFlatTerrainSurface();

    // 1. Отсутствие дублирования кэша: один слот (x = 1..2m) в color и shadow.
    {
        const std::array<uint32_t, 1> occupied{10u};
        const auto bytes = BuildSyntheticDetails(24, 10, occupied, 0x3);
        LevelDetails details;
        std::string reason;
        Check(details.LoadFromBytes(bytes, reason), "LoadFromBytes unified cache fixture");

        const float eye[3]{1.0f, 1.5f, 1.0f};
        const std::array<DetailShadowRegion, 1> regions{{{-10.f, -10.f, 10.f, 10.f}}};
        const DetailShadowBudget budget{4u * 1024u * 1024u, 2u * 1024u * 1024u, 16u * 1024u * 1024u, 64};

        std::vector<std::vector<DetailInstance>> instances;
        DetailStats stats{};
        details.Collect(eye, instances, stats);
        const auto afterColor = details.CacheDiagnostics();
        Check(afterColor.colorResidentSlots == 1 && afterColor.shadowResidentSlots == 0 &&
            afterColor.uniqueResidentSlots == 1 && afterColor.decompressCount == 1,
            "Collect must decode slot once");

        DetailShadowSnapshot snapshot;
        details.CollectShadow(regions, budget, eye, snapshot);
        const auto afterBoth = details.CacheDiagnostics();
        Check(snapshot.complete && !snapshot.placements.empty(), "CollectShadow must succeed");
        Check(afterBoth.decompressCount == 1 && afterBoth.colorResidentSlots == 1 &&
            afterBoth.shadowResidentSlots == 1 && afterBoth.sharedResidentSlots == 1 &&
            afterBoth.uniqueResidentSlots == 1,
            "shadow and color must share a single physical CachedSlot copy");

        // Уходим color-окном далеко -> color вытесняет слот, но shadow сохраняет единственную копию.
        const float farEye[3]{500.0f, 1.5f, 500.0f};
        details.Collect(farEye, instances, stats);
        const auto afterColorEvict = details.CacheDiagnostics();
        Check(afterColorEvict.colorResidentSlots == 0 && afterColorEvict.shadowResidentSlots == 1 &&
            afterColorEvict.uniqueResidentSlots == 1,
            "color eviction must preserve shared slot for shadow");

        // Перемещаем и shadow за пределы области -> слот полностью выгружается.
        const std::array<DetailShadowRegion, 1> farRegions{{{490.f, 490.f, 510.f, 510.f}}};
        details.CollectShadow(farRegions, budget, farEye, snapshot);
        const auto afterAllEvict = details.CacheDiagnostics();
        Check(afterAllEvict.uniqueResidentSlots == 0 && afterAllEvict.shadowCachedBytes == 0,
            "both memberships gone must release CachedSlot");
    }

    // 1b. Обратный порядок: сначала CollectShadow, потом Collect.
    {
        const std::array<uint32_t, 1> occupied{10u};
        const auto bytes = BuildSyntheticDetails(24, 10, occupied, 0x3);
        LevelDetails details;
        std::string reason;
        Check(details.LoadFromBytes(bytes, reason), "LoadFromBytes reverse cache order");

        const float eye[3]{1.0f, 1.5f, 1.0f};
        const std::array<DetailShadowRegion, 1> regions{{{-10.f, -10.f, 10.f, 10.f}}};
        const DetailShadowBudget budget{4u * 1024u * 1024u, 2u * 1024u * 1024u, 16u * 1024u * 1024u, 64};

        DetailShadowSnapshot snapshot;
        details.CollectShadow(regions, budget, eye, snapshot);
        const auto afterShadow = details.CacheDiagnostics();
        Check(afterShadow.decompressCount == 1 && afterShadow.shadowResidentSlots == 1,
            "CollectShadow must decode slot once");

        std::vector<std::vector<DetailInstance>> instances;
        DetailStats stats{};
        details.Collect(eye, instances, stats);
        const auto afterBoth = details.CacheDiagnostics();
        Check(afterBoth.decompressCount == 1 && afterBoth.sharedResidentSlots == 1 &&
            afterBoth.uniqueResidentSlots == 1,
            "Collect must reuse shadow-decoded slot with zero extra decompression");
    }

    // 2 и 3. Приоритет декодирования от eye + прогрессивная готовность в LevelDetails::CollectShadow.
    {
        // Слот 1 на x = -18..-16м (далеко, но id меньше), слот 10 на x = 0..2м (прямо у eye).
        const std::array<uint32_t, 2> occupied{1u, 10u};
        const auto bytes = BuildSyntheticDetails(24, 10, occupied, 0x3);
        LevelDetails details;
        std::string reason;
        Check(details.LoadFromBytes(bytes, reason), "LoadFromBytes priority & progressive fixture");

        const float eye[3]{1.0f, 1.5f, 1.0f};
        const std::array<DetailShadowRegion, 1> regions{{{-25.f, -5.f, 10.f, 5.f}}};

        // decodeSlots = 0: нет готовых слотов.
        {
            const DetailShadowBudget zeroBudget{4u * 1024u * 1024u, 2u * 1024u * 1024u, 16u * 1024u * 1024u, 0};
            DetailShadowSnapshot snap;
            details.CollectShadow(regions, zeroBudget, eye, snap);
            Check(!snap.complete && snap.cascadeCompleteMask == 0 && snap.cascadeReadyMask == 0 &&
                snap.pendingSlots == 2 && snap.placements.empty() &&
                snap.cascadeEvidence[0].readySlots == 0 && !snap.cascadeEvidence[0].renderable,
                "LevelDetails: zero ready slots must yield empty placements and renderable=false");
        }

        // decodeSlots = 1: сначала декодируется ближний слот 10 (а не слот 1!), и он сразу выдаётся в placements!
        {
            const DetailShadowBudget oneSlotBudget{4u * 1024u * 1024u, 2u * 1024u * 1024u, 16u * 1024u * 1024u, 1};
            DetailShadowSnapshot snap;
            details.CollectShadow(regions, oneSlotBudget, eye, snap);
            Check(!snap.complete && snap.cascadeCompleteMask == 0 && snap.spatialCompleteMask == 0 &&
                snap.cascadeReadyMask == 1 && snap.pendingSlots == 1 && !snap.placements.empty() &&
                snap.cascadeEvidence[0].readySlots == 1 && snap.cascadeEvidence[0].pendingSlots == 1 &&
                snap.cascadeEvidence[0].renderable &&
                snap.cascadeEvidence[0].reason == DetailShadowCoverageReason::Pending,
                "LevelDetails: partial readiness must emit near slot placements while keeping completeMask=0");
            for (const auto& p : snap.placements)
                Check(p.slot == 10u, "LevelDetails: closest slot 10 must be decoded before distant slot 1");
        }

        // Следующий кадр с decodeSlots = 1: додекодируется слот 1 -> complete == true.
        {
            const DetailShadowBudget oneSlotBudget{4u * 1024u * 1024u, 2u * 1024u * 1024u, 16u * 1024u * 1024u, 1};
            DetailShadowSnapshot snap;
            details.CollectShadow(regions, oneSlotBudget, eye, snap);
            Check(snap.complete && snap.cascadeCompleteMask == 1 && snap.spatialCompleteMask == 1 &&
                snap.cascadeReadyMask == 1 && snap.pendingSlots == 0,
                "LevelDetails: second frame must complete remaining slot");
        }

        // Отказ по transient budget (< transientBound) -> deniedSlots > 0, placements пустой.
        {
            const DetailShadowBudget deniedBudget{4u * 1024u * 1024u, 2u * 1024u * 1024u, 16u * 1024u * 1024u, 16, 16, 0};
            DetailShadowSnapshot snap;
            details.CollectShadow(regions, deniedBudget, eye, snap);
            Check(!snap.complete && snap.deniedSlots == 2 && snap.cascadeCompleteMask == 0 &&
                snap.cascadeReadyMask == 0 && snap.placements.empty() &&
                snap.cascadeEvidence[0].reason == DetailShadowCoverageReason::Denied,
                "LevelDetails: denied transient budget must report Denied with zero placements");
        }
    }

    // 4. Политика отбора кустов в LevelDetails::CollectShadow + ограничение каскадов + мутация на пропуск куста.
    {
        const std::array<uint32_t, 1> occupied{10u};
        const auto bytes = BuildSyntheticDetails(24, 10, occupied, 0x3);
        LevelDetails details;
        std::string reason;
        Check(details.LoadFromBytes(bytes, reason), "LoadFromBytes caster policy fixture");

        const float eye[3]{1.0f, 1.5f, 1.0f};
        const std::array<DetailShadowRegion, 3> regions{{
            {-5.f, -5.f, 5.f, 5.f},
            {-12.f, -12.f, 12.f, 12.f},
            {-30.f, -30.f, 30.f, 30.f}
        }};
        const DetailShadowBudget budget{4u * 1024u * 1024u, 2u * 1024u * 1024u, 16u * 1024u * 1024u, 64};

        // По умолчанию (minHeight = 0.0f, maxCascades = 4): присутствуют и трава (model 0), и куст (model 1).
        details.SetShadowCasterPolicy(DetailShadowCasterPolicy{0.0f, 4u});
        DetailShadowSnapshot allSnap;
        details.CollectShadow(regions, budget, eye, allSnap);
        size_t allGrass = 0, allBushes = 0;
        for (const auto& p : allSnap.placements)
        {
            if (p.model == 0) ++allGrass;
            if (p.model == 1) ++allBushes;
        }
        Check(allGrass > 0 && allBushes > 0 && allSnap.cascadeCompleteMask == 0b111 && allSnap.complete,
            "default policy must include both grass and bushes across all 3 cascades");

        // Профиль кустов (minHeight = 0.35f, maxCascades = 2): трава 0.15м отфильтрована, куст 0.80м проходит!
        details.SetShadowCasterPolicy(BushDetailShadowCasterPolicy());
        DetailShadowSnapshot bushSnap;
        details.CollectShadow(regions, budget, eye, bushSnap);
        size_t filteredGrass = 0, passedBushes = 0;
        for (const auto& p : bushSnap.placements)
        {
            if (p.model == 0) ++filteredGrass;
            if (p.model == 1) ++passedBushes;
        }
        Check(filteredGrass == 0 && passedBushes == allBushes &&
            bushSnap.cascadeReadyMask == 0b011 && bushSnap.cascadeCompleteMask == 0b011 && bushSnap.complete,
            "bush policy must filter 0.15m grass, retain 0.80m bushes and cap at 2 cascades");

        // Мутация на пропуск куста: minHeight = 0.90f отфильтровывает 0.80м куст -> oracle ловит пропажу кустов.
        details.SetShadowCasterPolicy(DetailShadowCasterPolicy{0.90f, 2u});
        DetailShadowSnapshot mutatedSnap;
        details.CollectShadow(regions, budget, eye, mutatedSnap);
        Check(mutatedSnap.placements.empty(),
            "mutation check: raising minHeight above 0.80m must drop all bush casters");
    }

    std::puts("PASS: LevelDetails unified cache, distance decode, partial readiness and bush policy");
}
#endif
} // namespace

int main()
{
    TestPriorityDecodingAndPartialReadiness();
    TestDetailShadowCasterPolicy();
#ifdef TEST_LEVEL_DETAILS_RUNTIME
    TestLevelDetailsUnifiedCacheAndStreaming();
#endif
    std::puts("PASS: test-f43-r3-detail-shadows all checks passed");
    return 0;
}
