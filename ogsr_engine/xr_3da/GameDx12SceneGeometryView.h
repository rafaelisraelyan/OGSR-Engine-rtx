#pragma once

#include "GameDx12AuxGeometry.h"
#include "GameDx12ShadowCullMask.h"

namespace gameaux12
{
struct SceneFrameIdentity
{
    uint64_t session;
    uint64_t epoch;
    uint64_t generation;
    uint64_t frame;

    bool MatchesLevel(uint64_t ownerSession, uint64_t ownerEpoch, uint64_t ownerGeneration) const noexcept
    {
        return session == ownerSession && epoch == ownerEpoch && generation == ownerGeneration;
    }
};

struct SceneGeometryView
{
    SceneFrameIdentity identity;
    uint32_t traceId;
    bool valid;
    std::span<const ObjectDraw> objects;
    std::span<const uint32_t> parts;
    std::span<const DirectX::XMFLOAT4X4> poses;
    std::span<const DetailDraw> details;
};

// Данные принадлежат опубликованному снимку GameVisuals. Номер
// кадра задаёт владелец записи. traceId доступен и для диагностики отказа.
inline SceneGeometryView BorrowSceneGeometry(const Frame& source, SceneFrameIdentity identity) noexcept
{
    if (!identity.MatchesLevel(source.session, source.epoch, source.registryGeneration))
        return {identity, source.traceId, false, {}, {}, {}, {}};
    return {identity, source.traceId, true, source.objects, source.objectMeshes, source.poses, source.details};
}

struct CameraVisibility
{
    const game_shadow12::ShadowCullPlane* planes;
    bool cull;

    bool Includes(const float center[3], float radius) const noexcept
    {
        return !cull || game_shadow12::ShadowSphereInside(planes, center, radius);
    }
};
}
