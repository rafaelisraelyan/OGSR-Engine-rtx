#pragma once

#include "GameDx12IndexWindow.h"

#include <array>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace gameorder12
{
enum class Domain : uint8_t { World, Hud };
enum class Phase : uint8_t { Opaque, ForwardStatic, ForwardDynamic, ForwardStrict };

struct Frame
{
    uint64_t session = 0, epoch = 0, frame = 0, scene = 0;
    Domain domain = Domain::World;
    // Привязка к камере, с которой R4 выполнил HOM/SSA.
    std::array<float, 16> viewProjection{};
};

struct Draw
{
    Phase phase{};
    uint8_t priorityGroup = 0, passIndex = 0;
    float squaredDistance = 0;
    // Позиция в фактическом порядке обхода соответствующей фазы.
    uint64_t ordinal = 0;
    uint32_t pass = 0;
    // Токены только до конца Frame. Placement берётся из самого draw.
    uint32_t instance = 0, part = 0;
    uint32_t objectId = UINT32_MAX, levelVisualId = UINT32_MAX;
    std::array<float, 16> placement{};
};

inline bool Valid(const Draw& draw) noexcept
{
    if (!draw.pass || !draw.part || !draw.ordinal || draw.priorityGroup > 1 || draw.phase > Phase::ForwardStrict ||
        (draw.phase == Phase::ForwardStrict && (!std::isfinite(draw.squaredDistance) || draw.squaredDistance < 0)))
        return false;
    for (float value : draw.placement)
        if (!std::isfinite(value))
            return false;
    return true;
}

inline bool Precedes(const Draw& a, const Draw& b) noexcept
{
    if (a.phase != b.phase)
        return a.phase < b.phase;
    return a.ordinal < b.ordinal;
}

enum class Surface : uint8_t { Water, Glass, StockForward };

struct SurfaceKey
{
    uint32_t objectId = UINT32_MAX;
    uint64_t objectGeneration = 0;
    // original child ordinal для объекта, level visual ID для статики.
    uint32_t part = UINT32_MAX;

    bool operator==(const SurfaceKey&) const = default;
};

struct SelectedWindow
{
    uint32_t ordinal;
    gameaux12::IndexWindow geometry;
};

struct SelectedDynamicSurface
{
    uint64_t objectGeneration;
    uint32_t childOrdinal;
    SelectedWindow window;
};

struct SelectedSurface
{
    Draw draw;
    Surface surface;
    std::string image;
    std::optional<SelectedDynamicSurface> dynamic{};
};

inline SurfaceKey Key(const SelectedSurface& surface) noexcept
{
    if (surface.dynamic)
        return {surface.draw.objectId, surface.dynamic->objectGeneration, surface.dynamic->childOrdinal};
    return {UINT32_MAX, 0, surface.draw.levelVisualId};
}

struct NativeDynamicSurface
{
    SurfaceKey key;
    std::span<const gameaux12::IndexWindow> windows;
    uint32_t indexCapacity;
    uint32_t vertexCapacity;

    bool Matches(SelectedWindow selected) const noexcept
    {
        const auto& range = selected.geometry;
        if (!gameaux12::IndexWindowFits(range, indexCapacity, vertexCapacity))
            return false;
        if (windows.empty())
            return selected.ordinal == 0 && range == gameaux12::IndexWindow{0, indexCapacity, vertexCapacity};
        return selected.ordinal < windows.size() && windows[selected.ordinal] == range;
    }
};

struct NativeSurface
{
    uint32_t visualId;
    Surface surface;
    std::string_view image;
    size_t index;
    std::array<float, 16> placement{};
    std::optional<NativeDynamicSurface> dynamic{};
};

struct ParticleRange
{
    Draw draw;
    size_t first, count;
};

struct Step
{
    Draw draw;
    size_t first, count;
    bool particles;
    std::optional<gameaux12::IndexWindow> indexWindow{};
};

enum class StaticMembership : uint8_t { Exact, SelectedVisibility };

struct RejectedSurface
{
    size_t selected = SIZE_MAX;
    size_t native = SIZE_MAX;
    SurfaceKey key{};
};

// Проверяем полный порядок до записи команд и первой копии воды. Для
// SelectedVisibility R4 HOM/portal/SSA определяет membership статики:
// Native frustum образует набор кандидатов, а рисуются выбранные R4 листья.
inline bool Build(std::span<const SelectedSurface> selected, std::span<const NativeSurface> native,
    std::span<const ParticleRange> particles, std::vector<Step>& out, const char** rejection = nullptr,
    StaticMembership membership = StaticMembership::Exact, RejectedSurface* failed = nullptr,
    std::optional<size_t> expectedParticleBatches = {})
{
    const auto reject = [rejection, failed](const char* reason, RejectedSurface detail = {})
    {
        if (rejection)
            *rejection = reason;
        if (failed)
            *failed = detail;
        return false;
    };
    if (rejection)
        *rejection = nullptr;
    if (failed)
        *failed = {};
    out.clear();
    if (membership == StaticMembership::Exact && selected.size() != native.size())
        return reject("surface_count");
    struct KeyHash
    {
        size_t operator()(const SurfaceKey& key) const noexcept
        {
            const auto part = (uint64_t(key.objectId) << 32) | key.part;
            return std::hash<uint64_t>{}(part) ^ std::hash<uint64_t>{}(key.objectGeneration);
        }
    };
    std::unordered_map<SurfaceKey, const NativeSurface*, KeyHash> indices;
    indices.reserve(native.size());
    for (const auto& surface : native)
    {
        const auto key = surface.dynamic ? surface.dynamic->key : SurfaceKey{UINT32_MAX, 0, surface.visualId};
        if (key.part == UINT32_MAX ||
            (surface.dynamic && (!key.objectGeneration || key.objectId == UINT32_MAX || surface.visualId != UINT32_MAX)) ||
            !indices.try_emplace(key, &surface).second)
            return reject("native_surface_identity", {SIZE_MAX, surface.index, key});
    }
    std::vector<Step> result;
    result.reserve(selected.size() + particles.size());
    for (const auto& entry : selected)
    {
        const auto& draw = entry.draw;
        const bool dynamic = entry.dynamic.has_value();
        const auto key = Key(entry);
        RejectedSurface failure{static_cast<size_t>(&entry - selected.data()), SIZE_MAX, key};
        if (!Valid(draw) || draw.passIndex || draw.phase == Phase::Opaque ||
            dynamic != (draw.instance != 0) ||
            (draw.phase != Phase::ForwardStrict &&
                draw.phase != (dynamic ? Phase::ForwardDynamic : Phase::ForwardStatic)))
            return reject("selected_surface_order", failure);
        if (dynamic && (!key.objectGeneration || key.objectId == UINT32_MAX || key.part == UINT32_MAX ||
            draw.levelVisualId != UINT32_MAX))
            return reject("selected_dynamic_identity", failure);
        auto found = indices.find(key);
        if (found == indices.end())
            return reject("selected_to_native_identity", failure);
        failure.native = found->second->index;
        if (found->second->image.empty() || found->second->surface != entry.surface ||
            found->second->image != entry.image)
            return reject("surface_kind_or_image", failure);
        if (std::memcmp(draw.placement.data(), found->second->placement.data(), sizeof(draw.placement)) != 0)
            return reject("surface_placement", failure);
        std::optional<gameaux12::IndexWindow> window;
        if (dynamic)
        {
            if (!found->second->dynamic || !found->second->dynamic->Matches(entry.dynamic->window))
                return reject("dynamic_index_window", failure);
            window = entry.dynamic->window.geometry;
        }
        result.push_back({draw, found->second->index, 1, false, window});
        indices.erase(found);
    }
    for (const auto& remaining : indices)
        if (membership == StaticMembership::Exact || remaining.second->dynamic)
            return reject("native_to_selected_identity", {SIZE_MAX, remaining.second->index, remaining.first});
    size_t nextBatch = 0;
    for (const auto& entry : particles)
    {
        if (!Valid(entry.draw) || entry.draw.phase == Phase::Opaque || !entry.count ||
            entry.first != nextBatch || entry.count > SIZE_MAX - nextBatch)
            return reject("particle_batch_range");
        nextBatch += entry.count;
        result.push_back({entry.draw, entry.first, entry.count, true, {}});
    }
    if (expectedParticleBatches && nextBatch != *expectedParticleBatches)
        return reject("particle_batch_coverage");
    std::sort(result.begin(), result.end(), [](const Step& a, const Step& b) { return Precedes(a.draw, b.draw); });
    for (size_t i = 1; i < result.size(); ++i)
    {
        const auto& a = result[i - 1].draw;
        const auto& b = result[i].draw;
        if (!Precedes(a, b) || (a.phase == Phase::ForwardStrict && b.phase == Phase::ForwardStrict &&
            a.squaredDistance < b.squaredDistance))
            return reject("mixed_draw_order");
    }
    out = std::move(result);
    return true;
}
}
