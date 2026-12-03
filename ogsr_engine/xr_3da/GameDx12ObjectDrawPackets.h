#pragma once

#include "GameDx12ObjectGeometry.h"
#include "GameDx12Surface.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>
#include <vector>

namespace gameaux12
{
struct ObjectDrawPacket
{
    uint32_t objectIndex;
    uint32_t meshIndex;
    bool operator==(const ObjectDrawPacket&) const = default;
};

template <class Mesh>
void PrepareShadowObjectPackets(std::span<const ObjectDraw> objects, const ObjectGeometryView<Mesh>& geometry,
    std::vector<std::pair<size_t, size_t>>& ranges, std::vector<ObjectDrawPacket>& packets)
{
    ranges.resize(objects.size());
    packets.clear();
    // Число объектов уже проверено при подготовке работы GR. Проверка frustum остаётся у прохода.
    for (size_t index = 0; index < objects.size(); ++index)
    {
        const auto& object = objects[index];
        const size_t first = packets.size();
        if (const auto parts = geometry.Parts(object))
            for (const uint32_t handle : *parts)
                if (const auto* mesh = geometry.Resolve(handle, object);
                    mesh && DescribeSurfacePasses(mesh->surface).shadowDepth != ShadowDepthTechnique::None)
                    packets.push_back({static_cast<uint32_t>(index), handle});
        ranges[index] = {first, packets.size()};
    }
}

template <class Mesh, class Emit>
bool VisitObjectColorPackets(const ObjectGeometryView<Mesh>& geometry, const ObjectDraw& object,
    std::span<const uint32_t> validatedParts, const Emit& emit)
{
    bool submitted = false;
    for (const uint32_t handle : validatedParts)
    {
        const auto* mesh = geometry.Resolve(handle, object);
        if (!mesh)
            continue;
        const auto pass = DescribeSurfacePasses(mesh->surface);
        if (!pass.colorMaterialSupported)
            continue;
        emit(handle, *mesh, pass.colorRoute == ColorPacketRoute::Deferred);
        submitted = true;
    }
    return submitted;
}
}
