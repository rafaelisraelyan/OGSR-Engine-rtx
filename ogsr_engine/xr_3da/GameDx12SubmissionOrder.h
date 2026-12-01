#pragma once

#include <array>
#include <algorithm>
#include <cmath>
#include <cstdint>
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

enum class Surface : uint8_t { Water, Glass };
struct SelectedSurface
{
    Draw draw;
    Surface surface;
    std::string image;
};

struct NativeSurface
{
    uint32_t visualId;
    Surface surface;
    std::string_view image;
    size_t index;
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
};

// Предварительная проверка целого набора. Native fallback доступен до
// записи любых смешанных команд, в том числе до первой копии воды.
inline bool Build(std::span<const SelectedSurface> selected, std::span<const NativeSurface> native,
    std::span<const ParticleRange> particles, std::vector<Step>& out)
{
    out.clear();
    if (selected.size() != native.size())
        return false;
    std::unordered_map<uint32_t, const NativeSurface*> indices;
    for (const auto& surface : native)
        if (surface.visualId == UINT32_MAX || surface.image.empty() ||
            !indices.try_emplace(surface.visualId, &surface).second)
            return false;
    std::vector<Step> result;
    result.reserve(selected.size() + particles.size());
    for (const auto& entry : selected)
    {
        const auto& draw = entry.draw;
        if (!Valid(draw) || draw.instance || draw.passIndex || draw.phase == Phase::Opaque ||
            draw.phase == Phase::ForwardDynamic)
            return false;
        auto found = indices.find(draw.levelVisualId);
        if (found == indices.end() || found->second->surface != entry.surface || found->second->image != entry.image)
            return false;
        result.push_back({draw, found->second->index, 1, false});
        indices.erase(found);
    }
    size_t nextBatch = 0;
    for (const auto& entry : particles)
    {
        if (!Valid(entry.draw) || entry.draw.phase == Phase::Opaque || !entry.count ||
            entry.first != nextBatch || entry.count > SIZE_MAX - nextBatch)
            return false;
        nextBatch += entry.count;
        result.push_back({entry.draw, entry.first, entry.count, true});
    }
    std::sort(result.begin(), result.end(), [](const Step& a, const Step& b) { return Precedes(a.draw, b.draw); });
    for (size_t i = 1; i < result.size(); ++i)
    {
        const auto& a = result[i - 1].draw;
        const auto& b = result[i].draw;
        if (!Precedes(a, b) || (a.phase == Phase::ForwardStrict && b.phase == Phase::ForwardStrict &&
            a.squaredDistance < b.squaredDistance))
            return false;
    }
    out = std::move(result);
    return true;
}
}
