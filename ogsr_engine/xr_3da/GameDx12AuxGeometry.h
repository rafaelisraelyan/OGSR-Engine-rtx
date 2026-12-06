#pragma once

#include <cstring>

#include "GameDx12AnimatedBounds.h"
#include "GameDx12HudMaterial.h"
#include "GameDx12Surface.h"

#include <DirectXMath.h>

#include "GameDx12IndexWindow.h"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace gameaux12
{
constexpr uint32_t kMaxBones = 128;
constexpr uint32_t kInvalidMesh = UINT32_MAX;
constexpr uint32_t kMaxFrameTransforms = 131072;

struct Vertex
{
    float position[3];
    float normal[3];
    float uv[2];
    uint32_t bones[4]{};
    float weights[4]{1.0f, 0.0f, 0.0f, 0.0f};
    // OGF tangent/bitangent в XYZ UNORM8. A=0 означает отсутствующий базис.
    uint32_t tangent = 0;
    uint32_t bitangent = 0;
};

struct Mesh
{
    std::vector<Vertex> vertices;
    std::vector<uint16_t> indices;
    std::vector<BoneLocalBounds> boneBounds;
    std::string texture;
    bool cutout = false;
    bool linearWrapShadowAlpha = false;
    bool skinned = false;
    std::string shader;
    SurfaceMode surface = SurfaceMode::Auto;
    // Окна с абсолютными смещениями в исходном индексном буфере, начиная с LOD0.
    std::vector<IndexWindow> indexWindows;
    uint32_t childOrdinal = UINT32_MAX;
    TransparentMaterial transparency = TransparentMaterial::None;
};

struct Part
{
    uint32_t mesh = kInvalidMesh;
    uint32_t requiredBones = 0;
};

struct ObjectDraw
{
    uint16_t id = 0;
    uint64_t generation = 0;
    uint32_t visual = 0;
    uint32_t firstMesh = 0;
    uint32_t meshCount = 0;
    uint32_t poseOffset = 0;
    uint32_t boneCount = 0;
    float center[3]{};
    float radius = 0.0f;
    float hemiCube[6]{};
    uint32_t hemiValidity = 0;
    float skyHemi = 0.0f;
    DirectX::XMFLOAT4X4 world;
    bool skinned = false;
    bool hud = false;
    uint32_t firstHudEmissivePart = 0;
    uint32_t hudEmissivePartCount = 0;
    uint32_t firstHudMaterialPart = 0;
    uint32_t hudMaterialPartCount = 0;
};

// Снимок placement на потоке владельца; исходная матрица остаётся affine.
struct DetailInstance
{
    DirectX::XMFLOAT4X4 world;
    DirectX::XMFLOAT3 terrainNormal;
    float hemi = 0.0f;
};

struct DetailDraw
{
    uint32_t mesh = kInvalidMesh;
    std::vector<DetailInstance> transforms;
};

struct Frame
{
    uint64_t session = 0;
    uint64_t epoch = 0;
    uint64_t registryGeneration = 0;
    uint32_t traceId = UINT32_MAX;
    std::vector<ObjectDraw> objects;
    std::vector<uint32_t> objectMeshes;
    std::vector<DirectX::XMFLOAT4X4> poses;
    std::vector<DetailDraw> details;
    std::vector<ObjectDraw> hudObjects;
    std::vector<gamehud12::MaterialPart> hudMaterials;
    gamehud12::EnvironmentLighting hudEnvironment;
    DirectX::XMFLOAT4X4 hudViewProjection;
    DirectX::XMFLOAT4X4 previousHudViewProjection;
    DirectX::XMFLOAT4X4 itemViewProjection;
};

inline bool ObjectPoseRangeValid(const ObjectDraw& object, size_t size) noexcept
{
    return object.boneCount != 0 && object.poseOffset <= size && object.boneCount <= size - object.poseOffset;
}

// Пустой диапазон допустим. Отсутствие значения означает отказ проверки.
inline std::optional<std::span<const uint32_t>> ObjectPartsRange(const ObjectDraw& object, size_t poseCount,
    std::span<const uint32_t> parts) noexcept
{
    if (object.generation == 0 || object.boneCount > kMaxBones || !ObjectPoseRangeValid(object, poseCount) ||
        object.firstMesh > parts.size() || object.meshCount > parts.size() - object.firstMesh)
        return std::nullopt;
    return parts.subspan(object.firstMesh, object.meshCount);
}

// Вызывается для валидных диапазонов слева направо. Курсоры указывают на
// первый свободный элемент после предыдущих принятых объектов.
inline void PackObjectRanges(Frame& frame, ObjectDraw& object, uint32_t& poses, uint32_t& meshes) noexcept
{
    if (poses != object.poseOffset)
        std::memmove(frame.poses.data() + poses, frame.poses.data() + object.poseOffset,
            object.boneCount * sizeof(frame.poses.front()));
    if (meshes != object.firstMesh)
        std::memmove(frame.objectMeshes.data() + meshes, frame.objectMeshes.data() + object.firstMesh,
            object.meshCount * sizeof(frame.objectMeshes.front()));
    object.poseOffset = poses;
    object.firstMesh = meshes;
    poses += object.boneCount;
    meshes += object.meshCount;
}
}
