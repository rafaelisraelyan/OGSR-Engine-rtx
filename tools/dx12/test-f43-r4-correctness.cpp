#define OGSR_ENABLE_EXPERIMENTAL_DX12_GAME_BRIDGE
#define OGSR_DX12_LIGHTTRACK_POLICY_ONLY

#include "EngineFrameTelemetry.h"
#include "GameDx12DetailShadowDraws.h"
#include "GameDx12Lighting.h"
#include "GameDx12LevelDetails.h"
#include "GameDx12PresentationPolicy.h"
#include "GameDx12RigidModel.h"
#include "GameDx12ShadowCullMask.h"
#include "GameDx12ShadowFilter.h"
#include "GameDx12SunCascades.h"
#include "LightTrack.h"
#include "gr/jobs/JobGroup.h"
#include "gr/jobs/JobSystem.h"

#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <exception>
#include <fstream>
#include <limits>
#include <stdexcept>

using u16 = uint16_t;
using Clock = std::chrono::steady_clock;
using namespace DirectX;

void Msg(const char* format, ...)
{
    va_list args;
    va_start(args, format);
    std::vprintf(format, args);
    va_end(args);
    std::putchar('\n');
}

struct Fvector { float x, y, z; };
struct Fmatrix
{
    float m[4][4]{};
    void mul_43(const Fmatrix& a, const Fmatrix& b)
    {
        XMFLOAT4X4 left, right, product;
        std::memcpy(&left, a.m, sizeof(left));
        std::memcpy(&right, b.m, sizeof(right));
        XMStoreFloat4x4(&product, XMLoadFloat4x4(&right) * XMLoadFloat4x4(&left));
        std::memcpy(m, &product, sizeof(m));
    }
};
Fmatrix Translation(float x)
{
    Fmatrix value;
    for (size_t i = 0; i < 4; ++i)
        value.m[i][i] = 1.0f;
    value.m[3][0] = x;
    return value;
}

struct shared_str
{
    const char* text = "";
    const char* c_str() const { return text; }
    const char* operator*() const { return *text ? text : nullptr; }
    bool operator==(const shared_str& other) const { return std::strcmp(text, other.text) == 0; }
};
struct Skeleton
{
    uint32_t bones = 1;
    Fmatrix pose = Translation(5.0f);
    uint32_t LL_BoneCount() const { return bones; }
    uint64_t RigidVisibleChildMask() const { return 1; }
    void CalculateBones(bool) {}
    const Fmatrix& LL_GetTransform_R(u16) const { return pose; }
};
enum { MT_SKELETON_RIGID, MT_SKELETON_ANIM };
class IRenderVisual
{
public:
    Skeleton* skeleton = nullptr;
    bool skinned = false;
    shared_str debugName;
    Skeleton* dcast_PKinematics() { return skeleton; }
    uint32_t getType() const { return skinned ? MT_SKELETON_ANIM : MT_SKELETON_RIGID; }
    shared_str getDebugName() const { return debugName; }
};
struct CObject;
struct ROS { virtual ~ROS() = default; };
struct CROS_impl : ROS
{
    void Dx12HemiCube(dx12_sky_hemi::Dx12HemiCube&) const {}
    float Dx12SkyHemi() const { return 0.0f; }
    bool NeedsDx12SkyHemi(Fvector) const { return false; }
    uint32_t Dx12SkyRemainingRays(Fvector) const { return 0; }
    bool Dx12SkyHasCompleted() const { return false; }
    bool HasDx12SkyMoved(Fvector) const { return false; }
    auto Dx12Validity() const { return dx12_sky_hemi::Dx12HemiValidity::Unknown; }
    void SampleDx12SkyHemi(Fvector, CObject*, CObject&, uint32_t) {}
};
struct CObject
{
    uint16_t id;
    IRenderVisual* visual;
    shared_str name;
    Fmatrix world = Translation(0.0f);
    struct { ::ROS* pROS = nullptr; bool pROS_Allowed = false; } renderable;
    uint16_t ID() const { return id; }
    uint64_t Dx12Generation() const { return 1; }
    IRenderVisual* Visual() const { return visual; }
    shared_str cNameVisual() const { return name; }
    const char* cNameSect_str() const { return "fixture"; }
    const Fmatrix& XFORM() const { return world; }
    void Center(Fvector& center) const { center = {}; }
    float Radius() const { return 0.25f; }
    bool getDestroy() const { return false; }
    bool GetTmpPreDestroy() const { return false; }
    bool getVisible() const { return true; }
    bool H_Parent() const { return false; }
    void MakeMeCrow() {}
    ::ROS* ROS() { return renderable.pROS; }
};
struct IGame_Level
{
    struct ObjectList
    {
        std::vector<CObject*> objects;
        uint32_t o_count() const { return static_cast<uint32_t>(objects.size()); }
        CObject* o_get_by_iterator(uint32_t index) { return objects[index]; }
        CObject* net_Find(u16) const { return nullptr; }
    } Objects;
};
constexpr bool TRUE = true;
constexpr float CROW_RADIUS2 = 40.0f;

struct GameDx12StaticSceneOwner12 {};
struct GameDx12NativeFrame12 { struct Recording { uint32_t slot, width, height; }; };
class GameDx12StaticScene12
{
public:
#include "sun-frame.inc"
    struct AuxStats {};
    uint64_t LevelSession() const { return session; }
    uint64_t LevelEpoch() const { return epoch; }
    uint64_t Generation() const { return generation; }
    size_t AuxMeshCount() const { return meshes; }
    uint64_t TextureFootprintBytes(std::span<const uint32_t>) const { return 0; }
    bool RegisterMeshes(const GameDx12StaticSceneOwner12&, std::span<const gameaux12::Mesh* const> sources,
        std::vector<uint32_t>& handles, std::string& reason)
    {
        if (reject)
        {
            reason = "fixture_register_failure";
            return false;
        }
        for (const auto* source : sources)
        {
            textures.push_back(source->texture);
            handles.push_back(static_cast<uint32_t>(meshes++));
        }
        return true;
    }
    uint64_t session = 1, epoch = 1, generation = 1;
    size_t meshes = 0;
    bool reject = false;
    std::vector<std::string> textures;
    bool m_sunShadow = true;
    struct ShadowPipelines { bool aux = true; } sunShadowPipelines;
    const ShadowPipelines& SunShadowPipelines() const { return sunShadowPipelines; }
    uint32_t m_sunShadowSlices = 3, m_sunShadowResolution = 2048;
};

#include "visuals-header.inc"

namespace
{
uint32_t fixtureBones = 1;
bool fixtureDetailSun = false;
uint32_t fixtureViewMode = 0, fixtureDistance = 160;
std::vector<gameaux12::DetailShadowRegion> collectedRegions;
bool fixtureMalformedCoverage = false;
constexpr gameaux12::DetailShadowBudget kDetailShadowBudget{};
struct SunSettings { uint32_t count, distance, biasMask; const char* profile; };
SunSettings SceneSunSettings() { return {3, fixtureDistance, 15, "test"}; }
bool SceneDetailSunShadowsRequested() { return fixtureDetailSun; }
bool SceneReceiverPlaneSunRequested() { return true; }
uint32_t SceneViewMode() { return fixtureViewMode; }
uint32_t SceneSunFilter() { return 0; }

gr::jobs::JobSystem g_j2aJobs;
bool EnsureJobs(std::string& reason)
{
    if (g_j2aJobs.IsInitialized())
        return true;
    gr::jobs::JobConfig config;
    config.backgroundWorkers = 2;
    if (g_j2aJobs.Initialize(config))
        return true;
    reason = "fixture GR initialization";
    return false;
}
double ElapsedMs(Clock::time_point start)
{
    return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}

gameaux12::Mesh MeshFor(std::string texture)
{
    gameaux12::Mesh model;
    model.texture = std::move(texture);
    model.vertices.resize(1);
    auto& vertex = model.vertices.front();
    vertex.position[0] = 2.0f;
    vertex.weights[0] = 1.0f;
    model.indices = {0};
    model.boneBounds.resize(1);
    gameaux12::ExpandBoneLocalBounds(model.boneBounds[0], vertex.position);
    return model;
}

void Check(bool passed, const char* message)
{
    if (!passed)
    {
        std::fprintf(stderr, "FAIL %s\n", message);
        std::exit(1);
    }
}
}

bool gameaux12::LevelDetails::Load(std::string&)
{
    m_models = {MeshFor("grass"), MeshFor("bush")};
    return true;
}

void gameaux12::LevelDetails::Collect(const float*, std::vector<std::vector<DetailInstance>>& instances, DetailStats&)
{
    instances.resize(2);
    for (size_t model = 0; model < instances.size(); ++model)
    {
        instances[model].assign(1, {});
        instances[model][0].world._41 = static_cast<float>(model + 1);
    }
}

void gameaux12::LevelDetails::CollectShadow(std::span<const DetailShadowRegion> regions,
    const DetailShadowBudget&, const float*, DetailShadowSnapshot& snapshot)
{
    collectedRegions.assign(regions.begin(), regions.end());
    snapshot.cascadeReadyMask = static_cast<uint32_t>((1u << regions.size()) - 1u);
    snapshot.spatialCompleteMask = snapshot.cascadeReadyMask;
    snapshot.cascadeCompleteMask = fixtureMalformedCoverage ? 0x80u : snapshot.spatialCompleteMask;
    snapshot.complete = true;
}

bool gameaux12::ReadSkeletalModel(const char* name, bool skinned, SkeletalModelSource& source, std::string&)
{
    source.boneCount = fixtureBones;
    source.parts = {{MeshFor(skinned ? std::string("skin:") + name : name), {}}};
    return true;
}

#include "sun-source.inc"
#include "gr-source.inc"
#include "visuals-source.inc"

void TestSun()
{
    GameDx12StaticScene12 scene;
    GameDx12NativeFrame12::Recording recording{1, 1920, 1080};
    const float eye[3]{10.0f, 3.0f, -4.0f};
    XMFLOAT4X4 viewProjection;
    XMStoreFloat4x4(&viewProjection, XMMatrixPerspectiveFovLH(1.1f, 16.0f / 9.0f, 0.1f, 300.0f));
    gamelight12::FrameSnapshot lighting;
    lighting.frame = 7;
    lighting.levelSession = scene.session;
    lighting.levelEpoch = scene.epoch;
    lighting.enabled = lighting.sunEnabled = lighting.shadowsEnabled = true;
    lighting.sunDirection = {0.3f, -0.8f, 0.5f};
    gameaux12::LevelDetails details;
    auto capture = [&] { return scene.CaptureSunFrame(recording, viewProjection, eye, lighting, &details); };

    Check(capture().plan.count == 3 && collectedRegions.empty(), "sun detail off: collection");
    fixtureDetailSun = true;
    lighting.sunEnabled = false;
    Check(!capture().details && collectedRegions.empty(), "sun night: collection");
    lighting.sunEnabled = true;
    lighting.shadowsEnabled = false;
    Check(!capture().details && collectedRegions.empty(), "sun shadow off: collection");
    lighting.shadowsEnabled = true;
    fixtureViewMode = 2;
    Check(!capture().details && collectedRegions.empty(), "sun view mode: collection");
    fixtureViewMode = 0;
    scene.sunShadowPipelines.aux = false;
    Check(!capture().details && collectedRegions.empty(), "sun pipeline missing: collection");
    scene.sunShadowPipelines.aux = true;

    auto checkRegions = [&](const auto& sun, uint32_t count, bool fitted)
    {
        Check(sun.fitted == fitted && sun.plan.count == count && sun.details &&
            collectedRegions.size() == count, "sun fitted/fallback publication");
        for (uint32_t i = 0; i < count; ++i)
        {
            gameaux12::DetailShadowRegion region{};
            Check(gameaux12::DetailCasterRegion(sun.plan.cascades[i].viewProjection, region) &&
                std::memcmp(&region, &collectedRegions[i], sizeof(region)) == 0, "sun exact region");
        }
    };
    checkRegions(capture(), 3, true);
    fixtureDistance = 1;
    checkRegions(capture(), 1, false);
    fixtureMalformedCoverage = true;
    Check(!capture().details, "sun malformed coverage");
    Msg("PASS sun flags, fitted/fallback, region identity, coverage mask");
}

void TestDetails()
{
    gameaux12::GameVisuals visuals;
    GameDx12StaticScene12 scene;
    IGame_Level level;
    const float eye[3]{};
    std::string reason;
    Check(visuals.Prepare(level, eye, scene, {}, reason), "details Prepare");
    const auto& groups = visuals.Snapshot().details;
    if (std::strcmp(std::getenv("OGSR_DX12_GAME_DETAILS"), "0") == 0)
    {
        Check(groups.empty() && scene.textures.empty(), "details disabled registry");
        Msg("PASS details disabled and no model registration");
        return;
    }
    Check(groups.size() == 2 && scene.textures == std::vector<std::string>{"grass", "bush"},
        "details independent registry");
    for (size_t i = 0; i < groups.size(); ++i)
        Check(groups[i].mesh == i && groups[i].transforms.size() == 1 &&
            groups[i].transforms[0].world._41 == static_cast<float>(i + 1), "details model/transform index");
    Msg("PASS independent detail registration and transform correspondence");
}

void TestModels()
{
    gameaux12::GameVisuals visuals;
    GameDx12StaticScene12 scene;
    IGame_Level level;
    Skeleton bones;
    IRenderVisual rigid{&bones, false, {}}, skin{&bones, true, {}};
    char name[16] = "shared";
    CObject a{1, &rigid, {name}}, b{2, &rigid, {"other"}}, c{3, &rigid, {"shared"}}, d{4, &skin, {"shared"}};
    level.Objects.objects = {&a, &b, &c, &d};
    const float eye[3]{};
    std::string reason;
    scene.reject = true;
    Check(!visuals.Prepare(level, eye, scene, {}, reason) && scene.meshes == 0, "models injected register failure");
    scene.reject = false;
    Check(visuals.Prepare(level, eye, scene, {}, reason), "models retry");
    const auto& frame = visuals.Snapshot();
    Check(frame.objects.size() == 4 && scene.meshes == 3, "models publish after retry");
    for (uint16_t i = 0; i < frame.objects.size(); ++i)
        Check(frame.objects[i].id == i + 1, "models level order");
    Check(frame.objects[0].visual == frame.objects[2].visual &&
        frame.objects[0].visual != frame.objects[3].visual, "models content and kind identity");
    Check(std::abs(frame.objects[3].center[0] - 7.0f) < 0.001f, "models animated bounds");
    const auto oldIdentity = frame.objects[0].visual;
    std::strcpy(name, "reused");
    Check(visuals.Prepare(level, eye, scene, {}, reason) && frame.objects[0].visual != oldIdentity &&
        scene.textures.back() == "reused", "models reused string address");
    ++scene.epoch;
    ++scene.generation;
    scene.meshes = 0;
    Check(visuals.Prepare(level, eye, scene, {}, reason) &&
        frame.registryGeneration == scene.generation && frame.objects.size() == 4, "models reset generation");
    Msg("PASS models repeat, failure/retry, kind, address reuse, bounds, generation");
}

void TestPoses()
{
    fixtureBones = gameaux12::kMaxBones;
    Skeleton good{fixtureBones, Translation(5.0f)};
    Skeleton bad{fixtureBones, Translation(std::numeric_limits<float>::quiet_NaN())};
    IRenderVisual goodVisual{&good, true, {}}, badVisual{&bad, true, {}};
    constexpr uint16_t capacity = gameaux12::kMaxFrameTransforms / gameaux12::kMaxBones;
    std::vector<CObject> objects;
    IGame_Level level;
    objects.reserve(capacity + 2);
    for (uint16_t i = 0; i < capacity + 2; ++i)
        objects.push_back({i, i >= capacity ? &goodVisual : &badVisual, {"skinned"}});
    for (auto& object : objects)
        level.Objects.objects.push_back(&object);
    gameaux12::GameVisuals visuals;
    GameDx12StaticScene12 scene;
    const float eye[3]{};
    std::string reason;
    Check(visuals.Prepare(level, eye, scene, {}, reason), "poses Prepare");
    const auto& frame = visuals.Snapshot();
    Check(frame.objects.size() == 2 && frame.poses.size() == 2 * fixtureBones &&
        frame.objectMeshes.size() == 2, "poses invalid capacity");
    for (size_t i = 0; i < frame.objects.size(); ++i)
    {
        const auto& object = frame.objects[i];
        Check(object.id == capacity + i && object.poseOffset == i * fixtureBones && object.firstMesh == i &&
            gameaux12::ObjectPoseRangeValid(object, frame.poses.size()) &&
            object.center[0] == 7.0f && frame.poses[object.poseOffset]._41 == 5.0f, "poses compact and bounds");
    }
    gameaux12::ObjectDraw invalid;
    invalid.poseOffset = UINT32_MAX;
    Check(!gameaux12::ObjectPoseRangeValid(invalid, frame.poses.size()), "poses invalid trace");

    const auto* originalObjects = frame.objects.data();
    const auto* originalPoses = frame.poses.data();
    const auto* originalHandles = frame.objectMeshes.data();
    const auto identityBefore = std::array{frame.session, frame.epoch, frame.registryGeneration};
    const auto traceBefore = frame.traceId;
    const auto handlesBefore = frame.objectMeshes;
    const auto poseCountBefore = frame.poses.size();
    std::vector<unsigned char> objectBytes(frame.objects.size() * sizeof(gameaux12::ObjectDraw));
    std::vector<unsigned char> poseBytes(poseCountBefore * sizeof(XMFLOAT4X4));
    std::memcpy(objectBytes.data(), originalObjects, objectBytes.size());
    std::memcpy(poseBytes.data(), originalPoses, poseBytes.size());
    for (const auto& object : frame.objects)
    {
        const auto range = gameaux12::ObjectPartsRange(object, frame.poses.size(), frame.objectMeshes);
        Check(range && range->size() == object.meshCount &&
            range->data() == originalHandles + object.firstMesh,
            "poses captured object part range borrows original handles");
    }

    constexpr uint32_t orderedHandles[] = {17, 4, 17, 23};
    constexpr uint32_t poseCount = 2 * gameaux12::kMaxBones;
    struct PartRangeCase
    {
        const char* name;
        uint64_t generation;
        uint32_t poseOffset, boneCount, firstMesh, meshCount;
        bool accepted;
    };
    const PartRangeCase cases[] = {
        {"poses original part order and duplicates", 1, 0, gameaux12::kMaxBones, 0, 4, true},
        {"poses interior part range", 1, 0, 1, 1, 2, true},
        {"poses exact final pose and mesh", 1, poseCount - 1, 1, 3, 1, true},
        {"poses valid empty at start", 1, 0, 1, 0, 0, true},
        {"poses valid empty at end", 1, 0, 1, 4, 0, true},
        {"poses zero generation", 0, 0, 1, 0, 1, false},
        {"poses zero bones", 1, 0, 0, 0, 1, false},
        {"poses too many bones", 1, 0, gameaux12::kMaxBones + 1, 0, 1, false},
        {"poses huge bone count", 1, 0, UINT32_MAX, 0, 1, false},
        {"poses offset at end with bones", 1, poseCount, 1, 0, 1, false},
        {"poses count past end", 1, poseCount - 1, 2, 0, 1, false},
        {"poses huge offset", 1, UINT32_MAX, 1, 0, 1, false},
        {"poses mesh offset at end with handles", 1, 0, 1, 4, 1, false},
        {"poses invalid empty past end", 1, 0, 1, 5, 0, false},
        {"poses mesh count past end", 1, 0, 1, 3, 2, false},
        {"poses huge first mesh", 1, 0, 1, UINT32_MAX, 1, false},
        {"poses huge mesh count", 1, 0, 1, 1, UINT32_MAX, false},
    };
    for (const auto& test : cases)
    {
        auto object = frame.objects.front();
        object.generation = test.generation;
        object.poseOffset = test.poseOffset;
        object.boneCount = test.boneCount;
        object.firstMesh = test.firstMesh;
        object.meshCount = test.meshCount;
        const auto range = gameaux12::ObjectPartsRange(object, poseCount, orderedHandles);
        Check(range.has_value() == test.accepted, test.name);
        if (range)
        {
            Check(range->size() == test.meshCount && range->data() == orderedHandles + test.firstMesh, test.name);
            for (size_t part = 0; part < range->size(); ++part)
                Check((*range)[part] == orderedHandles[test.firstMesh + part], test.name);
        }
    }

    auto empty = frame.objects.front();
    empty.firstMesh = 0;
    empty.meshCount = 0;
    const auto noParts = gameaux12::ObjectPartsRange(empty, frame.poses.size(), {});
    Check(noParts && noParts->empty(), "poses valid empty snapshot parts");
    empty.meshCount = 1;
    Check(!gameaux12::ObjectPartsRange(empty, frame.poses.size(), {}), "poses nonempty object with no parts");
    Check(!gameaux12::ObjectPartsRange(frame.objects.front(), 0, frame.objectMeshes), "poses empty pose snapshot");

    Check(frame.objects.data() == originalObjects && frame.poses.data() == originalPoses &&
        frame.objectMeshes.data() == originalHandles &&
        std::array{frame.session, frame.epoch, frame.registryGeneration} == identityBefore &&
        frame.traceId == traceBefore &&
        frame.objects.size() * sizeof(gameaux12::ObjectDraw) == objectBytes.size() &&
        frame.poses.size() == poseCountBefore && frame.objectMeshes == handlesBefore &&
        std::memcmp(frame.objects.data(), objectBytes.data(), objectBytes.size()) == 0 &&
        std::memcmp(frame.poses.data(), poseBytes.data(), poseBytes.size()) == 0,
        "poses part-range validation leaves captured inputs intact");
    Msg("PASS poses object parts range boundaries, handle order and snapshot integrity");
    Msg("PASS poses serial oracle ids=%u,%u bones=%zu poses_hash=%016llx center=%.3f",
        frame.objects[0].id, frame.objects[1].id, frame.poses.size(),
        static_cast<unsigned long long>(gameaux12::Hash(frame.poses)), frame.objects[0].center[0]);
}

void TestBounds()
{
    for (const float base : {0.0f, -1048550.0f, 1048550.0f})
    {
        for (const float density : {0.2f, 0.6f, 0.9f})
        {
            const float x = base - 0.001f - density / 1.7f;
            const float z = base - 0.001f + 2.0f + density / 1.7f;
            gameaux12::DetailPlacementBounds bounds;
            bounds.Include(x, z);
            const float eyeX = x - 29.9f, eyeZ = z;
            const float dx = eyeX - x;
            Check(gameaux12::EvaluateDetailGeometry(1, dx * dx, 1, 900, 1, 0, true).Eligible(),
                "detail oracle fixture");
            Check(bounds.InRange(eyeX, eyeZ, 900) && !bounds.InRange(x - 31, z, 900), "detail fade oracle");
        }
    }
    Msg("PASS detail placement extrema, jitter and rounding");
}

void TestTelemetry()
{
    using namespace ogsr_telemetry;
    Check(MatchesGpuPresent(12, 12) && !MatchesGpuPresent(12, 13) && !MatchesGpuPresent(0, 0),
        "telemetry GPU ID match");
    const std::array<double, 3> sorted{0.0, 2.0, 4.0};
    Check(TimingPercentile(sorted, 95) == 3.8 && TimingPercentile(sorted, -1) == 0 &&
        TimingPercentile(sorted, 101) == 0 && TimingPercentile(sorted, std::numeric_limits<double>::quiet_NaN()) == 0,
        "telemetry percentile range");
    auto& telemetry = EngineFrameTelemetry::Instance();
    NativeFrameSample sample;
    sample.active = sample.sceneRecorded = sample.eligible = sample.accepted = true;
    for (uint32_t i = 0; i < 605; ++i)
    {
        telemetry.BeginFrame(i + 1);
        telemetry.SetDx12BridgeMs(1000.0);
        sample.draws = i != 0;
        sample.accepted = i != 1;
        sample.sceneRecorded = i != 3;
        sample.diagnostic = i == 3;
        sample.eligible = i != 4;
        sample.present = i + 1;
        telemetry.SetNativeFrame(sample);
        telemetry.EndFrame(i == 2);
        Check(telemetry.ShouldBenchmarkQuit() == (i == 604), "telemetry successful-only count");
    }
    std::array<EngineFrameSample, EngineFrameTelemetry::kRingCapacity> ring;
    Check(telemetry.ExportSamples(ring.data(), ring.size()) == ring.size() && ring.front().frameIndex == 94 &&
        telemetry.LastCompleted().unattributedMs < 0.0, "telemetry ring and signed residual");
    telemetry.FlushSummaryAndReset();
    Check(telemetry.ExportSamples(ring.data(), ring.size()) == 0 && !telemetry.ShouldBenchmarkQuit(),
        "telemetry reset");
    std::ifstream csv(std::getenv("OGSR_FRAME_TELEMETRY_CSV"));
    std::string line;
    uint32_t lines = 0;
    size_t fields = 0;
    while (std::getline(csv, line))
    {
        const auto columns = static_cast<size_t>(std::ranges::count(line, ','));
        if (lines++ == 0)
            fields = columns;
        Check(columns == fields, "telemetry CSV schema");
    }
    Check(lines == 605, "telemetry full window exceeds ring");
    Msg("PASS telemetry 604 raw samples, 600 gameplay, ring reset and signed residual");
}

void TestPacing()
{
    using namespace game_present12;
    Check(FpsLimit("0", 60) == 0 && FpsLimit("120", 60) == 120 &&
        FpsLimit("120oops", 60) == 60 && FpsLimit("-1", 60) == 60 &&
        FpsLimit("4294967296", 60) == 60, "pacing FPS parse");
    for (const bool sync : {false, true})
        for (const bool uncapped : {false, true})
            for (const bool capable : {false, true})
                for (const bool allowed : {false, true})
                    for (const bool known : {false, true})
                        for (const bool fullscreen : {false, true})
                        {
                            const auto mode = EffectivePacing(sync, uncapped, 60, capable, allowed, known, fullscreen);
                            const bool vsync = sync && !uncapped;
                            Check(mode.syncInterval == static_cast<uint32_t>(vsync) &&
                                mode.fpsLimit == (uncapped ? 0u : 60u) &&
                                mode.tearing == (!vsync && capable && allowed && known && !fullscreen), "pacing mode matrix");
                        }
    Msg("PASS pacing 64 mode combinations and invalid input");
}

int main(int argc, char** argv)
{
    Check(argc == 2, "test argument");
    const std::string_view test(argv[1]);
    if (test == "sun") TestSun();
    else if (test == "details") TestDetails();
    else if (test == "models") TestModels();
    else if (test == "poses") TestPoses();
    else if (test == "bounds") TestBounds();
    else if (test == "telemetry") TestTelemetry();
    else if (test == "pacing") TestPacing();
    else Check(false, "unknown test");
}
