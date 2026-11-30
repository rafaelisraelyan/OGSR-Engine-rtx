#pragma once

#include "GameDx12AuxGeometry.h"

namespace gameaux12
{
// Заимствует опубликованные части кадра и таблицу мешей на время записи кадра.
template <class Mesh>
class ObjectGeometryView
{
public:
    ObjectGeometryView(std::span<const uint32_t> parts, std::span<const Mesh> meshes, size_t poseCount) noexcept
        : m_parts(parts), m_meshes(meshes), m_poseCount(poseCount) {}

    std::optional<std::span<const uint32_t>> Parts(const ObjectDraw& object) const noexcept
    {
        return ObjectPartsRange(object, m_poseCount, m_parts);
    }

    // Handle берётся из проверенного диапазона Parts конкретного объекта.
    const Mesh* Resolve(uint32_t handle, const ObjectDraw& object) const noexcept
    {
        if (handle >= m_meshes.size())
            return nullptr;
        const auto& mesh = m_meshes[handle];
        return mesh.skinned == object.skinned && mesh.requiredBones <= object.boneCount ? &mesh : nullptr;
    }

private:
    std::span<const uint32_t> m_parts;
    std::span<const Mesh> m_meshes;
    size_t m_poseCount;
};
}
