#pragma once

#include <DirectXMath.h>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <span>

namespace gameaux12
{
/// Локальный AABB вершин меша, привязанных к конкретной кости скелета.
struct BoneLocalBounds
{
    float min[3]{};
    float max[3]{};
    bool valid = false;
};

/// Расширяет локальный AABB кости новой точкой вершины с weight > 0.
inline void ExpandBoneLocalBounds(BoneLocalBounds& bounds, const float position[3]) noexcept
{
    if (!std::isfinite(position[0]) || !std::isfinite(position[1]) || !std::isfinite(position[2]))
        return;
    if (!bounds.valid)
    {
        bounds.min[0] = bounds.max[0] = position[0];
        bounds.min[1] = bounds.max[1] = position[1];
        bounds.min[2] = bounds.max[2] = position[2];
        bounds.valid = true;
        return;
    }
    bounds.min[0] = (std::min)(bounds.min[0], position[0]);
    bounds.min[1] = (std::min)(bounds.min[1], position[1]);
    bounds.min[2] = (std::min)(bounds.min[2], position[2]);
    bounds.max[0] = (std::max)(bounds.max[0], position[0]);
    bounds.max[1] = (std::max)(bounds.max[1], position[1]);
    bounds.max[2] = (std::max)(bounds.max[2], position[2]);
}

/// Вычисляет мировую ограничивающую сферу по локальным AABB костей и текущим матрицам позы.
/// Возвращает true при наличии хотя бы одной валидной кости с конечными координатами.
/// При возврате false вызывающая сторона должна использовать fallback (object->Center/Radius).
inline bool ComputeAnimatedWorldBounds(
    std::span<const uint32_t> partHandles,
    std::span<const std::span<const BoneLocalBounds>> meshBoneBounds,
    std::span<const DirectX::XMFLOAT4X4> poses,
    float padding,
    float outCenter[3],
    float& outRadius) noexcept
{
    if (partHandles.empty() || meshBoneBounds.empty() || poses.empty())
        return false;

    const float safePadding = (std::isfinite(padding) && padding > 0.0f) ? padding : 0.0f;

    float worldMin[3]{FLT_MAX, FLT_MAX, FLT_MAX};
    float worldMax[3]{-FLT_MAX, -FLT_MAX, -FLT_MAX};
    bool anyValid = false;

    for (const uint32_t handle : partHandles)
    {
        if (handle >= meshBoneBounds.size())
            continue;
        const auto boneList = meshBoneBounds[handle];
        const size_t boneLimit = (std::min)(boneList.size(), poses.size());
        for (size_t bone = 0; bone < boneLimit; ++bone)
        {
            const BoneLocalBounds& b = boneList[bone];
            if (!b.valid)
                continue;
            if (!std::isfinite(b.min[0]) || !std::isfinite(b.min[1]) || !std::isfinite(b.min[2]) ||
                !std::isfinite(b.max[0]) || !std::isfinite(b.max[1]) || !std::isfinite(b.max[2]))
                return false;

            const DirectX::XMFLOAT4X4& m = poses[bone];
            // Матрицы позы DX12 хранятся в row-vector соглашении: v_world = v_local * M.
            // Трансформация 8 углов AABB каждой кости гарантирует охват любых выпуклых
            // комбинаций весов skinning (sum(w_i) == 1, w_i > 0).
            for (int corner = 0; corner < 8; ++corner)
            {
                const float lx = (corner & 1) ? b.max[0] : b.min[0];
                const float ly = (corner & 2) ? b.max[1] : b.min[1];
                const float lz = (corner & 4) ? b.max[2] : b.min[2];

                const float wx = lx * m._11 + ly * m._21 + lz * m._31 + m._41;
                const float wy = lx * m._12 + ly * m._22 + lz * m._32 + m._42;
                const float wz = lx * m._13 + ly * m._23 + lz * m._33 + m._43;
                if (!std::isfinite(wx) || !std::isfinite(wy) || !std::isfinite(wz))
                    return false;

                worldMin[0] = (std::min)(worldMin[0], wx);
                worldMin[1] = (std::min)(worldMin[1], wy);
                worldMin[2] = (std::min)(worldMin[2], wz);
                worldMax[0] = (std::max)(worldMax[0], wx);
                worldMax[1] = (std::max)(worldMax[1], wy);
                worldMax[2] = (std::max)(worldMax[2], wz);
                anyValid = true;
            }
        }
    }

    if (!anyValid)
        return false;

    const float cx = 0.5f * (worldMin[0] + worldMax[0]);
    const float cy = 0.5f * (worldMin[1] + worldMax[1]);
    const float cz = 0.5f * (worldMin[2] + worldMax[2]);
    const float hx = 0.5f * (worldMax[0] - worldMin[0]);
    const float hy = 0.5f * (worldMax[1] - worldMin[1]);
    const float hz = 0.5f * (worldMax[2] - worldMin[2]);
    const float radius = std::sqrt(hx * hx + hy * hy + hz * hz) + safePadding;
    if (!std::isfinite(cx) || !std::isfinite(cy) || !std::isfinite(cz) || !std::isfinite(radius))
        return false;

    outCenter[0] = cx;
    outCenter[1] = cy;
    outCenter[2] = cz;
    outRadius = radius;
    return true;
}
}
