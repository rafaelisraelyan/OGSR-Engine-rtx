#include "stdafx.h"
#include "GameDx12GameVisuals.h"
#include "EngineFrameTelemetry.h"

#ifdef OGSR_ENABLE_EXPERIMENTAL_DX12_GAME_BRIDGE

#include "GameDx12J2APreparation.h"
#include "GameDx12ObjectLighting.h"
#include "GameDx12RigidModel.h"
#include "Render.h"
#include "dx12scopeguard.h"
#include "fmesh.h"
#include "igame_level.h"
#include "vis_common.h"
#include "xr_object.h"
#include "../Include/xrRender/Kinematics.h"
#include "../Layers/xrRender/LightTrack.h"

#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <iterator>

bool GameDx12UsesR4DeferredWeaponBase(LPCSTR name);
bool GameDx12UsesR4ForwardGlassBase(LPCSTR name);
bool GameDx12ReadR4DeferredSkeletalModelSource(LPCSTR name, bool& cutout);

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

struct GameVisuals::CaptureRequest
{
    CObject* object;
    IRenderVisual* visual;
    const Model* model;
    uint32_t levelIndex;
    bool skinned;
    bool reused;
    const gamehud12::OwnerDraw* hudDraw;
    const WorldDraw* worldDraw;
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

uint64_t ResolveModelMaterials(SkeletalModelSource& source)
{
    uint64_t sourceBytes = 0;
    for (auto& part : source.parts)
    {
        auto& mesh = part.mesh;
        if (mesh.surface == SurfaceMode::Auto && !mesh.texture.empty() && mesh.texture.size() <= 180)
        {
            const auto shader = CanonicalShaderName(mesh.shader);
            const bool stockDeferred = shader == "models_artefact" || shader == "models_artefact2" ||
                shader == "models_model_fur";
            bool cutout = false;
            if (TransparencyEnabled() && GameDx12UsesR4ForwardGlassBase(mesh.shader.c_str()))
            {
                mesh.surface = SurfaceMode::Translucent;
                mesh.transparency = ClassifySelectedTransparency(true, "model_env_lq");
                part.materialRejection.clear();
            }
            else if ((shader == "models_weapons" && GameDx12UsesR4DeferredWeaponBase(mesh.shader.c_str())) ||
                (stockDeferred && GameDx12ReadR4DeferredSkeletalModelSource(mesh.shader.c_str(), cutout)))
            {
                // Выбор Opaque/Cutout задаёт R4 blender из текущего VFS.
                mesh.surface = cutout ? SurfaceMode::Cutout : SurfaceMode::Opaque;
                mesh.cutout = cutout;
                mesh.linearWrapShadowAlpha = cutout && shader == "models_model_fur";
                part.materialRejection.clear();
            }
            else if (stockDeferred)
            {
                mesh.surface = SurfaceMode::Unsupported;
                part.materialRejection = "ogf_unsupported_r4_model_pass: " + mesh.shader;
            }
        }
        if (part.materialRejection.empty())
            sourceBytes += mesh.vertices.size() * sizeof(Vertex) + mesh.indices.size() * sizeof(uint16_t);
    }
    return sourceBytes;
}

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

GameVisuals::PoseResult GameVisuals::ResolvePose(const CaptureItem& item,
    std::span<DirectX::XMFLOAT4X4> poses) const
{
    PoseResult result;
    for (uint32_t bone = 0; bone < item.boneCount; ++bone)
    {
        Fmatrix pose;
        pose.mul_43(item.world, m_rawBones[item.rawBoneOffset + bone]);
        if (!CopyTransform(pose, poses[bone]))
            return result;
    }
    result.valid = true;
    constexpr float kAnimatedBoundsPadding = 0.05f;
    result.animated = ComputeAnimatedWorldBounds(
        std::span(m_frame.objectMeshes).subspan(item.firstMesh, item.meshCount),
        m_meshBoneBoundSpans, poses, kAnimatedBoundsPadding, result.center, result.radius);
    return result;
}

void GameVisuals::FinalizePoses(uint32_t& finalized, bool sample)
{
    const uint32_t end = static_cast<uint32_t>(m_captureItems.size());
    if (finalized == end)
        return;
    static const char* mode = std::getenv("OGSR_DX12_GAME_GR");
    static const bool verify = mode && std::strcmp(mode, "verify") == 0;
    static const bool parallel = verify || (mode && std::strcmp(mode, "parallel") == 0);
    static const uint32_t grain = []
    {
        const char* value = std::getenv("OGSR_DX12_GAME_GR_GRAIN");
        if (!value || !*value)
            return uint32_t{32};
        const unsigned long parsed = std::strtoul(value, nullptr, 10);
        return parsed >= 4 && parsed <= 4096 ? static_cast<uint32_t>(parsed) : uint32_t{32};
    }();

    const uint32_t count = end - finalized;
    m_poseResults.resize(count);
    auto compute = [this, first = finalized](uint32_t begin, uint32_t stop, uint32_t)
    {
        for (uint32_t i = begin; i < stop; ++i)
        {
            const auto& item = m_captureItems[first + i];
            auto poses = std::span(m_frame.poses).subspan(item.poseOffset, item.boneCount);
            m_poseResults[i] = ResolvePose(item, poses);
        }
    };
    bool parallelOk = false;
    if (parallel && (count >= 16 || verify))
    {
        GameDx12GRRangeStats12 stats{};
        std::string reason;
        // RunRanges присоединяет группу и при ошибке отправки/выполнения.
        parallelOk = GameDx12GR_RunRanges(count, grain, compute, stats, reason);
        if (!parallelOk)
            Msg("ph_dx12_f42: gr_fallback reason='%s' items=%u grain=%u", reason.c_str(), count, grain);
        else if (sample)
            Msg("ph_dx12_f42: gr_stats items=%u grain=%u completed=%llu", count, grain,
                static_cast<unsigned long long>(stats.completed));
    }
    if (!parallelOk)
        compute(0, count, 0);

    if (verify && parallelOk)
    {
        uint32_t mismatches = 0;
        std::array<DirectX::XMFLOAT4X4, kMaxBones> serialPoses;
        for (uint32_t i = 0; i < count; ++i)
        {
            const auto& item = m_captureItems[finalized + i];
            const auto serial = std::span(serialPoses).first(item.boneCount);
            auto poses = std::span(m_frame.poses).subspan(item.poseOffset, item.boneCount);
            auto& result = m_poseResults[i];
            const auto reference = ResolvePose(item, serial);
            const bool equal = result.valid == reference.valid && result.animated == reference.animated &&
                (!reference.animated || (std::ranges::equal(result.center, reference.center) &&
                    result.radius == reference.radius)) &&
                (!reference.valid || std::memcmp(poses.data(), serial.data(), serial.size_bytes()) == 0);
            if (equal)
                continue;
            ++mismatches;
            result = reference;
            if (reference.valid)
                std::ranges::copy(serial, poses.begin());
        }
        if (sample || mismatches)
            Msg("ph_dx12_f42: gr_verify items=%u mismatches=%u", count, mismatches);
    }

    uint32_t write = finalized;
    uint32_t poses = m_captureItems[finalized].poseOffset;
    uint32_t meshes = m_captureItems[finalized].firstMesh;
    for (uint32_t index = finalized; index < end; ++index)
    {
        auto entry = m_frame.objects[index];
        const auto& result = m_poseResults[index - finalized];
        if (!result.valid)
        {
            ++(entry.skinned ? m_skinnedCounts : m_rigidCounts).invalidPose;
            continue;
        }
        if (result.animated)
        {
            std::ranges::copy(result.center, entry.center);
            entry.radius = result.radius;
        }
        PackObjectRanges(m_frame, entry, poses, meshes);
        m_frame.objects[write] = entry;
        m_captureItems[write] = m_captureItems[index];
        m_capturedObjects[write] = m_capturedObjects[index];
        ++write;
    }
    m_frame.objects.resize(write);
    m_captureItems.resize(write);
    m_capturedObjects.resize(write);
    m_frame.poses.resize(poses);
    m_frame.objectMeshes.resize(meshes);
    m_rawBones.clear();
    finalized = write;
}

void GameVisuals::PrepareMeshBounds(size_t capacity)
{
    m_meshBoneBounds.reserve(capacity);
    m_meshBoneBoundSpans.reserve(capacity);
    m_meshBoneBounds.resize(capacity);
    m_meshBoneBoundSpans.resize(capacity);
}

void GameVisuals::PublishModelParts(GameDx12StaticScene12& scene, Model& model, SkeletalModelSource& source,
                                   std::span<const uint32_t>& handles)
{
    for (size_t i = 0; i < source.parts.size(); ++i)
    {
        auto& part = source.parts[i];
        if (!part.materialRejection.empty())
            continue;
        const uint32_t handle = handles.front();
        handles = handles.subspan(1);
        if (handle == kInvalidMesh)
            continue;
        model.parts[i] = {handle, scene.AuxMeshRequiredBones(handle)};
        m_meshBoneBounds[handle] = std::move(part.mesh.boneBounds);
        m_meshBoneBoundSpans[handle] = m_meshBoneBounds[handle];
        model.reason.clear();
    }
}

void GameVisuals::PrewarmStockDetector(GameDx12StaticScene12& scene, const GameDx12StaticSceneOwner12& owner)
{
    if (!gamehud12::Enabled())
        return;
    const char* name = GameDx12ConfiguredStockDetectorHudModel();
    if (!name || !scene.IsLoaded() || scene.GpuCompletionUnknown())
        return;

    using Clock = std::chrono::steady_clock;
    using Ms = std::chrono::duration<double, std::milli>;
    const auto start = Clock::now();
    std::string reason;
    SkeletalModelSource source;
    if (!ReadSkeletalModel(name, true, source, reason))
    {
        Msg("ph_dx12_hud_native_prewarm: model='%s' status=deferred phase=ogf reason='%s'", name, reason.c_str());
        return;
    }

    // Сохраняем те же маршруты и границы, что используются штатной записью HUD.
    // Модели с другим контрактом остаются на обычном пути загрузки.
    for (const auto& part : source.parts)
    {
        const auto surface = part.mesh.surface;
        if (!part.materialRejection.empty() ||
            (surface != SurfaceMode::Opaque && surface != SurfaceMode::Cutout && surface != SurfaceMode::HudSelflightOnly))
            return;
    }
    if (source.parts.empty())
        return;

    const auto registrationStart = Clock::now();
    if (!RegisterPrewarmModel(scene, owner, name, source, reason))
    {
        Msg("ph_dx12_hud_native_prewarm: model='%s' status=deferred phase=registry reason='%s'", name, reason.c_str());
        return;
    }
    Msg("ph_dx12_hud_native_prewarm: model='%s' status=ready parts=%zu ogf_ms=%.3f register_ms=%.3f",
        name, source.parts.size(), Ms(registrationStart - start).count(), Ms(Clock::now() - registrationStart).count());
}

bool GameVisuals::RegisterPrewarmModel(GameDx12StaticScene12& scene, const GameDx12StaticSceneOwner12& owner,
                                      const char* name, SkeletalModelSource& source, std::string& reason)
{
    if (m_frame.session != scene.LevelSession() || m_frame.epoch != scene.LevelEpoch())
        Reset();
    m_frame.session = scene.LevelSession();
    m_frame.epoch = scene.LevelEpoch();
    auto& ready = m_models[true];
    if (ready.contains(name))
        return true;
    if (m_modelIdentity >= kMaxAssets)
    {
        reason = "ogf_asset_budget";
        return false;
    }

    std::vector<const Mesh*> meshes;
    meshes.reserve(source.parts.size());
    for (const auto& part : source.parts)
        meshes.push_back(&part.mesh);
    ready.reserve(ready.size() + 1);
    ModelMap staged;
    auto& model = staged.try_emplace(name).first->second;
    model.identity = m_modelIdentity + 1;
    model.boneCount = source.boneCount;
    model.reason = "mesh_or_material_unavailable";
    model.parts.resize(meshes.size());
    PrepareMeshBounds(scene.AuxMeshCount() + meshes.size());
    std::vector<uint32_t> handles;
    if (!scene.RegisterMeshes(owner, meshes, handles, reason, true))
        return false;
    std::span<const uint32_t> registered(handles);
    PublishModelParts(scene, model, source, registered);
    ready.merge(staged);
    ++m_modelIdentity;
    return true;
}

void GameVisuals::PrewarmStockJupiterArtifact(GameDx12StaticScene12& scene, const GameDx12StaticSceneOwner12& owner)
{
    // Один маршрут с подтверждённым stall на Jupiter. Сторонние visual и
    // варианты материалов обрабатываются штатно при первом использовании.
    if (!Device.OnMainThread() || !scene.IsLoaded() || scene.GpuCompletionUnknown() ||
        !SkinnedEnabled() || !pSettings || !::Render || !pSettings->line_exist("af_oasis_heart", "visual"))
        return;

    constexpr char name[] = "dynamics\\artefacts\\af_cristall_plant";
    constexpr char file[] = "dynamics\\artefacts\\af_cristall_plant.ogf";
    const auto configured = pSettings->r_string("af_oasis_heart", "visual");
    if (!configured || (_stricmp(configured, name) != 0 && _stricmp(configured, file) != 0))
        return;

    using Clock = std::chrono::steady_clock;
    using Ms = std::chrono::duration<double, std::milli>;
    const auto start = Clock::now();
    SkeletalModelSource source;
    std::string reason;
    if (!ReadSkeletalModel(name, true, source, reason))
    {
        Msg("ph_dx12_artifact_prewarm: model='%s' status=deferred phase=ogf reason='%s'", name, reason.c_str());
        return;
    }
    constexpr std::array<std::string_view, 4> shaders{
        "models_xdistortcolor", "models_model", "models_artefact", "models_pautina"};
    if (source.parts.size() != shaders.size() || !std::equal(source.parts.begin(), source.parts.end(),
        shaders.begin(), [](const SkeletalPartSource& part, std::string_view shader) {
            return CanonicalShaderName(part.mesh.shader) == shader;
        }))
        return;

    // ModelPool загружает реальные R4 shaders через тот же selected-material
    // путь, который будет вызван при появлении объекта. Экземпляр возвращается
    // в штатный пул; ни живая игровая модель, ни GPU handle не уходят в TTAPI.
    const auto legacyStart = Clock::now();
    IRenderVisual* visual = ::Render->model_Create(name);
    if (!visual)
        return;
    ::Render->model_Delete(visual);
    const auto resolveStart = Clock::now();

    const auto geometryBytes = ResolveModelMaterials(source);
    if (geometryBytes == 0 || geometryBytes > kMaxBatchBytes ||
        std::ranges::any_of(source.parts, [](const SkeletalPartSource& part) { return !part.materialRejection.empty(); }))
        return;

    const auto registrationStart = Clock::now();
    if (!RegisterPrewarmModel(scene, owner, name, source, reason))
    {
        Msg("ph_dx12_artifact_prewarm: model='%s' status=deferred phase=registry reason='%s' legacy_ms=%.3f",
            name, reason.c_str(), Ms(resolveStart - legacyStart).count());
        return;
    }
    Msg("ph_dx12_artifact_prewarm: model='%s' status=ready parts=%zu geometry_bytes=%llu "
        "ogf_ms=%.3f legacy_ms=%.3f resolve_ms=%.3f register_ms=%.3f",
        name, source.parts.size(), static_cast<unsigned long long>(geometryBytes), Ms(legacyStart - start).count(),
        Ms(resolveStart - legacyStart).count(), Ms(registrationStart - resolveStart).count(),
        Ms(Clock::now() - registrationStart).count());
}

bool GameVisuals::Prepare(IGame_Level& level, const float eye[3], GameDx12StaticScene12& scene,
                          const GameDx12StaticSceneOwner12& owner, std::string& reason, float hudHorizontalScale,
                          std::span<const gamehud12::OwnerDraw> hud, std::span<const WorldDraw> world)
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
    m_frame.hudObjects.clear();
    m_frame.hudMaterials.clear();
    m_frame.hudEnvironment = {};
    m_hudEmissive.Invalidate(m_frame.epoch);
    m_hudEmissive.session = m_frame.session;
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
    double loadPendingMs = 0.0;
    double loadIoMs = 0.0;
    double registerMeshesMs = 0.0;
    double captureScanMs = 0.0;
    double poseBoundsMs = 0.0;
    double hemiMs = 0.0;
    double detailsCollectMs = 0.0;

    const bool loadDetails = !m_detailsAttempted && detailsEnabled;
    if (loadDetails)
    {
        std::string detailReason;
        const ogsr_telemetry::ScopedTimerMs ioTimer(measure);
        m_detailsLoaded = m_details.Load(detailReason);
        m_detailsAttempted = true;
        loadIoMs += ioTimer.ElapsedMs();
        Msg("ph_dx12_f42: details_load status=%s reason='%s' models=%zu",
            m_detailsLoaded ? "loaded" : "skipped", detailReason.c_str(), m_details.Models().size());
    }


    // Регистрация деталей не зависит от присутствия скелетных объектов.
    if (m_detailsLoaded && !m_detailsRegistered)
    {
        const auto& models = m_details.Models();
        std::vector<const Mesh*> sources;
        sources.reserve(models.size());
        for (const auto& model : models)
            sources.push_back(&model);
        std::vector<DetailDraw> groups(models.size());
        std::vector<uint32_t> handles;
        const ogsr_telemetry::ScopedTimerMs regTimer(measure);
        if (!sources.empty() && !scene.RegisterMeshes(owner, sources, handles, reason))
            return false;
        registerMeshesMs += regTimer.ElapsedMs();
        for (size_t i = 0; i < handles.size(); ++i)
            groups[i].mesh = handles[i];
        m_frame.details = std::move(groups);
        m_detailsRegistered = true;
        m_detailTextureBytes = scene.TextureFootprintBytes(handles);
    }

    struct PendingLoad
    {
        const std::string* name;
        Model* model;
        SkeletalModelSource source;
        bool skinned;
    };
    std::array<ModelMap, 2> newModels;
    std::vector<PendingLoad> pendingLoads;
    auto& requests = m_captureRequests;
    auto& emissiveSources = m_emissiveSources;
    // Указатели принадлежат только текущему Prepare. Память векторов сохраняется между кадрами.
    const auto releaseCaptureScratch = dx12scope::MakeScopeGuard([&]() noexcept
    {
        requests.clear();
        emissiveSources.clear();
    });
    uint32_t nextIdentity = m_modelIdentity;
    uint64_t batchBytes = 0;
    uint32_t reads = 0;

    shared_str tracedVisual;
    if (R1ObjectId() != UINT32_MAX)
        if (const auto* object = level.Objects.net_Find(static_cast<u16>(R1ObjectId()));
            object && object->Visual())
            tracedVisual = SourceVisualName(*object, object->Visual()->getType() == MT_SKELETON_ANIM);

    m_captureItems.clear();
    m_capturedObjects.clear();
    m_rawBones.clear();
    if (!m_hemiScratch)
        m_hemiScratch = std::make_unique<HemiScratch>();
    m_hemiScratch->updates.clear();
    m_hemiScratch->candidates.clear();
    m_hemiScratch->plan.clear();

    const ogsr_telemetry::ScopedTimerMs scanTimer(measure);
    ++m_prepareFrames;
    const bool sampleGr = measure && (m_prepareFrames == 1 || m_prepareFrames % 120 == 0);
    uint32_t finalized = 0;
    double poseMs = 0.0;
    auto finalizePoses = [&]
    {
        const ogsr_telemetry::ScopedTimerMs timer(measure);
        FinalizePoses(finalized, sampleGr);
        poseMs += timer.ElapsedMs();
    };
    if (rigidEnabled || skinnedEnabled || !hud.empty())
    {
        m_objects = level.Objects.o_count();
        auto enqueueCapture = [&](CObject* object, IRenderVisual* visual, const Model& modelData,
                                  bool skinned, Counts& counts,
                                  uint32_t levelIndex, const gamehud12::OwnerDraw* hudDraw, const WorldDraw* worldDraw)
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
                finalizePoses();
            if (bones > kMaxFrameTransforms - m_frame.poses.size())
            {
                ++counts.poseBudget;
                return;
            }

            // Для выбранного world visual обход R4 уже рассчитал кости на потоке игры.
            if (!worldDraw)
                skeleton->CalculateBones(TRUE);
            const uint64_t visibleChildren = skeleton->RigidVisibleChildMask();

            ObjectDraw entry;
            entry.id = object->ID();
            entry.generation = object->Dx12Generation();
            entry.visual = modelData.identity;
            entry.skinned = skinned;
            entry.hud = hudDraw != nullptr;
            entry.poseOffset = static_cast<uint32_t>(m_frame.poses.size());
            entry.boneCount = bones;
            entry.firstMesh = static_cast<uint32_t>(m_frame.objectMeshes.size());

            Fmatrix placement = worldDraw ? worldDraw->placement : object->XFORM();
            if (hudDraw)
            {
                static_assert(sizeof(Fmatrix) == sizeof(hudDraw->placement));
                std::memcpy(&placement, hudDraw->placement.data(), sizeof(placement));
                // Позиция рук в R4 относительна камере. HUD2 содержит её мировую
                // позицию и ту же HUD-проекцию, включая HUD_VIEWPORT_NEAR.
                placement.c.add(Device.vCameraPosition);
            }
            Fvector center;
            if (hudDraw)
                center = placement.c;
            else if (worldDraw)
                placement.transform_tiny(center, visual->getVisData().sphere.P);
            else
                object->Center(center);
            entry.center[0] = center.x;
            entry.center[1] = center.y;
            entry.center[2] = center.z;
            entry.radius = object->Radius();

            const bool headerValid =
                Finite(center.x) && Finite(center.y) && Finite(center.z) &&
                Finite(entry.radius) && entry.radius >= 0.0f &&
                CopyTransform(placement, entry.world);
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

            if (hudDraw)
            {
                GameDx12CaptureHudMaterialSources(*visual, visibleChildren, m_hudMaterialSources);
                if (m_hudMaterialSources.size() <= UINT32_MAX - m_frame.hudMaterials.size())
                {
                    entry.firstHudMaterialPart = static_cast<uint32_t>(m_frame.hudMaterials.size());
                    for (auto& source : m_hudMaterialSources)
                    {
                        if (source.childOrdinal >= parts.size())
                            continue;
                        const auto& part = parts[source.childOrdinal];
                        if (part.mesh == kInvalidMesh || part.requiredBones > bones)
                            continue;
                        source.base = CanonicalBaseTextureName(source.base);
                          m_frame.hudMaterials.push_back({part.mesh, std::move(source)});
                        ++entry.hudMaterialPartCount;
                    }
                }
                m_hudMaterialSources.clear();
                GameDx12CaptureHudEmissiveSources(*visual, visibleChildren, emissiveSources);
                if (emissiveSources.size() <= UINT32_MAX - m_hudEmissive.parts.size())
                {
                    entry.firstHudEmissivePart = static_cast<uint32_t>(m_hudEmissive.parts.size());
                    for (auto& source : emissiveSources)
                    {
                        if (source.childOrdinal >= parts.size())
                            continue;
                        const auto& part = parts[source.childOrdinal];
                        // У прохода может пока отсутствовать зарегистрированная native-геометрия.
                        const auto mesh = part.requiredBones <= bones ? part.mesh : kInvalidMesh;
                        source.normal.texture = CanonicalBaseTextureName(source.normal.texture);
                        source.special.texture = CanonicalBaseTextureName(source.special.texture);
                        m_hudEmissive.parts.push_back({mesh, std::move(source), entry.id, entry.generation, entry.visual});
                        ++entry.hudEmissivePartCount;
                    }
                }
            }

            const uint32_t rawBoneOffset = static_cast<uint32_t>(m_rawBones.size());
            m_rawBones.resize(rawBoneOffset + bones);
            for (uint16_t bone = 0; bone < bones; ++bone)
                m_rawBones[rawBoneOffset + bone] = skeleton->LL_GetTransform_R(bone);

            m_frame.poses.resize(entry.poseOffset + bones);
            m_frame.objects.push_back(entry);

            CaptureItem item{};
            item.world = placement;
            item.poseOffset = entry.poseOffset;
            item.boneCount = bones;
            item.rawBoneOffset = rawBoneOffset;
            item.firstMesh = entry.firstMesh;
            item.meshCount = entry.meshCount;
            item.levelIndex = levelIndex;
            m_captureItems.push_back(item);
            m_capturedObjects.push_back(object);
        };

        const auto enqueueRequest = [&](CObject* object, IRenderVisual* visual, std::string_view visualKey,
                                        uint32_t levelIndex, bool skinned, const gamehud12::OwnerDraw* hudDraw, const WorldDraw* worldDraw)
        {
            auto& counts = skinned ? m_skinnedCounts : m_rigidCounts;
            auto& ready = m_models[skinned];
            auto& staged = newModels[skinned];
            if (const auto it = ready.find(visualKey); it != ready.end())
            {
                requests.push_back({object, visual, &it->second, levelIndex, skinned, true, hudDraw, worldDraw});
                return;
            }
            if (const auto it = staged.find(visualKey); it != staged.end())
            {
                requests.push_back({object, visual, &it->second, levelIndex, skinned, false, hudDraw, worldDraw});
                return;
            }

            if (reads >= kMaxReadsPerFrame || nextIdentity >= kMaxAssets || batchBytes >= kMaxBatchBytes)
            {
                ++counts.waitingModel;
                return;
            }
            ++reads;
            const ogsr_telemetry::ScopedTimerMs ioTimer(measure);
            SkeletalModelSource source;
            std::string rejected;
            const bool loaded = ReadSkeletalModel(visualKey.data(), skinned, source, rejected);
            loadIoMs += ioTimer.ElapsedMs();

            const uint64_t sourceBytes = ResolveModelMaterials(source);
            if (sourceBytes > kMaxBatchBytes)
                rejected = "ogf_geometry_budget";
            else if (sourceBytes > kMaxBatchBytes - batchBytes)
            {
                ++counts.waitingModel;
                return;
            }

            const auto it = staged.try_emplace(std::string(visualKey)).first;
            auto& model = it->second;
            model.identity = ++nextIdentity;
            model.boneCount = source.boneCount;
            if (!loaded || !rejected.empty())
            {
                model.reason = rejected.empty() ? "ogf_unavailable" : std::move(rejected);
                if (*tracedVisual && visualKey == tracedVisual.c_str())
                    Msg("ph_dx12_r1: object_asset id=%u visual='%s' state=skipped reason='%s'",
                        R1ObjectId(), visualKey.data(), model.reason.c_str());
                auto& warnings = skinned ? m_skinnedWarnings : m_rigidWarnings;
                if (warnings < 36)
                {
                    ++warnings;
                    Msg(skinned ? "ph_dx12_f44: skinned_asset skipped visual='%s' reason='%s'" :
                                  "ph_dx12_f42: rigid_asset skipped visual='%s' reason='%s'",
                        visualKey.data(), model.reason.c_str());
                }
            }
            else
            {
                batchBytes += sourceBytes;
                model.parts.resize(source.parts.size());
                model.reason = "mesh_or_material_unavailable";
                pendingLoads.push_back({&it->first, &model, std::move(source), skinned});
            }
            requests.push_back({object, visual, &model, levelIndex, skinned, false, hudDraw, worldDraw});
        };

        std::unordered_map<const Fmatrix*, const WorldDraw*> worldByPlacement;
        worldByPlacement.reserve(world.size());
        for (const auto& draw : world)
            worldByPlacement.try_emplace(draw.sourcePlacement, &draw);

        const uint32_t worldCount = rigidEnabled || skinnedEnabled ? m_objects : 0;
        for (uint32_t i = 0; i < worldCount; ++i)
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
            const auto selected = worldByPlacement.find(&object->XFORM());
            const WorldDraw* worldDraw = selected != worldByPlacement.end() &&
                selected->second->visual == visual && selected->second->root == object->H_Root()
                ? selected->second : nullptr;
            if (object->H_Parent() && object->ID() == m_frame.traceId &&
                (m_prepareFrames == 1 || m_prepareFrames % 120 == 0))
            {
                const auto* root = object->H_Root();
                const char* state = worldDraw ? "selected" : selected == worldByPlacement.end() ?
                    "not_selected" : "identity_mismatch";
                Msg("ph_dx12_world_attachment: frame=%u session=%llu epoch=%llu id=%u generation=%llu "
                    "root_id=%u root_generation=%llu visual='%s' state=%s",
                    Device.dwFrame, static_cast<unsigned long long>(m_frame.session),
                    static_cast<unsigned long long>(m_frame.epoch), object->ID(),
                    static_cast<unsigned long long>(object->Dx12Generation()), root->ID(),
                    static_cast<unsigned long long>(root->Dx12Generation()), visual->getDebugName().c_str(), state);
            }
            // Инвентарь не участвует в world draw только по факту наличия Visual
            // или bVisible. R4 выбирает активный предмет и attachment-листья у владельца.
            if (object->H_Parent() ? !worldDraw : !object->getVisible())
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


            enqueueRequest(object, visual, visualName.c_str(), i, skinned, nullptr, worldDraw);
        }

        for (const auto& draw : hud)
        {
            if (!draw.owner || draw.owner->getDestroy() || draw.owner->GetTmpPreDestroy() || !draw.visual || draw.name.empty())
                continue;
            const auto type = draw.visual->getType();
            if (type == MT_SKELETON_ANIM || type == MT_SKELETON_RIGID)
                enqueueRequest(draw.owner, draw.visual, draw.name, UINT32_MAX, type == MT_SKELETON_ANIM, &draw, nullptr);
        }

        // Резервируем память для публикации до регистрации геометрии.
        for (size_t kind = 0; kind < newModels.size(); ++kind)
            if (!newModels[kind].empty())
                m_models[kind].reserve(m_models[kind].size() + newModels[kind].size());

        if (!pendingLoads.empty())
        {
            std::vector<const Mesh*> sources;
            for (const auto& entry : pendingLoads)
                for (const auto& part : entry.source.parts)
                    if (part.materialRejection.empty())
                        sources.push_back(&part.mesh);


            PrepareMeshBounds(scene.AuxMeshCount() + sources.size());
            std::vector<uint32_t> handles;
            const bool registerPending = !sources.empty();
            if (registerPending)
            {
                const ogsr_telemetry::ScopedTimerMs regTimer(measure);
                if (!scene.RegisterMeshes(owner, sources, handles, reason))
                    return false;
                registerMeshesMs += regTimer.ElapsedMs();
            }

            std::span<const uint32_t> registered(handles);
            for (auto& entry : pendingLoads)
                PublishModelParts(scene, *entry.model, entry.source, registered);
        }
        for (size_t kind = 0; kind < newModels.size(); ++kind)
            m_models[kind].merge(newModels[kind]);
        m_modelIdentity = nextIdentity;

        if (!pendingLoads.empty())
        {
            const char* sceneLog = std::getenv("OGSR_DX12_GAME_SCENE_LOG");
            const bool logMaterials = sceneLog && std::strcmp(sceneLog, "1") == 0;
            for (const auto& entry : pendingLoads)
            {
                auto& model = *entry.model;
                const bool skinned = entry.skinned;
                uint32_t published = 0;
                uint32_t partIndex = 0;
                for (const auto& part : entry.source.parts)
                {
                    const uint32_t handle = model.parts[partIndex].mesh;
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
                    if (handle != kInvalidMesh)
                        ++published;
                    else if (skinned && m_skinnedWarnings < 36)
                    {
                        ++m_skinnedWarnings;
                        Msg("ph_dx12_f44: skinned_part skipped visual='%s' part=%u reason='%s'",
                            entry.name->c_str(), partIndex, part.materialRejection.empty() ?
                                "mesh_or_material_unavailable" : part.materialRejection.c_str());
                    }
                    ++partIndex;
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
                }
            }
        }

        // Порядок списка уровня одинаков для готовых и впервые загруженных моделей.
        for (const auto& request : requests)
        {
            auto& counts = request.skinned ? m_skinnedCounts : m_rigidCounts;
            if (!request.model->reason.empty())
            {
                ++counts.missingModel;
                ++counts.rejections[request.model->reason];
                continue;
            }
            if (request.reused)
                ++counts.reused;
            enqueueCapture(request.object, request.visual, *request.model, request.skinned,
                counts, request.levelIndex, request.hudDraw, request.worldDraw);
        }
    }
    captureScanMs = std::max(0.0, scanTimer.ElapsedMs() - poseMs);
    loadPendingMs = loadIoMs + registerMeshesMs;

    finalizePoses();
    if (!hud.empty())
    {
        static_assert(sizeof(Fmatrix) == sizeof(DirectX::XMFLOAT4X4));
        std::memcpy(&m_frame.hudViewProjection, &Device.mFullTransform_hud2, sizeof(Fmatrix));
        std::memcpy(&m_frame.previousHudViewProjection, &Device.mFullTransform_hud_old2, sizeof(Fmatrix));
        std::memcpy(&m_frame.itemViewProjection, &Device.mFullTransform_hud, sizeof(Fmatrix));
        for (size_t row = 0; row < 4; ++row)
        {
            m_frame.hudViewProjection.m[row][0] *= hudHorizontalScale;
            m_frame.itemViewProjection.m[row][0] *= hudHorizontalScale;
        }
        const auto firstHud = std::ranges::find(m_frame.objects, true, &ObjectDraw::hud);
        m_frame.hudObjects.assign(firstHud, m_frame.objects.end());
        if (!m_frame.hudMaterials.empty())
            m_frame.hudEnvironment = GameDx12CaptureHudEnvironmentLighting();
        uint32_t nextEmissivePart = 0;
        bool detector3Selected = false;
        auto lightingOwner = m_capturedObjects.begin() + std::distance(m_frame.objects.begin(), firstHud);
        for (auto& draw : m_frame.hudObjects)
        {
            auto* object = *lightingOwner++;
            // R4 apply_object получает ROS корня из HUD submission. update_smooth
            // защищён Device.dwFrame, включая обе руки и предметы одного владельца.
            if (skyHemiEnabled)
                if (auto* ros = dynamic_cast<CROS_impl*>(object->renderable_ROS()))
                {
                    ros->update_smooth(object);
                    const auto* faces = ros->get_hemi_cube();
                    const auto scalar = 0.75f * ros->get_hemi();
                    if (Finite(scalar) && std::all_of(faces, faces + 6, Finite))
                    {
                        std::copy_n(faces, 6, draw.hemiCube);
                        draw.hemiValidity = gamelight12::kR4HudHemi;
                        draw.skyHemi = scalar;
                    }
                    if (Device.dwFrame % 120 == 0)
                        Msg("ph_dx12_hud_hemi: frame=%u owner=%u generation=%llu visual=%u mode=%u "
                            "cube=(%.5f,%.5f,%.5f,%.5f,%.5f,%.5f) scalar=%.5f",
                            Device.dwFrame, static_cast<unsigned>(draw.id),
                            static_cast<unsigned long long>(draw.generation), draw.visual, draw.hemiValidity,
                            draw.hemiCube[0], draw.hemiCube[1], draw.hemiCube[2], draw.hemiCube[3],
                            draw.hemiCube[4], draw.hemiCube[5], draw.skyHemi);
                }
            const auto first = draw.firstHudEmissivePart;
            draw.firstHudEmissivePart = nextEmissivePart;
            for (uint32_t part = first; part < first + draw.hudEmissivePartCount; ++part)
            {
                auto& source = m_hudEmissive.parts[part];
                detector3Selected |= source.source.family == gamehud12::EmissiveFamily::Detector3;
                if (nextEmissivePart != part)
                    m_hudEmissive.parts[nextEmissivePart] = std::move(source);
                ++nextEmissivePart;
            }
        }
        m_hudEmissive.parts.resize(nextEmissivePart);
        if (nextEmissivePart != 0)
        {
            const float pdaAffect = shader_exports.get_pda_params().x;
            const float alpha = gamehud12::SelflightAccumulatorAlpha(pdaAffect);
            if (Finite(pdaAffect) && Finite(alpha))
            {
                auto& inputs = m_hudEmissive.inputs.emplace();
                inputs.deviceFrame = Device.dwFrame;
                inputs.pdaAffect = pdaAffect;
                inputs.selflightAccumulatorAlpha = alpha;
                if (detector3Selected)
                {
                    gamehud12::Detector3Inputs detector3;
                    detector3.timerZ = Device.fTimeGlobal / 10.0f;
                    const auto detector = shader_exports.get_detector_params();
                    detector3.detector = {detector.x, detector.y};
                    bool finite = Finite(detector3.timerZ);
                    for (uint32_t index = 0; index < detector3.artefacts.size(); ++index)
                    {
                        const auto& artefact = shader_exports.get_artefact_position(index);
                        const auto& anomaly = shader_exports.get_anomaly_position(index);
                        detector3.artefacts[index] = {artefact.x, artefact.y};
                        detector3.anomalies[index] = {anomaly.x, anomaly.y};
                        finite &= Finite(artefact.x) && Finite(artefact.y) && Finite(anomaly.x) && Finite(anomaly.y);
                    }
                    if (finite)
                        inputs.detector3 = std::move(detector3);
                }
            }
        }
        m_frame.objects.erase(firstHud, m_frame.objects.end());
        m_captureItems.resize(m_frame.objects.size());
        m_capturedObjects.resize(m_frame.objects.size());
    }
    const uint32_t itemCount = static_cast<uint32_t>(m_frame.objects.size());
    poseBoundsMs = poseMs;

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
                const char* vName = object->cNameVisual().c_str();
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
    m_hudEmissive.registryGeneration = m_frame.registryGeneration;
    if (!hud.empty() && Device.dwFrame % 120 == 0)
    {
        const auto& emissive = HudEmissiveSnapshot();
        const bool current = emissive.Matches(m_frame.session, m_frame.epoch, m_frame.registryGeneration, Device.dwFrame);
        Msg("ph_dx12_hud: submitted_visuals=%zu captured_visuals=%zu emissive_parts=%zu emissive_inputs=%d detector3_inputs=%d",
            hud.size(), m_frame.hudObjects.size(), emissive.parts.size(), current ? 1 : 0,
            current && emissive.inputs->detector3 ? 1 : 0);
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
    m_frame.hudObjects.clear();
    m_frame.hudMaterials.clear();
    m_frame.hudEnvironment = {};
    m_hudEmissive.Invalidate(epoch);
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
        if (it == m_frame.objects.end() || !ObjectPoseRangeValid(*it, m_frame.poses.size()))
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
