#include <windows.h>
#include <immintrin.h>
#include "GameDx12AuxGeometry.h"
#include "GameDx12DeferredPass.h"
#include "GameDx12J2APreparation.h"
#include "GameDx12ShadowCullMask.h"
#ifdef OGSR_OBJECT_PACKET_MODULE
#include "GameDx12ObjectDrawPackets.h"
#elif defined(OGSR_OBJECT_GEOMETRY_MODULE)
#include "GameDx12ObjectGeometry.h"
#endif
#ifdef OGSR_SCENE_GEOMETRY_MODULE
#include "GameDx12SceneGeometryView.h"
#endif
#ifdef OGSR_COLOR_GEOMETRY_MODULE
#include "GameDx12ColorGeometry.h"
#endif
#ifdef OGSR_COLOR_GEOMETRY_GATE
struct ID3D12PipelineState;
#endif
#ifdef OGSR_STATIC_SHADOW_GATE
#include <atomic>

namespace
{
std::atomic<uint32_t> maskReductions;
std::atomic<uint32_t> foldedMasks;
constexpr unsigned kShadowMxcsrBits = 0xe040u;

class ScopedShadowMxcsr
{
public:
    explicit ScopedShadowMxcsr(unsigned control) : m_original(_mm_getcsr())
    {
        _mm_setcsr((m_original & ~kShadowMxcsrBits) | control);
    }

    ~ScopedShadowMxcsr() { _mm_setcsr(m_original); }

private:
    unsigned m_original;
};
}

namespace game_shadow12
{
uint32_t ObserveShadowPlaneMask(const ShadowCullPlane* planes, const float lo[3], const float hi[3],
    uint32_t mask, bool verified)
{
    const auto result = ReduceShadowPlaneMask(planes, lo, hi, mask, verified);
    maskReductions.fetch_add(1, std::memory_order_relaxed);
    if (result == 0)
        foldedMasks.fetch_add(1, std::memory_order_relaxed);
    return result;
}
}
#define ReduceShadowPlaneMask ObserveShadowPlaneMask
#endif
#ifdef OGSR_DYNAMIC_SHADOW_VIEW_MODULE
#include "GameDx12ShadowViewPreparation.h"
#endif
#ifdef OGSR_STATIC_SHADOW_GATE
#undef ReduceShadowPlaneMask
#endif
#include "gr/jobs/JobGroup.h"
#include "gr/jobs/JobSystem.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#define ZoneScopedN(...)
#define ZoneValue(...)

namespace
{
using Clock = std::chrono::steady_clock;
using gameaux12::SurfaceMode;
using gameaux12::TransparentMaterial;
using FrustumPlane = game_shadow12::ShadowCullPlane;
gr::jobs::JobSystem g_j2aJobs;

bool EnsureJobs(std::string&)
{
    if (g_j2aJobs.IsInitialized())
        return true;
    gr::jobs::JobConfig config;
    config.backgroundWorkers = 2;
    config.automaticWorkers = false;
    return g_j2aJobs.Initialize(config);
}

double Ms(Clock::time_point start)
{
    return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}

double ElapsedMs(Clock::time_point start) { return Ms(start); }
void Msg(const char*, ...) {}

void Check(bool condition, const char* error)
{
    if (!condition)
        throw std::runtime_error(error);
}

#include "packet-culling.inc"
}

#include "packet-gr.inc"

namespace
{
using ColorPacket = std::tuple<uint32_t, uint32_t, SurfaceMode, TransparentMaterial>;
#ifdef OGSR_SCENE_GEOMETRY_GATE
struct DetailPacket
{
    uint32_t mesh, first, count;
    SurfaceMode surface;
    std::vector<std::array<float, 7>> instances;
    bool operator==(const DetailPacket&) const = default;
};
#endif

#ifdef OGSR_COLOR_GEOMETRY_GATE
enum class ColorEventKind : uint32_t { Bind, Static, Aux, Trace };
struct ColorEvent
{
    ColorEventKind kind;
    std::array<uint32_t, 9> arguments{};
    std::array<float, 7> scalars{};
    bool operator==(const ColorEvent&) const = default;
};

struct DeferredIdentity
{
    char kind;
    uint32_t id, mesh;
    SurfaceMode surface;
    TransparentMaterial transparency;
    float depth;
    bool operator==(const DeferredIdentity&) const = default;
};

struct FixturePipeline
{
    uint32_t id;
    explicit operator bool() const noexcept { return id != 0; }
    ID3D12PipelineState* Get() noexcept { return reinterpret_cast<ID3D12PipelineState*>(&id); }
};
#endif

struct ColorPlan
{
    std::vector<ColorPacket> immediate, deferred;
    uint32_t rigidVisible = 0, rigidCulled = 0, rigidSubmitted = 0;
    uint32_t animatedVisible = 0, animatedCulled = 0, animatedSubmitted = 0;
#ifdef OGSR_SCENE_GEOMETRY_GATE
    std::vector<DetailPacket> details;
    uint32_t detailMissingMaterial = 0, detailCulled = 0, detailVisible = 0;
    uint32_t detailBudget = 0, detailSubmitted = 0, detailDraws = 0;
#endif
#ifdef OGSR_COLOR_GEOMETRY_GATE
    std::vector<ColorEvent> execution;
    std::vector<DeferredIdentity> deferredOrder;
    std::vector<SurfaceMode> staticSurfaces, surfaces;
    uint32_t staticDraws = 0, staticCulled = 0;
    uint32_t rigidDraws = 0, animatedDraws = 0, tracedDraws = 0;
#endif
    bool operator==(const ColorPlan&) const = default;
};

enum class ObjectRangeState : unsigned
{
    Valid,
    InvalidGeneration,
    InvalidPoseRange,
    InvalidMeshRange,
};

enum class MeshPartState : unsigned
{
    Caster,
    ColorOnly,
    InvalidHandle,
    SkinMismatch,
    InsufficientBones,
};

struct ObjectRange
{
    ObjectRangeState state;
    size_t offset = 0;
    std::vector<std::pair<uint32_t, MeshPartState>> parts;
    bool operator==(const ObjectRange&) const = default;
};

struct GameDx12StaticScene12
{
    struct DrawSource12
    {
        float center[3]{};
        float radius = 0;
#ifdef OGSR_COLOR_GEOMETRY_GATE
        uint32_t layout = 1, visualId = 0, icount = 0, shaderId = 0, descriptor = 0;
        SurfaceMode surface = SurfaceMode::Opaque;
        TransparentMaterial transparency = TransparentMaterial::None;
#endif
    };
    struct ShadowCasterNode
    {
        float minimum[3]{-2, -2, -2}, maximum[3]{2, 2, 2};
        uint32_t first = 0, count = 0, left = 0, right = 0;
    };
    struct ShadowCasterTree
    {
        std::vector<uint32_t> draws;
        std::vector<ShadowCasterNode> nodes;
        bool boundsVerified = false;
    };
    struct AuxMesh
    {
        SurfaceMode surface;
        TransparentMaterial transparency = TransparentMaterial::None;
        uint32_t requiredBones = 1;
        bool skinned = false;
#ifdef OGSR_SCENE_GEOMETRY_GATE
        float radius = 0;
#endif
#ifdef OGSR_COLOR_GEOMETRY_GATE
        uint32_t descriptor = 1, allocation = 0, vbOffset = 0, ibOffset = 0, indices = 0;
        struct { uint32_t StrideInBytes = 0, SizeInBytes = 0; } vb;
        struct { uint32_t Format = 0; } ib;
#endif
    };
    struct ShadowPipelines { std::array<int, 2> statics; };

#include "packet-types.inc"

    std::vector<DrawSource12> m_draws{{{-1, 0, 0}}, {{1, 0, 0}}, {{0, 0, 0}}, {{-1, 0, 0}}};
    std::array<ShadowCasterTree, 2> m_shadowCasters;
    std::vector<AuxMesh> m_auxMeshes{
        {SurfaceMode::Opaque}, {SurfaceMode::Cutout}, {SurfaceMode::OverlayBlend},
        {SurfaceMode::Cutout, TransparentMaterial::None, 2, true},
        {SurfaceMode::Translucent, TransparentMaterial::Water}, {SurfaceMode::OverlayOpaque}};
    ColorPlan color;
    std::vector<ObjectRange> objectRanges;
    bool preparedViewReady = false;
    const char* preparationMode = nullptr;
    std::string preparationFailure;
#ifdef OGSR_STATIC_SHADOW_GATE
    unsigned shadowMxcsr = 0;
    std::string workerFailure;
#endif

    uint64_t levelSession = 11, levelEpoch = 22, registryGeneration = 33;
#ifdef OGSR_SCENE_GEOMETRY_GATE
    uint64_t geometryFrame = 1;
    bool separateCamera = false;
    bool geometryValid = false;
    uint32_t geometryTrace = UINT32_MAX;
#endif
    uint64_t LevelSession() const { return levelSession; }
    uint64_t LevelEpoch() const { return levelEpoch; }
    uint64_t Generation() const { return registryGeneration; }
    bool Fail(std::string& reason, const char* error)
    {
        reason = preparationFailure = error;
        return false;
    }

    ObjectRange RejectedRange(const gameaux12::ObjectDraw& object, size_t poseCount, size_t partCount) const
    {
        if (object.generation == 0)
            return {ObjectRangeState::InvalidGeneration};
        if (object.boneCount > gameaux12::kMaxBones || !gameaux12::ObjectPoseRangeValid(object, poseCount))
            return {ObjectRangeState::InvalidPoseRange};
        if (object.firstMesh > partCount || object.meshCount > partCount - object.firstMesh)
            return {ObjectRangeState::InvalidMeshRange};
        throw std::runtime_error("unexpected rejection of a valid object range");
    }

    MeshPartState ObservePart(const gameaux12::ObjectDraw& object, uint32_t handle, const AuxMesh* resolved) const
    {
        if (resolved)
        {
            Check(handle < m_auxMeshes.size() && resolved == &m_auxMeshes[handle], "resolved mesh does not borrow the input entry");
            return gameaux12::CastsSunShadow(resolved->surface) ? MeshPartState::Caster : MeshPartState::ColorOnly;
        }
        if (handle >= m_auxMeshes.size())
            return MeshPartState::InvalidHandle;
        const auto& mesh = m_auxMeshes[handle];
        if (mesh.skinned != object.skinned)
            return MeshPartState::SkinMismatch;
        if (mesh.requiredBones > object.boneCount)
            return MeshPartState::InsufficientBones;
        throw std::runtime_error("unexpected rejection of a compatible mesh");
    }

    GameDx12StaticScene12()
    {
        auto& tree = m_shadowCasters[0];
        tree.draws = {2, 0, 1};
        tree.nodes = {{}, {}, {}};
        tree.nodes[0].left = 1;
        tree.nodes[0].right = 2;
        tree.nodes[1].count = 1;
        tree.nodes[2].first = 1;
        tree.nodes[2].count = 2;
        m_shadowCasters[1].draws = {3};
        m_shadowCasters[1].nodes = {{}};
        m_shadowCasters[1].nodes[0].count = 1;
    }

    bool Run(const gameaux12::Frame& extras, bool seed, const char* mode, bool shadowOnly = false)
    {
        preparedViewReady = false;
        preparationMode = nullptr;
        preparationFailure.clear();
        const auto cullStart = Clock::now();
        const bool cull = true;
#ifdef OGSR_STATIC_SHADOW_GATE
        const FrustumPlane inside{0, 0, 0, 1};
        const FrustumPlane planes[6] = {{1, 0, 0, 0}, inside, inside, inside, inside, inside};
        const FrustumPlane negative[6] = {{-1, 0, 0, 0}, inside, inside, inside, inside, inside};
#else
        const FrustumPlane planes[6] = {{1, 0, 0, 0}};
        const FrustumPlane negative[6] = {{-1, 0, 0, 0}};
#endif
        struct Pass
        {
            struct { uint32_t projection; } view;
            const FrustumPlane* planes;
            bool dynamic;
        };
#ifdef OGSR_SCENE_GEOMETRY_GATE
        const FrustumPlane separateShadow[6] = {{1, 0, 0, -3}};
        const auto* primaryShadow = separateCamera ? separateShadow : planes;
        struct { uint64_t frame; } lighting{geometryFrame};
        geometryValid = false;
        geometryTrace = UINT32_MAX;
#else
        const auto* primaryShadow = planes;
        struct { uint64_t frame = 1; } lighting;
#endif
        const std::array passes{Pass{{0}, primaryShadow, true}, Pass{{8}, negative, true}, Pass{{9}, negative, false}};
        const auto passCount = static_cast<uint32_t>(std::size(passes));
        struct { bool UsesParallelShadowLists() const { return true; } } recording;
        struct {
            bool casterPreparationRequested, casterPreparationActive = false;
            const char* grMode = "static-serial";
            double grParallelMs = 0, grSerialMs = 0, cull_ms = 0;
            uint64_t grPrepJobs = 0, grPrepCompleted = 0;
        } stats{seed};
        std::string reason;
#ifdef OGSR_STATIC_SHADOW_GATE
        workerFailure.clear();
        const ScopedShadowMxcsr ownerMxcsr(shadowMxcsr);
        const auto runFixtureRanges = [&](uint32_t count, uint32_t grain, const gr::jobs::RangeCallback& callback,
            GameDx12GRRangeStats12& rangeStats, std::string& workerReason)
        {
            const bool complete = GameDx12GR_RunRanges(count, grain, [&](uint32_t begin, uint32_t end, uint32_t worker)
            {
                const ScopedShadowMxcsr workerMxcsr(shadowMxcsr);
                Check((_mm_getcsr() & kShadowMxcsrBits) == shadowMxcsr, "static fixture worker MXCSR");
                callback(begin, end, worker);
            }, rangeStats, workerReason);
            if (!complete)
                workerFailure = workerReason;
            return complete;
        };
#define GameDx12GR_RunRanges runFixtureRanges
#define ReduceShadowPlaneMask ObserveShadowPlaneMask
#endif
#include "packet-preparation.inc"
#ifdef OGSR_STATIC_SHADOW_GATE
#undef ReduceShadowPlaneMask
#undef GameDx12GR_RunRanges
#endif
        preparationMode = stats.grMode;
        if (shadowOnly && !usePrepared)
            return true;
        Check(usePrepared && stats.casterPreparationActive == seed, "native preparation or seed fell back");
        const bool serial = std::strcmp(mode, "serial") == 0;
        const bool verify = std::strcmp(mode, "verify") == 0;
        Check(std::strcmp(stats.grMode, serial ? "static-serial-packets" : verify ? "static-verify" : "static-parallel") == 0,
            "unexpected native GR mode");
        Check(serial ? stats.grPrepJobs == 0 : stats.grPrepJobs != 0 && stats.grPrepJobs == stats.grPrepCompleted,
            "native GR workers did not complete");
        preparedViewReady = true;
        if (shadowOnly)
            return true;

#ifdef OGSR_SCENE_GEOMETRY_MODULE
        Check(sceneGeometry.identity.session == LevelSession() && sceneGeometry.identity.epoch == LevelEpoch() &&
            sceneGeometry.identity.generation == Generation() && sceneGeometry.identity.frame == lighting.frame &&
            sceneGeometry.traceId == extras.traceId && sceneGeometry.valid == validExtras,
            "geometry identity, trace selector or validity changed");
        const auto matchesInput = [validExtras](auto view, const auto& input)
        {
            return validExtras ? view.data() == input.data() && view.size() == input.size() : view.empty();
        };
        Check(matchesInput(sceneGeometry.objects, extras.objects) && matchesInput(sceneGeometry.parts, extras.objectMeshes) &&
            matchesInput(sceneGeometry.poses, extras.poses) && matchesInput(sceneGeometry.details, extras.details),
            "scene geometry must borrow exact source spans or expose an empty invalid view");
        const auto fixtureObjects = sceneGeometry.objects;
        const auto fixtureParts = sceneGeometry.parts;
#else
        const auto fixtureObjects = snapshot.objects;
        const auto fixtureParts = snapshot.parts;
#endif
#ifdef OGSR_SCENE_GEOMETRY_GATE
        geometryValid = validExtras;
#ifdef OGSR_SCENE_GEOMETRY_MODULE
        geometryTrace = sceneGeometry.traceId;
#else
        geometryTrace = extras.traceId;
#endif
#endif
        objectRanges.clear();
        for (const auto& object : fixtureObjects)
        {
#if defined(OGSR_OBJECT_PACKET_MODULE) || defined(OGSR_OBJECT_GEOMETRY_MODULE)
            const auto parts = objectGeometry.Parts(object);
#else
            const auto parts = gameaux12::ObjectPartsRange(object, poseCount, snapshot.parts);
            const auto legacyParts = objectParts(object);
            const auto expectedParts = parts.value_or(std::span<const uint32_t>{});
            Check(legacyParts.data() == expectedParts.data() && legacyParts.size() == expectedParts.size(),
                "legacy object traversal uses a different part range");
#endif
            if (!parts)
            {
                objectRanges.push_back(RejectedRange(object, poseCount, fixtureParts.size()));
                continue;
            }
            Check(object.firstMesh <= fixtureParts.size() && object.meshCount <= fixtureParts.size() - object.firstMesh &&
                parts->data() == fixtureParts.data() + object.firstMesh && parts->size() == object.meshCount,
                "object range does not borrow the exact frame part slice");
            auto& range = objectRanges.emplace_back(ObjectRange{ObjectRangeState::Valid, object.firstMesh});
            for (const uint32_t handle : *parts)
            {
#if defined(OGSR_OBJECT_PACKET_MODULE) || defined(OGSR_OBJECT_GEOMETRY_MODULE)
                const auto* mesh = objectGeometry.Resolve(handle, object);
#else
                const auto* mesh = objectMesh(handle, object);
#endif
                range.parts.emplace_back(handle, ObservePart(object, handle, mesh));
            }
        }

#ifdef OGSR_SCENE_GEOMETRY_GATE
        size_t transformCount = 1 + poseCount;
        for (const auto& detail : extras.details)
            transformCount += detail.transforms.size();
        std::vector<DirectX::XMFLOAT4X4> transformOutput(transformCount);
        const auto m_frameTransformsMapped = reinterpret_cast<uint8_t*>(transformOutput.data());
        const size_t transformOffset = 0;
#include "packet-pose-upload.inc"
        Check(validExtras ? transformDestination == m_frameTransformsMapped &&
            (poseCount == 0 || std::memcmp(transformOutput.data(), extras.poses.data(), poseCount * sizeof(transformOutput.front())) == 0)
            : transformDestination == nullptr, "actual pose copy differs from the accepted frame");
#ifndef OGSR_COLOR_GEOMETRY_GATE
        struct { int Get() const { return 1; } } m_pipelineDetail;
#endif
#endif

        DirectX::XMFLOAT4X4 logicalViewProjection{};
        logicalViewProjection._14 = 1.0f;
#ifdef OGSR_COLOR_GEOMETRY_GATE
        logicalViewProjection._44 = 0.5f;
#endif
        const auto captureColor = [&](bool usePrepared)
        {
            ColorPlan auxStats;
#include "packet-deferred.inc"
            const auto packet = [&](const AuxMesh& mesh, const gameaux12::ObjectDraw& object)
            {
                return ColorPacket{object.id, static_cast<uint32_t>(&mesh - m_auxMeshes.data()),
                    mesh.surface, mesh.transparency};
            };
#ifdef OGSR_COLOR_GEOMETRY_GATE
            struct
            {
                uint32_t draws = 0, culled = 0;
                std::vector<SurfaceMode> surfaces;
            } stats;
            enum class VisualTraceState : uint32_t { Submitted, Culled };
            FixturePipeline m_pipelineClassicCutout{1}, m_pipelineState{2},
                m_pipelineUv24Cutout{3}, m_pipelineUv24{4}, m_pipelineSkeletal{5}, m_pipelineDetail{6};
            constexpr float kWallmarkClipShift = 0.125f;
            constexpr bool dumpDraws = false, traceAux = false;
            constexpr uint64_t m_visualTraceFrame = 0;
            constexpr uint32_t kMaxVisualTraceMessages = 1;
            uint32_t m_auxTraceMessages = 0;
            struct FixtureTexture { uint32_t srvFormat = 0; };
            const std::array m_textures{FixtureTexture{}};
            const auto CountSurfaceDraw = [](auto& surfaces, SurfaceMode surface) { surfaces.push_back(surface); };
            const auto bindPipeline = [&](SurfaceMode surface, uint32_t layout, ID3D12PipelineState* regular,
                TransparentMaterial material)
            {
                const std::array pipelines{&m_pipelineClassicCutout, &m_pipelineState, &m_pipelineUv24Cutout,
                    &m_pipelineUv24, &m_pipelineSkeletal, &m_pipelineDetail};
                const auto found = std::ranges::find_if(pipelines, [regular](auto* pipeline) {
                    return pipeline->Get() == regular;
                });
                Check(found != pipelines.end(), "unknown regular PSO");
                auxStats.execution.push_back({ColorEventKind::Bind,
                    {static_cast<uint32_t>(surface), layout, (*found)->id, static_cast<uint32_t>(material)}});
            };
            const auto submitStaticGeometry = [&](const DrawSource12& draw, float clipShift)
            {
                auxStats.execution.push_back({ColorEventKind::Static,
                    {draw.visualId, draw.icount, draw.layout, draw.descriptor, draw.shaderId}, {clipShift}});
            };
            const auto traceStaticDraw = [&](const DrawSource12& draw, VisualTraceState state)
            {
                auxStats.execution.push_back({ColorEventKind::Trace, {draw.visualId, static_cast<uint32_t>(state)}});
            };
            const auto submitAuxGeometry = [&](const AuxMesh& mesh, uint32_t id, SurfaceMode surface,
                uint32_t first, uint32_t count, bool detail, float skyHemi, const float* cube,
                uint32_t hemiValidity, bool skinned)
            {
                const auto handle = static_cast<uint32_t>(&mesh - m_auxMeshes.data());
                auto& event = auxStats.execution.emplace_back(ColorEvent{ColorEventKind::Aux,
                    {id, handle, mesh.indices, first, count, static_cast<uint32_t>(surface),
                        static_cast<uint32_t>(detail), static_cast<uint32_t>(skinned), hemiValidity}, {skyHemi}});
                if (cube)
                    std::copy_n(cube, 6, event.scalars.begin() + 1);
                if (!detail)
                {
                    auxStats.immediate.emplace_back(id, handle, surface, mesh.transparency);
                    return;
                }
                Check(static_cast<size_t>(first) + count <= transformOutput.size(), "detail CPU transform range");
                auto& detailPacket = auxStats.details.emplace_back(DetailPacket{handle, first, count, surface});
                for (const auto& transform : std::span(transformOutput).subspan(first, count))
                    detailPacket.instances.push_back({transform._41, transform._42, transform._43,
                        transform._14, transform._24, transform._34, transform._44});
            };
#include "packet-color-callbacks.inc"
#else
            const auto drawObjectPart = [&](const AuxMesh& mesh, const gameaux12::ObjectDraw& object)
            {
                auxStats.immediate.push_back(packet(mesh, object));
            };
#ifdef OGSR_SCENE_GEOMETRY_GATE
            const auto drawMesh = [&](const AuxMesh&, uint32_t mesh, SurfaceMode surface,
                uint32_t first, uint32_t count, int pipeline)
            {
                Check(pipeline == 1 && static_cast<size_t>(first) + count <= transformOutput.size(),
                    "detail draw uses invalid pipeline or CPU transform range");
                auto& packet = auxStats.details.emplace_back(DetailPacket{mesh, first, count, surface});
                for (const auto& transform : std::span(transformOutput).subspan(first, count))
                    packet.instances.push_back({transform._41, transform._42, transform._43,
                        transform._14, transform._24, transform._34, transform._44});
            };
#endif
#endif
#include "packet-color.inc"
#ifdef OGSR_COLOR_GEOMETRY_GATE
#include "packet-deferred-sort.inc"
            for (const auto& entry : deferred)
            {
                if (entry.draw)
                    auxStats.deferredOrder.push_back({'s', entry.draw->visualId, 0, entry.surface, entry.transparency, entry.depth});
                else
                {
                    auxStats.deferred.push_back(packet(*entry.mesh, *entry.object));
                    auxStats.deferredOrder.push_back({'o', entry.object->id,
                        static_cast<uint32_t>(entry.mesh - m_auxMeshes.data()), entry.surface, entry.transparency, entry.depth});
                }
            }
            auxStats.staticDraws = stats.draws;
            auxStats.staticCulled = stats.culled;
            auxStats.staticSurfaces = std::move(stats.surfaces);
#else
            gameaux12::SortDeferredDraws(deferred, true);
            for (const auto& entry : deferred)
                auxStats.deferred.push_back(packet(*entry.mesh, *entry.object));
#endif
            return auxStats;
        };
        color = captureColor(true);
        Check(color == captureColor(false), "prepared and legacy color traversal differ");
        return true;
    }
};

#include "packet-clear.inc"

gameaux12::Frame MakeFrame(const GameDx12StaticScene12& scene)
{
    gameaux12::Frame frame;
    frame.session = scene.LevelSession();
    frame.epoch = scene.LevelEpoch();
    frame.registryGeneration = scene.Generation();
    frame.traceId = 101;
    frame.poses.resize(3);
    for (size_t i = 0; i < frame.poses.size(); ++i)
        DirectX::XMStoreFloat4x4(&frame.poses[i], DirectX::XMMatrixTranslation(static_cast<float>(i), 0, 0));
    frame.objectMeshes = {1, 0, 1, 2, 99, 3, 3, 0, 0, 99, 3, 4, 5, 0, 3};
    const auto append = [&](uint32_t first, uint32_t count, float x, bool skinned = false)
    {
        auto& object = frame.objects.emplace_back();
        object.id = static_cast<uint16_t>(100 + frame.objects.size());
        object.generation = 1;
        object.poseOffset = skinned ? 1u : 0u;
        object.boneCount = skinned ? 2u : 1u;
        object.skinned = skinned;
        object.firstMesh = first;
        object.meshCount = count;
        object.center[0] = x;
        DirectX::XMStoreFloat4x4(&object.world, DirectX::XMMatrixTranslation(x, 0, 0));
    };
    append(0, 6, 1);
    append(6, 2, -1, true);
    append(8, 1, 1);
    frame.objects.back().generation = 0;
    append(9, 2, 1);
    append(11, 2, 0);
    append(13, 1, -1);
    append(14, 1, 2, true);
    append(15, 0, 1);
    append(16, 0, 1);
    append(14, 1, 1, true);
    frame.objects.back().poseOffset = 2;
    return frame;
}

struct CapturedPlan
{
    GameDx12StaticScene12::FramePreparation frame;
    ColorPlan color;
    std::vector<ObjectRange> objectRanges;
    std::vector<std::pair<size_t, size_t>> seedRanges;
    std::vector<GameDx12StaticScene12::ShadowObjectPacket> seedPackets;
    bool operator==(const CapturedPlan&) const = default;
};

CapturedPlan CapturePlan(GameDx12StaticScene12& scene, const gameaux12::Frame& frame, const char* mode)
{
    const auto identities = std::tuple{frame.session, frame.epoch, frame.registryGeneration, frame.traceId};
    const auto objects = std::as_bytes(std::span(frame.objects));
    const auto parts = std::as_bytes(std::span(frame.objectMeshes));
    const auto poses = std::as_bytes(std::span(frame.poses));
    const std::vector objectBytes(objects.begin(), objects.end());
    const std::vector partBytes(parts.begin(), parts.end());
    const std::vector poseBytes(poses.begin(), poses.end());
    const auto unchanged = [](auto current, auto saved, const auto& bytes)
    {
        return current.data() == saved.data() && current.size() == bytes.size() &&
            std::memcmp(current.data(), bytes.data(), bytes.size()) == 0;
    };
#ifdef OGSR_SCENE_GEOMETRY_GATE
    const auto detailGroups = std::span(frame.details);
    std::vector<std::tuple<uint32_t, std::span<const std::byte>, std::vector<std::byte>>> detailBytes;
    for (const auto& group : detailGroups)
    {
        const auto bytes = std::as_bytes(std::span(group.transforms));
        detailBytes.emplace_back(group.mesh, bytes, std::vector<std::byte>(bytes.begin(), bytes.end()));
    }
#endif
    const auto checkInputs = [&]
    {
        Check(std::tuple{frame.session, frame.epoch, frame.registryGeneration, frame.traceId} == identities &&
            unchanged(std::as_bytes(std::span(frame.objects)), objects, objectBytes) &&
            unchanged(std::as_bytes(std::span(frame.objectMeshes)), parts, partBytes) &&
            unchanged(std::as_bytes(std::span(frame.poses)), poses, poseBytes), "snapshot mutated");
#ifdef OGSR_SCENE_GEOMETRY_GATE
        Check(std::span(frame.details).data() == detailGroups.data() && frame.details.size() == detailBytes.size(),
            "detail groups changed");
        for (size_t i = 0; i < detailBytes.size(); ++i)
        {
            const auto& [mesh, saved, bytes] = detailBytes[i];
            const auto current = std::as_bytes(std::span(frame.details[i].transforms));
            Check(frame.details[i].mesh == mesh && current.data() == saved.data() &&
                std::ranges::equal(current, bytes), "detail inputs changed");
        }
#else
        Check(frame.details.empty(), "snapshot details mutated");
#endif
    };

    Check(scene.Run(frame, true, mode), "native seed preparation");
    checkInputs();
    const CapturedPlan result{scene.m_preparedFrame, scene.color, scene.objectRanges,
        scene.m_shadowObjectRanges, scene.m_shadowObjectPackets};
    Check(scene.Run(frame, false, mode), "native per-view preparation");
    checkInputs();
    Check(scene.m_preparedFrame == result.frame && scene.color == result.color && scene.objectRanges == result.objectRanges,
        "seed and per-view packets differ");
    return result;
}

void PrintPackets(const char* scenario, const CapturedPlan& plan)
{
    constexpr std::array rangeNames{"valid", "invalid-generation", "invalid-pose-range", "invalid-mesh-range"};
    constexpr std::array partNames{"caster", "color-only", "invalid-handle", "skin-mismatch", "insufficient-bones"};
    std::printf("scenario %s\n", scenario);
    for (size_t index = 0; index < plan.objectRanges.size(); ++index)
    {
        const auto& range = plan.objectRanges[index];
        std::printf("parts %zu %s %zu %zu\n", index, rangeNames[static_cast<size_t>(range.state)], range.offset, range.parts.size());
        for (const auto& [handle, state] : range.parts)
            std::printf("part %zu %u %s\n", index, handle, partNames[static_cast<size_t>(state)]);
    }
    for (size_t index = 0; index < plan.seedRanges.size(); ++index)
    {
        const auto [first, last] = plan.seedRanges[index];
        std::printf("seed range %zu %zu %zu\n", index, first, last);
    }
    for (const auto& packet : plan.seedPackets)
        std::printf("seed object %u %u\n", packet.objectIndex, packet.meshIndex);
    const auto& frame = plan.frame;
    const auto& color = plan.color;
    for (const uint8_t visible : frame.statics)
        std::printf("static %u\n", static_cast<unsigned>(visible));
    for (const uint8_t visible : frame.objects)
        std::printf("object %u\n", static_cast<unsigned>(visible));
    for (size_t view = 0; view < frame.shadows.size(); ++view)
    {
        for (size_t layout = 0; layout < frame.shadows[view].statics.size(); ++layout)
            for (const auto index : frame.shadows[view].statics[layout])
                std::printf("shadow static %zu %zu %u\n", view, layout, index);
        for (const auto& packet : frame.shadows[view].objects)
            std::printf("shadow object %zu %u %u\n", view, packet.objectIndex, packet.meshIndex);
    }
    const auto writeColor = [](const char* pass, const auto& packets)
    {
        for (const auto& [id, mesh, surface, transparency] : packets)
            std::printf("color %s %u %u %u %u\n", pass, id, mesh,
                static_cast<unsigned>(surface), static_cast<unsigned>(transparency));
    };
    writeColor("immediate", color.immediate);
    writeColor("deferred", color.deferred);
    std::printf("color stats %u %u %u %u %u %u\n", color.rigidVisible, color.rigidCulled,
        color.rigidSubmitted, color.animatedVisible, color.animatedCulled, color.animatedSubmitted);
#ifdef OGSR_SCENE_GEOMETRY_GATE
    for (const auto& packet : color.details)
    {
        std::printf("detail packet %u %u %u %u\n", packet.mesh, packet.first, packet.count, static_cast<unsigned>(packet.surface));
        for (const auto& value : packet.instances)
            std::printf("detail transform %.3f %.3f %.3f %.3f %.3f %.3f %.3f\n",
                value[0], value[1], value[2], value[3], value[4], value[5], value[6]);
    }
    std::printf("detail counters %u %u %u %u %u %u\n", color.detailMissingMaterial, color.detailCulled,
        color.detailVisible, color.detailBudget, color.detailSubmitted, color.detailDraws);
#endif
#ifdef OGSR_COLOR_GEOMETRY_GATE
    for (const auto& event : color.execution)
    {
        std::printf("execute %u", static_cast<uint32_t>(event.kind));
        for (const auto argument : event.arguments)
            std::printf(" %u", argument);
        for (const auto scalar : event.scalars)
            std::printf(" %.3f", scalar);
        std::puts("");
    }
    for (const auto& entry : color.deferredOrder)
        std::printf("deferred order %c %u %u %u %u %.3f\n", entry.kind, entry.id, entry.mesh,
            static_cast<uint32_t>(entry.surface), static_cast<uint32_t>(entry.transparency), entry.depth);
    std::printf("geometry counters %u %u %u %u %u\n", color.staticDraws, color.staticCulled,
        color.rigidDraws, color.animatedDraws, color.tracedDraws);
#endif
}

#ifdef OGSR_COLOR_GEOMETRY_GATE
void CheckGeometryColor(const char* mode)
{
    GameDx12StaticScene12 scene;
    scene.m_draws.clear();
    scene.m_shadowCasters = {};
    using Surface = SurfaceMode;
    using Material = TransparentMaterial;
    const auto addStatic = [&](uint32_t layout, uint32_t id, float x, Surface surface, Material material = Material::None)
    {
        auto& draw = scene.m_draws.emplace_back();
        draw.layout = layout;
        draw.visualId = id;
        draw.icount = id * 3;
        draw.shaderId = id + 100;
        draw.descriptor = id + 200;
        draw.center[0] = x;
        draw.surface = surface;
        draw.transparency = material;
    };
    addStatic(3, 30, 2, Surface::Opaque);
    addStatic(1, 10, 1, Surface::Cutout);
    addStatic(2, 20, -1, Surface::Opaque);
    addStatic(2, 21, 1, Surface::Opaque);
    addStatic(2, 22, 2, Surface::Translucent, Material::Glass);
    addStatic(1, 12, 2, Surface::Translucent, Material::Water);
    addStatic(3, 31, 2, Surface::Translucent, Material::Glass);
    addStatic(3, 32, 3, Surface::Translucent, Material::Water);
    addStatic(1, 13, 2, Surface::Translucent, Material::Water);
    addStatic(2, 23, 0, Surface::Cutout);
    addStatic(1, 14, 1, Surface::OverlayOpaque);

    scene.m_auxMeshes.push_back({Surface::Translucent, Material::Glass});
    for (size_t i = 0; i < scene.m_auxMeshes.size(); ++i)
        scene.m_auxMeshes[i].indices = 30 + static_cast<uint32_t>(i) * 3;
    auto frame = MakeFrame(scene);
    auto& animated = frame.objects[6];
    animated.skyHemi = 0.75f;
    animated.hemiCube[2] = 0.5f;
    animated.hemiValidity = 4;
    auto translucent = frame.objects.front();
    translucent.id = 200;
    translucent.firstMesh = static_cast<uint32_t>(frame.objectMeshes.size());
    translucent.meshCount = 2;
    translucent.center[0] = 2;
    frame.objects.push_back(translucent);
    frame.objectMeshes.insert(frame.objectMeshes.end(), {4, 6});
    const auto detailAt = [](float x) {
        gameaux12::DetailInstance detail;
        DirectX::XMStoreFloat4x4(&detail.world, DirectX::XMMatrixTranslation(x, 0, 0));
        detail.terrainNormal = {0.25f, 0.5f, 0.75f};
        detail.hemi = 0.875f;
        return detail;
    };
    frame.details = {{0, {detailAt(1), detailAt(-1), detailAt(2)}}, {1, {detailAt(3)}}, {99, {detailAt(1)}}};

    const auto plan = CapturePlan(scene, frame, mode);
    const auto& color = plan.color;
    const std::vector<ColorPacket> immediate{
        {101, 1, Surface::Cutout, {}}, {101, 0, Surface::Opaque, {}}, {101, 1, Surface::Cutout, {}},
        {107, 3, Surface::Cutout, {}}};
    Check(color.immediate == immediate && color.rigidDraws == 3 && color.animatedDraws == 1 &&
        color.tracedDraws == 3, "immediate geometry order, duplicates or object counters");
    Check(color.staticDraws == 4 && color.staticCulled == 1 &&
        color.staticSurfaces == std::vector<Surface>({Surface::Cutout, Surface::Opaque, Surface::Cutout, Surface::Opaque}),
        "static surface grouping and visibility");
    const std::vector<DeferredIdentity> deferred{
        {'s', 14, 0, Surface::OverlayOpaque, Material::None, 1.5f}, {'o', 105, 5, Surface::OverlayOpaque, Material::None, 0.5f},
        {'o', 101, 2, Surface::OverlayBlend, Material::None, 1.5f},
        {'s', 32, 0, Surface::Translucent, Material::Water, 3.5f},
        {'s', 12, 0, Surface::Translucent, Material::Water, 2.5f}, {'s', 13, 0, Surface::Translucent, Material::Water, 2.5f},
        {'o', 200, 4, Surface::Translucent, Material::Water, 2.5f}, {'o', 105, 4, Surface::Translucent, Material::Water, 0.5f},
        {'s', 22, 0, Surface::Translucent, Material::Glass, 2.5f}, {'s', 31, 0, Surface::Translucent, Material::Glass, 2.5f},
        {'o', 200, 6, Surface::Translucent, Material::Glass, 2.5f}};
    Check(color.deferredOrder == deferred, "deferred material group, clip.w ordering or stable ties");
    const std::vector<DetailPacket> details{
        {0, 3, 2, Surface::Cutout, {{1, 0, 0, .25f, .5f, .75f, .875f}, {2, 0, 0, .25f, .5f, .75f, .875f}}},
        {1, 5, 1, Surface::Cutout, {{3, 0, 0, .25f, .5f, .75f, .875f}}}};
    Check(color.details == details && color.detailCulled == 1 && color.detailMissingMaterial == 1 &&
        color.detailVisible == 3 && color.detailSubmitted == 3 && color.detailDraws == 2 && color.detailBudget == 0,
        "detail instance range, transforms or counters");

    using Kind = ColorEventKind;
    std::vector<uint32_t> staticIds, psos;
    std::vector<ColorEvent> aux;
    for (size_t i = 0; i < color.execution.size(); ++i)
    {
        const auto& event = color.execution[i];
        if (event.kind == Kind::Bind)
            psos.push_back(event.arguments[2]);
        if (event.kind == Kind::Static || event.kind == Kind::Aux)
            Check(i > 0 && color.execution[i - 1].kind == Kind::Bind, "draw preceded its PSO binding");
        if (event.kind == Kind::Static)
        {
            staticIds.push_back(event.arguments[0]);
            Check(event.arguments[1] == event.arguments[0] * 3 && event.arguments[3] == event.arguments[0] + 200 &&
                event.arguments[4] == event.arguments[0] + 100, "static geometry draw inputs");
        }
        if (event.kind == Kind::Aux)
            aux.push_back(event);
    }
    Check(staticIds == std::vector<uint32_t>({10, 21, 23, 30}) &&
        psos == std::vector<uint32_t>({1, 4, 3, 4, 5, 5, 5, 5, 6, 6}), "layout order or regular PSO selection");
    Check(aux.size() == 6 && aux[0].arguments == std::array<uint32_t, 9>{101, 1, 33, 0, 1, 2, 0, 0, 0} &&
        aux[3] == ColorEvent{Kind::Aux, {107, 3, 39, 1, 1, 2, 0, 1, 4}, {.75f, 0, 0, .5f}} &&
        aux[4].arguments == std::array<uint32_t, 9>{0, 0, 30, 3, 2, 2, 1, 0, 0} &&
        aux[5].arguments == std::array<uint32_t, 9>{1, 1, 33, 5, 1, 2, 1, 0, 0},
        "auxiliary index count, pose offset, material, hemi or detail bindings");
    PrintPackets("geometry-color", plan);
}
#endif

#ifdef OGSR_SCENE_GEOMETRY_GATE
void CheckSceneGeometry(const char* mode)
{
    GameDx12StaticScene12 scene;
    auto frame = MakeFrame(scene);
    const auto detailAt = [](float x)
    {
        gameaux12::DetailInstance result;
        DirectX::XMStoreFloat4x4(&result.world, DirectX::XMMatrixTranslation(x, 0, 0));
        result.terrainNormal = {0.25f, 0.5f, 0.75f};
        result.hemi = 0.875f;
        return result;
    };
    frame.details = {{0, {detailAt(1), detailAt(-1)}}, {99, {detailAt(1)}},
        {3, {detailAt(1)}}, {1, {}}};

    const auto capture = [&](const char* scenario, const gameaux12::Frame& geometry, bool valid)
    {
        auto plan = CapturePlan(scene, geometry, mode);
        Check(scene.geometryValid == valid && scene.geometryTrace == geometry.traceId,
            "geometry validity or raw trace selector differs");
        std::printf("scene %s %llu %llu %llu %llu %u %u\n", scenario,
            static_cast<unsigned long long>(scene.LevelSession()), static_cast<unsigned long long>(scene.LevelEpoch()),
            static_cast<unsigned long long>(scene.Generation()), static_cast<unsigned long long>(scene.geometryFrame),
            static_cast<unsigned>(valid), scene.geometryTrace);
        PrintPackets(scenario, plan);
        return plan;
    };

    const auto positive = capture("scene-valid", frame, true);
    const auto& color = positive.color;
    const std::vector<DetailPacket> details{{0, 3, 1, SurfaceMode::Cutout,
        {{1.0f, 0.0f, 0.0f, 0.25f, 0.5f, 0.75f, 0.875f}}}};
    Check(color.details == details && color.detailMissingMaterial == 2 && color.detailCulled == 1 &&
        color.detailVisible == 1 && color.detailBudget == 0 && color.detailSubmitted == 1 && color.detailDraws == 1,
        "detail membership, GPU transform encoding, offsets or counters differ");
    Check(positive.objectRanges[7].state == ObjectRangeState::Valid && positive.objectRanges[7].parts.empty() &&
        positive.objectRanges[8].state == ObjectRangeState::InvalidMeshRange &&
        positive.objectRanges[9].state == ObjectRangeState::InvalidPoseRange, "object range validity in scene");
    using Packet = GameDx12StaticScene12::ShadowObjectPacket;
    const std::vector<Packet> shadowOnly{{1, 3}, {5, 0}};
    Check(positive.frame.objects[1] == 0 && positive.frame.objects[5] == 0 &&
        positive.frame.shadows[8].objects == shadowOnly, "camera invisibility rejected a shadow caster");

    scene.separateCamera = true;
    const auto separate = capture("scene-independent-frusta", frame, true);
    scene.separateCamera = false;
    Check(separate.color == positive.color && separate.frame.objects == positive.frame.objects &&
        separate.frame.shadows[0].objects.empty() && separate.frame.shadows[8].objects == shadowOnly,
        "shadow visibility changed camera geometry or reused a camera mask");

    const auto checkNoAux = [&](const CapturedPlan& plan)
    {
        Check(plan.frame.statics == positive.frame.statics && plan.frame.objects.empty() &&
            plan.color == ColorPlan{} && plan.objectRanges.empty() && plan.seedRanges.empty() && plan.seedPackets.empty(),
            "invalid or empty scene changed static masks or produced auxiliary geometry");
        for (size_t projection = 0; projection < plan.frame.shadows.size(); ++projection)
            Check(plan.frame.shadows[projection].statics == positive.frame.shadows[projection].statics &&
                plan.frame.shadows[projection].objects.empty(), "invalid or empty scene changed static or dynamic shadow packets");
    };
    struct StaleCase { const char* name; uint64_t gameaux12::Frame::*field; };
    const std::array staleCases{StaleCase{"stale-session", &gameaux12::Frame::session},
        StaleCase{"stale-epoch", &gameaux12::Frame::epoch}, StaleCase{"stale-generation", &gameaux12::Frame::registryGeneration}};
    for (const auto& test : staleCases)
    {
        auto stale = frame;
        ++(stale.*test.field);
        checkNoAux(capture(test.name, stale, false));
    }

    ++scene.levelSession;
    ++scene.levelEpoch;
    ++scene.registryGeneration;
    ++scene.geometryFrame;
    checkNoAux(capture("before-republication", frame, false));
    frame.session = scene.LevelSession();
    frame.epoch = scene.LevelEpoch();
    frame.registryGeneration = scene.Generation();
    Check(capture("republished", frame, true) == positive, "new owner identity did not restore identical packets");

    frame.objects.clear();
    frame.objectMeshes.clear();
    frame.poses.clear();
    frame.details.clear();
    checkNoAux(capture("empty-aux", frame, true));

    scene.m_draws.clear();
    scene.m_shadowCasters = {};
    const auto empty = capture("empty-scene", frame, true);
    Check(empty.frame.statics.empty() && empty.frame.objects.empty() && empty.color == ColorPlan{} &&
        std::ranges::all_of(empty.frame.shadows, [](const auto& view)
        {
            return view.objects.empty() && std::ranges::all_of(view.statics, [](const auto& layout) { return layout.empty(); });
        }), "empty scene produced packets");
}
#endif

#ifdef OGSR_DYNAMIC_SHADOW_GATE
using ShadowPacket = GameDx12StaticScene12::ShadowObjectPacket;
constexpr uint32_t kDynamicPacketCap = 1u << 20;
constexpr uint32_t kSharedPartCount = kDynamicPacketCap / 2;

void CheckRepeatedPacketRange(std::span<const ShadowPacket> packets, uint32_t objectIndex)
{
    Check(packets.size() == kSharedPartCount, "shared range packet count");
    for (size_t i = 0; i < packets.size(); ++i)
        Check(packets[i] == ShadowPacket{objectIndex, static_cast<uint32_t>(i % 2)}, "shared range packet order");
}

void CheckExactCap(std::span<const ShadowPacket> packets)
{
    Check(packets.size() == kDynamicPacketCap, "dynamic packet cap boundary");
    CheckRepeatedPacketRange(packets.first(kSharedPartCount), 0);
    CheckRepeatedPacketRange(packets.last(kSharedPartCount), 1);
}

gameaux12::Frame MakeOverlappingFrame(const GameDx12StaticScene12& scene)
{
    auto frame = MakeFrame(scene);
    frame.objects.resize(2, frame.objects.front());
    frame.objects.back() = frame.objects.front();
    frame.objects.back().id = 102;
    for (auto& object : frame.objects)
        object.meshCount = kSharedPartCount;
    frame.objectMeshes.resize(kSharedPartCount);
    for (uint32_t i = 0; i < kSharedPartCount; ++i)
        frame.objectMeshes[i] = i % 2;
    return frame;
}

void CheckDynamicShadows(const char* mode)
{
    const bool verify = std::strcmp(mode, "verify") == 0;
    GameDx12StaticScene12 scene;
    const auto fixtureFrame = MakeFrame(scene);
    GameDx12StaticScene12 emptyScene;
    emptyScene.m_draws.clear();
    emptyScene.m_shadowCasters = {};
    auto empty = MakeFrame(emptyScene);
    empty.objects.clear();
    empty.objectMeshes.clear();
    empty.poses.clear();
    for (const bool seed : {false, true})
    {
        Check(emptyScene.Run(empty, seed, mode, true) && emptyScene.preparedViewReady,
            "empty scene did not reach the shadow view consumer");
        Check(emptyScene.m_preparedFrame.shadows.size() == 10 &&
            std::ranges::all_of(emptyScene.m_preparedFrame.shadows, [](const auto& view) { return view.objects.empty(); }),
            "empty scene produced dynamic packets");
        Check(!seed || (emptyScene.m_shadowObjectRanges.empty() && emptyScene.m_shadowObjectPackets.empty()),
            "empty scene produced seed packets");
        std::printf("dynamic empty %u\n", static_cast<unsigned>(seed));

        Check(scene.Run(fixtureFrame, seed, mode, true) && scene.preparedViewReady,
            "normal scene did not reach the shadow view consumer");
        const auto& shadows = scene.m_preparedFrame.shadows;
        const std::vector<ShadowPacket> expectedPositive{{0, 1}, {0, 0}, {0, 1}, {6, 3}};
        const std::vector<ShadowPacket> expectedNegative{{1, 3}, {5, 0}};
        Check(shadows.size() == 10 && shadows[0].objects == expectedPositive && shadows[8].objects == expectedNegative,
            "normal scene dynamic caster membership or order");
        for (size_t projection = 0; projection < shadows.size(); ++projection)
        {
            const auto& packets = shadows[projection].objects;
            if (projection != 0 && projection != 8)
                Check(packets.empty(), "dynamic disabled or absent projection produced packets");
            for (const auto& packet : packets)
                std::printf("dynamic packet %u %zu %u %u\n", static_cast<unsigned>(seed), projection,
                    packet.objectIndex, packet.meshIndex);
        }
        if (seed)
        {
            const std::vector<std::pair<size_t, size_t>> expectedRanges{
                {0, 3}, {3, 4}, {4, 4}, {4, 4}, {4, 4}, {4, 5}, {5, 6}, {6, 6}, {6, 6}, {6, 6}};
            Check(scene.m_shadowObjectRanges == expectedRanges, "normal scene seed offsets");
        }

        auto overlap = MakeOverlappingFrame(scene);
        Check(scene.Run(overlap, seed, mode, true) && scene.preparedViewReady, "exact dynamic cap was rejected");
        CheckExactCap(scene.m_preparedFrame.shadows[0].objects);
        Check(scene.m_preparedFrame.shadows[8].objects.empty() && scene.m_preparedFrame.shadows[9].objects.empty(),
            "exact cap leaked into another projection");
        std::printf("dynamic exact-cap %u %u\n", static_cast<unsigned>(seed), kDynamicPacketCap);

        auto extra = overlap.objects.front();
        extra.id = 103;
        extra.firstMesh = 1;
        extra.meshCount = 1;
        overlap.objects.push_back(extra);
        const bool accepted = scene.Run(overlap, seed, mode, true);
        Check(!scene.preparedViewReady, "overflow published a partially prepared view");
        if (verify)
            Check(!accepted && scene.preparationFailure == "GR native verify failed; no partial frame submitted",
                "Verify did not abort the frame after dynamic packet overflow");
        else
            Check(accepted && scene.preparationMode && std::strcmp(scene.preparationMode, "static-serial-fallback") == 0,
                "serial or parallel overflow did not select the existing legacy fallback");
        CheckExactCap(scene.m_preparedFrame.shadows[0].objects);
        std::printf("dynamic overflow %u %u unpublished\n", static_cast<unsigned>(seed), kDynamicPacketCap + 1);

        // Больше cap в общем seed storage, но обе видимые проекции укладываются в cap.
        overlap.objects[1].center[0] = overlap.objects[2].center[0] = -1.0f;
        Check(scene.Run(overlap, seed, mode, true) && scene.preparedViewReady, "split projections were rejected");
        CheckRepeatedPacketRange(scene.m_preparedFrame.shadows[0].objects, 0);
        const auto& split = scene.m_preparedFrame.shadows[8].objects;
        Check(split.size() == kSharedPartCount + 1 && split.back() == ShadowPacket{2, 1}, "split projection tail");
        CheckRepeatedPacketRange(std::span(split).first(kSharedPartCount), 1);
        Check(scene.m_preparedFrame.shadows[9].objects.empty(), "split projection reached a dynamic-disabled pass");
        if (seed)
        {
            const std::vector<std::pair<size_t, size_t>> ranges{
                {0, kSharedPartCount}, {kSharedPartCount, kDynamicPacketCap}, {kDynamicPacketCap, kDynamicPacketCap + 1}};
            Check(scene.m_shadowObjectRanges == ranges, "overlapping object ranges did not produce exact seed ranges");
            Check(scene.m_shadowObjectPackets.size() == kDynamicPacketCap + 1 &&
                scene.m_shadowObjectPackets.back() == ShadowPacket{2, 1}, "overlapping seed packet tail");
            CheckExactCap(std::span(scene.m_shadowObjectPackets).first(kDynamicPacketCap));
        }
        std::printf("dynamic split %u %u %u %u\n", static_cast<unsigned>(seed), kSharedPartCount,
            kSharedPartCount + 1, kDynamicPacketCap + 1);
    }
}
#endif

#ifdef OGSR_STATIC_SHADOW_GATE
using ShadowNode = GameDx12StaticScene12::ShadowCasterNode;
using ShadowTree = GameDx12StaticScene12::ShadowCasterTree;
using StaticPackets = std::array<std::vector<uint32_t>, 2>;

ShadowNode MakeShadowNode(float minimum, float maximum, uint32_t first, uint32_t count,
    uint32_t left = 0, uint32_t right = 0)
{
    ShadowNode node;
    node.minimum[0] = minimum;
    node.maximum[0] = maximum;
    node.first = first;
    node.count = count;
    node.left = left;
    node.right = right;
    return node;
}

void CheckStaticPackets(const GameDx12StaticScene12& scene)
{
    const StaticPackets positive{{{4, 3, 2}, {2, 4}}};
    const StaticPackets negative{{{0, 2, 5}, {1, 2}}};
    const StaticPackets empty{};
    const auto& views = scene.m_preparedFrame.shadows;
    Check(views.size() == 10, "static fixture projection range");
    for (size_t projection = 0; projection < views.size(); ++projection)
    {
        const auto& expected = projection == 0 ? positive : (projection >= 8 ? negative : empty);
        Check(views[projection].statics == expected, "static shadow projection membership, layout or DFS order");
        for (size_t layout = 0; layout < expected.size(); ++layout)
            for (const auto draw : views[projection].statics[layout])
                std::printf("static packet %zu %zu %u\n", projection, layout, draw);
    }
}

ShadowTree MakeDeepShadowTree(uint32_t depth)
{
    ShadowTree tree;
    tree.draws = {0};
    for (uint32_t node = 0; node < depth; ++node)
        tree.nodes.push_back(MakeShadowNode(1, 1, 0, 0, depth + 1, node + 1));
    tree.nodes.push_back(MakeShadowNode(1, 1, 0, 1));
    tree.nodes.push_back(MakeShadowNode(1, 1, 0, 1));
    return tree;
}

void CheckStaticShadows(const char* mode)
{
    GameDx12StaticScene12 scene;
    scene.m_draws = {{{-2, 0, 0}}, {{-1, 0, 0}}, {{0, 0, 0}}, {{1, 0, 0}}, {{2, 0, 0}}, {{-3, 0, 0}}};
    scene.m_shadowCasters[0] = {{4, 3, 0, 2, 5},
        {MakeShadowNode(-3, 2, 0, 0, 1, 2), MakeShadowNode(1, 2, 0, 2),
            MakeShadowNode(-3, 0, 0, 0, 3, 4), MakeShadowNode(-2, 0, 2, 2),
            MakeShadowNode(-3, -3, 4, 1)}, false};
    scene.m_shadowCasters[1] = {{1, 2, 4}, {MakeShadowNode(-1, 2, 0, 3)}, false};
    const auto frame = MakeFrame(scene);
    struct MaskCase { bool verified, seed; unsigned mxcsr; };
    const std::array cases{
        MaskCase{true, true, 0}, MaskCase{false, true, 0}, MaskCase{true, false, 0},
        MaskCase{true, true, 0x8000}, MaskCase{true, true, 0x0040}, MaskCase{true, true, 0x2000}};
    for (const auto& test : cases)
    {
        for (auto& tree : scene.m_shadowCasters)
            tree.boundsVerified = test.verified;
        scene.shadowMxcsr = test.mxcsr;
        maskReductions = 0;
        foldedMasks = 0;
        Check(scene.Run(frame, test.seed, mode, true) && scene.preparedViewReady, "static preparation did not reach consumer");
        const bool allowMask = test.verified && test.seed && test.mxcsr == 0;
        Check(allowMask ? maskReductions > foldedMasks && foldedMasks > 0 : maskReductions == 0,
            "static mask did not preserve verified bounds, folded/residual cases or executing-thread MXCSR");
        std::printf("static mask %u %u %04x %u\n", static_cast<unsigned>(test.verified),
            static_cast<unsigned>(test.seed), test.mxcsr, static_cast<unsigned>(allowMask));
        CheckStaticPackets(scene);
    }

    scene.shadowMxcsr = 0;
    scene.m_draws = {{{1, 0, 0}}};
    scene.m_shadowCasters = {};
    const auto faultFrame = MakeFrame(scene);
    scene.m_shadowCasters[0] = MakeDeepShadowTree(32);
    Check(scene.Run(faultFrame, true, mode, true) && scene.preparedViewReady, "depth 32 rejected");
    Check(scene.m_preparedFrame.shadows[0].statics[0] == std::vector<uint32_t>(33, 0),
        "depth 32 leaf and DFS prefixes");
    std::puts("static depth 32 accepted");

    if (std::strcmp(mode, "verify") != 0)
        return;
    const auto checkRejection = [&](const char* name, const char* reason, size_t prefix)
    {
        Check(!scene.Run(faultFrame, true, mode, true) && !scene.preparedViewReady &&
            scene.preparationFailure == "GR native verify failed; no partial frame submitted" &&
            scene.workerFailure == reason, "Verify did not preserve the static failure reason and abort");
        Check(scene.m_preparedFrame.shadows[0].statics[0] == std::vector<uint32_t>(prefix, 0),
            "fault fixture did not prepare the expected private prefix before aborting");
        std::printf("static rejected %s: %s, prefix %zu unpublished\n", name, reason, prefix);
    };

    auto& tree = scene.m_shadowCasters[0];
    const ShadowTree twoLeaves{{0, 0},
        {MakeShadowNode(1, 1, 0, 0, 1, 2), MakeShadowNode(1, 1, 0, 1), MakeShadowNode(1, 1, 1, 1)}, true};
    tree = twoLeaves;
    tree.nodes[0].right = 99;
    checkRejection("child", "invalid shadow BVH child", 1);
    tree = twoLeaves;
    tree.nodes[2].first = UINT32_MAX;
    checkRejection("leaf-first", "invalid shadow BVH leaf", 1);
    tree = twoLeaves;
    tree.nodes[2].count = UINT32_MAX;
    checkRejection("leaf-count", "invalid shadow BVH leaf", 1);
    tree = twoLeaves;
    tree.draws[1] = UINT32_MAX;
    checkRejection("handle", "invalid static shadow handle", 1);
    tree = MakeDeepShadowTree(33);
    checkRejection("depth-33", "invalid shadow BVH child", 32);
}
#endif
}

int main(int argc, char** argv)
{
    try
    {
        Check(argc == 2 && _putenv_s("OGSR_DX12_GAME_GR", argv[1]) == 0 &&
            _putenv_s("OGSR_DX12_GAME_GR_GRAIN", "32") == 0, "configure fixture GR");
#if defined(OGSR_COLOR_GEOMETRY_GATE)
        Check(_putenv_s("OGSR_DX12_GAME_TRANSPARENCY", "1") == 0, "configure deferred transparency");
        CheckGeometryColor(argv[1]);
        g_j2aJobs.Shutdown();
        std::puts("PASS native geometry color parity");
#elif defined(OGSR_SCENE_GEOMETRY_GATE)
        CheckSceneGeometry(argv[1]);
        g_j2aJobs.Shutdown();
        std::puts("PASS native scene geometry parity");
#elif defined(OGSR_STATIC_SHADOW_GATE)
        CheckStaticShadows(argv[1]);
        g_j2aJobs.Shutdown();
        std::puts("PASS native static shadow view parity");
#elif defined(OGSR_DYNAMIC_SHADOW_GATE)
        CheckDynamicShadows(argv[1]);
        g_j2aJobs.Shutdown();
        std::puts("PASS native dynamic shadow view parity");
#else
        GameDx12StaticScene12 scene;
        const auto frame = MakeFrame(scene);
        const auto actual = CapturePlan(scene, frame, argv[1]);
        using Range = ObjectRangeState;
        using Part = MeshPartState;
        const std::vector<ObjectRange> expectedRanges{
            {Range::Valid, 0, {{1, Part::Caster}, {0, Part::Caster}, {1, Part::Caster},
                {2, Part::ColorOnly}, {99, Part::InvalidHandle}, {3, Part::SkinMismatch}}},
            {Range::Valid, 6, {{3, Part::Caster}, {0, Part::SkinMismatch}}},
            {Range::InvalidGeneration},
            {Range::Valid, 9, {{99, Part::InvalidHandle}, {3, Part::SkinMismatch}}},
            {Range::Valid, 11, {{4, Part::ColorOnly}, {5, Part::ColorOnly}}},
            {Range::Valid, 13, {{0, Part::Caster}}},
            {Range::Valid, 14, {{3, Part::Caster}}},
            {Range::Valid, 15},
            {Range::InvalidMeshRange},
            {Range::InvalidPoseRange},
        };
        const std::vector<std::pair<size_t, size_t>> expectedSeedRanges{
            {0, 3}, {3, 4}, {4, 4}, {4, 4}, {4, 4}, {4, 5}, {5, 6}, {6, 6}, {6, 6}, {6, 6}};
        const std::vector<GameDx12StaticScene12::ShadowObjectPacket> expectedSeedPackets{
            {0, 1}, {0, 0}, {0, 1}, {1, 3}, {5, 0}, {6, 3}};
        Check(actual.objectRanges == expectedRanges, "object ranges or mesh rejection reasons differ");
        Check(actual.seedRanges == expectedSeedRanges && actual.seedPackets == expectedSeedPackets,
            "shadow seed ranges, membership or order");

        GameDx12StaticScene12::FramePreparation expected;
        expected.statics = {0, 1, 1, 0};
        expected.objects = {1, 0, 1, 1, 1, 0, 1, 1, 1, 1};
        expected.shadows.resize(10);
        expected.shadows[0].statics[0] = {2, 1};
        expected.shadows[0].objects = {{0, 1}, {0, 0}, {0, 1}, {6, 3}};
        expected.shadows[8].statics[0] = expected.shadows[9].statics[0] = {2, 0};
        expected.shadows[8].statics[1] = expected.shadows[9].statics[1] = {3};
        expected.shadows[8].objects = {{1, 3}, {5, 0}};
        Check(actual.frame == expected, "shadow packet membership or order");
        auto swapped = actual.frame;
        std::swap(swapped.shadows[0].objects[0], swapped.shadows[0].objects[1]);
        Check(!(swapped == expected), "oracle missed reordered shadow packet");

        const ColorPlan expectedColor{
            {{101, 1, SurfaceMode::Cutout, {}}, {101, 0, SurfaceMode::Opaque, {}},
                {101, 1, SurfaceMode::Cutout, {}}, {107, 3, SurfaceMode::Cutout, {}}},
            {{105, 5, SurfaceMode::OverlayOpaque, {}}, {101, 2, SurfaceMode::OverlayBlend, {}},
                {105, 4, SurfaceMode::Translucent, TransparentMaterial::Water}},
            3, 1, 2, 1, 1, 1};
        Check(actual.color == expectedColor, "color packet visibility, membership, classification or order");
        PrintPackets("compatible-bones", actual);

        // Тот же skinned mesh и диапазон частей. Меняется только число костей объекта.
        auto insufficientBones = frame;
        insufficientBones.objects[6].boneCount = 1;
        auto expectedNegative = actual;
        expectedNegative.objectRanges[6].parts[0].second = Part::InsufficientBones;
        for (size_t index = 6; index < expectedNegative.seedRanges.size(); ++index)
            expectedNegative.seedRanges[index] = {5, 5};
        expectedNegative.seedPackets.pop_back();
        expectedNegative.frame.shadows[0].objects.pop_back();
        expectedNegative.color.immediate.pop_back();
        --expectedNegative.color.animatedSubmitted;
        const auto negative = CapturePlan(scene, insufficientBones, argv[1]);
        Check(negative == expectedNegative, "same-skin mesh with insufficient bones changed unrelated decisions");
        PrintPackets("insufficient-bones", negative);

        for (auto field : {&gameaux12::Frame::session, &gameaux12::Frame::epoch, &gameaux12::Frame::registryGeneration})
        {
            auto stale = frame;
            ++(stale.*field);
            Check(scene.Run(stale, true, argv[1]), "native stale preparation");
            Check(scene.m_preparedFrame.objects.empty() && scene.color == ColorPlan{} &&
                scene.objectRanges.empty() && scene.m_shadowObjectRanges.empty() && scene.m_shadowObjectPackets.empty(),
                "stale object snapshot");
            for (const auto& view : scene.m_preparedFrame.shadows)
                Check(view.objects.empty(), "stale snapshot produced caster packets");
        }
        g_j2aJobs.Shutdown();
        std::puts("PASS native object color and shadow packet parity");
#endif
        return 0;
    }
    catch (const std::exception& error)
    {
        std::fprintf(stderr, "FAIL: %s\n", error.what());
        return 1;
    }
}
