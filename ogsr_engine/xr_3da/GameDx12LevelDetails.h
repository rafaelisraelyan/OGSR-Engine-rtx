#pragma once

#ifdef OGSR_ENABLE_EXPERIMENTAL_DX12_GAME_BRIDGE

#include "GameDx12AuxGeometry.h"
#include "GameDx12DetailGeometryPolicy.h"
#include "GameDx12DetailShadowStreaming.h"
#include "../xrCDB/xrXRC.h"

#include <DirectXMath.h>

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

namespace gameaux12
{
struct DetailStats
{
    uint32_t models = 0;
    uint32_t slots = 0;
    uint32_t occupiedSlots = 0;
    uint32_t invalidEntries = 0;
    uint32_t invalidModels = 0;
    // Недекодированные слоты активного окна в текущем кадре.
    uint32_t pendingSlots = 0;
    // Точки, выбранные по палитре в готовых слотах окна. Eligible — точки,
    // успешно установленные на CForm до отсечения по дистанции и LOD.
    uint32_t source = 0;
    uint32_t eligible = 0;
    uint32_t nearExcluded = 0;
    uint32_t distanceCulled = 0;
    uint32_t lodCulled = 0;
    uint32_t noSurface = 0;
    uint32_t slopeRejected = 0;
    uint32_t candidateBudget = 0;
    uint32_t cacheBudgetSlots = 0;
    uint64_t geometryBytes = 0;
    bool enabled = false;
};

// Консервативные world XZ границы всех нужных объёмов теневых карт.
struct DetailShadowRegion { float minX, minZ, maxX, maxZ; };
struct DetailShadowBudget
{
    size_t cacheBytes = 0, outputBytes = 0, workingBytes = 0;
    size_t decodeSlots = 0;
    // 0 означает проверяемый default: resident + полный transient bound.
    size_t transientBytes = 0, peakBytes = 0;
};
struct DetailShadowPlacement
{
    uint32_t slot = 0, ordinal = 0, model = 0;
    DirectX::XMFLOAT4X4 world{};
    float radius = 0.f; // Сфера вокруг translation, включая смещение центра модели.
};
struct DetailShadowSnapshot
{
    std::vector<DetailShadowPlacement> placements;
    uint64_t generation = 0;
    size_t pendingSlots = 0, deniedSlots = 0, retainedSlots = 0, cachedBytes = 0, outputBytes = 0;
    uint32_t cascadeCompleteMask = 0;
    // Честная маска полной пространственной готовности (0 pending/denied и в бюджете)
    // и маска готовности к отрисовке уже декодированных слотов каскада.
    uint32_t spatialCompleteMask = 0;
    uint32_t cascadeReadyMask = 0;
    std::array<DetailShadowCascadeEvidence, 4> cascadeEvidence{};
    bool complete = false;
};

struct DetailCacheDiagnostics
{
    size_t uniqueResidentSlots = 0;
    size_t colorResidentSlots = 0;
    size_t shadowResidentSlots = 0;
    size_t sharedResidentSlots = 0;
    size_t colorPlacements = 0;
    size_t shadowCachedBytes = 0;
    uint64_t decompressCount = 0;
};

// Один набор level.details на игровую сессию. Заполняется только на потоке
// игрового кадра. На отрисовку передаются модели и матрицы по значению.
class LevelDetails
{
public:
    bool Load(std::string& reason);
    bool LoadFromBytes(std::span<const uint8_t> bytes, std::string& reason);
    const std::vector<Mesh>& Models() const { return m_models; }
    void SetShadowCasterPolicy(std::optional<DetailShadowCasterPolicy> policy) noexcept
    {
        m_shadowCasterPolicyOverride = policy;
    }
    DetailShadowCasterPolicy EffectiveShadowCasterPolicy() const noexcept;
    DetailCacheDiagnostics CacheDiagnostics() const noexcept;
    void Collect(const float eye[3],
                 std::vector<std::vector<DetailInstance>>& instances,
                 DetailStats& stats);
    // Только поток игрового кадра. Snapshot владеет данными; incomplete нельзя
    // использовать как полное membership для теневого кэша.
    void CollectShadow(std::span<const DetailShadowRegion> regions,
                       const DetailShadowBudget& budget, const float eye[3], DetailShadowSnapshot& out);

private:
    struct ModelParameters
    {
        float minScale = 0.f;
        float maxScale = 0.f;
        float radius = 0.f;
        float shadowRadius = 0.f;
        float height = 0.f;
    };

    struct Slot
    {
        uint16_t yBase = 0;
        uint8_t yHeight = 0;
        uint8_t hemi = 0;
        bool occupied = false;
        std::array<uint8_t, 4> model{};
        std::array<uint16_t, 4> palette{};
    };

    struct Placement
    {
        float position[3];
        float up[3];
        float yaw;
        float scale;
        uint8_t model;
        float hemi;
        DirectX::XMFLOAT4X4 unitWorld{};
    };

    struct CachedSlot
    {
        std::vector<Placement> placements;
        uint32_t noSurface = 0;
        uint32_t slopeRejected = 0;
        float centerX = 0.f;
        float centerZ = 0.f;
    };

    struct PlacementSettings
    {
        float density = 0.f;
        float scale = 0.f;
        float slope = 0.f;
        bool align = false;

        bool operator==(const PlacementSettings&) const = default;
    };

    struct PendingSlot
    {
        uint32_t index;
        float distanceSquared;
    };

    struct SharedSlotRecord
    {
        std::weak_ptr<const CachedSlot> data;
        PlacementSettings settings{};
    };

    bool Parse(std::span<const uint8_t> bytes, std::string& reason);
    CachedSlot Decompress(uint32_t index, const PlacementSettings& settings) const;
    std::shared_ptr<const CachedSlot> AcquireSlot(uint32_t index, const PlacementSettings& settings);
    void PruneSharedSlots();
    float SlotDistanceSquared(uint32_t index, const float eye[3]) const noexcept;

    uint32_t m_width = 0;
    uint32_t m_height = 0;
    int32_t m_offsetX = 0;
    int32_t m_offsetZ = 0;
    DetailStats m_loadStats;
    PlacementSettings m_settings;
    std::vector<Mesh> m_models;
    std::vector<ModelParameters> m_modelParameters;
    std::vector<Slot> m_slots;
    // Единый пул неизменяемых данных слотов с независимым membership для color и shadow.
    std::unordered_map<uint32_t, SharedSlotRecord> m_sharedSlots;
    std::unordered_map<uint32_t, std::shared_ptr<const CachedSlot>> m_colorSlots;
    std::vector<PendingSlot> m_pending;
    std::vector<uint32_t> m_ready;
    std::vector<const CachedSlot*> m_readySlots;
    size_t m_cachedPlacements = 0;
    PlacementSettings m_shadowSettings;
    std::unordered_map<uint32_t, std::shared_ptr<const CachedSlot>> m_shadowSlots;
    size_t m_shadowCachedBytes = 0;
    uint64_t m_shadowGeneration = 0;
    std::optional<DetailShadowCasterPolicy> m_shadowCasterPolicyOverride;
    mutable xrXRC m_collider;
    mutable uint64_t m_decompressCount = 0;
};
} // namespace gameaux12

#endif
