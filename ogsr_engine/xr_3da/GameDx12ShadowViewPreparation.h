#pragma once

#include "GameDx12ObjectDrawPackets.h"
#include "GameDx12ShadowCullMask.h"

#include <optional>
#include <stdexcept>

namespace game_shadow12
{
struct ShadowObjectSeeds
{
    std::span<const std::pair<size_t, size_t>> ranges;
    std::span<const gameaux12::ObjectDrawPacket> packets;
};

// Диапазоны заимствуются из seed-пакетов того же снимка. Подготовка GR
// проверила число объектов, а выход проекции очищен перед запуском worker.
template <class Mesh>
void PrepareDynamicShadowView(bool enabled, const ShadowCullPlane* frustum,
    std::span<const gameaux12::ObjectDraw> objects, const gameaux12::ObjectGeometryView<Mesh>& geometry,
    const std::optional<ShadowObjectSeeds>& seeds, size_t maxPackets, std::vector<gameaux12::ObjectDrawPacket>& packets)
{
    if (!enabled)
        return;

    for (uint32_t index = 0; index < objects.size(); ++index)
    {
        const auto& object = objects[index];
        if (!ShadowSphereInside(frustum, object.center, object.radius))
            continue;
        if (seeds)
        {
            const auto [first, last] = seeds->ranges[index];
            if (last - first > maxPackets - packets.size())
                throw std::runtime_error("GR native shadow packet cap exceeded");
            const auto parts = seeds->packets.subspan(first, last - first);
            packets.insert(packets.end(), parts.begin(), parts.end());
            continue;
        }
        for (const uint32_t handle : geometry.Parts(object).value_or(std::span<const uint32_t>{}))
        {
            const auto* mesh = geometry.Resolve(handle, object);
            if (mesh && gameaux12::CastsSunShadow(mesh->surface))
            {
                if (packets.size() == maxPackets)
                    throw std::runtime_error("GR native shadow packet cap exceeded");
                packets.push_back({index, handle});
            }
        }
    }
}
}
