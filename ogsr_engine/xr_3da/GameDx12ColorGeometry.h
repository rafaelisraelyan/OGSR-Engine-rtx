#pragma once

#include "GameDx12ObjectDrawPackets.h"
#include "GameDx12SceneGeometryView.h"
#include "GameDx12Surface.h"

#include <cmath>
#include <cstdint>
#include <span>

namespace gameaux12
{
struct ColorGeometryVisibility
{
    const CameraVisibility& camera;
    std::span<const uint8_t> statics;
    std::span<const uint8_t> objects;
    bool usePrepared;
};

// При usePrepared маски относятся к тем же диапазонам кадра.
template <class Draw, class OnCulled, class OnVisible>
void RecordStaticColorGeometry(std::span<const Draw> draws, const ColorGeometryVisibility& visibility,
    const OnCulled& onCulled, const OnVisible& onVisible)
{
    // Сохраняем порядок classic, uv@24 и flora с мировой матрицей.
    for (uint32_t variant = 1; variant <= 3; ++variant)
    {
        for (const auto& draw : draws)
        {
            if (draw.layout != variant)
                continue;
            if (visibility.usePrepared ? !visibility.statics[&draw - draws.data()] :
                !visibility.camera.Includes(draw.center, draw.radius))
            {
                onCulled(draw, variant);
                continue;
            }
            onVisible(draw, DescribeSurfacePasses(draw.surface).colorRoute);
        }
    }
}

// Владелец кадра проверил лимит poses. Колбэки потребляют заимствованные данные синхронно.
template <class Mesh, class AuxStats, class EmitObject, class EmitDetail, class WriteDetailTransform>
void RecordObjectDetailColorGeometry(const SceneGeometryView& scene, const ColorGeometryVisibility& visibility,
    const ObjectGeometryView<Mesh>& geometry, std::span<const Mesh> meshes, AuxStats& auxStats,
    const EmitObject& emitObject, const EmitDetail& emitDetail, const WriteDetailTransform& writeDetailTransform)
{
    if (!scene.valid)
        return;

    uint32_t next = static_cast<uint32_t>(scene.poses.size());
    for (const auto& object : scene.objects)
    {
        const auto parts = geometry.Parts(object).value_or(std::span<const uint32_t>{});
        if (parts.empty())
            continue;
        if (visibility.usePrepared ? !visibility.objects[&object - scene.objects.data()] :
            !visibility.camera.Includes(object.center, object.radius))
        {
            ++(object.skinned ? auxStats.animatedCulled : auxStats.rigidCulled);
            continue;
        }
        ++(object.skinned ? auxStats.animatedVisible : auxStats.rigidVisible);
        const bool submitted = VisitObjectColorPackets(geometry, object, parts,
            [&](uint32_t, const Mesh& mesh, bool deferredDraw)
            {
                emitObject(mesh, object, deferredDraw);
            });
        if (submitted)
            ++(object.skinned ? auxStats.animatedSubmitted : auxStats.rigidSubmitted);
    }

    for (const auto& group : scene.details)
    {
        if (group.mesh >= meshes.size() || meshes[group.mesh].skinned || meshes[group.mesh].requiredBones != 1)
        {
            auxStats.detailMissingMaterial += static_cast<uint32_t>(group.transforms.size());
            continue;
        }
        const auto& mesh = meshes[group.mesh];
        const uint32_t first = next;
        for (const auto& detail : group.transforms)
        {
            const auto& transform = detail.world;
            const float scale = std::hypot(transform._11, transform._12, transform._13);
            const float center[] = {transform._41, transform._42, transform._43};
            if (!visibility.camera.Includes(center, mesh.radius * scale))
            {
                ++auxStats.detailCulled;
                continue;
            }
            ++auxStats.detailVisible;
            if (next == kMaxFrameTransforms)
            {
                ++auxStats.detailBudget;
                continue;
            }
            // Последний столбец матрицы не влияет на xyz affine-преобразования;
            // он используется только в отдельном detail-потоке t1.
            auto gpuInstance = transform;
            gpuInstance._14 = detail.terrainNormal.x;
            gpuInstance._24 = detail.terrainNormal.y;
            gpuInstance._34 = detail.terrainNormal.z;
            gpuInstance._44 = detail.hemi;
            writeDetailTransform(next, gpuInstance);
            ++next;
        }
        if (next > first)
        {
            const uint32_t count = next - first;
            emitDetail(mesh, group.mesh, first, count);
            auxStats.detailSubmitted += count;
            ++auxStats.detailDraws;
        }
    }
}
}
