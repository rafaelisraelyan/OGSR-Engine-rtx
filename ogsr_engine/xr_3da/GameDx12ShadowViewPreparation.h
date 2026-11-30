#pragma once

#include "GameDx12ObjectDrawPackets.h"
#include "GameDx12ShadowCullMask.h"

#include <array>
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
// проверила число объектов, а выход проекции очищен перед запуском задачи.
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

// Выбор маски относится к MXCSR исполняющего потока. Порядок layout и
// обход слева направо совпадают с порядком записи подготовленной проекции.
template <class Tree, class Draw, size_t Layouts, class BoxTest>
void PrepareStaticShadowView(const ShadowCullPlane* frustum, std::span<const Tree, Layouts> casters,
    std::span<const Draw> draws, bool maskAllowed, const BoxTest& boxInside,
    std::array<std::vector<uint32_t>, Layouts>& output)
{
    for (size_t layout = 0; layout < casters.size(); ++layout)
    {
        const auto& tree = casters[layout];
        if (tree.nodes.empty())
            continue;
        auto& indices = output[layout];
        const auto visit = [&](const auto& self, uint32_t index, uint32_t depth, uint32_t mask) -> void
        {
            if (index >= tree.nodes.size() || depth > 32)
                throw std::runtime_error("invalid shadow BVH child");
            const auto& node = tree.nodes[index];
            if (!boxInside(frustum, node.minimum, node.maximum))
                return;
            if (maskAllowed && tree.boundsVerified && mask)
                mask = ReduceShadowPlaneMask(frustum, node.minimum, node.maximum, mask, true);
            if (node.count == 0)
            {
                self(self, node.left, depth + 1, mask);
                self(self, node.right, depth + 1, mask);
                return;
            }
            if (node.first > tree.draws.size() || node.count > tree.draws.size() - node.first)
                throw std::runtime_error("invalid shadow BVH leaf");
            for (size_t offset = 0; offset < node.count; ++offset)
            {
                const uint32_t drawIndex = tree.draws[node.first + offset];
                if (drawIndex >= draws.size())
                    throw std::runtime_error("invalid static shadow handle");
                const auto& draw = draws[drawIndex];
                // При пересечении хотя бы одной плоскости остаётся исходный float-тест.
                if (!mask || ShadowSphereInside(frustum, draw.center, draw.radius))
                    indices.push_back(drawIndex);
            }
        };
        visit(visit, 0, 0, 0x3f);
    }
}
}
