#include "stdafx.h"
#include "GameDx12GameVisuals.h"
#include "EngineFrameTelemetry.h"

#ifdef OGSR_ENABLE_EXPERIMENTAL_DX12_GAME_BRIDGE

#include "GameDx12J2APreparation.h"
#include "GameDx12RigidModel.h"
#include "fmesh.h"
#include "igame_level.h"
#include "vis_common.h"
#include "xr_object.h"
#include "../Include/xrRender/Kinematics.h"
#include "../Layers/xrRender/LightTrack.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <iterator>

namespace gameaux12
{
struct GameVisuals::HemiScratch
{
    struct HemiUpdate
    {
        CObject* object = nullptr;
        Fvector position{};
        size_t snapshotIndex = 0;
    };
    std::vector<HemiUpdate> updates;
    std::vector<dx12_sky_hemi::SkyHemiCandidate> candidates;
    std::vector<dx12_sky_hemi::SkyHemiScheduledItem> plan;
};

GameVisuals::GameVisuals() : m_hemiScratch(std::make_unique<HemiScratch>()) {}
GameVisuals::~GameVisuals() = default;
GameVisuals::GameVisuals(GameVisuals&&) noexcept = default;
GameVisuals& GameVisuals::operator=(GameVisuals&&) noexcept = default;

namespace
{
constexpr size_t kMaxAssets = 2048;
constexpr uint32_t kMaxReadsPerFrame = 96;
constexpr uint64_t kMaxBatchBytes = 48ull * 1024 * 1024;

bool Enabled(const char* name)
{
    const char* value = std::getenv(name);
    return value == nullptr || std::strcmp(value, "0") != 0;
}

bool SkinnedEnabled()
{
    static const bool enabled = []
    {
        const char* value = std::getenv("OGSR_DX12_GAME_SKINNED");
        return value && std::strcmp(value, "1") == 0;
    }();
    return enabled;
}

shared_str SourceVisualName(const CObject& object, bool skinned)
{
    if (skinned)
    {
        // CModelPool сохраняет нормализованное имя загруженного visual.
        const auto name = object.Visual()->getDebugName();
        if (*name)
            return name;
    }
    return object.cNameVisual();
}

uint32_t RequiredBones(const Mesh& mesh)
{
    uint32_t count = 0;
    for (const uint16_t index : mesh.indices)
    {
        const auto& vertex = mesh.vertices[index];
        for (size_t influence = 0; influence < std::size(vertex.bones); ++influence)
            if (vertex.weights[influence] > 0.0f)
                count = (std::max)(count, vertex.bones[influence] + 1);
    }
    return count;
}

bool Finite(float value)
{
    return (std::bit_cast<uint32_t>(value) & 0x7f800000u) != 0x7f800000u;
}

uint32_t ParseTraceId(const char* value)
{
    if (!value || *value < '0' || *value > '9')
        return UINT32_MAX;
    char* end = nullptr;
    const auto parsed = std::strtoul(value, &end, 10);
    return *end == '\0' && parsed <= UINT16_MAX ? static_cast<uint32_t>(parsed) : UINT32_MAX;
}

uint32_t R1ObjectId()
{
    static const uint32_t id = ParseTraceId(std::getenv("OGSR_DX12_GAME_R1_OBJECT_ID"));
    return id;
}

uint32_t TraceId()
{
    if (R1ObjectId() != UINT32_MAX)
        return R1ObjectId();
    static const uint32_t id = []
    {
        const char* value = SkinnedEnabled() ? std::getenv("OGSR_DX12_GAME_F44_TRACE_ID") : nullptr;
        if (!value || !*value)
            value = std::getenv("OGSR_DX12_GAME_F42_TRACE_ID");
        return ParseTraceId(value);
    }();
    return id;
}

bool CopyTransform(const Fmatrix& source, DirectX::XMFLOAT4X4& destination)
{
    for (const auto& row : source.m)
        for (const float value : row)
            if (!Finite(value))
                return false;
    static_assert(sizeof(source.m) == sizeof(destination));
    std::memcpy(&destination, source.m, sizeof(destination));
    return true;
}

uint64_t Hash(std::span<const DirectX::XMFLOAT4X4> matrices)
{
    uint64_t result = 14695981039346656037ull;
    for (const std::byte value : std::as_bytes(matrices))
    {
        result ^= std::to_integer<uint8_t>(value);
        result *= 1099511628211ull;
    }
    return result;
}
}

bool GameVisuals::LoadPending(IGame_Level& level, GameDx12StaticScene12& scene,
                              const GameDx12StaticSceneOwner12& owner, std::string& reason)
{
    // Используется единый проход в Prepare; оставлено для совместимости интерфейса.
    (void)level;
    (void)scene;
    (void)owner;
    (void)reason;
    return true;
}

bool GameVisuals::Prepare(IGame_Level& level, const float eye[3], GameDx12StaticScene12& scene,
                          const GameDx12StaticSceneOwner12& owner, std::string& reason)
{
    auto& telemetry = ogsr_telemetry::EngineFrameTelemetry::Instance();
    const bool measure = telemetry.Enabled();
    const ogsr_telemetry::ScopedTimerMs totalTimer(measure);

    if (m_frame.session != scene.LevelSession() || m_frame.epoch != scene.LevelEpoch())
        Reset();
    m_frame.session = scene.LevelSession();
    m_frame.epoch = scene.LevelEpoch();
    m_frame.registryGeneration = scene.Generation();
    m_frame.traceId = TraceId();
    m_frame.objects.clear();
    m_frame.objectMeshes.clear();
    m_frame.poses.clear();
    m_rigidCounts = {};
    m_skinnedCounts = {};
    m_objects = 0;
    m_visuals = 0;
    m_unsupported = 0;

    static const bool detailsEnabled = Enabled("OGSR_DX12_GAME_DETAILS");
    static const bool rigidEnabled = Enabled("OGSR_DX12_GAME_RIGID");
    static const bool skinnedEnabled = SkinnedEnabled();
    static const bool skyHemiEnabled = []
    {
        const char* hemi = std::getenv("OGSR_DX12_GAME_HEMI");
        const char* lighting = std::getenv("OGSR_DX12_GAME_LIGHTING");
        return hemi && lighting && std::strcmp(hemi, "1") == 0 && std::strcmp(lighting, "1") == 0;
    }();
    static const bool grParallel = []
    {
        const char* gr = std::getenv("OGSR_DX12_GAME_GR");
        return gr && (std::strcmp(gr, "parallel") == 0 || std::strcmp(gr, "verify") == 0);
    }();
    static const uint32_t grGrain = []
    {
        const char* value = std::getenv("OGSR_DX12_GAME_GR_GRAIN");
        if (!value || !*value)
            return uint32_t{32};
        const unsigned long parsed = std::strtoul(value, nullptr, 10);
        return parsed >= 4 && parsed <= 4096 ? static_cast<uint32_t>(parsed) : uint32_t{32};
    }();

    double loadPendingMs = 0.0;
    double loadIoMs = 0.0;
    double registerMeshesMs = 0.0;
    double captureScanMs = 0.0;
    double poseBoundsMs = 0.0;
    double hemiMs = 0.0;
    double detailsCollectMs = 0.0;

    const ogsr_telemetry::ScopedTimerMs loadStageTimer(measure);
    const bool loadDetails = !m_detailsAttempted && detailsEnabled;
    if (loadDetails)
    {
        m_detailsAttempted = true;
        std::string detailReason;
        const ogsr_telemetry::ScopedTimerMs ioTimer(measure);
        m_detailsLoaded = m_details.Load(detailReason);
        loadIoMs += ioTimer.ElapsedMs();
        Msg("ph_dx12_f42: details_load status=%s reason='%s' models=%zu",
            m_detailsLoaded ? "loaded" : "skipped", detailReason.c_str(), m_details.Models().size());
    }

    struct PendingLoad
    {
        const std::string* name;
        Model* model;
        SkeletalModelSource source;
        CObject* object;
        bool skinned;
        uint32_t levelIndex = UINT32_MAX;
    };
    std::vector<PendingLoad> pendingLoads;
    uint64_t batchBytes = 0;
    uint32_t reads = 0;

    shared_str tracedVisual;
    if (R1ObjectId() != UINT32_MAX)
        if (const auto* object = level.Objects.net_Find(static_cast<u16>(R1ObjectId()));
            object && object->Visual())
            tracedVisual = SourceVisualName(*object, object->Visual()->getType() == MT_SKELETON_ANIM);

    m_captureItems.clear();
    m_capturedObjects.clear();
    m_capturedVisualPtrs.clear();
    m_rawBones.clear();
    m_captureValid.clear();
    if (!m_hemiScratch)
        m_hemiScratch = std::make_unique<HemiScratch>();
    m_hemiScratch->updates.clear();
    m_hemiScratch->candidates.clear();
    m_hemiScratch->plan.clear();

    const ogsr_telemetry::ScopedTimerMs scanTimer(measure);
    if (rigidEnabled || skinnedEnabled)
    {
        m_objects = level.Objects.o_count();
        auto enqueueCapture = [&](CObject* object, IRenderVisual* visual, const Model& modelData,
                                  const void* visualStrPtr, bool skinned, Counts& counts,
                                  uint32_t levelIndex)
        {
            auto* skeleton = visual->dcast_PKinematics();
            const uint32_t bones = skeleton ? skeleton->LL_BoneCount() : 0;
            if (!bones || bones > kMaxBones || (skinned && bones != modelData.boneCount) ||
                !object->Dx12Generation())
            {
                ++counts.invalidPose;
                return;
            }
            if (bones > kMaxFrameTransforms - m_frame.poses.size())
            {
                ++counts.poseBudget;
                return;
            }

            // Вызывается после FrameMove на потоке игры. Тот же путь CKinematics использует R4.
            skeleton->CalculateBones(TRUE);
            const uint64_t visibleChildren = skeleton->RigidVisibleChildMask();

            ObjectDraw entry;
            entry.id = object->ID();
            entry.generation = object->Dx12Generation();
            entry.visual = modelData.identity;
            entry.skinned = skinned;
            entry.poseOffset = static_cast<uint32_t>(m_frame.poses.size());
            entry.boneCount = bones;
            entry.firstMesh = static_cast<uint32_t>(m_frame.objectMeshes.size());

            Fvector center;
            object->Center(center);
            entry.center[0] = center.x;
            entry.center[1] = center.y;
            entry.center[2] = center.z;
            entry.radius = object->Radius();

            const bool headerValid =
                Finite(center.x) && Finite(center.y) && Finite(center.z) &&
                Finite(entry.radius) && entry.radius >= 0.0f &&
                CopyTransform(object->XFORM(), entry.world);
            if (!headerValid)
            {
                ++counts.invalidPose;
                return;
            }

            const auto& parts = modelData.parts;
            for (size_t part = 0; part < parts.size(); ++part)
            {
                if (!(visibleChildren & (uint64_t{1} << part)))
                    continue;
                if (parts[part].mesh == kInvalidMesh || parts[part].requiredBones > bones)
                {
                    ++counts.missingParts;
                    continue;
                }
                m_frame.objectMeshes.push_back(parts[part].mesh);
                ++entry.meshCount;
            }
            if (entry.meshCount == 0)
            {
                m_frame.objectMeshes.resize(entry.firstMesh);
                ++counts.childHidden;
                return;
            }

            const uint32_t rawBoneOffset = static_cast<uint32_t>(m_rawBones.size());
            m_rawBones.resize(rawBoneOffset + bones);
            for (uint16_t bone = 0; bone < bones; ++bone)
                m_rawBones[rawBoneOffset + bone] = skeleton->LL_GetTransform_R(bone);

            m_frame.poses.resize(entry.poseOffset + bones);
            const uint32_t objectIndex = static_cast<uint32_t>(m_frame.objects.size());
            m_frame.objects.push_back(entry);

            CaptureItem item{};
            item.world = object->XFORM();
            item.poseOffset = entry.poseOffset;
            item.boneCount = bones;
            item.rawBoneOffset = rawBoneOffset;
            item.firstMesh = entry.firstMesh;
            item.meshCount = entry.meshCount;
            item.objectIndex = objectIndex;
            item.levelIndex = levelIndex;
            m_captureItems.push_back(item);
            m_capturedObjects.push_back(object);
            m_capturedVisualPtrs.push_back(visualStrPtr);
        };

        for (uint32_t i = 0; i < m_objects; ++i)
        {
            CObject* object = level.Objects.o_get_by_iterator(i);
            IRenderVisual* visual = object ? object->Visual() : nullptr;
            if (!visual)
                continue;
            ++m_visuals;
            const uint32_t type = visual->getType();
            const bool skinned = type == MT_SKELETON_ANIM;
            if ((skinned && !skinnedEnabled) ||
                (!skinned && (!rigidEnabled || type != MT_SKELETON_RIGID)))
            {
                ++m_unsupported;
                continue;
            }
            auto& counts = skinned ? m_skinnedCounts : m_rigidCounts;
            ++counts.supported;
            if (object->getDestroy() || object->GetTmpPreDestroy())
            {
                ++counts.destroyed;
                continue;
            }
            if (!object->getVisible() || (skinned && object->H_Parent()))
            {
                ++counts.hidden;
                continue;
            }
            const shared_str visualName = SourceVisualName(*object, skinned);
            if (!*visualName)
            {
                ++counts.missingModel;
                ++counts.rejections["missing_visual_name"];
                continue;
            }

            const std::string visualKey(visualName.c_str());
            const void* strPtr = visualName._get();
            Model* modelPtr = nullptr;
            if (m_pendingModels.find(visualKey) != m_pendingModels.end())
            {
                // Model is loaded this frame but mesh registration has not run yet.
                // Defer this object; it will be re-enqueued after registration.
                ++counts.waitingModel;
                m_deferredCaptures.push_back({object, visual, visualKey, skinned, i});
                continue;
            }
            if (const auto byStr = m_modelsByStr.find(visualKey); byStr != m_modelsByStr.end())
            {
                modelPtr = byStr->second;
            }
            else if (const auto byName = m_models.find(visualKey); byName != m_models.end())
            {
                modelPtr = &byName->second;
                m_modelsByStr.emplace(visualKey, modelPtr);
            }

            if (!modelPtr)
            {
                if (reads >= kMaxReadsPerFrame || m_models.size() >= kMaxAssets || batchBytes >= kMaxBatchBytes)
                {
                    ++counts.waitingModel;
                    continue;
                }

                ++reads;
                const ogsr_telemetry::ScopedTimerMs ioTimer(measure);
                SkeletalModelSource source;
                std::string rejected;
                const bool loaded = ReadSkeletalModel(visualName.c_str(), skinned, source, rejected);
                loadIoMs += ioTimer.ElapsedMs();

                uint64_t sourceBytes = 0;
                for (const auto& part : source.parts)
                    if (part.materialRejection.empty())
                        sourceBytes += part.mesh.vertices.size() * sizeof(Vertex) +
                            part.mesh.indices.size() * sizeof(uint16_t);
                if (sourceBytes > kMaxBatchBytes)
                    rejected = "ogf_geometry_budget";
                else if (sourceBytes > kMaxBatchBytes - batchBytes)
                {
                    ++counts.waitingModel;
                    continue;
                }

                const auto it = m_models.try_emplace(visualKey).first;
                auto& model = it->second;
                model.identity = static_cast<uint32_t>(m_models.size());
                model.boneCount = source.boneCount;
                m_modelsByStr.emplace(visualKey, &model);
                if (!loaded || !rejected.empty())
                {
                    model.reason = std::move(rejected);
                    if (*tracedVisual && visualName == tracedVisual)
                        Msg("ph_dx12_r1: object_asset id=%u visual='%s' state=skipped reason='%s'",
                            R1ObjectId(), visualName.c_str(), model.reason.c_str());
                    auto& warnings = skinned ? m_skinnedWarnings : m_rigidWarnings;
                    if (warnings < 36)
                    {
                        ++warnings;
                        Msg(skinned ? "ph_dx12_f44: skinned_asset skipped visual='%s' reason='%s'" :
                                      "ph_dx12_f42: rigid_asset skipped visual='%s' reason='%s'",
                            visualName.c_str(), model.reason.c_str());
                    }
                    ++counts.missingModel;
                    ++counts.rejections[model.reason];
                    continue;
                }
                batchBytes += sourceBytes;
                // AUD-R4-03: mark model as pending until mesh registration runs.
                m_pendingModels.emplace(visualKey, &model);
                pendingLoads.push_back({&it->first, &model, std::move(source), object, skinned, i});
                continue;
            }

            if (!modelPtr->reason.empty())
            {
                ++counts.missingModel;
                ++counts.rejections[modelPtr->reason];
                continue;
            }
            ++counts.reused;
            enqueueCapture(object, visual, *modelPtr, strPtr, skinned, counts, i);
        }

        // AUD-R4-04: details registration is independent of rigid/skinned flags.
        // Details must publish mesh handles even when both skeletal modes are disabled.
        if (loadDetails && m_detailsLoaded)
        {
            std::vector<const Mesh*> detailSources;
            for (const auto& model : m_details.Models())
                detailSources.push_back(&model);

            if (!detailSources.empty())
            {
                std::vector<uint32_t> detailHandles;
                const ogsr_telemetry::ScopedTimerMs regTimer(measure);
                if (!scene.RegisterMeshes(owner, detailSources, detailHandles, reason))
                    return false;
                registerMeshesMs += regTimer.ElapsedMs();

                bool updatedBounds = false;
                for (size_t i = 0; i < detailSources.size(); ++i)
                {
                    if (detailHandles[i] == kInvalidMesh)
                        continue;
                    if (detailHandles[i] >= m_meshBoneBounds.size())
                        m_meshBoneBounds.resize(detailHandles[i] + 1);
                    m_meshBoneBounds[detailHandles[i]] = detailSources[i]->boneBounds;
                    updatedBounds = true;
                }
                if (updatedBounds)
                {
                    m_meshBoneBoundSpans.resize(m_meshBoneBounds.size());
                    for (size_t i = 0; i < m_meshBoneBounds.size(); ++i)
                        m_meshBoneBoundSpans[i] = m_meshBoneBounds[i];
                }
                for (size_t index = 0; index < detailSources.size(); ++index)
                    m_frame.details.push_back({detailHandles[index], {}});
                m_detailTextureBytes = scene.TextureFootprintBytes(std::span(detailHandles).first(detailSources.size()));
            }
        }

        if (!pendingLoads.empty())
        {
            std::vector<const Mesh*> sources;
            for (const auto& entry : pendingLoads)
                for (const auto& part : entry.source.parts)
                    if (part.materialRejection.empty())
                        sources.push_back(&part.mesh);

            std::vector<uint32_t> handles;
            const bool registerPending = !sources.empty();
            if (registerPending)
            {
                const ogsr_telemetry::ScopedTimerMs regTimer(measure);
                if (!scene.RegisterMeshes(owner, sources, handles, reason))
                    return false;
                registerMeshesMs += regTimer.ElapsedMs();
            }

            const char* sceneLog = std::getenv("OGSR_DX12_GAME_SCENE_LOG");
            const bool logMaterials = sceneLog && std::strcmp(sceneLog, "1") == 0;
            size_t next = 0;
            for (const auto& entry : pendingLoads)
            {
                auto& model = *entry.model;
                const bool skinned = entry.skinned;
                uint32_t published = 0;
                for (const auto& part : entry.source.parts)
                {
                    const uint32_t handle = registerPending && part.materialRejection.empty() ? handles[next++] : kInvalidMesh;
                    const uint32_t partIndex = static_cast<uint32_t>(model.parts.size());
                    if (*tracedVisual && *entry.name == tracedVisual.c_str())
                        Msg("ph_dx12_r1: object_part id=%u visual='%s' child=%u shader='%s' texture='%s' "
                            "surface=%s mesh=%u vertices=%zu indices=%zu state=%s reason='%s'",
                            R1ObjectId(), entry.name->c_str(), partIndex, part.mesh.shader.c_str(),
                            part.mesh.texture.c_str(), SurfaceModeName(part.mesh.surface), handle,
                            part.mesh.vertices.size(), part.mesh.indices.size(),
                            handle == kInvalidMesh ? "skipped" : "registered", handle != kInvalidMesh ? "" :
                            part.materialRejection.empty() ? "mesh_or_material_unavailable" : part.materialRejection.c_str());
                    const bool specialSurface = part.mesh.surface != SurfaceMode::Auto &&
                        part.mesh.surface != SurfaceMode::Opaque && part.mesh.surface != SurfaceMode::Cutout;
                    if (logMaterials && m_materialLogs < 96 && (specialSurface || handle == kInvalidMesh))
                    {
                        ++m_materialLogs;
                        Msg("ph_dx12_f43: material_part visual='%s' part=%u mode=%s shader='%s' texture='%s' "
                            "indices=%zu state=%s reason='%s'", entry.name->c_str(), partIndex,
                            SurfaceModeName(part.mesh.surface), part.mesh.shader.c_str(), part.mesh.texture.c_str(),
                            part.mesh.indices.size(), handle == kInvalidMesh ? "skipped" : "registered",
                            handle != kInvalidMesh ? "" : part.materialRejection.empty() ?
                                "mesh_or_material_unavailable" : part.materialRejection.c_str());
                    }
                    model.parts.push_back({handle, handle == kInvalidMesh ? 0u : RequiredBones(part.mesh)});
                    if (handle != kInvalidMesh)
                        ++published;
                    else if (skinned && m_skinnedWarnings < 36)
                    {
                        ++m_skinnedWarnings;
                        Msg("ph_dx12_f44: skinned_part skipped visual='%s' part=%u reason='%s'",
                            entry.name->c_str(), partIndex, part.materialRejection.empty() ?
                                "mesh_or_material_unavailable" : part.materialRejection.c_str());
                    }
                }
                auto& counts = skinned ? m_skinnedCounts : m_rigidCounts;
                if (published)
                {
                    ++counts.newModels;
                    if (skinned && m_skinnedAssetLogs < 36)
                    {
                        ++m_skinnedAssetLogs;
                        Msg("ph_dx12_f44: skinned_asset loaded visual='%s' bones=%u parts=%u gpu_parts=%u",
                            entry.name->c_str(), model.boneCount, static_cast<uint32_t>(model.parts.size()), published);
                    }
                    if (entry.object && entry.object->Visual())
                    {
                        const shared_str vn = SourceVisualName(*entry.object, skinned);
                        enqueueCapture(entry.object, entry.object->Visual(), model, vn._get(), skinned, counts, entry.levelIndex);
                    }
                }
                else
                {
                    model.reason = "mesh_or_material_unavailable";
                    ++counts.missingModel;
                    ++counts.rejections[model.reason];
                }
            }

            // AUD-R4-03: second capture pass — re-enqueue objects deferred because
            // their visual model was pending mesh registration. All same-visual
            // instances are now published with populated parts, matching R3 behavior.
            for (const auto& deferred : m_deferredCaptures)
            {
                if (const auto byStr = m_modelsByStr.find(deferred.visualKey); byStr != m_modelsByStr.end())
                {
                    Model* deferredModel = byStr->second;
                    auto& counts = deferred.skinned ? m_skinnedCounts : m_rigidCounts;
                    if (!deferredModel->reason.empty())
                    {
                        ++counts.missingModel;
                        ++counts.rejections[deferredModel->reason];
                        continue;
                    }
                    enqueueCapture(deferred.object, deferred.visual, *deferredModel,
                                   deferred.visualKey.c_str(), deferred.skinned, counts, deferred.levelIndex);
                }
            }
            m_pendingModels.clear();
            m_deferredCaptures.clear();
        }
    }
    captureScanMs = scanTimer.ElapsedMs();
    loadPendingMs = loadIoMs + registerMeshesMs;

    // Этап 2: вычисление матриц костей и границ (чистый CPU, не пересекающиеся выходы).
    const ogsr_telemetry::ScopedTimerMs poseTimer(measure);
    const uint32_t itemCount = static_cast<uint32_t>(m_captureItems.size());
    if (itemCount > 0)
    {
        m_captureValid.assign(itemCount, 1);
        auto computeRange = [&](uint32_t beginIdx, uint32_t endIdx, uint32_t)
        {
            constexpr float kAnimatedBoundsPadding = 0.05f;
            for (uint32_t idx = beginIdx; idx < endIdx; ++idx)
            {
                const CaptureItem& item = m_captureItems[idx];
                bool valid = true;
                for (uint32_t bone = 0; bone < item.boneCount; ++bone)
                {
                    Fmatrix pose;
                    pose.mul_43(item.world, m_rawBones[item.rawBoneOffset + bone]);
                    DirectX::XMFLOAT4X4 composed;
                    if (!CopyTransform(pose, composed))
                    {
                        valid = false;
                        break;
                    }
                    m_frame.poses[item.poseOffset + bone] = composed;
                }
                if (!valid)
                {
                    m_captureValid[idx] = 0;
                    continue;
                }

                auto& entry = m_frame.objects[item.objectIndex];
                const std::span<const uint32_t> partHandles(
                    m_frame.objectMeshes.data() + item.firstMesh, item.meshCount);
                const std::span<const DirectX::XMFLOAT4X4> objectPoses(
                    m_frame.poses.data() + item.poseOffset, item.boneCount);
                float animCenter[3]{};
                float animRadius = 0.0f;
                if (ComputeAnimatedWorldBounds(partHandles, m_meshBoneBoundSpans, objectPoses,
                                               kAnimatedBoundsPadding, animCenter, animRadius))
                {
                    entry.center[0] = animCenter[0];
                    entry.center[1] = animCenter[1];
                    entry.center[2] = animCenter[2];
                    entry.radius = animRadius;
                }
            }
        };

        if (grParallel && itemCount >= 16)
        {
            GameDx12GRRangeStats12 grStats{};
            std::string grReason;
            const bool grOk = GameDx12GR_RunRanges(itemCount, grGrain, computeRange, grStats, grReason);
            if (!grOk)
            {
                // GR failure: fall back to serial owner computation and log
                // so silent degradation is visible in telemetry.
                computeRange(0, itemCount, 0);
                if (measure)
                    Msg("ph_dx12_f42: gr_fallback reason='%s' items=%u grain=%u",
                        grReason.c_str(), itemCount, grGrain);
            }
            else if (measure)
            {
                Msg("ph_dx12_f42: gr_stats items=%u grain=%u completed=%u",
                    itemCount, grGrain, grStats.completedRanges);
            }
        }
        else
        {
            computeRange(0, itemCount, 0);
        }
    }
    poseBoundsMs = poseTimer.ElapsedMs();

    // Этап 3: HemiCube, crow-контракт и discovery-логи (только главный поток).
    const ogsr_telemetry::ScopedTimerMs hemiTimer(measure);
    if (itemCount > 0)
    {
        const char* discovery = std::getenv("OGSR_DX12_GAME_F42_DISCOVERY");
        const bool discover = m_discoveryFrames < 3 && discovery && std::strcmp(discovery, "1") == 0;
        const char* skinnedDiscovery = std::getenv("OGSR_DX12_GAME_F44_DISCOVERY");
        const bool discoverSkinned = m_skinnedDiscoveryFrames < 3 && skinnedDiscovery &&
            std::strcmp(skinnedDiscovery, "1") == 0;
        uint32_t discovered = 0;
        uint32_t discoveredSkinned = 0;

        for (uint32_t idx = 0; idx < itemCount; ++idx)
        {
            if (!m_captureValid[idx])
            {
                auto& entry = m_frame.objects[idx];
                auto& counts = entry.skinned ? m_skinnedCounts : m_rigidCounts;
                ++counts.invalidPose;
                // AUD-R4-06: full rollback like R3 — invalidate pose ranges and
                // exclude from rendering entirely, rather than retaining
                // allocated pose/bone/mesh ranges with meshCount=0.
                entry.poseOffset = UINT32_MAX;
                entry.boneCount = 0;
                entry.firstMesh = UINT32_MAX;
                entry.meshCount = 0;
                continue;
            }

            auto& entry = m_frame.objects[idx];
            auto& counts = entry.skinned ? m_skinnedCounts : m_rigidCounts;
            ++counts.validPose;

            CObject* object = m_capturedObjects[idx];
            const float distance = std::hypot(entry.center[0] - eye[0], entry.center[1] - eye[1], entry.center[2] - eye[2]);
            if (skyHemiEnabled)
            {
                auto* ros = dynamic_cast<CROS_impl*>(object->renderable.pROS);
                if (ros)
                {
                    dx12_sky_hemi::Dx12HemiCube cube{};
                    ros->Dx12HemiCube(cube);
                    for (size_t face = 0; face < 6; ++face)
                        entry.hemiCube[face] = cube.faces[face];
                    entry.hemiValidity = static_cast<uint32_t>(cube.validity);
                    entry.skyHemi = ros->Dx12SkyHemi();
                }
                if (distance < 40.0f + entry.radius && object->renderable.pROS_Allowed)
                {
                    float tracePosArr[3]{};
                    const float centerArr[3]{entry.center[0], entry.center[1], entry.center[2]};
                    dx12_sky_hemi::ComputeDx12SkyTracePosition(
                        centerArr, entry.radius, entry.world._42, tracePosArr);
                    const Fvector position{tracePosArr[0], tracePosArr[1], tracePosArr[2]};
                    if (!ros || ros->NeedsDx12SkyHemi(position))
                    {
                        const uint32_t remaining = ros
                            ? ros->Dx12SkyRemainingRays(position)
                            : dx12_sky_hemi::kDefaultHemiSamples;
                        if (remaining > 0)
                        {
                            const uint32_t candIdx = static_cast<uint32_t>(m_hemiScratch->updates.size());
                            m_hemiScratch->updates.push_back({object, position, idx});
                            dx12_sky_hemi::SkyHemiCandidate candidate{};
                            candidate.candidateIndex = candIdx;
                            candidate.levelIndex = m_captureItems[idx].levelIndex;
                            candidate.distance = distance;
                            candidate.remainingRays = remaining;
                            candidate.skinned = entry.skinned;
                            candidate.hasCompleted = ros && ros->Dx12SkyHasCompleted();
                            candidate.moved = ros && ros->HasDx12SkyMoved(position);
                            candidate.validity = ros ? ros->Dx12Validity() : dx12_sky_hemi::Dx12HemiValidity::Unknown;
                            m_hemiScratch->candidates.push_back(candidate);
                        }
                    }
                }
            }
            if (distance < CROW_RADIUS2 + entry.radius)
                object->MakeMeCrow();

            auto& discoveryCount = entry.skinned ? discoveredSkinned : discovered;
            if ((entry.skinned ? discoverSkinned : discover) && discoveryCount < 80 && distance < 25.0f)
            {
                const char* vName = m_capturedVisualPtrs[idx] ? object->cNameVisual().c_str() : "";
                Msg(entry.skinned ? "ph_dx12_f44: skinned_nearby id=%u generation=%llu section='%s' visual='%s' "
                                    "bones=%u parts=%u distance=%.3f position=(%.3f,%.3f,%.3f)" :
                                    "ph_dx12_f42: nearby id=%u generation=%llu section='%s' visual='%s' "
                                    "bones=%u parts=%u distance=%.3f position=(%.3f,%.3f,%.3f)",
                    entry.id, entry.generation, object->cNameSect_str(), vName,
                    entry.boneCount, entry.meshCount, distance, entry.world._41, entry.world._42, entry.world._43);
                ++discoveryCount;
            }
        }

        if (skyHemiEnabled && !m_hemiScratch->candidates.empty())
        {
            const uint32_t adaptiveBudget = dx12_sky_hemi::ComputeAdaptiveDx12HemiRayBudget(m_hemiScratch->candidates);
            dx12_sky_hemi::PlanDx12SkyHemiUpdates(
                m_hemiScratch->candidates,
                m_nextHemiObject,
                adaptiveBudget,
                m_hemiScratch->plan,
                m_nextHemiObject);
            for (const auto& item : m_hemiScratch->plan)
            {
                const auto& hemiUpdate = m_hemiScratch->updates[item.candidateIndex];
                if (auto* ros = dynamic_cast<CROS_impl*>(hemiUpdate.object->ROS()))
                {
                    ros->SampleDx12SkyHemi(hemiUpdate.position, hemiUpdate.object, *hemiUpdate.object, item.raysBudget);
                    dx12_sky_hemi::Dx12HemiCube cube{};
                    ros->Dx12HemiCube(cube);
                    auto& dst = m_frame.objects[hemiUpdate.snapshotIndex];
                    for (size_t face = 0; face < 6; ++face)
                        dst.hemiCube[face] = cube.faces[face];
                    dst.hemiValidity = static_cast<uint32_t>(cube.validity);
                    dst.skyHemi = ros->Dx12SkyHemi();
                }
            }
        }
        if (discover)
            m_discoveryFrames = m_rigidCounts.waitingModel == 0 ? 3 : m_discoveryFrames + 1;
        if (discoverSkinned)
            m_skinnedDiscoveryFrames = m_skinnedCounts.waitingModel == 0 ? 3 : m_skinnedDiscoveryFrames + 1;
    }
    hemiMs = hemiTimer.ElapsedMs();

    if (m_detailsLoaded)
    {
        const ogsr_telemetry::ScopedTimerMs detailsTimer(measure);
        m_details.Collect(eye, m_detailInstances, m_detailStats);
        for (size_t model = 0; model < m_frame.details.size(); ++model)
            m_frame.details[model].transforms.swap(m_detailInstances[model]);
        detailsCollectMs = detailsTimer.ElapsedMs();
    }

    if (measure)
    {
        telemetry.SetGameVisualsTimings(
            totalTimer.ElapsedMs(), loadPendingMs, loadIoMs, registerMeshesMs,
            captureScanMs, poseBoundsMs, hemiMs, detailsCollectMs,
            m_objects, static_cast<uint32_t>(m_frame.objects.size()),
            static_cast<uint32_t>(m_frame.poses.size()));
    }
    return true;
}

void GameVisuals::Reset()
{
    *this = GameVisuals{};
}

void GameVisuals::InvalidateFrame(uint64_t epoch)
{
    m_frame.epoch = epoch;
    m_frame.registryGeneration = 0;
    m_frame.objects.clear();
    m_frame.objectMeshes.clear();
    m_frame.poses.clear();
    for (auto& group : m_frame.details)
        group.transforms.clear();
}

void GameVisuals::LogPresent(uint64_t present, uint64_t fence,
    const GameDx12StaticScene12::AuxStats& draws, const GameDx12StaticScene12::AuxStats& resources) const
{
    if (R1ObjectId() != UINT32_MAX && (present <= 3 || present % 120 == 0))
    {
        const auto it = std::find_if(m_frame.objects.begin(), m_frame.objects.end(),
            [](const ObjectDraw& entry) { return entry.id == R1ObjectId(); });
        Msg("ph_dx12_r1: object_frame present=%llu id=%u state=%s parts=%u draws=%u",
            present, R1ObjectId(), it == m_frame.objects.end() ? "absent_from_snapshot" :
            draws.tracedDraws == 0 ? "snapshot_without_draw" : "submitted",
            it == m_frame.objects.end() ? 0u : it->meshCount, draws.tracedDraws);
    }
    else if (R1ObjectId() == UINT32_MAX && present <= 480 && m_frame.traceId != UINT32_MAX)
    {
        const uint32_t id = m_frame.traceId;
        const auto it = std::find_if(m_frame.objects.begin(), m_frame.objects.end(),
            [id](const ObjectDraw& entry) { return entry.id == id; });
        if (it == m_frame.objects.end())
            Msg(SkinnedEnabled() && std::getenv("OGSR_DX12_GAME_F44_TRACE_ID") ?
                    "ph_dx12_f44: skinned_trace present=%llu fence=%llu session=%llu id=%u state=absent" :
                    "ph_dx12_f42: trace present=%llu fence=%llu session=%llu id=%u state=absent",
                present, fence, m_frame.session, id);
        else
        {
            Msg(it->skinned ? "ph_dx12_f44: skinned_trace present=%llu fence=%llu session=%llu id=%u "
                              "generation=%llu state=%s visual=%u parts=%u draws=%u "
                              "world_hash=%016llx pose_hash=%016llx world=(%.4f,%.4f,%.4f)" :
                              "ph_dx12_f42: trace present=%llu fence=%llu session=%llu id=%u "
                              "generation=%llu state=%s visual=%u parts=%u draws=%u "
                              "world_hash=%016llx pose_hash=%016llx world=(%.4f,%.4f,%.4f)",
                present, fence, m_frame.session, id, it->generation,
                draws.tracedDraws != 0 ? "submitted" : "culled",
                it->visual, it->meshCount, draws.tracedDraws, Hash(std::span(&it->world, 1)),
                Hash(std::span(m_frame.poses).subspan(it->poseOffset, it->boneCount)),
                it->world._41, it->world._42, it->world._43);
        }
    }
    if (present != 1 && present != 30 && present % 120 != 0)
        return;
    Msg("ph_dx12_f42: rigid present=%llu fence=%llu objects=%u visuals=%u supported_type=%u "
        "unsupported_type=%u destroyed=%u hidden=%u valid_pose=%u invalid_pose=%u child_hidden=%u "
        "waiting_model=%u rejected_model=%u missing_parts=%u pose_budget=%u "
        "visible=%u culled=%u submitted=%u draws=%u new_models=%u reused_objects=%u",
        present, fence, m_objects, m_visuals, m_rigidCounts.supported, m_unsupported,
        m_rigidCounts.destroyed, m_rigidCounts.hidden, m_rigidCounts.validPose, m_rigidCounts.invalidPose,
        m_rigidCounts.childHidden, m_rigidCounts.waitingModel, m_rigidCounts.missingModel,
        m_rigidCounts.missingParts, m_rigidCounts.poseBudget, draws.rigidVisible, draws.rigidCulled,
        draws.rigidSubmitted, draws.rigidDraws, m_rigidCounts.newModels, m_rigidCounts.reused);
    for (const auto& [reason, count] : m_rigidCounts.rejections)
        Msg("ph_dx12_f42: rigid_skip present=%llu reason='%s' objects=%u", present, reason.c_str(), count);
    if (SkinnedEnabled())
    {
        const auto& counts = m_skinnedCounts;
        Msg("ph_dx12_f44: skinned present=%llu fence=%llu supported_type=%u destroyed=%u "
            "hidden=%u valid_pose=%u invalid_pose=%u child_hidden=%u waiting_model=%u "
            "rejected_model=%u missing_parts=%u pose_budget=%u visible=%u culled=%u "
            "submitted=%u draws=%u new_models=%u reused_objects=%u",
            present, fence, counts.supported, counts.destroyed, counts.hidden, counts.validPose,
            counts.invalidPose, counts.childHidden, counts.waitingModel, counts.missingModel,
            counts.missingParts, counts.poseBudget, draws.animatedVisible, draws.animatedCulled,
            draws.animatedSubmitted, draws.animatedDraws, counts.newModels, counts.reused);
        for (const auto& [reason, count] : counts.rejections)
            Msg("ph_dx12_f44: skinned_skip present=%llu reason='%s' objects=%u", present, reason.c_str(), count);
    }
    Msg("ph_dx12_f42: resources meshes=%u geometry_bytes=%llu new_textures=%u texture_bytes=%llu",
        resources.meshesUploaded, resources.geometryBytes, resources.texturesUploaded, resources.textureBytes);
    if (!m_detailsLoaded)
        return;
    const auto& s = m_detailStats;
    Msg("ph_dx12_f42: details present=%llu models=%u slots=%u occupied_slots=%u "
        "geometry_bytes=%llu texture_footprint_bytes=%llu source=%u eligible=%u visible=%u submitted=%u draws=%u "
        "skipped_surface=%u skipped_slope=%u skipped_near=%u skipped_distance=%u skipped_lod=%u "
        "skipped_frustum=%u skipped_material=%u skipped_budget=%u pending_slots=%u "
        "budget_slots=%u invalid_entries=%u invalid_models=%u",
        present, s.models, s.slots, s.occupiedSlots, s.geometryBytes, m_detailTextureBytes, s.source, s.eligible,
        draws.detailVisible, draws.detailSubmitted, draws.detailDraws, s.noSurface, s.slopeRejected,
        s.nearExcluded, s.distanceCulled, s.lodCulled, draws.detailCulled, draws.detailMissingMaterial,
        draws.detailBudget + s.candidateBudget, s.pendingSlots, s.cacheBudgetSlots,
        s.invalidEntries, s.invalidModels);
}
}

#endif
