#pragma once

#include "GameDx12DetailShadowStreaming.h"
#include <DirectXMath.h>
#include <array>
#include <cstdint>
#include <vector>

namespace gameaux12
{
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
}
