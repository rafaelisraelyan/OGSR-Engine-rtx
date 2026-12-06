#include "stdafx.h"
#include "GameDx12StaticScene.h"
#include "GameDx12ParticleCapture.h"
#include "GameDx12SceneDetailBindings.h"
#include "GameDx12TextureUpload.h"
#include "GameDx12ColorGeometry.h"
#include "GameDx12DeferredPass.h"
#include "GameDx12ObjectGeometry.h"
#include "GameDx12RenderDiagnostics.h"
#include "GameDx12ObjectLighting.h"
#include "GameDx12SceneGeometryView.h"
#include "GameDx12ClusteredLighting.h"
#include "GameDx12ShadowRecording.h"
#include "GameDx12StaticShadowCache.h"
#include "GameDx12ShadowAddress.h"
#include "GameDx12ShadowCullMask.h"
#include "GameDx12ShadowViewPreparation.h"
#include "GameDx12ShadowFilter.h"
#include "GameDx12ShadowFilterHlsl.h"
#include "GameDx12DetailShadowDraws.h"
#include "GameDx12J2APreparation.h"
#include "GameDx12SunCascades.h"
#include "GameDx12WaterHlsl.h"
#include "GameDx12WaterRecording.h"

#ifdef OGSR_ENABLE_EXPERIMENTAL_DX12_GAME_BRIDGE

#include "GameDx12LevelDetails.h"
#include "GameDx12PsoDiagnostics.h"
#include "GameDx12HudContact.h"
#include "GameDx12HudLightingHlsl.h"
#include "CustomHUD.h"
#include "../Layers/xrRender/xrRender_console.h"

#include <d3dcompiler.h>

#include <algorithm>
#include <bit>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <xmmintrin.h>
#include <new>
#include <stdexcept>
#include <unordered_set>
#include <utility>

bool GameDx12ReadR4DeferredAlphaSource(LPCSTR name, bool& blended);
bool GameDx12UsesR4ForwardGlassBase(LPCSTR name);
bool GameDx12ReadR4TreeAlphaSource(LPCSTR name, bool& cutout);
bool GameDx12ReadR4TerrainSource(LPCSTR shader, LPCSTR baseTexture,
                               std::array<std::string, 4>& layerNames, float& detailScale);

namespace
{
using Clock = std::chrono::steady_clock;
using gameaux12::SurfaceMode;

constexpr uint32_t kPointShadowFaces = game_shadow12::PointFaces;
constexpr uint32_t kLocalShadowLayers = game_shadow12::LocalLayers;
constexpr uint32_t kLocalShadowSize = 1024;
static_assert(kLocalShadowLayers == 24); // Legacy physical bank layout, not a projection ABI capacity.

struct LocalLightGpu
{
    DirectX::XMFLOAT4 positionInverseRangeSquared;
    DirectX::XMFLOAT4 directionOuterCos;
    DirectX::XMFLOAT4 colorInnerCos;
    uint32_t type[4];
};

struct LocalShadowGpuProjection
{
    DirectX::XMFLOAT4X4 matrix;
    game_shadow12::ShadowViewAddress address;
};
static_assert(sizeof(LocalShadowGpuProjection)==80);
static_assert(offsetof(LocalShadowGpuProjection,address)==64);

// Per-frame scalar ABI; variable local records live in root SRVs.
struct SceneFrameConstants
{
    DirectX::XMFLOAT4X4 viewProjection;
    DirectX::XMFLOAT4 cameraPosition;
    std::array<DirectX::XMFLOAT4X4, game_shadow12::MaxSunCascades> sunShadowViewProjection;
    DirectX::XMFLOAT4 ambient;
    DirectX::XMFLOAT4 sunDirection;
    DirectX::XMFLOAT4 sunColor;
    uint32_t lightingFlags[4];
    DirectX::XMFLOAT4 hemiColor;
    DirectX::XMFLOAT4X4 inverseViewProjection;
    DirectX::XMFLOAT4 waterWeather;
    DirectX::XMFLOAT4 waterSky;
    uint32_t diagnosticLight[4]; // Целевой GPU slot + 1, явный ID, frame slot, номер кадра.
    DirectX::XMFLOAT4 diagnosticOrigin;
    uint32_t legacyWaterSsr;
    uint32_t sunFilter;
    uint32_t sunReceiverBiasMask;
    uint32_t sunShadowResolution;
    DirectX::XMFLOAT4 sunCameraForward; // w: 1 для выбора по camera-space depth.
    std::array<DirectX::XMFLOAT4, game_shadow12::MaxSunCascades> sunCascadeData; // near, far, blend, world texel
    std::array<float, game_shadow12::MaxSunCascades> sunDepthBias; // Нормализованный receiver bias по срезам.
    uint32_t sunCasterCounts[4];
    uint32_t localShadowConfig[4]; // x: проекции, y: страницы, z/w: слои и разрешение legacy-страницы.
    uint32_t clusterTiles[4]; // viewport width/height и размер XY тайла.
    uint32_t clusterGrid[4]; // количество тайлов X/Y, Z срезов, индексов.
    float clusterDepth[4]; // near, far, масштаб log2, резерв.
    uint32_t localFilterRadius;
    float pointFaceBlendStart;
    float fogNear;
    float fogInverseRange;
    DirectX::XMFLOAT4 fogColor;
};
static_assert(sizeof(LocalLightGpu) == 64);
static_assert(offsetof(LocalLightGpu, positionInverseRangeSquared) == 0);
static_assert(offsetof(LocalLightGpu, directionOuterCos) == 16);
static_assert(offsetof(LocalLightGpu, colorInnerCos) == 32);
static_assert(offsetof(LocalLightGpu, type) == 48);
static_assert(offsetof(SceneFrameConstants, sunShadowViewProjection) == 80);
static_assert(offsetof(SceneFrameConstants, lightingFlags) == 384);
static_assert(sizeof(DirectX::XMFLOAT4X4) == 64);
static_assert(offsetof(SceneFrameConstants, hemiColor) == 400);
static_assert(offsetof(SceneFrameConstants, diagnosticLight) == 512);
static_assert(offsetof(SceneFrameConstants, clusterTiles) == 688);
static_assert(offsetof(SceneFrameConstants, localFilterRadius) == 736);
static_assert(offsetof(SceneFrameConstants, pointFaceBlendStart) == 740);
static_assert(offsetof(SceneFrameConstants, fogNear) == 744);
static_assert(offsetof(SceneFrameConstants, fogColor) == 752);
static_assert(sizeof(SceneFrameConstants) == 768);
static_assert(offsetof(SceneFrameConstants, diagnosticOrigin) ==
    offsetof(SceneFrameConstants, diagnosticLight) + 16);
static_assert(offsetof(SceneFrameConstants, legacyWaterSsr) ==
    offsetof(SceneFrameConstants, diagnosticOrigin) + sizeof(DirectX::XMFLOAT4));
static_assert(offsetof(SceneFrameConstants, sunCameraForward) == offsetof(SceneFrameConstants, legacyWaterSsr) + 16);
static_assert(offsetof(SceneFrameConstants, sunCascadeData) == offsetof(SceneFrameConstants, sunCameraForward) + 16);
static_assert(offsetof(SceneFrameConstants, sunDepthBias) == offsetof(SceneFrameConstants, sunCascadeData) + 64);
constexpr uint64_t kConstantAlignment = D3D12_CONSTANT_BUFFER_DATA_PLACEMENT_ALIGNMENT;
constexpr uint64_t kFrameConstantsSize = (sizeof(SceneFrameConstants) + kConstantAlignment - 1) &
    ~(kConstantAlignment - 1);
static_assert(offsetof(SceneFrameConstants, localShadowConfig) == offsetof(SceneFrameConstants, sunCasterCounts) + 16);
static_assert(kFrameConstantsSize == 768);
constexpr uint64_t kFrameConstantsSlots = GameDx12NativeFrame12::kFrameCount;
constexpr uint64_t kHudConstantsOffset = kFrameConstantsSize * kFrameConstantsSlots;
constexpr uint64_t kStagingBytes = 128ull * 1024ull * 1024ull;
constexpr uint64_t kStagingAlignment = 512ull;
constexpr uint32_t kMaxTextures = 16384;
constexpr uint32_t kSunShadowDescriptor = kMaxTextures + 1;
// Слой используемого света передаётся как root constant при записи карты.
constexpr uint32_t kShadowLayerRoot = 8;
constexpr uint32_t kLocalShadowSrvRoot = 9;
constexpr uint32_t kNullWaterDescriptor = kSunShadowDescriptor + 1;
constexpr uint32_t kWaterSrvCount = gamewater12::SectionSrvCount;
constexpr uint32_t kWaterDescriptorEnd = kNullWaterDescriptor +
    kWaterSrvCount * (1 + GameDx12NativeFrame12::kFrameCount);
constexpr uint32_t kLocalShadowDescriptor = kWaterDescriptorEnd;
using gamescene12::kHemiSrvRoot;
using gamescene12::kTerrainSrvRoot;
using gamescene12::kTerrainScaleRoot;
constexpr uint32_t kLocalLightBufferRoot = 13;
constexpr uint32_t kLocalProjectionBufferRoot = 14;
constexpr uint32_t kLocalPageShapesRoot = 15;
constexpr uint32_t kClusterGridRoot = 16;
constexpr uint32_t kClusterIndicesRoot = 17;
constexpr uint32_t kTerrainDescriptor = kLocalShadowDescriptor + 1;
using gamescene12::kTerrainTextureCount;
constexpr uint32_t kMaxTerrainSets = 128;
constexpr uint32_t kNullLocalShadowDescriptor = kTerrainDescriptor +
    kTerrainTextureCount * (1 + kMaxTerrainSets);
constexpr uint32_t kNullWaterCubeDescriptor = kNullLocalShadowDescriptor + 1;
constexpr uint32_t kWaterSurfaceFirst = kNullWaterCubeDescriptor + 1;
constexpr uint32_t kSceneDescriptorCount = kWaterSurfaceFirst +
    gamewater12::SurfaceTextureCount * GameDx12NativeFrame12::kFrameCount;
constexpr uint32_t kSoftParticleDepthFirst = kSceneDescriptorCount;
uint32_t HudContactDepthFirst() noexcept
{
    return kSoftParticleDepthFirst +
        (GameDx12UseR4ParticleSubmissions() ? GameDx12NativeFrame12::kFrameCount : 0);
}
uint32_t HudParticleDepthFirst() noexcept
{
    return HudContactDepthFirst() + (gamehud12::ContactShadowsEnabled() ?
        gamehud12::kContactDepthTableSize * GameDx12NativeFrame12::kFrameCount : 0);
}
uint32_t HudSelflightRawFirst() noexcept
{
    return HudParticleDepthFirst() + (gamehud12::Enabled() && GameDx12UseR4ParticleSubmissions() ?
        2 * GameDx12NativeFrame12::kFrameCount : 0);
}
constexpr uint32_t kScreenDescriptorCount = kMaxTextures;
static_assert(kSunShadowDescriptor == kMaxTextures + 1);
static_assert(kNullWaterDescriptor == kSunShadowDescriptor + 1);
static_assert(kLocalShadowDescriptor == kNullWaterDescriptor +
    kWaterSrvCount * (1 + GameDx12NativeFrame12::kFrameCount));
static_assert(kTerrainDescriptor == kLocalShadowDescriptor + 1);
static_assert(kSceneDescriptorCount > kTerrainDescriptor);
constexpr uint32_t kLightmapHemi = 1024u;
constexpr uint32_t kTerrainDetail = 2048u;
constexpr uint32_t kTerrainBaseHemi = 4096u;
constexpr uint32_t kObjectSkyHemi = 8192u;
constexpr uint32_t kDetailMaterial = 16384u;
constexpr uint32_t kTreeMaterial = 32768u;
constexpr uint32_t kSkinnedMaterial = 65536u;
constexpr uint32_t kSolarProbeObjectMaterial = 131072u;

void LogSolarMatrix(uint64_t frame, uint32_t slice, const char* kind, uint32_t id, std::span<const float, 16> m)
{
    Msg("ph_dx12_solar_matrix: frame=%llu slice=%u kind=%s id=%u "
        "matrix=(%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g)",
        static_cast<unsigned long long>(frame), slice, kind, id, m[0], m[1], m[2], m[3],
        m[4], m[5], m[6], m[7], m[8], m[9], m[10], m[11], m[12], m[13], m[14], m[15]);
}
constexpr float kSunShadowRadius = 48.0f;
// Центр ближней области приёмников в 20 м перед камерой. Глубина сохраняет
// запас для удалённых от камеры, но расположенных выше по свету caster'ов.
constexpr float kSunShadowForward = 20.0f;
constexpr uint64_t kMaxAuxGeometryBytes = 64ull * 1024 * 1024;
constexpr uint64_t kMaxAuxTextureBytes = 256ull * 1024 * 1024;
constexpr uint64_t kTransformSlotBytes =
    gameaux12::kMaxFrameTransforms * sizeof(DirectX::XMFLOAT4X4);
// Оценка рабочей памяти, а не лимит количества размещений. Декодирование
// продолжает работу в следующих кадрах, выдавая только полный новый снимок.
constexpr size_t kDetailShadowUploadBytes = 32u * 1024 * 1024;
constexpr gameaux12::DetailShadowBudget kDetailShadowBudget{
    64u * 1024 * 1024, 32u * 1024 * 1024, 16u * 1024 * 1024, 256};
static_assert(sizeof(DirectX::XMFLOAT4X4) == 4 * 4 * sizeof(float));
constexpr uint64_t kMaxTextureBytes = 16ull * 1024ull * 1024ull;
constexpr uint64_t kMaxSceneTextureBytes = 4ull * 1024ull * 1024ull * 1024ull;
constexpr const char* kFallbackTextureName = "";
constexpr uint8_t kMaxVisualTraceMessages = 12;

// Use the very same vertex range and affine transform as the draw. OGF header
// bounds may already be world-space; never transform them a second time.
bool BuildTreeWorldBounds(const xraylevel12::PoolVisual& visual,
    const xraylevel12::LevelPools& pools, std::span<const uint8_t> bytes,
    float (&center)[3], float& radius)
{
    if (visual.vb_id >= pools.vertex_pools.size() || visual.vcount == 0)
        return false;
    const auto& pool = pools.vertex_pools[visual.vb_id];
    if (!pool.supported || pool.stride < 3 * sizeof(float) ||
        visual.vbase > pool.count || visual.vcount > pool.count - visual.vbase ||
        pool.data_offset > bytes.size())
        return false;
    const uint64_t start = uint64_t{visual.vbase} * pool.stride;
    const uint64_t size = uint64_t{visual.vcount} * pool.stride;
    const uint64_t available = bytes.size() - pool.data_offset;
    if (start > available || size > available - start)
        return false;
    double minimum[3] = {(std::numeric_limits<double>::max)(), (std::numeric_limits<double>::max)(), (std::numeric_limits<double>::max)()};
    double maximum[3] = {-(std::numeric_limits<double>::max)(), -(std::numeric_limits<double>::max)(), -(std::numeric_limits<double>::max)()};
    for (uint32_t i = 0; i < visual.vcount; ++i)
    {
        float p[3];
        std::memcpy(p, bytes.data() + pool.data_offset + start + uint64_t{i} * pool.stride, sizeof(p));
        for (uint32_t axis = 0; axis < 3; ++axis)
        {
            const double v = double{p[0]} * visual.world[axis] +
                double{p[1]} * visual.world[4 + axis] +
                double{p[2]} * visual.world[8 + axis] + visual.world[12 + axis];
            if (!std::isfinite(v) || std::abs(v) > (std::numeric_limits<float>::max)() / 4.0)
                return false;
            minimum[axis] = (std::min)(minimum[axis], v);
            maximum[axis] = (std::max)(maximum[axis], v);
        }
    }
    double extent[3];
    for (uint32_t axis = 0; axis < 3; ++axis)
    {
        center[axis] = static_cast<float>((minimum[axis] + maximum[axis]) * 0.5);
        extent[axis] = (std::max)(maximum[axis] - center[axis], center[axis] - minimum[axis]);
    }
    const double r = std::hypot(extent[0], extent[1], extent[2]);
    // Small allowance for float GPU transform and BVH arithmetic.
    const double scale = (std::max)({1.0, r, std::abs(double{center[0]}),
        std::abs(double{center[1]}), std::abs(double{center[2]})});
    radius = static_cast<float>(r + 1.0e-5 * scale);
    return std::isfinite(radius);
}

bool HasPackedLightmapUv(const xraylevel12::PoolVisual& visual, const xraylevel12::LevelPools& pools)
{
    if (visual.layout != xraylevel12::VertexLayout12::UvAt24 || visual.vb_id >= pools.vertex_pools.size())
        return false;
    constexpr uint8_t short2 = 6, short4 = 7, texcoord = 5;
    const auto& pool = pools.vertex_pools[visual.vb_id];
    for (uint32_t index = 0; index < pool.declaration_count; ++index)
    {
        const auto& element = pool.declaration[index];
        if (element.stream == 0 && element.method == 0 && element.usage == texcoord &&
            ((element.offset == 28 && element.type == short2 && element.usage_index == 1) ||
             (element.offset == 24 && element.type == short4 && element.usage_index == 0)))
            return true;
    }
    return false;
}

bool HasCutoutCoverage(const XrayTextureData12& dds)
{
    const bool bc1 = dds.format == DXGI_FORMAT_BC1_UNORM;
    if ((!bc1 && dds.format != DXGI_FORMAT_BC3_UNORM) || dds.mips.empty())
        return false;

    const auto& mip = dds.mips.front();
    const size_t blockBytes = bc1 ? 8u : 16u;
    const size_t blocksX = (mip.width + size_t{3}) / 4;
    const size_t blocksY = (mip.height + size_t{3}) / 4;
    if (blocksX == 0 || blocksY == 0 || blocksX > mip.rowPitch / blockBytes ||
        blocksY > mip.dataSize / mip.rowPitch ||
        mip.dataOffset > dds.data.size() || mip.dataSize > dds.data.size() - mip.dataOffset)
        return false;

    // Достаточно равномерной выборки одного mip, даже для больших DDS.
    // Нужны обе выраженные группы покрытия: нулевые и непрозрачные пиксели.
    const size_t blockCount = blocksX * blocksY;
    const size_t step = (blockCount + 4095u) / 4096u;
    size_t transparent = 0;
    size_t opaque = 0;
    size_t sampled = 0;
    for (size_t index = 0; index < blockCount; index += step)
    {
        const size_t x = index % blocksX;
        const size_t y = index / blocksX;
        const uint8_t* block = dds.data.data() + mip.dataOffset +
            y * mip.rowPitch + x * blockBytes;
        uint32_t alpha[8] = {};
        uint64_t selectors = 0;
        uint32_t selectorBits = 2;
        if (bc1)
        {
            const uint32_t a = block[0] | (uint32_t{block[1]} << 8);
            const uint32_t b = block[2] | (uint32_t{block[3]} << 8);
            alpha[0] = alpha[1] = alpha[2] = 255;
            alpha[3] = a > b ? 255 : 0;
            for (uint32_t byte = 0; byte < 4; ++byte)
                selectors |= uint64_t{block[4 + byte]} << (8 * byte);
        }
        else
        {
            alpha[0] = block[0];
            alpha[1] = block[1];
            const uint32_t steps = alpha[0] > alpha[1] ? 7 : 5;
            for (uint32_t i = 1; i < steps; ++i)
                alpha[i + 1] = ((steps - i) * alpha[0] + i * alpha[1]) / steps;
            alpha[7] = steps == 5 ? 255 : alpha[7];
            selectorBits = 3;
            for (uint32_t byte = 0; byte < 6; ++byte)
                selectors |= uint64_t{block[2 + byte]} << (8 * byte);
        }
        for (uint32_t pixel = 0; pixel < 16; ++pixel)
        {
            if (x * 4 + pixel % 4 >= mip.width || y * 4 + pixel / 4 >= mip.height)
                continue;
            const uint32_t selector = static_cast<uint32_t>(selectors >> (pixel * selectorBits)) &
                ((1u << selectorBits) - 1u);
            const uint32_t value = alpha[selector];
            transparent += value <= 16;
            opaque += value >= 200;
            ++sampled;
        }
    }
    return sampled != 0 && transparent * 20 >= sampled && opaque * 64 >= sampled &&
        (transparent + opaque) * 10 >= sampled * 9;
}

void CountSurfaceDraw(GameDx12StaticScene12::SurfaceStats& stats, SurfaceMode surface)
{
    switch (surface)
    {
    case SurfaceMode::Opaque: ++stats.opaque; break;
    case SurfaceMode::Cutout: ++stats.cutout; break;
    case SurfaceMode::OverlayOpaque: ++stats.overlayOpaque; break;
    case SurfaceMode::OverlayCutout: ++stats.overlayCutout; break;
    case SurfaceMode::OverlayBlend: ++stats.overlayBlend; break;
    case SurfaceMode::OverlayMultiply: ++stats.overlayMultiply; break;
    case SurfaceMode::Translucent: ++stats.translucent; break;
    default: break;
    }
}

// Эти флаги передаются в MaterialCB обоих путей.
constexpr uint32_t kSampleBase = 1u;
constexpr uint32_t kClipAlpha = 2u;
constexpr uint32_t kUnlit = 4u;
constexpr uint32_t kOutputAlpha = 8u;
constexpr uint32_t kWallmarkClamp = 16u;
constexpr uint32_t kTwoSidedNormal = 32u;
constexpr uint32_t kWaterAlpha = 64u;
constexpr uint32_t kAdvancedWater = 128u;
constexpr uint32_t kPuddleMaterial = 256u;
constexpr uint32_t kVertexHemi = 512u;
// R4 WallmarksEngine вычитает этот сдвиг из проекционного _43.
constexpr float kWallmarkClipShift = 0.0001f;

double Ms(Clock::time_point start)
{
    return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}

DirectX::XMFLOAT4X4 Transpose(const DirectX::XMFLOAT4X4& matrix)
{
    DirectX::XMFLOAT4X4 result;
    DirectX::XMStoreFloat4x4(
        &result, DirectX::XMMatrixTranspose(DirectX::XMLoadFloat4x4(&matrix)));
    return result;
}

bool SceneSunShadowsRequested()
{
    static const bool enabled = []
    {
        const char* lighting = std::getenv("OGSR_DX12_GAME_LIGHTING");
        const char* sun = std::getenv("OGSR_DX12_GAME_SUN");
        const char* shadows = std::getenv("OGSR_DX12_GAME_SHADOWS");
        const char* sunShadows = std::getenv("OGSR_DX12_GAME_SUN_SHADOWS");
        return lighting && sun && shadows && std::strcmp(lighting, "1") == 0 &&
            std::strcmp(sun, "1") == 0 && std::strcmp(shadows, "1") == 0 &&
            (!sunShadows || std::strcmp(sunShadows, "0") != 0);
    }();
    return enabled;
}

bool SceneLitDecalsEnabled()
{
    static const bool enabled = []
    {
        const char* value = std::getenv("OGSR_DX12_GAME_LIT_DECALS");
        return value == nullptr || std::strcmp(value, "0") != 0;
    }();
    return enabled;
}

bool SceneDynamicSunShadowsRequested()
{
    static const bool enabled = []
    {
        const char* value = std::getenv("OGSR_DX12_GAME_DYNAMIC_SUN_SHADOWS");
        return value != nullptr && std::strcmp(value, "1") == 0;
    }();
    return enabled;
}

bool SceneDetailSunShadowsRequested()
{
    static const bool enabled = []
    {
        const char* value = std::getenv("OGSR_DX12_GAME_DETAIL_SUN_SHADOWS");
        return value && std::strcmp(value, "1") == 0;
    }();
    return enabled;
}

bool SceneLocalShadowsRequested()
{
    static const bool enabled = []
    {
        const char* lighting = std::getenv("OGSR_DX12_GAME_LIGHTING");
        const char* lights = std::getenv("OGSR_DX12_GAME_LOCAL_LIGHTS");
        const char* shadows = std::getenv("OGSR_DX12_GAME_LOCAL_SHADOWS");
        return lighting && lights && shadows && std::strcmp(lighting, "1") == 0 &&
            std::strcmp(lights, "1") == 0 && std::strcmp(shadows, "1") == 0;
    }();
    return enabled;
}

// Experimental policies are opt-in at the engine boundary; the FR3 launcher
// enables them explicitly and exposes legacy A/B switches.
bool SceneReceiverPlaneSunRequested()
{
    static const bool enabled = []
    {
        const char* value = std::getenv("OGSR_DX12_GAME_RECEIVER_PLANE_SUN");
        return value && std::strcmp(value, "1") == 0;
    }();
    return enabled;
}

uint32_t SceneSunFilter()
{
    static const uint32_t mode = []
    {
        const char* value = std::getenv("OGSR_DX12_GAME_SUN_FILTER");
        return game_shadow12::SunFilterMode(value ? value : "");
    }();
    return mode;
}

uint32_t SceneLocalFilterRadius()
{
    static const uint32_t radius = []
    {
        const char* value = std::getenv("OGSR_DX12_GAME_LOCAL_FILTER");
        return game_shadow12::LocalFilterRadius(value ? value : "");
    }();
    return radius;
}

struct SunSettings
{
    uint32_t count;
    uint32_t resolution;
    uint32_t distance;
    uint32_t biasMask;
    const char* profile;
};

const SunSettings& SceneSunSettings()
{
    static const auto settings = []
    {
        const auto read = [](const char* name, uint32_t fallback, uint32_t min, uint32_t max)
        {
            const char* value = std::getenv(name);
            if (!value)
                return fallback;
            const auto end = value + std::strlen(value);
            uint32_t number = 0;
            const auto result = std::from_chars(value, end, number);
            return result.ec == std::errc{} && result.ptr == end && number >= min && number <= max ? number : fallback;
        };
        SunSettings result{1, game_shadow12::DefaultResolution, 0, 15, "legacy"};
        if (const char* profile = std::getenv("OGSR_DX12_GAME_SUN_PROFILE"))
        {
            if (std::strcmp(profile, "performance") == 0)
                result = {2, 1024, 100, 15, "performance"};
            else if (std::strcmp(profile, "balanced") == 0)
                result = {3, 2048, 160, 15, "balanced"};
            else if (std::strcmp(profile, "quality") == 0)
                result = {4, 2048, 160, 15, "quality"};
        }
        result.count = read("OGSR_DX12_GAME_SUN_CASCADES", result.count, 1, game_shadow12::MaxSunCascades);
        const auto resolution = read("OGSR_DX12_GAME_SUN_RESOLUTION", result.resolution, 1024, 4096);
        if (game_shadow12::ValidResolution(resolution))
            result.resolution = resolution;
        if (result.count > 1 && result.distance == 0)
            result.distance = result.count == 2 ? 100u : 160u;
        result.distance = read("OGSR_DX12_GAME_SUN_DISTANCE", result.distance, 10, 1000);
        result.biasMask = read("OGSR_DX12_GAME_SUN_BIAS_MASK", result.biasMask, 0, 15);
        return result;
    }();
    return settings;
}

uint32_t SceneLocalShadowBanksRequested()
{
    static const uint32_t banks = []
    {
        const char* value = std::getenv("OGSR_DX12_GAME_LOCAL_SHADOW_BANKS");
        if (value && value[0] >= '1' && value[0] <= '3' && value[1] == '\0')
            return static_cast<uint32_t>(value[0] - '0');
        return 1u;
    }();
    return banks;
}

bool SceneSuppressUnmappedLocalLightsRequested()
{
    static const bool enabled = []
    {
        const char* value = std::getenv("OGSR_DX12_GAME_SUPPRESS_UNMAPPED_LOCAL_LIGHTS");
        return value && std::strcmp(value, "1") == 0;
    }();
    return enabled;
}

bool SceneStableLocalPriorityRequested()
{
    static const bool enabled = []
    {
        const char* value = std::getenv("OGSR_DX12_GAME_STABLE_LOCAL_PRIORITY");
        return value && std::strcmp(value, "1") == 0;
    }();
    return enabled;
}

DirectX::XMFLOAT4X4 SunShadowViewProjection(const float camera[3],
    const DirectX::XMFLOAT4X4& viewProjection, const gamelight12::Vec3& sunDirection, uint32_t resolution)
{
    using namespace DirectX;
    const XMVECTOR direction = XMVector3Normalize(XMVectorSet(sunDirection.x, sunDirection.y, sunDirection.z, 0.0f));
    const XMVECTOR up = game_shadow12::SunShadowUp(direction);
    const XMVECTOR right = XMVector3Normalize(XMVector3Cross(up, direction));
    const XMVECTOR vertical = XMVector3Cross(direction, right);
    const XMVECTOR forward = XMVector3Normalize(XMVectorSet(viewProjection._14, viewProjection._24,
        viewProjection._34, 0.0f));
    XMVECTOR center = XMVectorMultiplyAdd(forward, XMVectorReplicate(kSunShadowForward),
        XMVectorSet(camera[0], camera[1], camera[2], 1.0f));
    constexpr float diameter = 2.0f * kSunShadowRadius;
    const float texel = diameter / static_cast<float>(resolution);
    const float centerX = XMVectorGetX(XMVector3Dot(center, right));
    const float centerY = XMVectorGetX(XMVector3Dot(center, vertical));
    center = XMVectorMultiplyAdd(right, XMVectorReplicate(std::round(centerX / texel) * texel - centerX), center);
    center = XMVectorMultiplyAdd(vertical, XMVectorReplicate(std::round(centerY / texel) * texel - centerY), center);
    const XMVECTOR eye = XMVectorSubtract(center, XMVectorScale(direction, 96.0f));
    const XMMATRIX view = XMMatrixLookToLH(eye, direction, up);
    DirectX::XMFLOAT4X4 result;
    XMStoreFloat4x4(&result, view * XMMatrixOrthographicLH(diameter, diameter, 0.1f, 192.0f));
    return result;
}

bool FiniteMatrix(const DirectX::XMFLOAT4X4& matrix)
{
    for (uint32_t row = 0; row < 4; ++row)
        for (uint32_t column = 0; column < 4; ++column)
            if (!std::isfinite(matrix.m[row][column]))
                return false;
    return true;
}

uint32_t RequiredAuxBones(const gameaux12::Mesh& mesh)
{
    uint32_t required = 0;
    for (const uint16_t index : mesh.indices)
    {
        if (index >= mesh.vertices.size())
            return 0;
        const auto& vertex = mesh.vertices[index];
        float total = 0.f;
        for (uint32_t influence = 0; influence < std::size(vertex.bones); ++influence)
        {
            const float weight = vertex.weights[influence];
            const uint32_t bone = vertex.bones[influence];
            if (!std::isfinite(weight) || weight < 0.f || weight > 1.0f + 1.0e-6f)
                return 0;
            if (bone >= gameaux12::kMaxBones || (weight == 0.f && bone != 0))
                return 0;
            required = (std::max)(required, bone + 1);
            total += weight;
        }
        if (std::abs(total - 1.f) > 1.e-4f)
            return 0;
    }
    return required;
}

D3D12_RESOURCE_DESC BufferDesc(uint64_t size)
{
    D3D12_RESOURCE_DESC desc = {};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width = size;
    desc.Height = 1;
    desc.DepthOrArraySize = 1;
    desc.MipLevels = 1;
    desc.Format = DXGI_FORMAT_UNKNOWN;
    desc.SampleDesc.Count = 1;
    desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    return desc;
}

constexpr const char* kFrameShaderConstants = R"(
struct LocalLightData
{
    float4 positionInverseRangeSquared;
    float4 directionOuterCos;
    float4 colorInnerCos;
    uint4 type;
};

cbuffer FrameCB : register(b0)
{
    float4x4 ViewProjection;
    float4 CameraPosition;
    float4x4 SunShadowViewProjection[4];
    float4 Ambient;
    float4 SunDirection;
    float4 SunColor;
    uint4 LightingFlags;
    float4 HemiColor;
    float4x4 InverseViewProjection;
    float4 WaterWeather;
    float4 WaterSky;
    uint4 DiagnosticLight;
    float4 DiagnosticOrigin;
    uint LegacyWaterSsr;
    uint SunFilter;
    uint SunReceiverBiasMask;
    uint SunShadowResolution;
    float4 SunCameraForward;
    float4 SunCascadeData[4];
    float4 SunDepthBias;
    uint4 SunCasterCounts;
    uint4 LocalShadowConfig;
    uint4 ClusterTiles;
    uint4 ClusterGrid;
    float4 ClusterDepth;
    uint LocalFilterRadius;
    float PointFaceBlendStart;
    float FogNear;
    float FogInverseRange;
    float4 FogColor;
};

// CPU uploads transposed matrices: each consecutive float4 is one
// column of the original row-vector transform. Explicit dots avoid
// depending on structured matrix packing conventions.
struct LocalShadowMatrix
{
    float4 column0;
    float4 column1;
    float4 column2;
    float4 column3;
    uint4 address; // page ordinal, physical slice, resolution, group/face
};
StructuredBuffer<LocalLightData> LocalLights : register(t13);
StructuredBuffer<LocalShadowMatrix> LocalShadowMatrices : register(t14);
uint LocalShadowMatrixIndex(uint projection)
{
    // Root SRV не задаёт границу. Ограничиваем адрес и в ветвях,
    // где FXC может вынести загрузку из-под проверки проекции.
    return min(projection, max(LocalShadowConfig.x, 1u) - 1u);
}
float4 ProjectLocalMatrix(float4 world, uint slice)
{
    const LocalShadowMatrix m = LocalShadowMatrices[LocalShadowMatrixIndex(slice)];
    return float4(dot(world,m.column0),dot(world,m.column1),dot(world,m.column2),dot(world,m.column3));
}

// Фаза штатных watermove/watermove_tc. Время приходит из immutable snapshot.
float WaterDisplacement(float3 position)
{
    return sin(WaterWeather.x + dot(position, float3(0.11f, 0.13f, 0.07f) * 25.0f)) / 60.0f;
}

float2 WaterWaveUv(float2 uv, float2 position, float amplitude, float seconds)
{
    const float angle = seconds * 0.1f + dot(position, float2(0.2111f, 0.2333f) * amplitude);
    return uv + amplitude * float2(sin(angle), cos(angle));
}

float4 WaterNormalCoordinates(float2 uv, float2 position)
{
    return float4(WaterWaveUv(uv, position, 0.15f, WaterWeather.x),
        WaterWaveUv(uv * 1.1f, position, 0.55f, WaterWeather.x));
}

cbuffer ShadowLayerCB : register(b6)
{
    uint ShadowLayer;
};

float4 ProjectShadow(float4 world)
{
    const uint slice = ShadowLayer & 3u;
    const uint localSlice = ShadowLayer - 4u;
    if (ShadowLayer < 4u)
        return mul(world, SunShadowViewProjection[slice]);
    if (localSlice < LocalShadowConfig.x)
        return ProjectLocalMatrix(world, localSlice);
    return float4(0, 0, 2, 1);
}

// FXC размещает поля по порядку. VS и PS используют одну декларацию,
// чтобы TEXCOORD0 оставался в одном регистре при компоновке PSO.
struct ShadowInterpolants
{
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
};
)";

gamepso12::ShaderConfig SceneShaderConfig(bool pageTable)
{
    const auto sunMode = SceneSunFilter();
    const bool continuous = sunMode >= game_shadow12::FirstContinuousSunMode &&
        sunMode <= game_shadow12::LastContinuousSunMode;
    return {gamelight12::LegacyDiagnosticLightScale,
        continuous ? sunMode - game_shadow12::FirstContinuousSunMode + 1u : 0u,
        SceneLocalFilterRadius(), pageTable};
}

bool CompileShader(std::string_view source, const char* entryPoint,
                   const char* target, ID3D10Blob** outBlob,
                   std::string& reason, bool pageTable = false, bool solarProbe = false, bool hudContact = false,
                   bool waterSurface = false, bool hudMaterial = false)
{
    ComPtr<ID3D10Blob> error;
    const auto config = SceneShaderConfig(pageTable);
    const auto maxLocalLights = std::to_string(config.legacyLights);
    const auto sunRadius = std::to_string(config.sunRadius);
    const auto localRadius = std::to_string(config.localRadius);
    const D3D_SHADER_MACRO definitions[] = {{"LEGACY_DIAGNOSTIC_LIGHT_SCALE", maxLocalLights.c_str()},
        {"OGSR_DX12_CONTINUOUS_SUN", sunRadius.c_str()}, {"OGSR_DX12_CONTINUOUS_LOCAL", localRadius.c_str()},
        {"OGSR_DX12_SOLAR_PROBE", solarProbe ? "1" : "0"},
        {"OGSR_DX12_HUD_CONTACT", hudContact ? "1" : "0"},
        {"OGSR_DX12_WATER_SURFACE", waterSurface ? "1" : "0"},
        {"OGSR_DX12_HUD_MATERIAL", hudMaterial ? "1" : "0"},
        {pageTable ? "OGSR_DX12_SHADOW_PAGE_TABLE" : nullptr, pageTable ? "1" : nullptr}, {nullptr, nullptr}};
    std::string shader(kFrameShaderConstants);
    shader += source;
    const HRESULT hr = D3DCompile(shader.data(), shader.size(), nullptr, definitions,
                                  nullptr, entryPoint, target, config.Flags(), 0, outBlob,
                                  &error);
    if (FAILED(hr))
    {
        char stage[160]{};
        std::snprintf(stage, sizeof(stage), "HLSL compile failed entry=%s profile=%s HRESULT=0x%08X",
                      entryPoint, target, static_cast<unsigned>(hr));
        reason = stage;
        if (error && error->GetBufferSize() != 0)
        {
            const auto* message = static_cast<const char*>(error->GetBufferPointer());
            const size_t length = error->GetBufferSize();
            reason += " compiler=";
            reason.append(message, message[length - 1] == '\0' ? length - 1 : length);
        }
        return false;
    }
    return true;
}

constexpr D3D12_INPUT_ELEMENT_DESC kStaticLayout[] = {
    {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0,
     D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
    {"NORMAL", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 12,
     D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
    {"TANGENT", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 16,
     D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
    {"BINORMAL", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 20,
     D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
    {"COLOR", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 24,
     D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
    {"TEXCOORD", 0, DXGI_FORMAT_R16G16_SINT, 0, 28,
     D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
};

// F4.1: вторая фактическая раскладка level.geom — TEXCOORD0 по смещению
// 24 (вместо COLOR@24 + TEXCOORD@28). Шейдеры и состояния те же, поэтому
// отличается только input layout.
constexpr D3D12_INPUT_ELEMENT_DESC kStaticLayoutUv24[] = {
    {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0,
     D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
    {"NORMAL", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 12,
     D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
    {"TANGENT", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 16,
     D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
    {"BINORMAL", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 20,
     D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
    {"TEXCOORD", 0, DXGI_FORMAT_R16G16B16A16_SINT, 0, 24,
     D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
};

constexpr D3D12_INPUT_LAYOUT_DESC kStaticInputLayouts[] = {
    {kStaticLayout, static_cast<UINT>(std::size(kStaticLayout))},
    {kStaticLayoutUv24, static_cast<UINT>(std::size(kStaticLayoutUv24))},
};

using AuxVertex = gameaux12::Vertex;
static_assert(sizeof(AuxVertex) == 72 && offsetof(AuxVertex, tangent) == 64);
constexpr D3D12_INPUT_ELEMENT_DESC kAuxLayout[] = {
    {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(AuxVertex, position),
     D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
    {"NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(AuxVertex, normal),
     D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
    {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(AuxVertex, uv),
     D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
    {"BLENDINDICES", 0, DXGI_FORMAT_R32G32B32A32_UINT, 0, offsetof(AuxVertex, bones),
     D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
    {"BLENDWEIGHT", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, offsetof(AuxVertex, weights),
     D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
    {"TANGENT", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, offsetof(AuxVertex, tangent),
     D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
    {"BINORMAL", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, offsetof(AuxVertex, bitangent),
     D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
};
// Основные world, shadow и distortion PSO по-прежнему читают префикс записи.
constexpr D3D12_INPUT_LAYOUT_DESC kAuxInputLayout = {kAuxLayout, static_cast<UINT>(std::size(kAuxLayout)) - 2u};
constexpr D3D12_INPUT_LAYOUT_DESC kHudMaterialLayout = {kAuxLayout, static_cast<UINT>(std::size(kAuxLayout))};

// Входная раскладка ровно та, что запекает level-компилятор (FVF 0x112).
// D3D12 R8G8B8A8_UNORM раскладывает байты в те же компоненты, что D3D9
// D3DCOLOR, поэтому unpack_normal(x).zyx остаётся эквивалентным R4.
constexpr const char* kSceneVertexShader = R"(
struct VSInput
{
    float3 position : POSITION;
    float4 nh       : NORMAL;
    float4 tangent  : TANGENT;
    float4 binormal : BINORMAL;
    int4   tc       : TEXCOORD0;
};

struct VSOutput
{
    float4 position : SV_Position;
    float3 normal   : NORMAL;
    float2 uv       : TEXCOORD0;
    float3 world    : TEXCOORD1;
    float hemi      : TEXCOORD2;
    float2 lmapUv   : TEXCOORD3;
#if OGSR_DX12_WATER_SURFACE
    float4 waterWaveUv : TEXCOORD4;
    float3 waterTangent : TEXCOORD5;
    float3 waterBinormal : TEXCOORD6;
#endif
};

// F4.1: мировая матрица объекта. Для запечённой статики уровня — identity,
// для flora (MT_TREE_*) — xform из OGF_TREEDEF2.
cbuffer ObjectCB : register(b3)
{
    row_major float4x4 World;
};

cbuffer StaticGeometryCB : register(b4)
{
    uint TreeGeometry;
    float WallmarkClipShift;
    uint AdvancedWaterGeometry;
    float PuddleHeight;
};

float2 MaterialUv(VSInput input)
{
    // FTreeVisual и tree_s используют короткие UV без дробной добавки и масштаб 16.
    return TreeGeometry != 0 ? float2(input.tc.xy) * (16.0f / 32768.0f) :
        (float2(input.tc.xy) + float2(input.tangent.w, input.binormal.w)) * (32.0f / 32768.0f);
}

VSOutput main(VSInput input)
{
    VSOutput output;
    float4 worldPosition = mul(float4(input.position, 1.0f), World);
    if (TreeGeometry == 0 && AdvancedWaterGeometry != 0)
        worldPosition.y += WaterDisplacement(worldPosition.xyz);
    output.position = mul(worldPosition, ViewProjection);
    if (output.position.z > 0.0f)
        output.position.z = max(0.0f, output.position.z - WallmarkClipShift);
    const float3 modelNormal = 2.0f * input.nh.zyx - 1.0f;
    output.normal = mul(modelNormal, (float3x3)World);
    if (LightingFlags.x != 0)
    {
        const float3 row0 = World[0].xyz;
        const float3 row1 = World[1].xyz;
        const float3 row2 = World[2].xyz;
        const float3 cofactor0 = cross(row1, row2);
        const float determinant = dot(row0, cofactor0);
        if (abs(determinant) > 1.0e-8f)
        {
            const float3 transformed = modelNormal.x * cofactor0 +
                modelNormal.y * cross(row2, row0) + modelNormal.z * cross(row0, row1);
            output.normal = transformed * sign(determinant);
        }
    }
    output.uv = MaterialUv(input);
    output.world = worldPosition.xyz;
    // Для дерева последние два DWORD b4 содержат коэффициенты TREEDEF2.
    output.hemi = TreeGeometry != 0 ? input.nh.w * asfloat(AdvancedWaterGeometry) + PuddleHeight : input.nh.w;
    output.lmapUv = float2(input.tc.zw) * (1.0f / 32768.0f);
#if OGSR_DX12_WATER_SURFACE
    output.waterWaveUv = WaterNormalCoordinates(output.uv, worldPosition.xz);
    output.waterTangent = mul(2.0f * input.tangent.zyx - 1.0f, (float3x3)World);
    output.waterBinormal = mul(2.0f * input.binormal.zyx - 1.0f, (float3x3)World);
#endif
    return output;
}

VSOutput puddleMain(uint id : SV_VertexID)
{
    const float2 quad[6] = {
        float2(-1, -1), float2(-1, 1), float2(1, -1),
        float2(-1, 1), float2(1, 1), float2(1, -1)
    };
    const float2 corner = quad[id];
    VSOutput output = (VSOutput)0;
    const float4 worldPosition = mul(float4(corner.x, PuddleHeight, corner.y, 1), World);
    output.world = worldPosition.xyz;
    output.position = mul(worldPosition, ViewProjection);
    output.normal = normalize(World[1].xyz);
    output.uv = corner;
#if OGSR_DX12_WATER_SURFACE
    const float3 axis = abs(output.normal.x) < 0.99f ? float3(-1, 0, 0) : float3(0, 0, 1);
    output.waterTangent = normalize(axis - output.normal * dot(axis, output.normal));
    output.waterBinormal = cross(output.normal, output.waterTangent);
#endif
    return output;
}

ShadowInterpolants shadowMain(VSInput input)
{
    ShadowInterpolants output;
    const float4 worldPosition = mul(float4(input.position, 1.0f), World);
    output.position = ProjectShadow(worldPosition);
    output.uv = MaterialUv(input);
    return output;
}
)";

constexpr const char* kAuxVertexShader = R"(
cbuffer DrawCB : register(b3)
{
    uint MatrixBase;
    float3 HemiPos;
    float3 HemiNeg;
    uint HemiMode;
#if OGSR_DX12_HUD_MATERIAL
    float2 HudMaterialAndMipBias;
#endif
};

cbuffer AuxGeometryCB : register(b4)
{
    uint ReservedGeometry;
    float WallmarkClipShift;
    uint AdvancedWaterGeometry;
    float ObjectSkyHemi;
};

struct Transform
{
    float4 row0, row1, row2, row3;
};
StructuredBuffer<Transform> Transforms : register(t1);

float4x4 LoadWorldTransform(uint index)
{
    const Transform transform = Transforms[index];
    return float4x4(transform.row0, transform.row1, transform.row2, transform.row3);
}

struct VSOutput
{
    float4 position : SV_Position;
    float3 normal : NORMAL;
    float2 uv : TEXCOORD0;
    float3 world : TEXCOORD1;
    float hemi   : TEXCOORD2;
    float2 lmapUv : TEXCOORD3;
#if OGSR_DX12_WATER_SURFACE
    float4 waterWaveUv : TEXCOORD4;
    float3 waterTangent : TEXCOORD5;
    float3 waterBinormal : TEXCOORD6;
#endif
#if OGSR_DX12_HUD_MATERIAL
    float4 hudTangent : TEXCOORD7;
    float4 hudBitangent : TEXCOORD8;
    float3 hudRawNormal : TEXCOORD9;
    nointerpolation float2 hudMaterial : TEXCOORD10;
#endif
};

void SkinVertex(float3 position, float3 normal, uint4 bones, float4 weights, uint instance,
                out float3 worldPosition, out float3 worldNormal
#if OGSR_DX12_HUD_MATERIAL
                , float3 tangent, float3 bitangent, out float3 worldTangent, out float3 worldBitangent
#endif
)
{
    // Матрицы позы уже включают object-to-world. Для деталей offset
    // адресует последовательность инстансов, у каждого одна матрица.
    const uint baseIndex = MatrixBase + instance;
    worldPosition = 0.0f;
    worldNormal = 0.0f;
#if OGSR_DX12_HUD_MATERIAL
    worldTangent = worldBitangent = 0.0f;
#endif
    [unroll]
    for (uint influence = 0; influence < 4; ++influence)
    {
        const float weight = weights[influence];
        if (weight > 0.0f)
        {
            const float4x4 world = LoadWorldTransform(baseIndex + bones[influence]);
            worldPosition += weight * mul(float4(position, 1.0f), world).xyz;
            // Как skinning_dir в R4, берём только линейную часть.
            worldNormal += weight * mul(normal, (float3x3)world);
#if OGSR_DX12_HUD_MATERIAL
            worldTangent += weight * mul(tangent, (float3x3)world);
            worldBitangent += weight * mul(bitangent, (float3x3)world);
#endif
        }
    }
}

VSOutput main(float3 position : POSITION, float3 normal : NORMAL, float2 uv : TEXCOORD0,
              uint4 bones : BLENDINDICES, float4 weights : BLENDWEIGHT,
              uint instance : SV_InstanceID
#if OGSR_DX12_HUD_MATERIAL
              , float4 tangent : TANGENT, float4 bitangent : BINORMAL
#endif
)
{
    float3 worldPosition, worldNormal;
    VSOutput output;
#if OGSR_DX12_HUD_MATERIAL
    float3 worldTangent, worldBitangent;
    SkinVertex(position, normal, bones, weights, instance, worldPosition, worldNormal,
        2.0f * tangent.xyz - 1.0f, 2.0f * bitangent.xyz - 1.0f, worldTangent, worldBitangent);
    output.hudTangent = float4(worldTangent, tangent.w);
    output.hudBitangent = float4(worldBitangent, bitangent.w);
    output.hudRawNormal = worldNormal;
    output.hudMaterial = HudMaterialAndMipBias;
#else
    SkinVertex(position, normal, bones, weights, instance, worldPosition, worldNormal);
#endif
    if (AdvancedWaterGeometry != 0)
        worldPosition.y += WaterDisplacement(worldPosition);
    output.position = mul(float4(worldPosition, 1.0f), ViewProjection);
    if (output.position.z > 0.0f)
        output.position.z = max(0.0f, output.position.z - WallmarkClipShift);
    const float normalSquared = dot(worldNormal, worldNormal);
    output.normal = normalSquared > 0.0f ? normalize(worldNormal) : float3(0, 1, 0);
    if (ReservedGeometry != 0)
    {
        const Transform detail = Transforms[MatrixBase + instance];
        output.normal = normalize(float3(detail.row0.w, detail.row1.w, detail.row2.w));
    }
    output.uv = uv;
    output.world = worldPosition;
    if (ReservedGeometry != 0)
    {
        output.hemi = Transforms[MatrixBase + instance].row3.w;
    }
    else if (HemiMode != 0)
    {
        // deffer_model_flat/bump берут нормаль после skinning до нормализации.
        const bool r4HudHemi = HemiMode == 3u; // gamelight12::kR4HudHemi.
        const float3 n = r4HudHemi ? worldNormal : output.normal;
        const float3 hc = lerp(HemiNeg, HemiPos, step(0.0f, n));
        output.hemi = r4HudHemi ? saturate(dot(abs(n), hc)) : dot(n * n, hc);
    }
    else
    {
        output.hemi = ObjectSkyHemi;
    }
    output.lmapUv = 0.0f;
#if OGSR_DX12_WATER_SURFACE
    output.waterWaveUv = WaterNormalCoordinates(uv, worldPosition.xz);
    output.waterTangent = output.waterBinormal = 0.0f;
#endif
    return output;
}

#if !OGSR_DX12_HUD_MATERIAL
ShadowInterpolants shadowMain(float3 position : POSITION, float3 normal : NORMAL,
                              float2 uv : TEXCOORD0, uint4 bones : BLENDINDICES,
                              float4 weights : BLENDWEIGHT, uint instance : SV_InstanceID)
{
    float3 worldPosition, worldNormal;
    SkinVertex(position, normal, bones, weights, instance, worldPosition, worldNormal);
    ShadowInterpolants output;
    output.position = ProjectShadow(float4(worldPosition, 1.0f));
    output.uv = uv;
    return output;
}
#endif
)";

const std::string kScenePixelShader = std::string(R"(
Texture2D BaseColor : register(t0);
Texture2DArray<float> SunShadow : register(t2);
#if defined(OGSR_DX12_SHADOW_PAGE_TABLE)
Texture2DArray<float> LocalShadowPages[] : register(t0, space1);
StructuredBuffer<uint4> LocalShadowPageShapes : register(t15);
// Даже если компилятор переместит чтение через ветку, индекс остаётся
// в пределах таблицы. При нулевом count владелец привязывает null SRV.
#define LOCAL_SHADOW_PAGE(ordinal) LocalShadowPages[NonUniformResourceIndex(min(ordinal, max(LocalShadowConfig.y, 1u) - 1u))]
#else
Texture2DArray<float> LocalShadow : register(t6);
#define LOCAL_SHADOW_PAGE(ordinal) LocalShadow
#endif
Texture2D HemiLightmap : register(t7);
Texture2D TerrainMask : register(t8);
Texture2D TerrainRed : register(t9);
Texture2D TerrainGreen : register(t10);
Texture2D TerrainBlue : register(t11);
Texture2D TerrainAlpha : register(t12);

cbuffer TerrainCB : register(b7)
{
    float TerrainScale;
};
Texture2D WaterNormal : register(t3);
Texture2D OpaqueColor : register(t4);
Texture2D<float> OpaqueDepth : register(t5);
SamplerState BaseSampler : register(s0);
SamplerState WallmarkSampler : register(s1);
SamplerComparisonState SunShadowSampler : register(s2);
SamplerComparisonState SunPointSampler : register(s3);
SamplerState ModelShadowAlphaSampler : register(s4);

cbuffer MaterialCB : register(b1)
{
    uint TextureMode;
    uint MaterialId;
    uint ViewMode;
    float AlphaThreshold;
};

struct PSInput
{
    float4 position : SV_Position;
    float3 normal   : NORMAL;
    float2 uv       : TEXCOORD0;
    float3 world    : TEXCOORD1;
    float hemi      : TEXCOORD2;
    float2 lmapUv   : TEXCOORD3;
#if OGSR_DX12_WATER_SURFACE
    float4 waterWaveUv : TEXCOORD4;
    float3 waterTangent : TEXCOORD5;
    float3 waterBinormal : TEXCOORD6;
#endif
#if OGSR_DX12_HUD_MATERIAL
    float4 hudTangent : TEXCOORD7;
    float4 hudBitangent : TEXCOORD8;
    float3 hudRawNormal : TEXCOORD9;
    nointerpolation float2 hudMaterial : TEXCOORD10;
#endif
};

float3 SafeDirection(float3 value)
{
    const float lengthSquared = dot(value, value);
    return lengthSquared > 1.0e-12f ? value * rsqrt(lengthSquared) : 0.0f;
}

float3 SunPlaneNormal(float3 dx, float3 dy)
{
    // Сначала убираем масштаб производных, затем измеряем угол между ними.
    const float sx = max(max(abs(dx.x), abs(dx.y)), abs(dx.z));
    const float sy = max(max(abs(dy.x), abs(dy.y)), abs(dy.z));
    if (!all(isfinite(float2(sx, sy))) || min(sx, sy) <= 0.0f)
        return 0.0f;
    return SafeDirection(cross(dx / sx, dy / sy));
}

float SunNormalOffset(uint slice, float cosine)
{
    const float offset = SunCameraForward.w != 0.0f ? min(0.025f, 0.5f * SunCascadeData[slice].w) : 0.025f;
    return (SunReceiverBiasMask & 1u) != 0 ? offset * (1.0f - cosine) : 0.0f;
}

bool ProjectSunReceiver(float3 position, float3 normal, float cosine, uint slice, out float3 coords)
{
    const float3 receiver = position + normal * SunNormalOffset(slice, cosine);
    const float4 clipPosition = mul(float4(receiver, 1.0f), SunShadowViewProjection[slice]);
    coords = 0.0f;
    if (!all(isfinite(clipPosition)) || clipPosition.w <= 0.0f)
        return false;
    const float3 projected = clipPosition.xyz / clipPosition.w;
    coords = float3(projected.xy * float2(0.5f, -0.5f) + 0.5f, projected.z);
    return all(isfinite(coords)) && all(coords > 0.0f) && all(coords < 1.0f);
}

// Orthographic receiver-plane correction: each comparison uses the depth
// of the same geometric plane at the sampled texel center. The shading
// normal is not a reliable plane normal on a smooth skinned surface.
bool SunReceiverGradient(float3 planeNormal, uint slice, out float2 gradient, out float incidence)
{
    gradient = 0.0f;
    incidence = 0.0f;
    const float4x4 projection = SunShadowViewProjection[slice];
    const float3 x = float3(projection[0][0], projection[1][0], projection[2][0]);
    const float3 y = float3(projection[0][1], projection[1][1], projection[2][1]);
    const float3 z = float3(projection[0][2], projection[1][2], projection[2][2]);
    const float x2 = dot(x, x), y2 = dot(y, y), z2 = dot(z, z);
    const float n2 = dot(planeNormal, planeNormal);
    if (!all(isfinite(float4(x2, y2, z2, n2))) ||
        min(x2, min(y2, z2)) <= 1.0e-12f || n2 <= 1.0e-12f)
        return false;
    const float nz = dot(planeNormal, z);
    incidence = abs(nz) * rsqrt(n2 * z2);
    // Обратная проекция плоскости теряет обусловленность при n·z = 0.
    // При cos <= 1/32 глубину за пределами центра больше не экстраполируем.
    if (!isfinite(incidence) || incidence <= 1.0f / 32.0f)
        return false;
    gradient = (-z2 / nz) * float2(2.0f * dot(planeNormal, x) / x2,
                                  -2.0f * dot(planeNormal, y) / y2);
    return all(isfinite(gradient));
}

float SunStoredDepth(int2 texel, uint slice)
{
    // Белая граница совпадает с аппаратным comparison sampler.
    return any(texel < 0) || any(texel >= (int)SunShadowResolution) ? 1.0f : SunShadow.Load(int4(texel, slice, 0));
}

float SunPlaneTap(int2 texel, float2 uv, float compareDepth, float2 gradient, uint slice)
{
    const float2 center = (float2(texel) + 0.5f) / (float)SunShadowResolution;
    return compareDepth + dot(center - uv, gradient) <= SunStoredDepth(texel, slice) ? 1.0f : 0.0f;
}

float SunPlaneVisibility(float2 uv, float compareDepth, float2 gradient, uint slice)
{
    const float2 pixel = uv * (float)SunShadowResolution - 0.5f;
    const int2 base = int2(floor(pixel));
    const float2 weight = frac(pixel);
    const float a = SunPlaneTap(base, uv, compareDepth, gradient, slice);
    const float b = SunPlaneTap(base + int2(1, 0), uv, compareDepth, gradient, slice);
    const float c = SunPlaneTap(base + int2(0, 1), uv, compareDepth, gradient, slice);
    const float d = SunPlaneTap(base + int2(1, 1), uv, compareDepth, gradient, slice);
    return lerp(lerp(a, b, weight.x), lerp(c, d, weight.x), weight.y);
}

)")
    + game_shadow12::ContinuousSunFilterHlsl + game_shadow12::IxRayPcf5Hlsl + R"(
float SunContinuousVisibility(float2 uv, float compareDepth, float3 planeNormal, uint slice, int radius)
{
    float2 gradient;
    float incidence;
    if (!SunReceiverGradient(planeNormal, slice, gradient, incidence))
    {
        // Нулевую нормаль намеренно передаёт путь skinned. Сохраняем PCF без коррекции.
        if (all(planeNormal == 0.0f))
            return ContinuousSunFilter(uv, compareDepth, 0.0f, slice, radius);
        return SunShadow.SampleCmpLevelZero(SunPointSampler, float3(uv, slice), compareDepth);
    }
    const float exactVisibility = ContinuousSunFilter(uv, compareDepth, gradient, slice, radius);
    [branch]
    if (incidence < 1.0f / 16.0f)
    {
        const float pointVisibility = SunShadow.SampleCmpLevelZero(SunPointSampler, float3(uv, slice), compareDepth);
        return lerp(pointVisibility, exactVisibility, smoothstep(1.0f / 32.0f, 1.0f / 16.0f, incidence));
    }
    return exactVisibility;
}

float SunFilterVisibility(float3 coords, float3 planeNormal, uint slice)
{
    const float2 uv = coords.xy;
    const float compareDepth = coords.z - SunDepthBias[slice];
#if defined(OGSR_DX12_CONTINUOUS_SUN) && OGSR_DX12_CONTINUOUS_SUN > 0
    return SunContinuousVisibility(uv, compareDepth, planeNormal, slice, OGSR_DX12_CONTINUOUS_SUN);
#else
#if !defined(OGSR_DX12_CONTINUOUS_SUN)
    if (SunFilter >= 9u && SunFilter <= 11u)
        return SunContinuousVisibility(uv, compareDepth, planeNormal, slice, (int)SunFilter - 8);
#endif
    if (SunFilter == 12u)
        return IxRayPcf5(uv, compareDepth, slice);
    float2 gradient;
    float incidence;
    if ((SunFilter == 4 || SunFilter == 7) &&
        SunReceiverGradient(planeNormal, slice, gradient, incidence) && incidence > 0.1f)
        return SunPlaneVisibility(uv, compareDepth, gradient, slice);
    if (SunFilter == 1)
        return SunShadow.SampleCmpLevelZero(SunPointSampler, float3(uv, slice), compareDepth);
    if (SunFilter == 5 || SunFilter == 6 || SunFilter == 8)
    {
        // Pair adjacent texels per axis. A midpoint comparison sample
        // averages two binary comparisons; a 2x2 pair represents four.
        // Weight the unpaired final row/column once, preserving the
        // original snapped, uniform box kernel and white-border semantics.
        const int radius = SunFilter == 5 ? 1 : SunFilter == 6 ? 2 : 3;
        const float resolution = (float)SunShadowResolution;
        const float2 center = floor(uv * resolution) + 0.5f;
        float sum = 0;
        [loop]
        for (int y = -radius; y <= radius; y += 2)
        {
            const float wy = y < radius ? 2.0f : 1.0f;
            [loop]
            for (int x = -radius; x <= radius; x += 2)
            {
                const float wx = x < radius ? 2.0f : 1.0f;
                const float2 offset = float2(x, y) + 0.5f * (float2(wx, wy) - 1.0f);
                sum += wx * wy * SunShadow.SampleCmpLevelZero(SunShadowSampler,
                    float3((center + offset) / resolution, slice), compareDepth);
            }
        }
        const int width = 2 * radius + 1;
        return sum / (float)(width * width);
    }
    float visibility = SunShadow.SampleCmpLevelZero(SunShadowSampler, float3(uv, slice), compareDepth);
    if (SunFilter == 2 || SunFilter == 4)
        return visibility;
    // Дополнительные две билинейные выборки только на границе тени.
    [branch]
    if (visibility > 0.0f && visibility < 1.0f)
    {
        const float2 offset = float2(0.75f, 0.5f) / (float)SunShadowResolution;
        visibility = (visibility +
            SunShadow.SampleCmpLevelZero(SunShadowSampler, float3(uv + offset, slice), compareDepth) +
            SunShadow.SampleCmpLevelZero(SunShadowSampler, float3(uv - offset, slice), compareDepth)) / 3.0f;
    }
    return visibility;
#endif
}
)"
R"(
struct SunSelection
{
    uint slice;
    uint nextSlice;
    float3 coords;
    float3 nextCoords;
    float blend;
    float fade;
};

bool UsesStockHudLighting()
{
    return (TextureMode & 2097152u) != 0;
}

SunSelection SelectSun(float3 position, float3 normal, float cosine)
{
    SunSelection selected = (SunSelection)0;
    selected.slice = selected.nextSlice = 4u;
    const uint count = min(LightingFlags.w, 4u);
    if (count == 0)
        return selected;
    const bool useDepth = SunCameraForward.w != 0.0f;
    const float depth = dot(position - CameraPosition.xyz, SunCameraForward.xyz);
    // У слоя оружия собственная ближняя плоскость. Его пиксели перед
    // world near могут лежать внутри уже записанной карты солнца.
    const bool beforeNear = UsesStockHudLighting() ? depth <= 0.0f : depth < SunCascadeData[0].x;
    if (useDepth && (beforeNear || depth > SunCascadeData[count - 1].y))
        return selected;
    [loop]
    for (uint index = 0; index < count; ++index)
    {
        if (useDepth && depth > SunCascadeData[index].y)
            continue;
        if (ProjectSunReceiver(position, normal, cosine, index, selected.coords))
        {
            selected.slice = index;
            break;
        }
    }
    if (selected.slice >= count)
        return selected;
    if (!useDepth)
    {
        const float2 edge = min(selected.coords.xy, 1.0f - selected.coords.xy);
        selected.fade = 1.0f - saturate(min(edge.x, edge.y) * 16.0f);
        return selected;
    }
    const float4 primary = SunCascadeData[selected.slice];
    const float4 farCascade = SunCascadeData[count - 1];
    selected.fade = smoothstep(farCascade.z, farCascade.y, depth);
    const uint next = selected.slice + 1;
    if (next < count && depth > primary.z &&
        ProjectSunReceiver(position, normal, cosine, next, selected.nextCoords))
    {
        selected.nextSlice = next;
        selected.blend = smoothstep(primary.z, primary.y, depth);
    }
    return selected;
}

float SunSelectedVisibility(SunSelection selected, float3 planeNormal)
{
    if (selected.slice >= 4)
        return 1.0f;
    float visibility = SunFilterVisibility(selected.coords, planeNormal, selected.slice);
    if (selected.nextSlice < 4)
        visibility = lerp(visibility, SunFilterVisibility(selected.nextCoords, planeNormal, selected.nextSlice), selected.blend);
    return lerp(visibility, 1.0f, selected.fade);
}

float SunVisibility(float3 position, float3 normal, float cosine, float3 planeNormal)
{
    return SunSelectedVisibility(SelectSun(position, normal, cosine), planeNormal);
}

float3 DebugSun(uint mode, SunSelection selected, float3 planeNormal, float cosine)
{
    const uint slice = selected.slice;
    if (slice >= 4)
        return float3(1, 0, 1);
    const float3 coords = selected.coords;
    const float resolution = (float)SunShadowResolution;
    const float stored = SunStoredDepth(int2(coords.xy * resolution), slice);
    const float bias = SunDepthBias[slice];
    if (mode == 19)
        return SunSelectedVisibility(selected, planeNormal).xxx;
    if (mode == 20)
    {
        const float delta = coords.z - bias - stored;
        return float3(saturate(delta * 1024.0f), saturate(-delta * 1024.0f), 0);
    }
    if (mode == 26) return float3(coords.xy, 0);
    if (mode == 27 || mode == 37) return coords.zzz;
    if (mode == 28) return stored.xxx;
    if (mode == 29) return float3(saturate(SunNormalOffset(slice, cosine) * 40.0f), saturate(bias * 10000), 0);
    if (mode == 30)
    {
        float2 gradient;
        float incidence;
        if (!SunReceiverGradient(planeNormal, slice, gradient, incidence))
            return float3(1, 0, 1);
        return float3(saturate(0.5f + gradient * 0.25f), 0);
    }
    const float2 weights = frac(coords.xy * resolution - 0.5f);
    if (mode == 31) return float3(weights, weights.x * weights.y);
    if (mode == 32)
    {
        const float2 texel = frac(coords.xy * resolution);
        const float2 edge = min(texel, 1.0f - texel);
        return step(0.1f, min(edge.x, edge.y)).xxx;
    }
    if (mode == 33)
    {
        const float3 colors[4] = {float3(1,0,0), float3(0,1,0), float3(0,0,1), float3(1,1,0)};
        return selected.nextSlice < 4 ? lerp(colors[slice], colors[selected.nextSlice], selected.blend) : colors[slice];
    }
    if (mode == 34) return float3(0, 1.0f - selected.fade, selected.fade);
    if (mode == 35) return float3(selected.blend, selected.fade, 0);
    if (mode == 36) return saturate(SunCascadeData[slice].w * 2.0f).xxx;
    return saturate(log2(1.0f + SunCasterCounts[slice]) / 16.0f).xxx;
}

)"
R"(// Explicit reasons: no map is expected; a bad layer/projection is not.
static const uint LOCAL_NO_MAP = 0;
static const uint LOCAL_VALID = 1;
static const uint LOCAL_OUTSIDE = 2;
static const uint LOCAL_BAD_LAYER = 3;
static const uint LOCAL_BAD_PROJECTION = 4;

bool ValidLocalAddress(uint4 address)
{
    [branch]
    if (address.x >= LocalShadowConfig.y || address.z == 0u)
        return false;
#if defined(OGSR_DX12_SHADOW_PAGE_TABLE)
    [branch]
    if (LocalShadowConfig.w != 0u)
        return address.x == 0u && address.z == LocalShadowConfig.w && address.y < LocalShadowConfig.z;
    const uint4 shape = LocalShadowPageShapes[min(address.x, max(LocalShadowConfig.y, 1u) - 1u)];
    return address.z == shape.x && address.z == shape.y && address.y < shape.z;
#else
    return address.x == 0u && address.y < LocalShadowConfig.z;
#endif
}

uint ProjectLocalFace(uint first, uint layer, uint faces, uint4 baseAddress, float3 receiver, out float3 coords)
{
    coords = 0.0f;
    if (layer >= LocalShadowConfig.x)
        return LOCAL_BAD_LAYER;
    const uint4 address = LocalShadowMatrices[LocalShadowMatrixIndex(layer)].address;
    const uint face = layer - first;
    if (!ValidLocalAddress(address) || address.x != baseAddress.x ||
        address.z != baseAddress.z || address.y < baseAddress.y ||
        address.y - baseAddress.y != face || address.w != (faces | (face << 8)))
        return LOCAL_BAD_LAYER;
    const float4 clipPosition = ProjectLocalMatrix(float4(receiver, 1.0f), layer);
    if (!all(isfinite(clipPosition)) || clipPosition.w <= 0.0f)
        return LOCAL_BAD_PROJECTION;
    const float3 projected = clipPosition.xyz / clipPosition.w;
    coords = float3(projected.xy * float2(0.5f, -0.5f) + 0.5f, projected.z);
    if (!all(isfinite(coords)))
        return LOCAL_BAD_PROJECTION;
    return all(coords > 0.0f) && all(coords < 1.0f) ? LOCAL_VALID : LOCAL_OUTSIDE;
}

uint ProjectLocalShadow(LocalLightData source, float3 position, float3 normal, float3 lightDirection,
                        out float3 coords, out uint layer, out float3 receiver)
{
    coords = 0.0f;
    layer = 0;
    receiver = position;
    if (source.type.y == 0)
        return LOCAL_NO_MAP;
    layer = source.type.y - 1;
    if (layer >= LocalShadowConfig.x || source.type.x > 1u)
        return LOCAL_BAD_LAYER;
    const uint faces = source.type.x == 0u ? 6u : 1u;
    const uint first = layer;
    if (faces > LocalShadowConfig.x - first)
        return LOCAL_BAD_LAYER;
    const uint4 baseAddress = LocalShadowMatrices[LocalShadowMatrixIndex(first)].address;
    if (!ValidLocalAddress(baseAddress) || baseAddress.w != faces)
        return LOCAL_BAD_LAYER;
    // Смещение задаётся в метрах. Грань point-карты выбирается уже
    // по смещённому приёмнику, который будет спроецирован в эту грань.
    const float3 lightPosition = source.positionInverseRangeSquared.xyz;
    const float footprint = clamp(length(position - lightPosition) / (float)baseAddress.z, 0.004f, 0.05f);
    receiver = position + lightDirection * 0.003f +
        normal * (footprint * (1.0f - saturate(dot(normal, lightDirection))));
    if (source.type.x == 0)
    {
        const float3 delta = receiver - lightPosition;
        const float3 axis = abs(delta);
        if (axis.x >= max(axis.y, axis.z))
            layer += delta.x >= 0.0f ? 0 : 1;
        else if (axis.y >= axis.z)
            layer += delta.y >= 0.0f ? 2 : 3;
        else
            layer += delta.z >= 0.0f ? 4 : 5;
    }
    return ProjectLocalFace(first, layer, faces, baseAddress, receiver, coords);
}

uint ProjectLocalShadow(LocalLightData source, float3 position, float3 normal, float3 lightDirection,
                        out float3 coords, out uint layer)
{
    float3 receiver;
    return ProjectLocalShadow(source, position, normal, lightDirection, coords, layer, receiver);
}

// Differentiate clip.xyz / clip.w along the geometric receiver plane.
// The common 1/w cancels when solving depth as a function of shadow UV.
float2 LocalReceiverGradient(float3 coords, float3 planeNormal, uint layer)
{
    const LocalShadowMatrix m = LocalShadowMatrices[LocalShadowMatrixIndex(layer)];
    const float3 w = m.column3.xyz;
    const float2 ndc = (coords.xy - 0.5f) * float2(2.0f, -2.0f);
    const float3 u = 0.5f * (m.column0.xyz - ndc.x * w);
    const float3 v = -0.5f * (m.column1.xyz - ndc.y * w);
    const float3 depth = m.column2.xyz - coords.z * w;
    const float3 ray = cross(u, v);
    const float determinant = dot(planeNormal, ray);
    if (abs(determinant) <= max(1.0e-8f, 0.01f * length(ray)))
        return 0.0f;
    const float2 gradient = float2(dot(depth, cross(v, planeNormal)),
                                   dot(depth, cross(planeNormal, u))) / determinant;
    return all(isfinite(gradient)) ? gradient : 0.0f;
}

float CompareLocalShadow(float2 uv, float3 coords, float2 gradient, uint4 address)
{
    if (!any(gradient))
        return LOCAL_SHADOW_PAGE(address.x).SampleCmpLevelZero(SunShadowSampler, float3(uv, address.y), coords.z);

    const float texel = rcp((float)address.z);
    const float2 pixel = uv * (float)address.z - 0.5f;
    const float2 base = floor(pixel);
    const float2 weight = frac(pixel);
    // Gather the same bilinear footprint, with the depth of the receiver
    // plane at each texel center. The clamp sampler repeats edge texels.
    const float4 depths = LOCAL_SHADOW_PAGE(address.x).GatherRed(WallmarkSampler,
        float3((base + 1.0f) * texel, address.y));
    const float2 low = min((base + 0.5f) * texel, 1.0f - 0.5f * texel) - coords.xy;
    const float2 high = min((base + 1.5f) * texel, 1.0f - 0.5f * texel) - coords.xy;
    const float4 reference = coords.z + gradient.x * float4(low.x, high.x, high.x, low.x) +
        gradient.y * float4(high.y, high.y, low.y, low.y);
    const float4 visible = step(reference, depths);
    return lerp(lerp(visible.w, visible.z, weight.x), lerp(visible.x, visible.y, weight.x), weight.y);
}

)"
    + game_shadow12::ContinuousLocalFilterHlsl + R"(
float SampleLocalVisibility(float3 coords, uint layer, float2 gradient)
{
    if (layer >= LocalShadowConfig.x)
        return 1.0f;
    const uint4 address = LocalShadowMatrices[LocalShadowMatrixIndex(layer)].address;
    if (!ValidLocalAddress(address))
        return 1.0f;
#if defined(OGSR_DX12_CONTINUOUS_LOCAL) && OGSR_DX12_CONTINUOUS_LOCAL > 0
    // Тот же радиус PCF3/5/7 приходит из frame CB. На RTX 5070 Laptop
    // константный аргумент приводил к отказу создания SM5.1 PSO.
    return ContinuousLocalFilter(coords, gradient, address, (int)clamp(LocalFilterRadius, 1u, 3u));
#else
#if !defined(OGSR_DX12_CONTINUOUS_LOCAL)
    if (LocalFilterRadius >= 1u && LocalFilterRadius <= 3u)
        return ContinuousLocalFilter(coords, gradient, address, (int)LocalFilterRadius);
#endif
    const float2 halfTexel = 0.5f / (float)address.z;
    const float2 center = clamp(coords.xy, halfTexel, 1.0f - halfTexel);
    float visibility = CompareLocalShadow(center, coords, gradient, address);
    [branch]
    if (visibility > 0.0f && visibility < 1.0f)
    {
        // Узкий PCF на границе. Не читаем белый border за последним текселем.
        const float2 offset = float2(0.55f, 0.55f) / (float)address.z;
        const float2 low = clamp(coords.xy - offset, halfTexel, 1.0f - halfTexel);
        const float2 high = clamp(coords.xy + offset, halfTexel, 1.0f - halfTexel);
        visibility = (visibility +
            CompareLocalShadow(low, coords, gradient, address) +
            CompareLocalShadow(high, coords, gradient, address)) / 3.0f;
    }
    return visibility;
#endif
}

float LocalVisibility(LocalLightData source, float3 position, float3 normal, float3 lightDirection, float3 planeNormal)
{
    float3 coords, receiver;
    uint layer;
    if (ProjectLocalShadow(source, position, normal, lightDirection, coords, layer, receiver) != LOCAL_VALID)
        return 1.0f;
    const float primary = SampleLocalVisibility(coords, layer, LocalReceiverGradient(coords, planeNormal, layer));
#if !defined(OGSR_DX12_CONTINUOUS_LOCAL) || OGSR_DX12_CONTINUOUS_LOCAL > 0
    if (source.type.x == 0 && LocalFilterRadius != 0u &&
        PointFaceBlendStart > 0.0f && PointFaceBlendStart < 1.0f)
    {
        const float3 delta = receiver - source.positionInverseRangeSquared.xyz;
        const float3 axis = abs(delta);
        const float largest = max(axis.x, max(axis.y, axis.z));
        if (largest > 0.0f)
        {
            const uint first = source.type.y - 1u;
            const uint4 baseAddress = LocalShadowMatrices[LocalShadowMatrixIndex(first)].address;
            float visibility = primary, total = 1.0f;
            [loop]
            for (uint i = 0; i < 3; ++i)
            {
                const uint other = first + 2 * i + (delta[i] < 0.0f ? 1u : 0u);
                const float weight = smoothstep(PointFaceBlendStart, 1.0f, axis[i] / largest);
                if (other == layer || weight <= 0.0f)
                    continue;
                float3 otherCoords;
                if (ProjectLocalFace(first, other, 6u, baseAddress, receiver, otherCoords) == LOCAL_VALID)
                {
                    visibility += weight * SampleLocalVisibility(otherCoords, other,
                        LocalReceiverGradient(otherCoords, planeNormal, other));
                    total += weight;
                }
            }
            return visibility / total;
        }
    }
#endif
    return primary;
}

bool DebugLightMatches(uint index)
{
    return DiagnosticLight.y == 0 || DiagnosticLight.x == index + 1;
}

float LocalFalloff(LocalLightData source, float3 toLight);
float LocalAngular(LocalLightData source, float3 normal, float3 lightDir);

float3 DebugLocalShadow(float3 position, float3 normal, float3 planeNormal, uint mode)
{
    [loop]
    for (uint index = 0; index < LightingFlags.z; ++index)
    {
        const LocalLightData source = LocalLights[index];
        const float3 delta = source.positionInverseRangeSquared.xyz - position;
        const float3 lightDirection = SafeDirection(delta);
        if (mode == 5)
        {
            if (DebugLightMatches(index) && LocalFalloff(source, delta) > 0.0f &&
                LocalAngular(source, normal, lightDirection) > 0.0f)
                return LocalVisibility(source, position, normal, lightDirection, planeNormal).xxx;
            continue;
        }
        if (!DebugLightMatches(index) || source.type.y == 0 ||
            dot(delta, delta) * source.positionInverseRangeSquared.w >= 1.0f ||
            (source.type.x != 0 && dot(-lightDirection, source.directionOuterCos.xyz) < source.directionOuterCos.w))
            continue;
        float3 coords;
        uint layer;
        if (ProjectLocalShadow(source, position, normal, lightDirection, coords, layer) != LOCAL_VALID)
            continue;
        if (mode == 40 || mode == 41)
        {
            const uint4 address = LocalShadowMatrices[LocalShadowMatrixIndex(layer)].address;
            if (mode == 40)
                return 0.15f + 0.85f * frac(float3(address.x + 1u, address.y + 1u, (address.w >> 8) + 1u) *
                    float3(0.618f, 0.381f, 0.173f));
            return (address.z / 1024.0f).xxx;
        }
        if (mode == 4)
        {
            const uint4 address = LocalShadowMatrices[LocalShadowMatrixIndex(layer)].address;
            const float3 sampleCoords = float3(coords.xy, address.y);
            const float depth = LOCAL_SHADOW_PAGE(address.x).SampleLevel(WallmarkSampler, sampleCoords, 0);
            const float nearDepth = asfloat(source.type.z);
            const float farDepth = asfloat(source.type.w);
            const float linearDepth = nearDepth * farDepth / lerp(farDepth, nearDepth, depth);
            return saturate((linearDepth - nearDepth) / (farDepth - nearDepth)).xxx;
        }
        if (mode == 44)
            return SampleLocalVisibility(coords, layer, LocalReceiverGradient(coords, planeNormal, layer)).xxx;
        return frac((layer + 1) * float3(0.618f, 0.381f, 0.173f));
    }
    return float3(0.12f, 0.0f, 0.12f);
}

float3 AmbientLighting()
{
    // hmodel R4 декодирует L_ambient перед сложением с линейным прямым
    // светом. IndirectHemi ниже уже вычитает декодированный базовый вклад.
    return UsesStockHudLighting() ? pow(max(0.0f, Ambient.rgb), 2.2f) : Ambient.rgb;
}

float3 IndirectHemi(float3 normal, float bakedHemi)
{
    if (HemiColor.w <= 0.0f || (TextureMode & (512u | 1024u | 4096u | 8192u)) == 0)
        return 0.0f;
    // R4 v_hemi: направленная полусфера модулируется одним запечённым каналом,
    // а для объектного 6-компонентного hemi_cube направление уже учтено в вершине.
    const float weight = (TextureMode & 8192u) != 0
        ? saturate(bakedHemi)
        : saturate(bakedHemi) * saturate(0.5f + 0.5f * normal.y);
    const float3 ambient = max(0.0f, Ambient.rgb);
    return pow(ambient + max(0.0f, HemiColor.rgb) * weight, 2.2f) - pow(ambient, 2.2f);
}

float LocalFalloff(LocalLightData source, float3 toLight)
{
    // R4 plight_local: q-linear falloff, .95 радиуса уже в снимке.
    return saturate(1.0f - max(0.1f, dot(toLight, toLight)) * source.positionInverseRangeSquared.w);
}

float LocalAngular(LocalLightData source, float3 normal, float3 lightDir)
{
    const float cone = source.type.x != 0 ?
        smoothstep(source.directionOuterCos.w, source.colorInnerCos.w,
                   dot(-lightDir, source.directionOuterCos.xyz)) : 1.0f;
    const float cosine = saturate(dot(normal, lightDir));
    return cone * cosine;
}

StructuredBuffer<uint2> ClusterRanges : register(t16);
StructuredBuffer<uint> ClusterLightIndices : register(t17);

bool LookupCluster(float3 world, float2 screen, out uint2 range)
{
    range = 0;
    [branch]
    if (ClusterGrid.z == 0 || any(screen < 0) || any(screen >= float2(ClusterTiles.xy)))
        return false;
    const float4 clip = mul(float4(world, 1.0f), ViewProjection);
    if (!(clip.w >= ClusterDepth.x && clip.w <= ClusterDepth.y))
        return false;
    const float2 projected = (clip.xy / clip.w * float2(0.5f, -0.5f) + 0.5f) * ClusterTiles.xy;
    if (!all(projected >= 0.0f) || !all(projected < float2(ClusterTiles.xy)))
        return false;
    const uint2 tile = uint2(screen) / ClusterTiles.zw;
    // Растровый экранный тайл может расходиться с повторной проекцией
    // интерполированных world coordinates. В таком кадре сохраняем полный цикл.
    if (any(tile != uint2(projected) / ClusterTiles.zw) || any(tile >= ClusterGrid.xy))
        return false;
    const uint z = min((uint)max(0.0f, log2(clip.w / ClusterDepth.x) * ClusterDepth.z), ClusterGrid.z - 1);
    const uint2 candidate = ClusterRanges[(z * ClusterGrid.y + tile.y) * ClusterGrid.x + tile.x];
    if (candidate.x > ClusterGrid.w || candidate.y > ClusterGrid.w - candidate.x || candidate.y > LightingFlags.z)
        return false;
    range = candidate;
    return true;
}

)"
+ gamehud12::kContactShadowsHlsl + R"(
#if OGSR_DX12_HUD_MATERIAL
struct HudMaterialShading
{
    float3 albedo;
    float3 f0;
    float3 view;
    float roughness;
    bool flora;
};
float3 HudDirectResponse(HudMaterialShading material, float3 normal, float3 lightDirection);
#endif
float3 LocalLighting(float3 normal, float3 position, float2 screen, float3 planeNormal, bool diagnostic, bool withShadows
#if OGSR_DX12_HUD_MATERIAL
    , float3 geometricNormal, HudMaterialShading material
#endif
)
{
#if !OGSR_DX12_HUD_MATERIAL
    const float3 geometricNormal = normal;
#endif
    float3 light = 0.0f;
    uint2 range = 0;
    const bool clustered = (TextureMode & 64u) == 0 && LookupCluster(position, screen, range);
    const uint count = clustered ? range.y : LightingFlags.z;
#if OGSR_DX12_HUD_CONTACT
    uint remainingContactLights = HudContactLocalLightLimit;
#endif
    [loop]
    for (uint item = 0; item < count; ++item)
    {
        uint index = item;
        [branch]
        if (clustered)
        {
            // Безопасный адрес даже при спекулятивной оценке ветки FXC.
            const uint last = max(ClusterGrid.w, 1u) - 1u;
            index = ClusterLightIndices[min(range.x + item, last)];
        }
        if (index >= LightingFlags.z || (diagnostic && !DebugLightMatches(index)))
            continue;
        // Root SRV не несёт размера. Защищаем загрузку и в случае,
        // когда FXC выносит её из условной ветви при трансформации цикла.
        const uint lastLight = max(LightingFlags.z, 1u) - 1u;
        const LocalLightData source = LocalLights[min(index, lastLight)];
        const float3 toLight = source.positionInverseRangeSquared.xyz - position;
        const float falloff = LocalFalloff(source, toLight);
        if (falloff <= 0.0f)
            continue;
        const float3 lightDir = SafeDirection(toLight);
        const float angular = LocalAngular(source, normal, lightDir);
        if (angular > 0.0f)
        {
            float visibility = withShadows ? LocalVisibility(source, position, geometricNormal, lightDir, planeNormal) : 1.0f;
#if OGSR_DX12_HUD_CONTACT
            if (withShadows && visibility > 0.0f && remainingContactLights != 0u)
            {
                --remainingContactLights;
                visibility = min(visibility, HudContactVisibility(position, geometricNormal, lightDir, length(toLight), screen));
            }
#endif
#if OGSR_DX12_HUD_MATERIAL
            const float cone = angular / max(1.0e-5f, saturate(dot(normal, lightDir)));
            const float3 response = HudDirectResponse(material, normal, lightDir) * cone;
            light += source.colorInnerCos.rgb * (pow(falloff, 2.2f) * visibility) * response;
#else
            light += source.colorInnerCos.rgb * (pow(falloff, 2.2f) * angular * visibility);
#endif
        }
    }
    return light;
}

float4 SampleBaseColor(float2 uv)
{
    return (TextureMode & 16) != 0 ? BaseColor.SampleLevel(WallmarkSampler, uv, 0) :
        BaseColor.Sample(BaseSampler, uv);
}

void ApplyAlphaTest(float alpha)
{
    if ((TextureMode & 2) != 0)
        clip(alpha - AlphaThreshold);
}

float DistanceFog(float3 world)
{
    return saturate((length(world - CameraPosition.xyz) - FogNear) * FogInverseRange);
}

float3 ToDisplay(float3 color)
{
    color = saturate(color);
    return max(min(12.92f * color, 0.04045f),
               1.055f * pow(color, 1.0f / 2.4f) - 0.055f);
}

float3 ToSceneColor(float3 radiance)
{
#if OGSR_DX12_SCENE_HDR
    return radiance;
#else
    return ToDisplay(radiance);
#endif
}

float3 TerrainAlbedo(float3 baseLinear, float2 uv, float3 world)
{
    // R4 ограничивает detail range. Плавный переход сохраняет базовый слой
    // за пределами полезной дальности и убирает пять дальних выборок.
    const float3 viewOffset = world - CameraPosition.xyz;
    const float distanceSquared = dot(viewOffset, viewOffset);
    const float2 uvDx = ddx(uv);
    const float2 uvDy = ddy(uv);
    if (distanceSquared >= 2500.0f)
        return baseLinear;
    const float4 mask = TerrainMask.SampleGrad(BaseSampler, uv, uvDx, uvDy);
    const float weight = dot(mask, 1.0f);
    if (weight <= 1.0e-5f)
        return baseLinear;
    const float2 detailUv = uv * TerrainScale;
    const float2 detailDx = uvDx * TerrainScale;
    const float2 detailDy = uvDy * TerrainScale;
    const float3 layers = (TerrainRed.SampleGrad(BaseSampler, detailUv, detailDx, detailDy).rgb * mask.r +
        TerrainGreen.SampleGrad(BaseSampler, detailUv, detailDx, detailDy).rgb * mask.g +
        TerrainBlue.SampleGrad(BaseSampler, detailUv, detailDx, detailDy).rgb * mask.b +
        TerrainAlpha.SampleGrad(BaseSampler, detailUv, detailDx, detailDy).rgb * mask.a) / weight;
    const float3 encoded = saturate(2.0f * ToDisplay(baseLinear) * layers);
    const float3 decoded = lerp(encoded / 12.92f, pow((encoded + 0.055f) / 1.055f, 2.4f),
                               step(0.04045f, encoded));
    return lerp(baseLinear, decoded, 1.0f - smoothstep(1225.0f, 2500.0f, distanceSquared));
}

)"
+ gamehud12::kHudSelflightMathHlsl + gameworldemissive12::kCompositionHlsl + gamehud12::kMaterialLightingHlsl + R"(
#if OGSR_DX12_SOLAR_PROBE
RasterizerOrderedByteAddressBuffer SolarProbe : register(u1);
cbuffer SolarProbeCB : register(b8) { uint2 SolarProbePixel; }

void StoreSolarSample(uint index, uint slice, float3 coords, float3 world, float cosine)
{
    if (slice >= 4)
        return;
    const uint2 texel = uint2(coords.xy * (float)SunShadowResolution);
    const float stored = SunStoredDepth(int2(texel), slice);
    const float bias = SunDepthBias[slice];
    const float4 raw = mul(float4(world, 1.0f), SunShadowViewProjection[slice]);
    const uint offset = 48 + index * 32;
    SolarProbe.Store4(offset, asuint(float4(coords, stored)));
    SolarProbe.Store4(offset + 16,
        asuint(float4(raw.z / raw.w, SunNormalOffset(slice, cosine), bias, coords.z - bias - stored)));
    SolarProbe.Store2(112 + index * 8, texel);
}

void StoreSolarProbe(PSInput input, float3 normal, float cosine)
{
    // Повторяем LESS для непрозрачного прохода после alpha test.
    // ROV сохраняет порядок записи при равной глубине.
    if (input.position.z >= asfloat(SolarProbe.Load(0)))
        return;
    const SunSelection selection = SelectSun(input.world, normal, cosine);
    SolarProbe.Store4(0, uint4(asuint(input.position.z), DiagnosticLight.w, DiagnosticLight.z, MaterialId));
    SolarProbe.Store4(16, uint4(asuint(input.world), TextureMode));
    SolarProbe.Store4(32, uint4(selection.slice, selection.nextSlice, asuint(selection.blend), asuint(selection.fade)));
    StoreSolarSample(0, selection.slice, selection.coords, input.world, cosine);
    StoreSolarSample(1, selection.nextSlice, selection.nextCoords, input.world, cosine);
}
#endif

float4 main(PSInput input, bool frontFace : SV_IsFrontFace) : SV_Target
{
    // Считаем производные плоскости до clip и ветвления на режимы материалов.
    // Для skinned-персонажей (kSkinnedMaterial = 65536) гладкая деформируемая
    // поверхность не является плоскостью, поэтому экранная производная не используется.
    const bool sharedSunProbe = SunFilter >= 9u && SunFilter <= 12u;
    const bool useReceiverPlane = (TextureMode & 65536u) == 0 &&
        (LocalShadowConfig.x != 0u || SunFilter == 4 || sharedSunProbe || ViewMode == 24 || ViewMode == 30);
    const float3 correctedPlaneNormal = useReceiverPlane ?
        SunPlaneNormal(ddx_fine(input.world), ddy_fine(input.world)) : 0.0f;
    const bool flipNormal = !frontFace && (TextureMode & 32) != 0;
    const float3 geometricNormal = SafeDirection(flipNormal ? -input.normal : input.normal);
    float2 materialUv = input.uv;
#if OGSR_DX12_HUD_MATERIAL
    const float3 viewDirection = SafeDirection(CameraPosition.xyz - input.world);
    materialUv = HudMaterialUv(input, viewDirection);
    float gloss;
    const float3 n = HudShadingNormal(input, geometricNormal, materialUv, flipNormal, gloss);
#else
    const float3 n = geometricNormal;
#endif
    float4 baseColor = float4(0.72f, 0.72f, 0.76f, 1.0f);
    const bool textured = (TextureMode & 1) != 0;
    if (textured)
    {
#if OGSR_DX12_HUD_MATERIAL
        baseColor = HudBaseColor(input, materialUv);
#else
        baseColor = SampleBaseColor(materialUv);
#endif
    }
#if OGSR_DX12_HUD_MATERIAL
    const HudMaterialShading material = ReadHudMaterial(baseColor.rgb, gloss, input.hudMaterial.x, viewDirection);
#endif
    const bool hudSelflight = (TextureMode & 262144u) != 0;
    const bool worldLamp = (TextureMode & 524288u) != 0;
    const bool worldEmissive = worldLamp || (TextureMode & 1048576u) != 0;
    if (hudSelflight)
        baseColor.rgb = DecodeHudSelflight(baseColor.rgb);
    if (worldEmissive)
        baseColor.rgb = DecodeWorldEmissive(baseColor.rgb);
    ApplyAlphaTest(baseColor.a);
    if (ViewMode == 1)
        return float4(frac((MaterialId + 1) * float3(0.618f, 0.381f, 0.173f)), 1.0f);
    if (ViewMode == 2)
        return float4(frac(input.uv), saturate(n.y * 0.5f + 0.5f), 1.0f);
    if (ViewMode == 3)
        return textured ? float4(0.1f, 0.1f, 0.1f, 1.0f)
                        : float4(0.9f, 0.1f, 0.1f, 1.0f);
    if ((ViewMode >= 4 && ViewMode <= 6) || ViewMode == 40 || ViewMode == 44)
        return float4(DebugLocalShadow(input.world, n, correctedPlaneNormal, ViewMode), 1.0f);
    if (ViewMode == 41)
        return DiagnosticLight.y != 0 ? float4(DebugLocalShadow(input.world, n, correctedPlaneNormal, ViewMode), 1.0f) :
            float4((LightingFlags.w != 0u ? SunShadowResolution / 4096.0f : 0.0f).xxx, 1.0f);
    if (ViewMode == 42)
    {
        if ((TextureMode & 16384u) != 0) return float4(0.15f, 0.8f, 0.15f, 1);
        if ((TextureMode & 32768u) != 0) return float4(0.7f, 0.4f, 0.15f, 1);
        if ((TextureMode & 4096u) != 0) return float4(0.5f, 0.55f, 0.3f, 1);
        if ((TextureMode & 2u) != 0) return float4(0.7f, 0.25f, 0.65f, 1);
        if ((TextureMode & 8u) != 0) return float4(0.2f, 0.55f, 0.85f, 1);
        return float4(0.35f, 0.35f, 0.35f, 1);
    }
    if ((TextureMode & 2048u) != 0)
        baseColor.rgb = TerrainAlbedo(baseColor.rgb, input.uv, input.world);
    if (ViewMode == 7)
    {
#if OGSR_DX12_HUD_MATERIAL
        return float4(baseColor.rgb, 1.0f);
#else
        return float4(ToDisplay(baseColor.rgb), 1.0f);
#endif
    }
    if (ViewMode == 8)
        return float4(n * 0.5f + 0.5f, 1.0f);
    float bakedHemi = input.hemi;
    if ((TextureMode & 1024u) != 0 && HemiColor.w > 0.0f)
        bakedHemi = HemiLightmap.Sample(WallmarkSampler, input.lmapUv).a; // CoP: s_hemi alpha.
    if ((TextureMode & 4096u) != 0)
        bakedHemi = baseColor.a; // BmmD terrain: alpha базового слоя перед detail.
    if (ViewMode == 39)
        return float4(saturate(bakedHemi).xxx, 1.0f);
    if (ViewMode == 10)
        return float4(ToDisplay(IndirectHemi(n, bakedHemi)), 1.0f);
    if (ViewMode == 15 || ViewMode == 16)
    {
        const uint count = LightingFlags.z;
        if (DiagnosticLight.x == 0 || DiagnosticLight.x > count)
            return float4(1.0f, 0.0f, 1.0f, 1.0f);
        if (ViewMode == 16)
            return float4(DiagnosticLight.x / (float)max((uint)LEGACY_DIAGNOSTIC_LIGHT_SCALE,count),
                          (DiagnosticLight.w & 255u) / 255.0f, DiagnosticLight.z / 2.0f, 1.0f);
        const LocalLightData source = LocalLights[DiagnosticLight.x - 1];
        const float3 toLight = source.positionInverseRangeSquared.xyz - input.world;
        const float falloff = LocalFalloff(source, toLight);
        const float3 lightDir = SafeDirection(toLight);
        const float angular = LocalAngular(source, n, lightDir);
        const float3 raw = source.colorInnerCos.rgb * (pow(falloff, 2.2f) * angular);
        const float visibility = falloff > 0.0f && angular > 0.0f ?
            LocalVisibility(source, input.world, geometricNormal, lightDir, correctedPlaneNormal) : 1.0f;
        return float4(falloff, visibility, dot(raw * visibility, float3(0.2126f, 0.7152f, 0.0722f)), 1.0f);
    }
    if (ViewMode == 17)
        return float4(saturate(0.5f + (input.world - DiagnosticOrigin.xyz) * (1.0f / 16.0f)), 1.0f);
    if (ViewMode == 18)
    {
        const uint count = LightingFlags.z;
        if (DiagnosticLight.x == 0 || DiagnosticLight.x > count)
            return float4(1, 0, 1, 1);
        const LocalLightData source = LocalLights[DiagnosticLight.x - 1];
        const float3 delta = source.positionInverseRangeSquared.xyz - input.world;
        const float3 direction = SafeDirection(delta);
        if (LocalFalloff(source, delta) <= 0.0f || LocalAngular(source, n, direction) <= 0.0f)
            return float4(0, 0, 0, 1);
        float3 coords;
        uint layer;
        const uint status = ProjectLocalShadow(source, input.world, geometricNormal, direction, coords, layer);
        if (status == LOCAL_NO_MAP) return float4(1, 0, 0, 1);
        if (status == LOCAL_OUTSIDE) return float4(1, 1, 0, 1);
        if (status == LOCAL_BAD_LAYER) return float4(0, 1, 1, 1);
        if (status == LOCAL_BAD_PROJECTION) return float4(1, 0, 1, 1);
        return float4(0, 0.25f + 0.75f * SampleLocalVisibility(coords, layer,
            LocalReceiverGradient(coords, correctedPlaneNormal, layer)), 0, 1);
    }
    const float sunCosine = LightingFlags.y != 0 ? saturate(dot(n, -SunDirection.xyz)) : 0.0f;
    const float receiverSunCosine = LightingFlags.y != 0 ?
        saturate(dot(geometricNormal, -SunDirection.xyz)) : 0.0f;
#if OGSR_DX12_SOLAR_PROBE
    [branch] if (all(uint2(input.position.xy) == SolarProbePixel))
        StoreSolarProbe(input, geometricNormal, receiverSunCosine);
#endif
    // Geometric receiver plane, computed before the light-dependent branch.
    const bool continuousReceiverPlane = SunFilter == 7
#if OGSR_DX12_HUD_MATERIAL
        && (TextureMode & 65536u) == 0
#endif
        ;
    const float3 planeNormal = continuousReceiverPlane ? SafeDirection(cross(ddx(input.world), ddy(input.world))) :
        (SunFilter == 4 || sharedSunProbe || ViewMode == 24 || ViewMode == 30 ? correctedPlaneNormal : 0.0f);
    if (ViewMode == 19 || ViewMode == 20 || (ViewMode >= 26 && ViewMode <= 38))
        return float4(DebugSun(ViewMode, SelectSun(input.world, geometricNormal, receiverSunCosine),
            planeNormal, receiverSunCosine), 1);
    if (ViewMode == 21)
        return float4(ToDisplay(AmbientLighting()), 1);
    if (ViewMode == 22)
        return float4(ToDisplay(SunColor.rgb * sunCosine *
            SunVisibility(input.world, geometricNormal, receiverSunCosine, planeNormal)), 1);
    if (ViewMode == 43)
        return float4(ToDisplay(SunColor.rgb * sunCosine), 1);
    if (ViewMode == 24)
        return float4(planeNormal * (dot(planeNormal, n) < 0.0f ? -0.5f : 0.5f) + 0.5f, 1);

    // FXC встраивает LocalLighting в каждый вызов. Один вызов сохраняет
    // параметры диагностики и основной сцены и уменьшает полный DXBC.
    const bool sceneLit = (TextureMode & 4) == 0 && LightingFlags.x != 0;
    const bool diagnosticLocal = ViewMode == 13 || ViewMode == 14;
    const bool displayLocal = ViewMode == 14 || ViewMode == 23;
    float3 localLighting = 0.0f;
    [branch] if (sceneLit || diagnosticLocal || displayLocal)
        localLighting = LocalLighting(n, input.world, input.position.xy, correctedPlaneNormal,
            diagnosticLocal, ViewMode != 14
#if OGSR_DX12_HUD_MATERIAL
            , geometricNormal, material
#endif
        );
    if (displayLocal)
        return float4(ToDisplay(localLighting), 1);
    if (ViewMode == 13)
    {
        const float3 luminance = float3(0.2126f, 0.7152f, 0.0722f);
        const float direct = dot(SunColor.rgb * sunCosine, luminance);
        const float local = dot(localLighting, luminance);
        const float3 display = ToDisplay(float3(direct, 0.0f, local));
        return float4(display.r, SunVisibility(input.world, geometricNormal, receiverSunCosine, planeNormal), display.b, 1.0f);
    }
    float3 light = 1.0f;
    if ((TextureMode & 4) == 0)
    {
        if (LightingFlags.x != 0)
        {
#if OGSR_DX12_HUD_MATERIAL
            float3 environmentSpecular;
            const float3 environmentDiffuse = HudIndirectResponse(material, n, bakedHemi, environmentSpecular);
            if (ViewMode == 53)
                return float4(ToDisplay(environmentDiffuse), 1.0f);
            if (ViewMode == 54)
                return float4(ToDisplay(environmentSpecular), 1.0f);
            if (ViewMode == 55)
                return float4(gloss, material.roughness, input.hudMaterial.x, 1.0f);
            light = environmentDiffuse + environmentSpecular + localLighting;
#else
            light = AmbientLighting() + IndirectHemi(n, bakedHemi) + localLighting;
#endif
            if (sunCosine > 0.0f)
            {
                float visibility = SunVisibility(input.world, geometricNormal, receiverSunCosine, planeNormal);
#if OGSR_DX12_HUD_CONTACT
                if (visibility > 0.0f)
                    visibility = min(visibility, HudContactVisibility(input.world, geometricNormal, -SunDirection.xyz, 1.0f, input.position.xy));
#endif
#if OGSR_DX12_HUD_MATERIAL
                light += SunColor.rgb * (visibility * HudDirectResponse(material, n, -SunDirection.xyz));
#else
                light += SunColor.rgb * (sunCosine * visibility);
#endif
            }
        }
        else
        {
            const float3 sunDir = normalize(float3(-0.42f, 0.78f, 0.35f));
            const float sun = saturate(dot(n, sunDir));
            const float sky = saturate(n.y) * 0.22f;
            light = 0.55f + 0.45f * sun + sky;
        }
    }
    if (ViewMode == 9)
        return float4(ToDisplay(light), 1.0f);
    // Diagnostic HDR over-range: red marks a channel that would be clipped
    // by the existing LDR final composition. No production exposure change.
#if OGSR_DX12_HUD_MATERIAL
    const float3 lit = sceneLit ? light : HudGammaDecode(baseColor.rgb) * light;
#else
    const float3 lit = baseColor.rgb * light;
#endif
    if (ViewMode == 25)
        return float4(saturate(max(lit - 1.0f, 0.0f)), 1);
    float3 linearColor = hudSelflight ? ComposeHudSelflight(lit, baseColor.rgb, AlphaThreshold) : lit;
    if (worldEmissive)
    {
        const float4 accumulator = WorldEmissiveAccumulator(baseColor.rgb, worldLamp, AlphaThreshold);
        linearColor = ComposeWorldEmissive(lit, baseColor.rgb, accumulator);
    }
    float alpha = (TextureMode & 8) != 0 ? baseColor.a : 1.0f;
    // Прозрачная вода до переноса R4 scene/depth/refraction: DDS alpha
    // меняет непрозрачность базового слоя, оставляя геометрию за водой видимой.
    if ((TextureMode & 64) != 0)
        alpha = lerp(0.25f, 0.60f, alpha);
    const float fog = ViewMode == 0 ? DistanceFog(input.world) : 0.0f;
    const float3 color = lerp(linearColor, FogColor.rgb, fog);
    return float4(ViewMode == 0 ? ToSceneColor(color) : ToDisplay(color), alpha);
}

void shadowMain(ShadowInterpolants input)
{
    if ((TextureMode & 2) != 0)
    {
        const float alpha = MaterialId != 0 ?
            BaseColor.SampleBias(ModelShadowAlphaSampler, input.uv, asfloat(ViewMode)).a :
            SampleBaseColor(input.uv).a;
        ApplyAlphaTest(alpha);
    }
}

void hudCoverageMain(PSInput input)
{
    if ((TextureMode & 2) != 0)
    {
#if OGSR_DX12_HUD_MATERIAL
        const float2 uv = HudMaterialUv(input, SafeDirection(CameraPosition.xyz - input.world));
        ApplyAlphaTest(HudBaseColor(input, uv).a);
#else
        ApplyAlphaTest((TextureMode & 1) != 0 ? SampleBaseColor(input.uv).a : 1.0f);
#endif
    }
}
)";

// Шесть плоскостей из row-vector ViewProjection (как в GameDx12Bridge.cpp).
using FrustumPlane = game_shadow12::ShadowCullPlane;

bool NormalizePlane(FrustumPlane& plane)
{
    const float length =
        std::sqrt(plane.nx * plane.nx + plane.ny * plane.ny + plane.nz * plane.nz);
    if (!std::isfinite(length) || length < 1.0e-9f)
        return false;
    plane.nx /= length;
    plane.ny /= length;
    plane.nz /= length;
    plane.d /= length;
    return true;
}

bool BuildFrustum(const DirectX::XMFLOAT4X4& full, FrustumPlane planes[6])
{
    float column[4][4] = {};
    for (uint32_t row = 0; row < 4; ++row)
        for (uint32_t index = 0; index < 4; ++index)
            column[index][row] = full.m[row][index];

    const auto set = [&planes, &column](uint32_t index, float sign0, float sign3)
    {
        FrustumPlane& plane = planes[index];
        plane.nx = column[0][0] * sign0 + column[3][0] * sign3;
        plane.ny = column[0][1] * sign0 + column[3][1] * sign3;
        plane.nz = column[0][2] * sign0 + column[3][2] * sign3;
        plane.d = column[0][3] * sign0 + column[3][3] * sign3;
        return NormalizePlane(plane);
    };
    const auto setAxis = [&planes, &column](uint32_t index, float sign1,
                                            float sign3)
    {
        FrustumPlane& plane = planes[index];
        plane.nx = column[1][0] * sign1 + column[3][0] * sign3;
        plane.ny = column[1][1] * sign1 + column[3][1] * sign3;
        plane.nz = column[1][2] * sign1 + column[3][2] * sign3;
        plane.d = column[1][3] * sign1 + column[3][3] * sign3;
        return NormalizePlane(plane);
    };

    if (!set(0, 1.0f, 1.0f) || !set(1, -1.0f, 1.0f) ||
        !setAxis(2, 1.0f, 1.0f) || !setAxis(3, -1.0f, 1.0f))
        return false;

    FrustumPlane& nearPlane = planes[4];
    nearPlane.nx = column[2][0];
    nearPlane.ny = column[2][1];
    nearPlane.nz = column[2][2];
    nearPlane.d = column[2][3];
    FrustumPlane& farPlane = planes[5];
    farPlane.nx = column[3][0] - column[2][0];
    farPlane.ny = column[3][1] - column[2][1];
    farPlane.nz = column[3][2] - column[2][2];
    farPlane.d = column[3][3] - column[2][3];
    return NormalizePlane(nearPlane) && NormalizePlane(farPlane);
}

bool SphereInside(const FrustumPlane planes[6], const float center[3],
                  float radius)
{
    return game_shadow12::ShadowSphereInside(planes, center, radius);
}

bool BoxInside(const FrustumPlane* planes, const float minimum[3], const float maximum[3])
{
    for (uint32_t index = 0; index < 6; ++index)
    {
        const auto& plane = planes[index];
        const float x = plane.nx >= 0.0f ? maximum[0] : minimum[0];
        const float y = plane.ny >= 0.0f ? maximum[1] : minimum[1];
        const float z = plane.nz >= 0.0f ? maximum[2] : minimum[2];
        if (plane.nx * x + plane.ny * y + plane.nz * z + plane.d < 0.0f)
            return false;
    }
    return true;
}

struct LocalShadowViews
{
    std::array<std::array<FrustumPlane, 6>, kLocalShadowLayers> frusta{};
    std::array<bool, kLocalShadowLayers> active{};
    std::vector<uint8_t> invalidProjection;
    std::vector<uint8_t> suppressed;
    uint32_t count = 0;
};

struct LocalProjection
{
    std::array<DirectX::XMFLOAT4X4, kPointShadowFaces> matrices{};
    std::array<std::array<FrustumPlane, 6>, kPointShadowFaces> frusta{};
    uint32_t count = 0;
};

bool BuildLocalShadowProjection(const gamelight12::LocalLight& light, LocalProjection& result)
{
    using namespace DirectX;
    constexpr gamelight12::Vec3 cubeDirections[] = {
        {1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}
    };
    constexpr gamelight12::Vec3 cubeUp[] = {
        {0, 1, 0}, {0, 1, 0}, {0, 0, -1}, {0, 0, 1}, {0, 1, 0}, {0, 1, 0}
    };
    static_assert(std::size(cubeDirections) == kPointShadowFaces);
    const bool spot = light.type == gamelight12::LocalType::Spot;
    const uint32_t faceCount = spot ? 1u : kPointShadowFaces;
    // Поля фильтрации по краям карты и на стыках шести граней.
    const float nominalFov = spot ? 2.0f * std::acos(light.outerCos) : XM_PIDIV2;
    float fov = nominalFov + 0.04f;
    if (SceneLocalFilterRadius() != 0 &&
        !game_shadow12::GuardedLocalFov(nominalFov, game_shadow12::MinShadowMapResolution, fov, !spot))
        return false;
    if (!std::isfinite(fov) || fov <= 0.0f || fov >= XM_PI)
        return false;
    const auto vector = [](const gamelight12::Vec3& v) { return XMVectorSet(v.x, v.y, v.z, 0.0f); };
    const XMVECTOR eye = vector(light.position);
    if (!std::isfinite(light.shadowNear) || !std::isfinite(light.shadowFar) ||
        light.shadowNear <= 0.0f || light.shadowFar <= light.shadowNear)
        return false;
    const XMMATRIX projection = XMMatrixPerspectiveFovLH(fov, 1.0f, light.shadowNear, light.shadowFar);
    for (uint32_t face = 0; face < faceCount; ++face)
    {
        const auto direction = vector(spot ? light.direction : cubeDirections[face]);
        const auto up = spot ? game_shadow12::SpotShadowUp(direction, vector(light.shadowRight)) : vector(cubeUp[face]);
        DirectX::XMFLOAT4X4 matrix;
        XMStoreFloat4x4(&matrix, XMMatrixLookToLH(eye, direction, up) * projection);
        if (!FiniteMatrix(matrix) || !BuildFrustum(matrix, result.frusta[face].data()))
            return false;
        result.matrices[face] = Transpose(matrix);
    }
    result.count = faceCount;
    return true;
}

bool SelectLocalShadowViews(const gamelight12::FrameSnapshot& lighting,
    uint32_t banks, game_shadow12::LocalAllocationState& previous,
    const SceneFrameConstants& constants, std::span<LocalLightGpu> localLights,
    std::span<LocalShadowGpuProjection> localProjections, LocalShadowViews& views)
{
    const uint32_t lightCount = constants.lightingFlags[2];
    if (lightCount != localLights.size() || lightCount != lighting.localLights.size() ||
        lightCount != views.invalidProjection.size() || lightCount != views.suppressed.size() ||
        !game_shadow12::ValidBanks(banks) || localProjections.size() != banks * game_shadow12::LayersPerBank)
        return false;
    std::vector<game_shadow12::LocalCandidate> candidates(lightCount);
    // Validate all eligible projections, but retain only selected matrices.
    // Rebuild the small set of winners instead of storing six matrices and
    // six frusta for every visible light in a potentially large frame.
    for (uint32_t i = 0; i < lightCount; ++i)
    {
        const auto& light = lighting.localLights[i];
        if (!light.castsShadow || !light.id)
            continue;
        LocalProjection validation;
        if (!BuildLocalShadowProjection(light, validation))
        {
            views.invalidProjection[i] = true;
            continue;
        }
        candidates[i] = {light.id, light.selectionScore,
            light.type == gamelight12::LocalType::Spot, light.nearVolume, true};
    }
    const auto plan = game_shadow12::AllocateLocalShadows(
        std::span(candidates.data(), lightCount), banks, lighting.levelSession, lighting.levelEpoch,
        previous, SceneStableLocalPriorityRequested());
    if (plan.eligibleCandidates.size() != lightCount) return false;
    for (uint32_t slot = 0; slot < banks * game_shadow12::SlotsPerBank; ++slot)
    {
        const uint32_t index = plan.candidate[slot];
        if (index == game_shadow12::NoCandidate)
            continue;
        const auto& light = lighting.localLights[index];
        LocalProjection projection;
        if (!BuildLocalShadowProjection(light, projection)) return false;
        const uint32_t first = game_shadow12::SlotBase(slot);
        for (uint32_t face = 0; face < projection.count; ++face)
        {
            const uint32_t layer = first + face;
            localProjections[layer].matrix = projection.matrices[face];
            views.frusta[layer] = projection.frusta[face];
            views.active[layer] = true;
            ++views.count;
        }
        auto& type = localLights[index].type;
        type[1] = first + 1;
        type[2] = std::bit_cast<uint32_t>(light.shadowNear);
        type[3] = std::bit_cast<uint32_t>(light.shadowFar);
    }
    previous = plan.next;
    uint32_t suppressed = 0;
    // Explicit A/B policy only: suppress direct contribution of eligible
    // shadow-casting lights that have no map. Never suppress genuine unshadowed
    // lights or the deliberate NoLocalShadows mode. Default remains legacy.
    if (SceneSuppressUnmappedLocalLightsRequested())
        for (uint32_t i = 0; i < lightCount; ++i)
            if (plan.eligibleCandidates[i] != 0 && lighting.localLights[i].sourceShadow &&
                localLights[i].type[1] == 0)
            {
                auto& color = localLights[i].colorInnerCos;
                color.x = color.y = color.z = 0.0f;
                views.suppressed[i] = true;
                ++suppressed;
            }
    if (lighting.frame % 120 == 0 || lighting.diagnosticBurst)
        Msg("ph_dx12_lsa: frame=%llu banks=%u eligible=%u assigned=%u retained=%u released=%u misses=%u suppressed=%u views=%u",
            static_cast<unsigned long long>(lighting.frame), banks, plan.eligible, plan.assigned,
            plan.retained, plan.released, plan.misses, suppressed, views.count);
    return true;
}

uint32_t SceneViewMode()
{
    static const uint32_t mode = []
    {
        const char* value = std::getenv("OGSR_DX12_GAME_SCENE_VIEW");
        if (value == nullptr || value[0] == '\0')
            return 0u;
        const unsigned long parsed = std::strtoul(value, nullptr, 10);
        return parsed <= 44ul ? static_cast<uint32_t>(parsed) : 0u;
    }();
    return mode;
}

bool SceneCullDisabled()
{
    static const bool disabled = []
    {
        const char* value = std::getenv("OGSR_DX12_GAME_SCENE_CULL");
        return value != nullptr && std::strcmp(value, "0") == 0;
    }();
    return disabled;
}

// Диагностика: принудительно отключить alpha-test clip. Нужна, чтобы
// отделить «геометрия не загружена» от «материал вырезан порогом».
bool SceneAlphaTestDisabled()
{
    static const bool disabled = []
    {
        const char* value = std::getenv("OGSR_DX12_GAME_SCENE_NOTEST");
        return value != nullptr && std::strcmp(value, "1") == 0;
    }();
    return disabled;
}

const std::array<uint32_t, 2>& R1VisualSelection()
{
    static const auto selected = []
    {
        constexpr std::array<uint32_t, 2> empty{UINT32_MAX, UINT32_MAX};
        const char* value = std::getenv("OGSR_DX12_GAME_R1_VISUAL_ID");
        if (!value || !*value)
            return empty;

        auto ids = empty;
        std::string_view remaining(value);
        for (auto& id : ids)
        {
            const auto comma = remaining.find(',');
            auto token = remaining.substr(0, comma);
            const auto first = token.find_first_not_of(" \t");
            if (first == token.npos)
                break;
            token = token.substr(first, token.find_last_not_of(" \t") - first + 1);
            const char* end = token.data() + token.size();
            const auto parse = std::from_chars(token.data(), end, id);
            if (parse.ec != std::errc{} || parse.ptr != end || id == UINT32_MAX)
                break;
            if (comma == remaining.npos)
            {
                if (ids[1] == ids[0])
                    ids[1] = UINT32_MAX;
                return ids;
            }
            remaining.remove_prefix(comma + 1);
        }
        Msg("ph_dx12_f43_r1: invalid OGSR_DX12_GAME_R1_VISUAL_ID expected one or two decimal IDs");
        return empty;
    }();
    return selected;
}

uint8_t R1VisualTraceSlot(const std::array<uint32_t, 2>& selected, uint32_t visualId)
{
    for (uint8_t slot = 0; slot < selected.size(); ++slot)
        if (selected[slot] != UINT32_MAX && selected[slot] == visualId)
            return slot;
    return UINT8_MAX;
}

// F4.1-E: per-draw дамп для сравнения с R4 (ph_cmp: r4draw).
bool SceneCompareEnabled()
{
    static const bool enabled = []
    {
        const char* value = std::getenv("OGSR_DX12_CMP");
        return value != nullptr && std::strcmp(value, "1") == 0;
    }();
    return enabled;
}

// Process-lifetime карантин: неизвестное завершение GPU-работы запрещает
// освобождение ресурсов, поэтому они остаются до конца процесса.
// Сырые указатели без деструкторов: аварийный путь не должен аллоцировать.
constexpr uint32_t kQuarantineBuffers = 16;
constexpr uint32_t kQuarantineTextures = 4096;

struct StaticSceneQuarantine12
{
    bool occupied = false;
    IUnknown* buffers[kQuarantineBuffers] = {};
    IUnknown* textures[kQuarantineTextures] = {};
    uint32_t bufferCount = 0;
    uint32_t textureCount = 0;
    IUnknown* heap = nullptr;
    IUnknown* constants = nullptr;
    IUnknown* rootSignature = nullptr;
    IUnknown* pipelineState = nullptr;
};

StaticSceneQuarantine12 g_staticQuarantine;
} // namespace

#include "GameDx12HudRecord.inl"
#include "GameDx12WorldEmissiveRecord.inl"
#include "GameDx12DistortionRecord.inl"

GameDx12StaticScene12::~GameDx12StaticScene12()
{
    // Любой ещё удерживаемый объект может иметь неизвестное завершение.
    if (m_loaded || m_gpuUnknown || m_uploadSubmitted || m_passSubmitted || !m_screenTextures.empty())
        QuarantineGpu();
    else
        ReleaseGpu();
}

bool GameDx12StaticScene12::Fail(std::string& reason, const char* text)
{
    m_lastError = text != nullptr ? text : "static scene failure";
    reason = m_lastError;
    return false;
}

bool GameDx12StaticScene12::Fail(std::string& reason, const std::string& text)
{
    m_lastError = text;
    reason = text;
    return false;
}

void GameDx12StaticScene12::BuildShadowCasterTrees()
{
    for (uint32_t index = 0; index < static_cast<uint32_t>(m_draws.size()); ++index)
    {
        const auto& draw = m_draws[index];
        if (CastsSunShadow(draw.surface))
            m_shadowCasters[draw.layout == 1 ? 0 : 1].draws.push_back(index);
    }
    // AABB узлов объединяет те же мировые сферы, что использует отсечение
    // отдельных draw. Локальные карты пропускают целые ветви уровня.
    for (auto& tree : m_shadowCasters)
    {
        tree.boundsVerified = std::all_of(tree.draws.begin(), tree.draws.end(), [&](uint32_t index)
        {
            const auto& draw = m_draws[index];
            // Проверка битов сохраняет смысл и в конфигурации /fp:fast.
            const auto finite = [](float value) { return (std::bit_cast<uint32_t>(value) & 0x7f800000u) != 0x7f800000u; };
            return finite(draw.radius) && (std::bit_cast<uint32_t>(draw.radius) & 0x80000000u) == 0 &&
                std::all_of(std::begin(draw.center), std::end(draw.center), finite);
        });
        if (!tree.draws.empty())
            BuildShadowCasterNode(tree, 0, static_cast<uint32_t>(tree.draws.size()));
    }
}

uint32_t GameDx12StaticScene12::BuildShadowCasterNode(ShadowCasterTree& tree, uint32_t first, uint32_t count)
{
    const uint32_t nodeIndex = static_cast<uint32_t>(tree.nodes.size());
    tree.nodes.emplace_back();
    ShadowCasterNode node{};
    node.first = first;
    node.count = count;
    const auto& firstDraw = m_draws[tree.draws[first]];
    for (uint32_t axis = 0; axis < 3; ++axis)
    {
        node.minimum[axis] = firstDraw.center[axis] - firstDraw.radius;
        node.maximum[axis] = firstDraw.center[axis] + firstDraw.radius;
    }
    for (uint32_t offset = 1; offset < count; ++offset)
    {
        const auto& draw = m_draws[tree.draws[first + offset]];
        for (uint32_t axis = 0; axis < 3; ++axis)
        {
            node.minimum[axis] = (std::min)(node.minimum[axis], draw.center[axis] - draw.radius);
            node.maximum[axis] = (std::max)(node.maximum[axis], draw.center[axis] + draw.radius);
        }
    }

    constexpr uint32_t leafSize = 12;
    if (count > leafSize)
    {
        const auto extent = [&](uint32_t axis) { return node.maximum[axis] - node.minimum[axis]; };
        uint32_t axis = extent(1) > extent(0) ? 1u : 0u;
        if (extent(2) > extent(axis))
            axis = 2;
        const uint32_t leftCount = count / 2;
        auto begin = tree.draws.begin() + first;
        std::nth_element(begin, begin + leftCount, begin + count, [&](uint32_t left, uint32_t right)
        {
            return m_draws[left].center[axis] < m_draws[right].center[axis];
        });
        node.count = 0;
        node.left = BuildShadowCasterNode(tree, first, leftCount);
        node.right = BuildShadowCasterNode(tree, first + leftCount, count - leftCount);
    }
    tree.nodes[nodeIndex] = node;
    return nodeIndex;
}

namespace
{
void PrewarmStockDetector(ID3D12Device& device, gamehud12::SelflightPipelineCache& pipelines, bool contact)
{
    const auto start = Clock::now();
    try
    {
        std::vector<gamehud12::EmissiveSource> sources;
        GameDx12CollectStockDetectorSelflight(sources);
        const auto captured = Clock::now();
        uint32_t selected = 0, ready = 0;
        for (const auto& source : sources)
        {
            gamehud12::SelflightPipelineKey key;
            if (source.normal.texture != source.special.texture ||
                !gamehud12::ResolveSelflightPipelineKey(source, false, key))
                continue;
            ++selected;
            if (pipelines.Prewarm(device, key, contact))
                ++ready;
        }
        using Ms = std::chrono::duration<double, std::milli>;
        Msg("ph_dx12_hud_prewarm: detector1 selected=%u ready=%u contact=%d r4_ms=%.3f pso_ms=%.3f",
            selected, ready, static_cast<int>(contact), Ms(captured - start).count(), Ms(Clock::now() - captured).count());
    }
    catch (const std::exception&)
    {
        Msg("ph_dx12_hud_prewarm: detector1 deferred after recoverable preparation failure");
    }
}
}

bool GameDx12StaticScene12::CreatePipeline(ID3D12Device* device, DXGI_FORMAT sceneFormat,
                                           std::string& reason)
{
    static_assert(gamewater12::SceneEnvironmentTable == kClusterIndicesRoot + 1);
    static_assert(kSolarProbeBufferRoot == gamewater12::SceneRainTable + 1);
    m_solarProbePipeline = GameDx12NativeFrame12::SolarProbeOptions().frames != 0;
    D3D12_ROOT_PARAMETER params[kSolarProbePixelRoot + 1] = {};
    if (m_solarProbePipeline)
    {
        D3D12_FEATURE_DATA_D3D12_OPTIONS options{};
        if (FAILED(device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS, &options, sizeof(options))) ||
            !options.ROVsSupported)
            return Fail(reason, "solar receiver probe requires rasterizer-ordered UAVs");
        params[kSolarProbeBufferRoot].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
        params[kSolarProbeBufferRoot].Descriptor.ShaderRegister = 1;
        params[kSolarProbeBufferRoot].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        params[kSolarProbePixelRoot].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        params[kSolarProbePixelRoot].Constants.ShaderRegister = 8;
        params[kSolarProbePixelRoot].Constants.Num32BitValues = 2;
        params[kSolarProbePixelRoot].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    }
    params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    params[0].Descriptor.ShaderRegister = 0;
    params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;

    D3D12_DESCRIPTOR_RANGE range = {};
    range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    range.NumDescriptors = 1;
    range.BaseShaderRegister = 0;
    range.OffsetInDescriptorsFromTableStart = 0;
    params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    params[1].DescriptorTable.NumDescriptorRanges = 1;
    params[1].DescriptorTable.pDescriptorRanges = &range;
    params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

    params[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    params[2].Constants.ShaderRegister = 1;
    params[2].Constants.Num32BitValues = 4;
    params[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

    params[3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    params[3].Constants.ShaderRegister = 3;
    params[3].Constants.Num32BitValues = 16;
    params[3].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;

    params[4].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
    params[4].Descriptor.ShaderRegister = 1;
    params[4].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;

    params[5].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    params[5].Constants.ShaderRegister = 4;
    params[5].Constants.Num32BitValues = 4;
    params[5].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;

    auto shadowRange = range;
    shadowRange.BaseShaderRegister = 2;
    params[6].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    params[6].DescriptorTable.NumDescriptorRanges = 1;
    params[6].DescriptorTable.pDescriptorRanges = &shadowRange;
    params[6].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

    auto waterRange = range;
    waterRange.NumDescriptors = kWaterSrvCount;
    waterRange.BaseShaderRegister = 3;
    params[7].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    params[7].DescriptorTable.NumDescriptorRanges = 1;
    params[7].DescriptorTable.pDescriptorRanges = &waterRange;
    params[7].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

    params[kShadowLayerRoot].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    params[kShadowLayerRoot].Constants.ShaderRegister = 6;
    params[kShadowLayerRoot].Constants.Num32BitValues = 1;
    params[kShadowLayerRoot].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;

    auto localShadowRange = range;
    m_shadowPageSampling = game_shadow12::ShadowDescriptors::Supported(*device);
    localShadowRange.BaseShaderRegister = m_shadowPageSampling ? 0 : 6;
    localShadowRange.RegisterSpace = m_shadowPageSampling ? 1 : 0;
    localShadowRange.NumDescriptors = m_shadowPageSampling ? UINT32_MAX : 1;
    params[kLocalShadowSrvRoot].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    params[kLocalShadowSrvRoot].DescriptorTable.NumDescriptorRanges = 1;
    params[kLocalShadowSrvRoot].DescriptorTable.pDescriptorRanges = &localShadowRange;
    params[kLocalShadowSrvRoot].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

    auto hemiRange = range;
    hemiRange.BaseShaderRegister = 7;
    params[kHemiSrvRoot].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    params[kHemiSrvRoot].DescriptorTable.NumDescriptorRanges = 1;
    params[kHemiSrvRoot].DescriptorTable.pDescriptorRanges = &hemiRange;
    params[kHemiSrvRoot].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

    auto terrainRange = range;
    terrainRange.BaseShaderRegister = 8;
    terrainRange.NumDescriptors = kTerrainTextureCount;
    params[kTerrainSrvRoot].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    params[kTerrainSrvRoot].DescriptorTable.NumDescriptorRanges = 1;
    params[kTerrainSrvRoot].DescriptorTable.pDescriptorRanges = &terrainRange;
    params[kTerrainSrvRoot].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

    params[kTerrainScaleRoot].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    params[kTerrainScaleRoot].Constants.ShaderRegister = 7;
    params[kTerrainScaleRoot].Constants.Num32BitValues = 1;
    params[kTerrainScaleRoot].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

    params[kLocalLightBufferRoot].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
    params[kLocalLightBufferRoot].Descriptor.ShaderRegister = 13;
    params[kLocalLightBufferRoot].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    params[kLocalProjectionBufferRoot].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
    params[kLocalProjectionBufferRoot].Descriptor.ShaderRegister = 14;
    params[kLocalProjectionBufferRoot].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;

    params[kLocalPageShapesRoot].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
    params[kLocalPageShapesRoot].Descriptor.ShaderRegister = 15;
    params[kLocalPageShapesRoot].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

    for (const uint32_t slot : {kClusterGridRoot, kClusterIndicesRoot})
    {
        params[slot].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
        params[slot].Descriptor.ShaderRegister = slot;
        params[slot].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    }

    std::array<D3D12_DESCRIPTOR_RANGE, 2> waterEnvironmentRanges{};
    gamewater12::DescribeEnvironmentRoot(params, waterEnvironmentRanges);
    D3D12_DESCRIPTOR_RANGE rainRange{};
    gamewater12::DescribeRainRoot(params[gamewater12::SceneRainTable], rainRange);

    D3D12_STATIC_SAMPLER_DESC sampler = {};
    sampler.Filter = D3D12_FILTER_ANISOTROPIC;
    sampler.AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    sampler.AddressV = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    sampler.MaxAnisotropy = 8;
    sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_ALWAYS;
    sampler.BorderColor = D3D12_STATIC_BORDER_COLOR_OPAQUE_BLACK;
    sampler.MaxLOD = D3D12_FLOAT32_MAX;
    sampler.ShaderRegister = 0;
    sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

    auto wallmarkSampler = sampler;
    wallmarkSampler.Filter = D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT;
    wallmarkSampler.AddressU = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    wallmarkSampler.AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    wallmarkSampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    wallmarkSampler.MaxAnisotropy = 1;
    wallmarkSampler.ShaderRegister = 1;
    auto shadowSampler = wallmarkSampler;
    shadowSampler.Filter = D3D12_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT;
    shadowSampler.AddressU = D3D12_TEXTURE_ADDRESS_MODE_BORDER;
    shadowSampler.AddressV = D3D12_TEXTURE_ADDRESS_MODE_BORDER;
    shadowSampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_BORDER;
    shadowSampler.BorderColor = D3D12_STATIC_BORDER_COLOR_OPAQUE_WHITE;
    shadowSampler.ComparisonFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
    shadowSampler.ShaderRegister = 2;
    auto pointShadowSampler = shadowSampler;
    pointShadowSampler.Filter = D3D12_FILTER_COMPARISON_MIN_MAG_MIP_POINT;
    pointShadowSampler.ShaderRegister = 3;
    // Штатный shadow_direct_base_aref модели читает smp_linear, а не smp_base.
    auto modelShadowAlphaSampler = sampler;
    modelShadowAlphaSampler.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
    modelShadowAlphaSampler.MaxAnisotropy = 1;
    modelShadowAlphaSampler.ShaderRegister = 4;
    auto rainSampler = modelShadowAlphaSampler;
    rainSampler.ShaderRegister = 5;
    auto hudBaseSampler = sampler;
    hudBaseSampler.MaxAnisotropy = 16;
    hudBaseSampler.ShaderRegister = 6;
    const D3D12_STATIC_SAMPLER_DESC samplers[] = {
        sampler, wallmarkSampler, shadowSampler, pointShadowSampler, modelShadowAlphaSampler, rainSampler, hudBaseSampler};

    D3D12_ROOT_SIGNATURE_DESC rootDesc = {};
    rootDesc.NumParameters = (m_solarProbePipeline ? kSolarProbePixelRoot :
        gamewater12::SceneRainTable) + 1;
    rootDesc.pParameters = params;
    rootDesc.NumStaticSamplers = static_cast<UINT>(std::size(samplers));
    rootDesc.pStaticSamplers = samplers;
    rootDesc.Flags =
        D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;

    ComPtr<ID3D10Blob> signature;
    ComPtr<ID3D10Blob> error;
    HRESULT hr = D3D12SerializeRootSignature(
        &rootDesc, D3D_ROOT_SIGNATURE_VERSION_1_0, signature.GetAddressOf(),
        error.GetAddressOf());
    if (FAILED(hr))
    {
        reason = error != nullptr
                     ? std::string(static_cast<const char*>(error->GetBufferPointer()),
                                   error->GetBufferSize())
                     : "static scene root signature serialization failed";
        return false;
    }
    hr = device->CreateRootSignature(0, signature->GetBufferPointer(),
                                     signature->GetBufferSize(),
                                     IID_PPV_ARGS(m_rootSignature.GetAddressOf()));
    if (FAILED(hr))
        return Fail(reason, "static scene root signature creation failed");
    m_rootSignatureHash = gamepso12::BytecodeHash(signature->GetBufferPointer(), signature->GetBufferSize());

    ComPtr<ID3D10Blob> vertexShader;
    ComPtr<ID3D10Blob> pixelShader;
    const std::string colorShader = (sceneFormat == gamecompose12::HdrFormat ?
        "#define OGSR_DX12_SCENE_HDR 1\n" : "") + kScenePixelShader;
    if (!CompileShader(kSceneVertexShader, "main", "vs_5_0",
                       vertexShader.GetAddressOf(), reason) ||
        !CompileShader(colorShader, "main", m_shadowPageSampling || m_solarProbePipeline ? "ps_5_1" : "ps_5_0",
                       pixelShader.GetAddressOf(), reason, m_shadowPageSampling, m_solarProbePipeline))
        return false;

    D3D12_RASTERIZER_DESC rasterizer = {};
    rasterizer.FillMode = D3D12_FILL_MODE_SOLID;
    const char* cullValue = std::getenv("OGSR_DX12_GAME_SCENE_CULL");
    rasterizer.CullMode = (cullValue != nullptr && std::strcmp(cullValue, "none") == 0)
                              ? D3D12_CULL_MODE_NONE
                              : D3D12_CULL_MODE_BACK;
    m_cullEnabled = rasterizer.CullMode == D3D12_CULL_MODE_BACK;
    rasterizer.FrontCounterClockwise = FALSE;
    rasterizer.DepthBias = D3D12_DEFAULT_DEPTH_BIAS;
    rasterizer.DepthBiasClamp = D3D12_DEFAULT_DEPTH_BIAS_CLAMP;
    rasterizer.SlopeScaledDepthBias = D3D12_DEFAULT_SLOPE_SCALED_DEPTH_BIAS;
    rasterizer.DepthClipEnable = TRUE;
    rasterizer.MultisampleEnable = FALSE;
    rasterizer.AntialiasedLineEnable = FALSE;
    rasterizer.ForcedSampleCount = 0;
    rasterizer.ConservativeRaster = D3D12_CONSERVATIVE_RASTERIZATION_MODE_OFF;

    D3D12_BLEND_DESC blend = {};
    blend.AlphaToCoverageEnable = FALSE;
    blend.IndependentBlendEnable = FALSE;
    blend.RenderTarget[0].BlendEnable = FALSE;
    blend.RenderTarget[0].LogicOpEnable = FALSE;
    blend.RenderTarget[0].LogicOp = D3D12_LOGIC_OP_NOOP;
    blend.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;

    D3D12_DEPTH_STENCIL_DESC depth = {};
    depth.DepthEnable = TRUE;
    depth.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
    depth.DepthFunc = D3D12_COMPARISON_FUNC_LESS;
    depth.StencilEnable = FALSE;

    D3D12_GRAPHICS_PIPELINE_STATE_DESC desc = {};
    desc.pRootSignature = m_rootSignature.Get();
    desc.VS = {vertexShader->GetBufferPointer(), vertexShader->GetBufferSize()};
    desc.PS = {pixelShader->GetBufferPointer(), pixelShader->GetBufferSize()};
    desc.BlendState = blend;
    desc.SampleMask = UINT_MAX;
    desc.RasterizerState = rasterizer;
    desc.DepthStencilState = depth;
    desc.InputLayout = kStaticInputLayouts[0];
    desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    desc.NumRenderTargets = 1;
    desc.RTVFormats[0] = sceneFormat;
    desc.DSVFormat = DXGI_FORMAT_D32_FLOAT;
    desc.SampleDesc.Count = 1;
    desc.SampleDesc.Quality = 0;
    desc.NodeMask = 0;
    desc.Flags = D3D12_PIPELINE_STATE_FLAG_NONE;

    const auto create = [&](const char* name, const D3D12_GRAPHICS_PIPELINE_STATE_DESC& pso,
                            ID3D12PipelineState** output, const char* vertexEntry = "main", const char* pixelEntry = "main")
    {
        std::string diagnostic;
        if (SUCCEEDED(gamepso12::Create(*device, pso, output, name, vertexEntry, pixelEntry,
            SceneShaderConfig(m_shadowPageSampling), m_rootSignatureHash, diagnostic, Msg)))
            return true;
        return Fail(reason, diagnostic);
    };
    const auto createDeferred = [&](const char* layout, DeferredPipelines& pipelines)
    {
        for (uint32_t slot = 0; slot < DeferredPipelines::Count; ++slot)
        {
            auto deferred = desc;
            deferred.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
            deferred.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
            if (slot != DeferredPipelines::Translucent)
            {
                // D32_FLOAT и обычный Z: ограниченный отрицательный bias
                // отделяет накладку от её опорной плоскости.
                deferred.RasterizerState.DepthBias = -1;
                deferred.RasterizerState.SlopeScaledDepthBias = -0.5f;
                deferred.RasterizerState.DepthBiasClamp = -4.0e-6f;
            }
            auto& target = deferred.BlendState.RenderTarget[0];
            target.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_RED |
                D3D12_COLOR_WRITE_ENABLE_GREEN | D3D12_COLOR_WRITE_ENABLE_BLUE;
            if (slot != DeferredPipelines::Solid)
            {
                target.BlendEnable = TRUE;
                target.SrcBlend = slot == DeferredPipelines::Multiply
                    ? D3D12_BLEND_DEST_COLOR : D3D12_BLEND_SRC_ALPHA;
                target.DestBlend = slot == DeferredPipelines::Multiply
                    ? D3D12_BLEND_SRC_COLOR : D3D12_BLEND_INV_SRC_ALPHA;
                target.BlendOp = D3D12_BLEND_OP_ADD;
                target.SrcBlendAlpha = D3D12_BLEND_ONE;
                target.DestBlendAlpha = D3D12_BLEND_ZERO;
                target.BlendOpAlpha = D3D12_BLEND_OP_ADD;
            }
            constexpr const char* variants[] = {"solid", "blend", "multiply", "translucent"};
            static_assert(std::size(variants) == DeferredPipelines::Count);
            char name[96]{};
            std::snprintf(name, sizeof(name), "deferred_%s_%s", layout, variants[slot]);
            if (!create(name, deferred, pipelines.states[slot].GetAddressOf()))
                return false;
        }
        return true;
    };

    const bool waterEnabled = gamewater12::WaterEnabled();
    const bool puddlesEnabled = gamewater12::PuddlesEnabled();
    ComPtr<ID3D10Blob> waterPixelShader, waterVertexShader, waterAuxVertexShader;
    if (waterEnabled || puddlesEnabled)
    {
        const size_t split = colorShader.find("float3 TerrainAlbedo");
        if (split == std::string::npos)
            return Fail(reason, "water pixel shader split marker missing");
        const std::string waterSource = colorShader.substr(0, split) + gamewater12::kWaterPixelShaderHlsl;
        if (!CompileShader(waterSource.c_str(), "waterMain", m_shadowPageSampling ? "ps_5_1" : "ps_5_0",
                           waterPixelShader.GetAddressOf(), reason, m_shadowPageSampling, false, false, true))
            return false;
    }
    if (waterEnabled &&
        (!CompileShader(kSceneVertexShader, "main", "vs_5_0", waterVertexShader.GetAddressOf(), reason,
                        false, false, false, true) ||
         !CompileShader(kAuxVertexShader, "main", "vs_5_0", waterAuxVertexShader.GetAddressOf(), reason,
                        false, false, false, true)))
        return false;

    const auto createWater = [&](const char* name, D3D12_GRAPHICS_PIPELINE_STATE_DESC pso,
                                 ID3D10Blob* vertex, ID3D12PipelineState** output)
    {
        if (!waterEnabled)
            return true;
        pso.VS = {vertex->GetBufferPointer(), vertex->GetBufferSize()};
        pso.PS = {waterPixelShader->GetBufferPointer(), waterPixelShader->GetBufferSize()};
        pso.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
        pso.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
        auto& target = pso.BlendState.RenderTarget[0];
        target.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_RED |
            D3D12_COLOR_WRITE_ENABLE_GREEN | D3D12_COLOR_WRITE_ENABLE_BLUE;
        target.BlendEnable = TRUE;
        target.SrcBlend = D3D12_BLEND_SRC_ALPHA;
        target.DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
        target.BlendOp = D3D12_BLEND_OP_ADD;
        target.SrcBlendAlpha = D3D12_BLEND_ONE;
        target.DestBlendAlpha = D3D12_BLEND_ZERO;
        target.BlendOpAlpha = D3D12_BLEND_OP_ADD;
        std::string diagnostic;
        if (SUCCEEDED(gamepso12::Create(*device, pso, output, name, "main", "waterMain",
            SceneShaderConfig(m_shadowPageSampling), m_rootSignatureHash, diagnostic, Msg)))
            return true;
        return Fail(reason, diagnostic);
    };

    auto cutoutDesc = desc;
    cutoutDesc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    if (!create("static_classic", desc, m_pipelineState.GetAddressOf()) ||
        !create("static_classic_cutout", cutoutDesc, m_pipelineClassicCutout.GetAddressOf()) ||
        !createDeferred("classic", m_deferredPipelines[0]) ||
        !createWater("water_classic", desc, waterVertexShader.Get(), m_waterPipelines[0].GetAddressOf()))
        return false;

    desc.InputLayout = kStaticInputLayouts[1];
    cutoutDesc.InputLayout = kStaticInputLayouts[1];
    if (!create("static_uv24", desc, m_pipelineUv24.GetAddressOf()) ||
        !create("static_uv24_cutout", cutoutDesc, m_pipelineUv24Cutout.GetAddressOf()) ||
        !createDeferred("uv24", m_deferredPipelines[1]) ||
        !createWater("water_uv24", desc, waterVertexShader.Get(), m_waterPipelines[1].GetAddressOf()))
        return false;

    if (puddlesEnabled)
    {
        ComPtr<ID3D10Blob> puddleVertex;
        std::string puddleError;
        if (CompileShader(kSceneVertexShader, "puddleMain", "vs_5_0",
                          puddleVertex.GetAddressOf(), puddleError, false, false, false, true))
        {
            auto puddle = desc;
            puddle.VS = {puddleVertex->GetBufferPointer(), puddleVertex->GetBufferSize()};
            puddle.PS = {waterPixelShader->GetBufferPointer(), waterPixelShader->GetBufferSize()};
            puddle.InputLayout = {};
            puddle.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
            puddle.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
            puddle.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
            const HRESULT puddleHr = gamepso12::Create(*device, puddle, m_pipelinePuddle.GetAddressOf(),
                "puddle", "puddleMain", "waterMain", SceneShaderConfig(m_shadowPageSampling), m_rootSignatureHash,
                puddleError, Msg);
            if (FAILED(puddleHr))
                Msg("ph_dx12_f43e: puddle PSO unavailable hr=0x%08X", static_cast<unsigned>(puddleHr));
        }
        else
            Msg("ph_dx12_f43e: puddle VS unavailable reason='%s'", puddleError.c_str());
    }

    ComPtr<ID3D10Blob> auxVertex;
    if (!CompileShader(kAuxVertexShader, "main", "vs_5_0",
                       auxVertex.GetAddressOf(), reason))
        return false;
    desc.VS = {auxVertex->GetBufferPointer(), auxVertex->GetBufferSize()};
    desc.InputLayout = kAuxInputLayout;
    if (!create("skeletal", desc, m_pipelineSkeletal.GetAddressOf()) ||
        !createDeferred("skeletal", m_deferredPipelines[2]) ||
        !createWater("water_skeletal", desc, waterAuxVertexShader.Get(), m_waterPipelines[2].GetAddressOf()))
        return false;
    ComPtr<ID3D10Blob> hudShaded, coverage;
    if (gamehud12::ContactShadowsEnabled())
    {
        if (!CompileShader(colorShader, "hudCoverageMain", "ps_5_0", coverage.GetAddressOf(), reason) ||
            !CompileShader(colorShader, "main", m_shadowPageSampling || m_solarProbePipeline ? "ps_5_1" : "ps_5_0",
                hudShaded.GetAddressOf(), reason, m_shadowPageSampling, m_solarProbePipeline, true))
            return false;
        auto prepass = desc;
        prepass.PS = {coverage->GetBufferPointer(), coverage->GetBufferSize()};
        prepass.NumRenderTargets = 0;
        prepass.RTVFormats[0] = DXGI_FORMAT_UNKNOWN;
        auto contact = desc;
        contact.PS = {hudShaded->GetBufferPointer(), hudShaded->GetBufferSize()};
        if (!create("hud_contact_depth", prepass, m_hudContactPrepass.GetAddressOf(), "main", "hudCoverageMain") ||
            !create("hud_contact_shaded", contact, m_hudContactShaded.GetAddressOf()))
            return false;
    }
    m_hudSelflight.Configure(desc, *signature.Get(), *auxVertex.Get(), *pixelShader.Get(), hudShaded.Get(), coverage.Get());
    if (gamehud12::Enabled())
    {
        const bool contactEnabled = gamehud12::ContactShadowsEnabled();
        auto material = desc;
        material.InputLayout = kHudMaterialLayout;
        material.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
        ComPtr<ID3D10Blob> vertex, color, contactColor, contactCoverage;
        const char* profile = m_shadowPageSampling || m_solarProbePipeline ? "ps_5_1" : "ps_5_0";
        if (!CompileShader(kAuxVertexShader, "main", "vs_5_0", vertex.GetAddressOf(), reason, false, false, false, false, true) ||
            !CompileShader(colorShader, "main", profile, color.GetAddressOf(), reason,
                m_shadowPageSampling, m_solarProbePipeline, false, false, true))
            return false;
        material.VS = {vertex->GetBufferPointer(), vertex->GetBufferSize()};
        if (contactEnabled &&
            (!CompileShader(colorShader, "main", profile, contactColor.GetAddressOf(), reason,
                m_shadowPageSampling, m_solarProbePipeline, true, false, true) ||
             !CompileShader(colorShader, "hudCoverageMain", "ps_5_0", contactCoverage.GetAddressOf(), reason,
                false, false, false, false, true)))
            return false;
        for (size_t cull = 0; cull < m_hudMaterialPsos[0].size(); ++cull)
        {
            material.RasterizerState.CullMode = cull ? D3D12_CULL_MODE_NONE : D3D12_CULL_MODE_BACK;
            material.PS = {color->GetBufferPointer(), color->GetBufferSize()};
            if (!create("hud_material", material, m_hudMaterialPsos[0][cull].GetAddressOf()))
                return false;
            if (contactEnabled)
            {
                material.PS = {contactColor->GetBufferPointer(), contactColor->GetBufferSize()};
                if (!create("hud_material_contact", material, m_hudMaterialPsos[1][cull].GetAddressOf()))
                    return false;
                auto depthMaterial = material;
                depthMaterial.NumRenderTargets = 0;
                depthMaterial.RTVFormats[0] = DXGI_FORMAT_UNKNOWN;
                depthMaterial.PS = {contactCoverage->GetBufferPointer(), contactCoverage->GetBufferSize()};
                if (!create("hud_material_coverage", depthMaterial,
                    m_hudMaterialCoveragePsos[cull].GetAddressOf(), "main", "hudCoverageMain"))
                    return false;
            }
        }
        PrewarmStockDetector(*device, m_hudSelflight, contactEnabled);
    }
    desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    return create("level_detail", desc, m_pipelineDetail.GetAddressOf());
}

bool GameDx12StaticScene12::CreateSunShadowPipeline(ID3D12Device* device, std::string& reason)
{
    constexpr const char* entry = "shadowMain";
    constexpr const char* vertexProfile = "vs_5_0";
    constexpr const char* pixelProfile = "ps_5_0";
    ComPtr<ID3D10Blob> vertex;
    ComPtr<ID3D10Blob> pixel;
    if (!CompileShader(kSceneVertexShader, entry, vertexProfile, vertex.GetAddressOf(), reason) ||
        !CompileShader(kScenePixelShader, entry, pixelProfile, pixel.GetAddressOf(), reason))
        return false;

    // Depth-only проход. PS оставляет фиксированную глубину и отсекает
    // alpha-tested пиксели по тем же TEXCOORD0 и порогу, что в основной сцене.
    D3D12_GRAPHICS_PIPELINE_STATE_DESC shadow{};
    shadow.pRootSignature = m_rootSignature.Get();
    shadow.VS = {vertex->GetBufferPointer(), vertex->GetBufferSize()};
    shadow.PS = {pixel->GetBufferPointer(), pixel->GetBufferSize()};
    shadow.SampleMask = UINT_MAX;
    shadow.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    shadow.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    shadow.RasterizerState.DepthClipEnable = TRUE;
    shadow.RasterizerState.DepthBias = 8;
    shadow.RasterizerState.SlopeScaledDepthBias = 0.85f;
    shadow.RasterizerState.DepthBiasClamp = 0.00004f;
    shadow.DepthStencilState.DepthEnable = TRUE;
    shadow.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
    shadow.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS;
    shadow.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    shadow.NumRenderTargets = 0;
    shadow.DSVFormat = DXGI_FORMAT_D32_FLOAT;
    shadow.SampleDesc.Count = 1;

    constexpr uint32_t rasterConstant = 4u;
    constexpr uint32_t rasterSlope = 8u;
    constexpr uint32_t rasterMask = rasterConstant | rasterSlope;
    const uint32_t sunBiasMask = SceneSunSettings().biasMask;
    const bool overrideSunBias = SceneSunShadowsRequested() && (sunBiasMask & rasterMask) != rasterMask;
    auto sunShadow = shadow;
    if ((sunBiasMask & rasterConstant) == 0)
        sunShadow.RasterizerState.DepthBias = 0;
    if ((sunBiasMask & rasterSlope) == 0)
        sunShadow.RasterizerState.SlopeScaledDepthBias = 0.0f;

    static_assert(std::size(kStaticInputLayouts) == std::tuple_size_v<decltype(ShadowPipelines::statics)>);
    constexpr const char* layoutNames[] = {"sun_shadow_classic", "sun_shadow_uv24"};
    constexpr const char* biasLayoutNames[] = {"sun_shadow_bias_classic", "sun_shadow_bias_uv24"};
    for (size_t i = 0; i < std::size(kStaticInputLayouts); ++i)
    {
        shadow.InputLayout = kStaticInputLayouts[i];
        if (FAILED(gamepso12::Create(*device, shadow, m_shadowPipelines.statics[i].GetAddressOf(),
            layoutNames[i], entry, entry, SceneShaderConfig(false), m_rootSignatureHash, reason, Msg)))
            return false;
        if (overrideSunBias)
        {
            sunShadow.InputLayout = shadow.InputLayout;
            if (FAILED(gamepso12::Create(*device, sunShadow, m_sunBiasPipelines.statics[i].GetAddressOf(),
                biasLayoutNames[i], entry, entry, SceneShaderConfig(false), m_rootSignatureHash, reason, Msg)))
                return false;
        }
    }
    if (SceneDynamicSunShadowsRequested() || SceneLocalShadowsRequested() || SceneDetailSunShadowsRequested())
    {
        ComPtr<ID3D10Blob> auxVertex;
        std::string auxReason;
        if (CompileShader(kAuxVertexShader, entry, vertexProfile, auxVertex.GetAddressOf(), auxReason))
        {
            shadow.VS = {auxVertex->GetBufferPointer(), auxVertex->GetBufferSize()};
            shadow.InputLayout = kAuxInputLayout;
            const auto auxHr = gamepso12::Create(*device, shadow, m_shadowPipelines.aux.GetAddressOf(),
                "sun_shadow_skeletal", entry, entry, SceneShaderConfig(false), m_rootSignatureHash, auxReason, Msg);
            if (SUCCEEDED(auxHr) && overrideSunBias)
            {
                sunShadow.VS = shadow.VS;
                sunShadow.InputLayout = shadow.InputLayout;
                gamepso12::Create(*device, sunShadow, m_sunBiasPipelines.aux.GetAddressOf(),
                    "sun_shadow_bias_skeletal", entry, entry, SceneShaderConfig(false), m_rootSignatureHash, auxReason, Msg);
            }
        }
        if (!auxReason.empty())
        {
            Msg("ph_dx12_f43e: sun_shadow_dynamic state=fallback reason='%s'", auxReason.c_str());
            if (FAILED(device->GetDeviceRemovedReason()))
            {
                reason = auxReason;
                return false;
            }
        }
    }
    const auto logBias = [](const char* scope, const D3D12_RASTERIZER_DESC& raster)
    {
        Msg("ph_dx12_shadow_pso_bias: scope=%s depth_bias=%d slope_scaled_depth_bias=%.6f depth_bias_clamp=%.8f",
            scope, raster.DepthBias, raster.SlopeScaledDepthBias, raster.DepthBiasClamp);
    };
    if (SceneSunShadowsRequested())
    {
        logBias("sun", overrideSunBias ? sunShadow.RasterizerState : shadow.RasterizerState);
        if (SceneSunFilter() == game_shadow12::IxRayPcf5SunMode)
            Msg("ph_dx12_csm_filter: mode=ixraypcf5 samples=9 comparison=less_equal "
                "sampler=linear_white_border weights=1,3,4,3,1 normalization=144 receiver_bias=shared");
    }
    if (SceneLocalShadowsRequested())
        logBias("local", shadow.RasterizerState);
    return true;
}

bool GameDx12StaticScene12::CreateFrameConstants(ID3D12Device* device,
                                                 std::string& reason)
{
    const uint64_t bytes = 2 * kHudConstantsOffset;
    D3D12_HEAP_PROPERTIES uploadHeap = {};
    uploadHeap.Type = D3D12_HEAP_TYPE_UPLOAD;
    const auto desc = BufferDesc(bytes);
    const HRESULT hr = device->CreateCommittedResource(
        &uploadHeap, D3D12_HEAP_FLAG_NONE, &desc,
        D3D12_RESOURCE_STATE_GENERIC_READ, nullptr,
        IID_PPV_ARGS(m_frameConstants.GetAddressOf()));
    if (FAILED(hr))
        return Fail(reason, "static scene constant buffer creation failed");
    const D3D12_RANGE noRead{};
    if (FAILED(m_frameConstants->Map(0, &noRead, &m_frameConstantsMapped)))
        return Fail(reason, "static scene constant buffer mapping failed");
    std::memset(m_frameConstantsMapped, 0, static_cast<size_t>(bytes));
    return true;
}

bool GameDx12StaticScene12::CreateSunShadow(ID3D12Device* device, std::string& reason)
{
    const auto& settings = SceneSunSettings();
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC image{};
    image.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    image.MipLevels = 1;
    image.Format = DXGI_FORMAT_R32_TYPELESS;
    image.SampleDesc.Count = 1;
    image.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
    D3D12_CLEAR_VALUE clear{};
    clear.Format = DXGI_FORMAT_D32_FLOAT;
    clear.DepthStencil.Depth = 1.0f;
    const auto allocate = [&](uint32_t slices, uint32_t resolution)
    {
        image.Width = image.Height = resolution;
        image.DepthOrArraySize = static_cast<UINT16>(slices);
        ComPtr<ID3D12Resource> maps;
        HRESULT hr = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &image,
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, &clear, IID_PPV_ARGS(maps.GetAddressOf()));
        if (FAILED(hr))
            return hr;
        D3D12_DESCRIPTOR_HEAP_DESC desc{};
        desc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_DSV;
        desc.NumDescriptors = slices;
        ComPtr<ID3D12DescriptorHeap> views;
        hr = device->CreateDescriptorHeap(&desc, IID_PPV_ARGS(views.GetAddressOf()));
        if (FAILED(hr))
            return hr;
        auto handle = views->GetCPUDescriptorHandleForHeapStart();
        const auto stride = device->GetDescriptorHandleIncrementSize(desc.Type);
        D3D12_DEPTH_STENCIL_VIEW_DESC dsv{};
        dsv.Format = DXGI_FORMAT_D32_FLOAT;
        dsv.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2DARRAY;
        dsv.Texture2DArray.ArraySize = 1;
        for (uint32_t slice = 0; slice < slices; ++slice, handle.ptr += stride)
        {
            dsv.Texture2DArray.FirstArraySlice = slice;
            device->CreateDepthStencilView(maps.Get(), &dsv, handle);
        }
        m_sunShadowBytes = device->GetResourceAllocationInfo(0, 1, &image).SizeInBytes;
        m_sunShadowResolution = resolution;
        m_sunShadowSlices = slices;
        m_sunShadowDsvStride = stride;
        m_sunShadow = std::move(maps);
        m_sunShadowDsv = std::move(views);
        return S_OK;
    };
    HRESULT hr = allocate(settings.count, settings.resolution);
    if (FAILED(hr) && (settings.count != 1 || settings.resolution != game_shadow12::DefaultResolution) &&
        SUCCEEDED(device->GetDeviceRemovedReason()))
    {
        Msg("ph_dx12_csm: allocation fallback requested=%u/%u hr=0x%08X effective=1/2048",
            settings.count, settings.resolution, static_cast<unsigned>(hr));
        hr = allocate(1, game_shadow12::DefaultResolution);
    }
    if (FAILED(hr))
    {
        Msg("ph_dx12_csm: allocation failed hr=0x%08X", static_cast<unsigned>(hr));
        return Fail(reason, "sun shadow DSV heap allocation failed");
    }
    return true;
}

bool GameDx12StaticScene12::CreateLocalShadow(ID3D12Device* device, std::string& reason)
{
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC image{};
    image.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    image.Width = kLocalShadowSize;
    image.Height = kLocalShadowSize;
    image.MipLevels = 1;
    image.Format = DXGI_FORMAT_R32_TYPELESS;
    image.SampleDesc.Count = 1;
    image.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
    D3D12_CLEAR_VALUE clear{};
    clear.Format = DXGI_FORMAT_D32_FLOAT;
    clear.DepthStencil.Depth = 1.0f;
    const uint32_t requested = SceneLocalShadowBanksRequested();
    for (uint32_t banks = requested; banks != 0; --banks)
    {
        const uint32_t slices = banks * game_shadow12::LayersPerBank;
        image.DepthOrArraySize = static_cast<UINT16>(slices);
        ComPtr<ID3D12Resource> maps;
        ComPtr<ID3D12DescriptorHeap> descriptors;
        HRESULT hr = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &image,
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, &clear, IID_PPV_ARGS(maps.GetAddressOf()));
        D3D12_DESCRIPTOR_HEAP_DESC desc{};
        desc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_DSV;
        desc.NumDescriptors = slices;
        if (SUCCEEDED(hr))
            hr = device->CreateDescriptorHeap(&desc, IID_PPV_ARGS(descriptors.GetAddressOf()));
        if (FAILED(hr))
        {
            Msg("ph_dx12_lsa: allocation_failed requested_banks=%u attempted_banks=%u hr=0x%08X",
                requested, banks, static_cast<unsigned>(hr));
            if (FAILED(device->GetDeviceRemovedReason()))
                break;
            continue;
        }
        const auto stride = device->GetDescriptorHandleIncrementSize(desc.Type);
        D3D12_DEPTH_STENCIL_VIEW_DESC dsv{};
        dsv.Format = DXGI_FORMAT_D32_FLOAT;
        dsv.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2DARRAY;
        dsv.Texture2DArray.ArraySize = 1;
        auto handle = descriptors->GetCPUDescriptorHandleForHeapStart();
        for (uint32_t layer = 0; layer < slices; ++layer, handle.ptr += stride)
        {
            dsv.Texture2DArray.FirstArraySlice = layer;
            device->CreateDepthStencilView(maps.Get(), &dsv, handle);
        }
        m_localShadowSlices = slices;
        m_localShadowBytes = device->GetResourceAllocationInfo(0, 1, &image).SizeInBytes;
        m_localShadowDsvStride = stride;
        m_localShadow = std::move(maps);
        m_localShadowDsv = std::move(descriptors);
        m_localShadowAllocation = {};
        Msg("ph_dx12_lsa: allocation_ready requested_banks=%u effective_banks=%u slices=%u bytes=%llu suppress_unmapped=%d",
            requested, banks, slices, static_cast<unsigned long long>(m_localShadowBytes),
            SceneSuppressUnmappedLocalLightsRequested() ? 1 : 0);
        return true;
    }
    return Fail(reason, "local shadow bank allocation failed");
}

bool GameDx12StaticScene12::CreateInstanceBuffer(ID3D12Device* device,
                                                 std::string& reason)
{
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_UPLOAD;
    const auto desc = BufferDesc(kTransformSlotBytes * kFrameConstantsSlots);
    const D3D12_RANGE noRead{};
    if (FAILED(device->CreateCommittedResource(
            &heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_GENERIC_READ,
            nullptr, IID_PPV_ARGS(m_frameTransforms.GetAddressOf()))) ||
        FAILED(m_frameTransforms->Map(0, &noRead, &m_frameTransformsMapped)))
        return Fail(reason, "scene transform buffer allocation failed");
    return true;
}

bool GameDx12StaticScene12::PrepareUpload(
    const GameDx12StaticSceneOwner12& owner, std::span<const uint8_t> geomBytes,
    const std::vector<GameDx12SceneTexture12>& textures, std::string& reason)
{
    ID3D12Device* device = owner.device;
    (void)device;
    HRESULT hr = owner.allocator->Reset();
    if (FAILED(hr))
        return Fail(reason, "static scene upload allocator reset failed");
    hr = owner.list->Reset(owner.allocator, nullptr);
    if (FAILED(hr))
        return Fail(reason, "static scene upload list reset failed");

    if (!CreatePools(owner, geomBytes, reason))
        return false;
    if (!CreateTextures(owner, textures, false, reason))
        return false;
    return true;
}

// Копирование через один staging-буфер: чанк ограничен свободным остатком,
// а при заполнении — Close/Execute/Signal/Wait/Reset. Так полный уровень не
// требует staging размером во весь level.geom.
bool GameDx12StaticScene12::CreatePools(
    const GameDx12StaticSceneOwner12& owner, std::span<const uint8_t> geomBytes,
    std::string& reason)
{
    ID3D12Device* device = owner.device;
    D3D12_HEAP_PROPERTIES defaultHeap = {};
    defaultHeap.Type = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_HEAP_PROPERTIES uploadHeap = {};
    uploadHeap.Type = D3D12_HEAP_TYPE_UPLOAD;

    const auto stagingDesc = BufferDesc(kStagingBytes);
    auto& staging = m_copyStaging;
    if (FAILED(device->CreateCommittedResource(
            &uploadHeap, D3D12_HEAP_FLAG_NONE, &stagingDesc,
            D3D12_RESOURCE_STATE_GENERIC_READ, nullptr,
            IID_PPV_ARGS(staging.GetAddressOf()))))
        return Fail(reason, "static scene staging buffer creation failed");
    void* mapped = nullptr;
    const D3D12_RANGE noRead{};
    if (FAILED(staging->Map(0, &noRead, &mapped)))
        return Fail(reason, "static scene staging buffer mapping failed");

    uint64_t cursor = 0;
    const auto flush = [&]() -> bool
    {
        if (cursor == 0)
            return true;
        if (!SubmitAndWait(owner, reason))
            return false;
        if (FAILED(owner.allocator->Reset()) ||
            FAILED(owner.list->Reset(owner.allocator, nullptr)))
        {
            Fail(reason, "static scene upload list reset failed");
            return false;
        }
        cursor = 0;
        return true;
    };

    m_vertexPools.clear();
    m_indexPools.clear();
    m_vertexPools.resize(m_poolRefs.vertex_pools.size());
    m_indexPools.resize(m_poolRefs.index_pools.size());

    const auto uploadBuffer = [&](const xraylevel12::VertexPoolInfo* vb,
                                 const xraylevel12::IndexPoolInfo* ib,
                                 Buffer12& target) -> bool
    {
        uint64_t bytes = 0;
        uint64_t sourceOffset = 0;
        uint32_t stride = 1;
        uint32_t elements = 0;
        if (vb != nullptr)
        {
            stride = vb->stride;
            elements = vb->count;
            bytes = static_cast<uint64_t>(vb->count) * vb->stride;
            sourceOffset = vb->data_offset;
        }
        else
        {
            elements = ib->count;
            bytes = static_cast<uint64_t>(ib->count) * 2ull;
            sourceOffset = ib->data_offset;
        }
        if (bytes == 0 || sourceOffset > geomBytes.size() ||
            bytes > geomBytes.size() - static_cast<size_t>(sourceOffset))
        {
            Fail(reason, "static scene pool range exceeds level.geom");
            return false;
        }
        if (bytes > static_cast<uint64_t>(std::numeric_limits<UINT>::max()))
        {
            Fail(reason, "static scene pool exceeds one D3D12 buffer");
            return false;
        }
        const auto desc = BufferDesc(bytes);
        // Буферы D3D12 всегда создаются в COMMON: COPY_DEST для buffer
        // игнорируется и даёт предупреждение Debug Layer. Явный барьер ниже
        // переводит ресурс в состояние чтения.
        if (FAILED(device->CreateCommittedResource(
                &defaultHeap, D3D12_HEAP_FLAG_NONE, &desc,
                D3D12_RESOURCE_STATE_COMMON, nullptr,
                IID_PPV_ARGS(target.resource.GetAddressOf()))))
        {
            Fail(reason, "static scene pool allocation failed");
            return false;
        }
        target.bytes = bytes;

        uint64_t copied = 0;
        while (copied < bytes)
        {
            if (cursor == kStagingBytes)
            {
                if (!flush())
                    return false;
            }
            const uint64_t available = kStagingBytes - cursor;
            const uint64_t chunk = (std::min)(available, bytes - copied);
            std::memcpy(static_cast<uint8_t*>(mapped) + cursor,
                        geomBytes.data() + sourceOffset + copied,
                        static_cast<size_t>(chunk));
            owner.list->CopyBufferRegion(target.resource.Get(), copied, staging.Get(),
                                         cursor, chunk);
            cursor += (chunk + kStagingAlignment - 1) / kStagingAlignment *
                      kStagingAlignment;
            if (cursor > kStagingBytes)
                cursor = kStagingBytes;
            copied += chunk;
        }

        // Буферы в D3D12 не имеют реального состояния: COMMON совместим с
        // любым использованием, а transition barrier для buffer даёт
        // предупреждение Debug Layer. Поэтому барьер не ставится вовсе.
        (void)stride;
        (void)elements;
        return true;
    };

    uint64_t geometryBytes = 0;
    for (size_t index = 0; index < m_poolRefs.vertex_pools.size(); ++index)
    {
        if (!uploadBuffer(&m_poolRefs.vertex_pools[index], nullptr,
                          m_vertexPools[index]))
            return false;
        geometryBytes += m_vertexPools[index].bytes;
    }
    for (size_t index = 0; index < m_poolRefs.index_pools.size(); ++index)
    {
        if (!uploadBuffer(nullptr, &m_poolRefs.index_pools[index],
                          m_indexPools[index]))
            return false;
        geometryBytes += m_indexPools[index].bytes;
    }
    if (!flush())
        return false;
    staging->Unmap(0, nullptr);
    staging.Reset();
    m_stats.geometry_bytes = geometryBytes;
    m_stats.vertex_pools = static_cast<uint32_t>(m_vertexPools.size());
    m_stats.index_pools = static_cast<uint32_t>(m_indexPools.size());

    // Предвычисленные view-объекты: адреса валидны, пока живы пулы.
    for (auto& draw : m_draws)
    {
        if (draw.vbPool >= m_vertexPools.size() ||
            draw.ibPool >= m_indexPools.size())
            return Fail(reason, "static scene draw references a missing pool");
        const auto& vbInfo = m_poolRefs.vertex_pools[draw.vbPool];
        const auto& ibInfo = m_poolRefs.index_pools[draw.ibPool];
        draw.vertexView.BufferLocation =
            m_vertexPools[draw.vbPool].resource->GetGPUVirtualAddress() +
            static_cast<uint64_t>(draw.vbase) * vbInfo.stride;
        draw.vertexView.SizeInBytes = draw.vcount * vbInfo.stride;
        draw.vertexView.StrideInBytes = vbInfo.stride;
        draw.indexView.BufferLocation =
            m_indexPools[draw.ibPool].resource->GetGPUVirtualAddress() +
            static_cast<uint64_t>(draw.ibase) * 2ull;
        draw.indexView.SizeInBytes = draw.icount * 2u;
        draw.indexView.Format = DXGI_FORMAT_R16_UINT;
        (void)ibInfo;
    }
    return true;
}

uint32_t GameDx12StaticScene12::RawSceneTextureDescriptor(uint32_t textureIndex) noexcept
{
    return HudSelflightRawFirst() + textureIndex;
}

HRESULT GameDx12StaticScene12::EnsureSharedTextureHeap(ID3D12Device& device, bool pageSampling)
{
    if (m_gpuUnknown)
        return E_UNEXPECTED;
    if (m_textureHeap)
        return S_OK;

    const uint32_t screenCount = gameui12::Enabled() ? kScreenDescriptorCount : 0;
    const uint32_t firstScreen = RawSceneTextureDescriptor(kMaxTextures);
    const uint32_t necessary = firstScreen + screenCount;
    D3D12_DESCRIPTOR_HEAP_DESC heap{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,
        pageSampling ? D3D12_MAX_SHADER_VISIBLE_DESCRIPTOR_HEAP_SIZE_TIER_2 : necessary,
        D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, 0};
    auto result = device.CreateDescriptorHeap(&heap, IID_PPV_ARGS(m_textureHeap.GetAddressOf()));
    if (FAILED(result) && pageSampling)
    {
        heap.NumDescriptors = necessary;
        result = device.CreateDescriptorHeap(&heap, IID_PPV_ARGS(m_textureHeap.GetAddressOf()));
    }
    if (FAILED(result))
        return result;

    m_textureDescriptorSize = device.GetDescriptorHandleIncrementSize(heap.Type);
    m_screenDescriptorFirst = firstScreen;
    m_screenDescriptorCount = screenCount;
    return m_textureDescriptorSize ? S_OK : E_UNEXPECTED;
}

bool GameDx12StaticScene12::CreateTextures(
    const GameDx12StaticSceneOwner12& owner,
    const std::vector<GameDx12SceneTexture12>& textures, bool append,
    std::string& reason)
{
    ID3D12Device* device = owner.device;
    D3D12_SHADER_RESOURCE_VIEW_DESC nullSrv = {};
    nullSrv.Format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
    nullSrv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    nullSrv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    nullSrv.Texture2D.MipLevels = 1;
    if (!append)
    {
        const HRESULT heapResult = EnsureSharedTextureHeap(*device, m_shadowPageSampling);
        if (FAILED(heapResult))
            return Fail(reason, "scene descriptor heap creation failed");
        const uint32_t shadowFirst = m_screenDescriptorFirst + m_screenDescriptorCount;
        if (m_shadowPageSampling && m_textureHeap->GetDesc().NumDescriptors > shadowFirst)
        {
            auto descriptors = std::make_unique<game_shadow12::ShadowDescriptors>();
            if (FAILED(descriptors->Initialize(*device, *owner.fence, *m_textureHeap.Get(), shadowFirst)))
                return Fail(reason, "shadow descriptor tail initialization failed");
            m_shadowDescriptors = std::move(descriptors);
        }
        if (m_textureDescriptorSize == 0 || (m_sunShadow &&
            (m_sunShadowSlices == 0 || m_sunShadowSlices > game_shadow12::MaxSunCascades ||
             m_sunShadow->GetDesc().DepthOrArraySize != m_sunShadowSlices)))
            return Fail(reason, "invalid scene shadow descriptor layout");
        const auto base = m_textureHeap->GetCPUDescriptorHandleForHeapStart();
        device->CreateShaderResourceView(nullptr, &nullSrv, base);
        auto shadowSrv = nullSrv;
        shadowSrv.Format = DXGI_FORMAT_R32_FLOAT;
        auto shadow = base;
        shadow.ptr += static_cast<SIZE_T>(kSunShadowDescriptor) * m_textureDescriptorSize;
        auto arraySrv = shadowSrv;
        arraySrv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
        arraySrv.Texture2DArray = {};
        arraySrv.Texture2DArray.MipLevels = 1;
        arraySrv.Texture2DArray.ArraySize = m_sunShadow ? m_sunShadowSlices : 1;
        device->CreateShaderResourceView(m_sunShadow.Get(), &arraySrv, shadow);

        auto localSrv = arraySrv;
        if (m_localShadow && (!game_shadow12::ValidBanks(m_localShadowSlices / game_shadow12::LayersPerBank) ||
            m_localShadowSlices % game_shadow12::LayersPerBank != 0 ||
            m_localShadow->GetDesc().DepthOrArraySize != m_localShadowSlices))
            return Fail(reason, "invalid local shadow bank descriptor layout");
        localSrv.Texture2DArray.ArraySize = m_localShadow ? m_localShadowSlices : game_shadow12::LayersPerBank;
        auto local = base;
        local.ptr += static_cast<SIZE_T>(kLocalShadowDescriptor) * m_textureDescriptorSize;
        device->CreateShaderResourceView(m_localShadow.Get(), &localSrv, local);
        // У воды, массива теней и terrain непересекающиеся интервалы.
        for (uint32_t index = kNullWaterDescriptor; index < kWaterDescriptorEnd; ++index)
        {
            auto descriptor = base;
            descriptor.ptr += static_cast<SIZE_T>(index) * m_textureDescriptorSize;
            device->CreateShaderResourceView(nullptr,
                (index - kNullWaterDescriptor) % kWaterSrvCount == 2 ? &shadowSrv : &nullSrv, descriptor);
        }
        for (uint32_t index = kTerrainDescriptor; index < kNullLocalShadowDescriptor; ++index)
        {
            auto descriptor = base;
            descriptor.ptr += static_cast<SIZE_T>(index) * m_textureDescriptorSize;
            device->CreateShaderResourceView(nullptr, &nullSrv, descriptor);
        }
        auto nullLocal = base;
        nullLocal.ptr += static_cast<SIZE_T>(kNullLocalShadowDescriptor) * m_textureDescriptorSize;
        localSrv.Texture2DArray.ArraySize = 1;
        device->CreateShaderResourceView(nullptr, &localSrv, nullLocal);
        auto nullWaterCube = base;
        nullWaterCube.ptr += static_cast<SIZE_T>(kNullWaterCubeDescriptor) * m_textureDescriptorSize;
        D3D12_SHADER_RESOURCE_VIEW_DESC cubeSrv{};
        cubeSrv.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        cubeSrv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBE;
        cubeSrv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        cubeSrv.TextureCube.MipLevels = 1;
        device->CreateShaderResourceView(nullptr, &cubeSrv, nullWaterCube);
        for (uint32_t slot = kWaterSurfaceFirst; slot < kSceneDescriptorCount; ++slot)
        {
            auto nullWaterSurface = base;
            nullWaterSurface.ptr += static_cast<SIZE_T>(slot) * m_textureDescriptorSize;
            device->CreateShaderResourceView(nullptr, &nullSrv, nullWaterSurface);
        }
        localSrv.Texture2DArray.ArraySize = m_localShadow ? m_localShadowSlices : game_shadow12::LayersPerBank;
        Msg("ph_dx12_f43fr2: local_shadow_srv t=6 slot=%u dimension=2d_array format=R32_FLOAT "
            "slices=%u resource=%d water_end=%u terrain_start=%u", kLocalShadowDescriptor,
            localSrv.Texture2DArray.ArraySize, m_localShadow ? 1 : 0, kWaterDescriptorEnd, kTerrainDescriptor);
    }
    if (textures.empty())
        return true;
    const size_t baseIndex = m_textures.size();
    if (textures.size() > kMaxTextures - baseIndex)
        return Fail(reason, "scene texture descriptor budget exhausted");
    auto cpu = m_textureHeap->GetCPUDescriptorHandleForHeapStart();
    cpu.ptr += baseIndex * m_textureDescriptorSize;

    D3D12_HEAP_PROPERTIES defaultHeap = {};
    defaultHeap.Type = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_HEAP_PROPERTIES uploadHeap = {};
    uploadHeap.Type = D3D12_HEAP_TYPE_UPLOAD;
    const auto stagingDesc = BufferDesc(kStagingBytes);
    auto& staging = m_copyStaging;
    if (FAILED(device->CreateCommittedResource(
            &uploadHeap, D3D12_HEAP_FLAG_NONE, &stagingDesc,
            D3D12_RESOURCE_STATE_GENERIC_READ, nullptr,
            IID_PPV_ARGS(staging.GetAddressOf()))))
        return Fail(reason, "static scene texture staging creation failed");
    void* mapped = nullptr;
    const D3D12_RANGE noRead{};
    if (FAILED(staging->Map(0, &noRead, &mapped)))
        return Fail(reason, "static scene texture staging mapping failed");

    const auto flush = [&]() -> bool
    {
        if (!SubmitAndWait(owner, reason))
            return false;
        if (FAILED(owner.allocator->Reset()) ||
            FAILED(owner.list->Reset(owner.allocator, nullptr)))
        {
            Fail(reason, "static scene texture list reset failed");
            return false;
        }
        return true;
    };

    m_textures.resize(baseIndex + textures.size());
    const uint64_t budget = append ? kMaxAuxTextureBytes - m_auxResources.textureBytes
                                   : kMaxSceneTextureBytes;
    uint64_t cursor = 0;
    uint64_t textureBytes = 0;
    uint32_t uploaded = 0;
    uint32_t failed = 0;

    for (size_t index = 0; index < textures.size(); ++index)
    {
        cpu.ptr += m_textureDescriptorSize;
        const auto& source = textures[index];
        device->CreateShaderResourceView(nullptr, &nullSrv, cpu);
        const auto& dds = source.dds;
        const bool cube = dds.arraySize == 6;
        m_textureKeys.emplace(source.name, static_cast<uint32_t>(baseIndex + index));
        if (dds.data.empty() || dds.mipCount == 0)
        {
            ++failed;
            continue;
        }
        gametexture12::UploadLayout layout;
        if (!gametexture12::Layout(*device, dds, layout))
        {
            ++failed;
            Msg("ph_dx12_f41: texture unsupported name='%s' format=%u",
                source.name.c_str(), static_cast<unsigned>(dds.format));
            continue;
        }
        const auto total = layout.bytes;
        const auto srvFormat = cube || gamewater12::UsesLinearTexture(source.name) ? dds.format : layout.srgb;
        if (total > kStagingBytes || total > budget - textureBytes)
        {
            ++failed;
            Msg("ph_dx12_f41: texture too large name='%s' bytes=%llu",
                source.name.c_str(), static_cast<unsigned long long>(total));
            continue;
        }

        auto& texture = m_textures[baseIndex + index];
        texture.sceneKey = source.name;
        texture.alphaTest = source.alphaTest;
        texture.footprintBytes = total;
        if (FAILED(device->CreateCommittedResource(
                &defaultHeap, D3D12_HEAP_FLAG_NONE, &layout.image,
                D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                IID_PPV_ARGS(texture.image.GetAddressOf()))))
            return Fail(reason, "static scene texture allocation failed");

        if (cursor + total > kStagingBytes)
        {
            if (!flush())
                return false;
            cursor = 0;
        }
        if (!gametexture12::RecordUpload(*owner.list, *texture.image.Get(), *staging.Get(),
                mapped, cursor, dds, layout))
            return Fail(reason, "static scene texture copy exceeds staging");
        cursor += (total + D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT - 1) /
                  D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT *
                  D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT;
        auto srv = gametexture12::Srv(srvFormat, dds.mipCount);
        if (cube)
        {
            srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBE;
            srv.TextureCube = {0, dds.mipCount, 0.0f};
        }
        device->CreateShaderResourceView(texture.image.Get(), &srv, cpu);
        texture.srvFormat = srvFormat;
        if (!cube && dds.format != layout.srgb)
        {
            texture.hudRawDescriptor = RawSceneTextureDescriptor(static_cast<uint32_t>(baseIndex + index));
            texture.hudRawFormat = dds.format;
            auto raw = m_textureHeap->GetCPUDescriptorHandleForHeapStart();
            raw.ptr += static_cast<SIZE_T>(texture.hudRawDescriptor) * m_textureDescriptorSize;
            const auto view = gametexture12::Srv(dds.format, dds.mipCount);
            device->CreateShaderResourceView(texture.image.Get(), &view, raw);
        }

        textureBytes += total;
        ++uploaded;
    }

    if (cursor != 0 && !flush())
        return false;
    staging->Unmap(0, nullptr);
    staging.Reset();

    if (append)
    {
        m_auxResources.texturesUploaded += uploaded;
        m_auxResources.textureBytes += textureBytes;
    }
    else
    {
        m_stats.textures_requested = static_cast<uint32_t>(textures.size());
        m_stats.textures_uploaded = uploaded;
        m_stats.textures_failed = failed;
        m_stats.texture_bytes = textureBytes;
    }
    return true;
}

bool GameDx12StaticScene12::SubmitAndWait(
    const GameDx12StaticSceneOwner12& owner, std::string& reason)
{
    if (FAILED(owner.list->Close()))
        return Fail(reason, "scene upload list close failed");
    if (*owner.fenceValue >= UINT64_MAX - 1)
        return Fail(reason, "scene upload fence overflow");
    m_gpuUnknown = true;
    ID3D12CommandList* lists[] = {owner.list};
    owner.queue->ExecuteCommandLists(1, lists);
    const uint64_t expected = ++(*owner.fenceValue);
    if (FAILED(owner.queue->Signal(owner.fence, expected)))
        return Fail(reason, "static scene fence signal failed");
    if (owner.fence->GetCompletedValue() < expected &&
        FAILED(owner.fence->SetEventOnCompletion(expected, owner.fenceEvent)))
        return Fail(reason, "static scene fence event failed");
    if (owner.fence->GetCompletedValue() < expected &&
        WaitForSingleObject(owner.fenceEvent, kFenceTimeoutMs) != WAIT_OBJECT_0)
        return Fail(reason, "static scene fence wait failed");
    const uint64_t completed = owner.fence->GetCompletedValue();
    if (completed == UINT64_MAX || completed < expected ||
        owner.device->GetDeviceRemovedReason() != S_OK)
        return Fail(reason, "static scene completion unconfirmed");
    m_uploadFenceValue = expected;
    m_gpuUnknown = false;
    return true;
}

bool GameDx12StaticScene12::Load(
    const GameDx12StaticSceneOwner12& owner, const char* levelName,
    uint64_t levelSession, uint64_t levelEpoch,
    const xraylevel12::LevelPools& pools, std::span<const uint8_t> geomBytes,
    const std::vector<GameDx12SceneTexture12>& textures,
    const std::vector<GameDx12StaticMaterial12>& materials, std::string& reason)
{
    if (owner.device == nullptr || owner.queue == nullptr ||
        owner.fence == nullptr || owner.fenceEvent == nullptr ||
        owner.allocator == nullptr || owner.list == nullptr ||
        owner.fenceValue == nullptr)
        return Fail(reason, "invalid static scene owner context");
    if (m_loaded || m_gpuUnknown || m_uploadSubmitted)
        return Fail(reason, "static scene is already loaded");
    if (levelName == nullptr || levelName[0] == '\0')
        return Fail(reason, "missing static scene level name");
    if (levelSession == 0 || levelEpoch == 0)
        return Fail(reason, "invalid static scene identity");
    if (geomBytes.empty())
        return Fail(reason, "empty level.geom payload");
    if (materials.size() != pools.visuals.size())
        return Fail(reason, "material list does not match the visual list");
    if (textures.size() > kMaxTextures)
        return Fail(reason, "static scene texture count exceeds capacity");

    try
    {
        m_stats = LoadStats12{};
        m_stats.visuals_total = static_cast<uint32_t>(pools.visuals.size());
        m_stats.visuals_drawable = pools.visuals_drawable;
        m_stats.visuals_rejected = pools.visuals_rejected;
        m_poolRefs = pools;
        m_forwardVisualIndices.clear();
        for (size_t i = 0; i < m_poolRefs.visuals.size(); ++i)
        {
            const auto& visual = m_poolRefs.visuals[i];
            if (visual.drawable && (visual.type == xraylevel12::kMtNormal ||
                visual.type == xraylevel12::kMtProgressive))
            {
                const auto [it, inserted] = m_forwardVisualIndices.try_emplace(visual.id, i);
                if (!inserted)
                    it->second = SIZE_MAX;
            }
        }
        m_levelName = levelName;
        m_levelSession = levelSession;
        m_levelEpoch = levelEpoch;
        m_visualTrace = {};
        m_visualTraceFrame = 0;
        m_auxTraceMessages = 0;
        m_generation = (levelSession * 0x9E3779B97F4A7C15ull) ^
                       (levelEpoch * 0xBF58476D1CE4E5B9ull) ^
                       0x4634314C4C534354ull;
        if (m_generation == 0)
            m_generation = 1;

        m_draws.clear();
        m_draws.reserve(pools.visuals_drawable);
        const auto& selected = R1VisualSelection();
        std::array<bool, 2> seen{};
        std::vector<int8_t> cutoutCoverage(textures.size(), -1);
        std::vector<std::array<uint32_t, kTerrainTextureCount>> terrainSets;
        for (size_t index = 0; index < pools.visuals.size(); ++index)
        {
            const auto& visual = pools.visuals[index];
            const uint8_t traceSlot = R1VisualTraceSlot(selected, visual.id);
            if (traceSlot != UINT8_MAX)
                seen[traceSlot] = true;
            if (!visual.drawable)
            {
                if (traceSlot != UINT8_MAX)
                    Msg("ph_dx12_f43_r1: static visual_id=%u type=%u shader_id=%u "
                        "state=rejected reason='%s'",
                        visual.id, static_cast<unsigned>(visual.type), visual.shader_id,
                        xraylevel12::ReadErrorMessage(visual.reject));
                continue;
            }
            const auto& material = materials[index];
            if (material.hasOverride)
                ++m_stats.material_overrides;
            if (material.surface == SurfaceMode::Unsupported)
            {
                ++m_stats.unsupported_materials;
                if (traceSlot != UINT8_MAX)
                    Msg("ph_dx12_f43_r1: static visual_id=%u shader_id=%u "
                        "state=rejected reason='unsupported_material'",
                        visual.id, visual.shader_id);
                continue;
            }
            DrawSource12 draw;
            draw.visualId = visual.id;
            draw.vbPool = visual.vb_id;
            draw.ibPool = visual.ib_id;
            draw.vbase = visual.vbase;
            draw.vcount = visual.vcount;
            draw.ibase = visual.ibase;
            draw.icount = visual.icount;
            draw.shaderId = visual.shader_id;
            draw.traceSlot = traceSlot;
            const bool haveTexture = material.textureIndex < textures.size();
            if (haveTexture)
                draw.descriptor = material.textureIndex + 1;
            else if (material.textureIndex != GameDx12StaticMaterial12::kNoTexture)
                return Fail(reason, "static material references an out-of-range texture");
            bool binaryAlpha = haveTexture && textures[material.textureIndex].alphaTest;
            if (haveTexture && !binaryAlpha && material.checkAlphaCoverage)
            {
                auto& cached = cutoutCoverage[material.textureIndex];
                if (cached < 0)
                    cached = HasCutoutCoverage(textures[material.textureIndex].dds) ? 1 : 0;
                binaryAlpha = cached == 1;
            }
            draw.surface = ResolveSurface(material.surface, binaryAlpha);
            draw.wallmarkClamp = material.wallmarkClamp;
            const bool tree = visual.type == xraylevel12::kMtTreeSt || visual.type == xraylevel12::kMtTreePm;
            draw.vertexHemi = (tree && visual.has_world) || (!visual.has_world && !material.usesHemiLightmap &&
                visual.layout == xraylevel12::VertexLayout12::Classic);
            draw.treeHemiScale = visual.tree_hemi_scale;
            draw.treeHemiBias = visual.tree_hemi_bias;
            if (!visual.has_world && material.hemiTextureIndex < textures.size() &&
                HasPackedLightmapUv(visual, pools))
                draw.hemiDescriptor = material.hemiTextureIndex + 1;
            draw.terrainBaseHemi = !visual.has_world && haveTexture && material.terrainBaseHemi;
            if (!visual.has_world && material.terrainScale > 0.0f)
            {
                const auto found = std::find(terrainSets.begin(), terrainSets.end(), material.terrainTextures);
                if (found != terrainSets.end())
                    draw.terrainSet = static_cast<uint32_t>(std::distance(terrainSets.begin(), found)) + 1;
                else if (terrainSets.size() < kMaxTerrainSets)
                {
                    terrainSets.push_back(material.terrainTextures);
                    draw.terrainSet = static_cast<uint32_t>(terrainSets.size());
                }
                draw.terrainScale = material.terrainScale;
            }
            draw.transparency = material.transparency;
            draw.layout =
                visual.layout == xraylevel12::VertexLayout12::UvAt24 ? 2 : 1;
            for (int axis = 0; axis < 3; ++axis)
                draw.center[axis] = visual.sphere_center[axis];
            draw.radius = visual.sphere_radius;
            if (visual.has_world)
            {
                draw.layout = 3;
                for (uint32_t element = 0; element < 16; ++element)
                    draw.world[element] = visual.world[element];
                float center[3]{};
                float radius = 0.0f;
                static const bool legacyFloraBounds = gamewater12::Enabled("OGSR_DX12_GAME_LEGACY_FLORA_BOUNDS");
                if (!legacyFloraBounds)
                {
                    if (BuildTreeWorldBounds(visual, pools, geomBytes, center, radius))
                    {
                        for (uint32_t axis = 0; axis < 3; ++axis)
                            draw.center[axis] = center[axis];
                        draw.radius = radius;
                    }
                    else
                        Msg("ph_dx12_fr3: tree_bounds invalid visual=%u; retaining header bounds", visual.id);
                }
            }
            m_draws.push_back(draw);
        }
        for (size_t slot = 0; slot < selected.size(); ++slot)
            if (selected[slot] != UINT32_MAX && !seen[slot])
                Msg("ph_dx12_f43_r1: static visual_id=%u state=rejected "
                    "reason='visual_not_in_level_pool'", selected[slot]);
        if (m_draws.empty())
            return Fail(reason, "level has no drawable static geometry");

        m_sceneColorFormat = owner.sceneColorFormat;
        if (!CreatePipeline(owner.device, m_sceneColorFormat, reason) ||
            !CreateFrameConstants(owner.device, reason) ||
            !CreateInstanceBuffer(owner.device, reason))
        {
            ReleaseGpu();
            return false;
        }

        const HRESULT distortionHr = m_distortion.Initialize(*owner.device, kAuxInputLayout, m_sceneColorFormat);
        if (FAILED(distortionHr))
        {
            m_distortion.Reset();
            Msg("ph_dx12_distortion: state=unavailable initialize_hr=0x%08X", static_cast<unsigned>(distortionHr));
        }
        const bool sunShadowsRequested = SceneSunShadowsRequested();
        const bool localShadowsRequested = SceneLocalShadowsRequested();
        if (sunShadowsRequested || localShadowsRequested)
        {
            std::string shadowReason;
            if (!CreateSunShadowPipeline(owner.device, shadowReason))
            {
                m_shadowPipelines = {};
                m_sunBiasPipelines = {};
                Msg("ph_dx12_f43e: shadow_pso state=fallback reason='%s'", shadowReason.c_str());
            }
            else
            {
                if (sunShadowsRequested)
                {
                    if (CreateSunShadow(owner.device, shadowReason))
                        Msg("ph_dx12_f43b: sun_shadow state=ready format=D32_FLOAT size=%u slices=%u bytes=%llu",
                            m_sunShadowResolution, m_sunShadowSlices, static_cast<unsigned long long>(m_sunShadowBytes));
                    else
                    {
                        m_sunShadow.Reset();
                        m_sunShadowDsv.Reset();
                        Msg("ph_dx12_f43b: sun_shadow state=fallback reason='%s'", shadowReason.c_str());
                    }
                }
                if (localShadowsRequested)
                {
                    if (CreateLocalShadow(owner.device, shadowReason))
                        Msg("ph_dx12_f43e: local_shadow state=ready size=%u layers=%u",
                            kLocalShadowSize, m_localShadowSlices);
                    else
                    {
                        m_localShadow.Reset();
                        m_localShadowDsv.Reset();
                        Msg("ph_dx12_f43e: local_shadow state=fallback reason='%s'", shadowReason.c_str());
                    }
                }
            }
            if (FAILED(owner.device->GetDeviceRemovedReason()))
            {
                ReleaseGpu();
                return Fail(reason, "device removed during shadow initialization");
            }
        }

        const auto poolsStart = Clock::now();
        if (!PrepareUpload(owner, geomBytes, textures, reason))
        {
            if (m_gpuUnknown)
                QuarantineGpu();
            else
            {
                (void)owner.list->Close();
                ReleaseGpu();
            }
            return false;
        }
        m_stats.pools_ms = Ms(poolsStart);
        if (FAILED(owner.list->Close()))
        {
            ReleaseGpu();
            return Fail(reason, "scene upload final close failed");
        }

        for (auto& texture : m_textures)
            texture.upload.Reset();
        m_uploadConfirmed = true;

        std::array<bool, kMaxTerrainSets + 1> terrainReady{};
        uint32_t terrainReadyCount = 0;
        auto terrainCpu = m_textureHeap->GetCPUDescriptorHandleForHeapStart();
        terrainCpu.ptr += static_cast<SIZE_T>(kTerrainDescriptor + kTerrainTextureCount) * m_textureDescriptorSize;
        for (size_t setIndex = 0; setIndex < terrainSets.size(); ++setIndex)
        {
            const auto& set = terrainSets[setIndex];
            const bool complete = std::all_of(set.begin(), set.end(), [&](uint32_t index)
            {
                return index < m_textures.size() && m_textures[index].image != nullptr;
            });
            if (complete)
            {
                for (uint32_t index : set)
                {
                    const auto& texture = m_textures[index];
                    D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
                    // Маска и слои читаются как записанные UNORM значения R4.
                    // Преобразование цвета выполняется после смешивания.
                    srv.Format = textures[index].dds.format;
                    srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
                    srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
                    srv.Texture2D.MipLevels = texture.image->GetDesc().MipLevels;
                    owner.device->CreateShaderResourceView(texture.image.Get(), &srv, terrainCpu);
                    terrainCpu.ptr += m_textureDescriptorSize;
                }
                terrainReady[setIndex + 1] = true;
                ++terrainReadyCount;
            }
            else
                terrainCpu.ptr += static_cast<SIZE_T>(kTerrainTextureCount) * m_textureDescriptorSize;
        }
        uint32_t lightmapDraws = 0;
        uint32_t terrainDraws = 0;
        for (auto& draw : m_draws)
        {
            // Есть запись DDS в таблице, но отсутствует загруженный SRV.
            // Обычная поверхность получит диагностический цвет, а вырезка
            // или накладка без текстуры пропускается.
            const uint32_t requestedDescriptor = draw.descriptor;
            const bool haveSrv = requestedDescriptor != kNullDescriptor &&
                m_textures[requestedDescriptor - 1].image != nullptr;
            const bool skip = !haveSrv && draw.surface != SurfaceMode::Opaque;
            if (!haveSrv)
            {
                if (draw.descriptor != kNullDescriptor || draw.surface != SurfaceMode::Opaque)
                    ++m_stats.material_missing_srv;
                draw.descriptor = kNullDescriptor;
                if (!skip)
                    ++m_stats.draws_without_texture;
            }
            if (!haveSrv)
                draw.terrainBaseHemi = false;
            if (draw.hemiDescriptor != kNullDescriptor && !m_textures[draw.hemiDescriptor - 1].image)
                draw.hemiDescriptor = kNullDescriptor;
            if (!terrainReady[draw.terrainSet])
                draw.terrainSet = 0;
            if (!skip && draw.hemiDescriptor != kNullDescriptor)
                ++lightmapDraws;
            if (!skip && draw.terrainSet != 0)
                ++terrainDraws;
            if (!skip && IsCutout(draw.surface))
                ++m_stats.drawing_alpha_test;
            if (draw.traceSlot != UINT8_MAX)
            {
                const auto* source = requestedDescriptor == kNullDescriptor
                    ? nullptr : &textures[requestedDescriptor - 1];
                const auto byteOffset = uint64_t{draw.vbase} * draw.vertexView.StrideInBytes;
                Msg("ph_dx12_f43f: material visual_id=%u shader_id=%u albedo_srv=%u hemi_srv=%u terrain_set=%u detail_scale=%.3f",
                    draw.visualId, draw.shaderId, draw.descriptor, draw.hemiDescriptor, draw.terrainSet, draw.terrainScale);
                Msg("ph_dx12_f43_r1: static visual_id=%u shader_id=%u texture='%s' "
                    "state=%s reason='%s' pso='%s' layout=%u srv=%u requested_srv=%u "
                    "dds_format=%u srv_format=%u thm_binary=%d "
                    "vb_pool=%u vbase=%u vcount=%u vb_offset=%llu vb_stride=%u vb_bytes=%u "
                    "ib_pool=%u ibase=%u icount=%u ib_offset=%llu ib_format=%u "
                    "start_index=0 base_vertex=0",
                    draw.visualId, draw.shaderId, source ? source->name.c_str() : "-",
                    skip ? "rejected" : "ready", haveSrv ? "none" : "no_srv",
                    gameaux12::SurfaceModeName(draw.surface), static_cast<unsigned>(draw.layout),
                    draw.descriptor, requestedDescriptor,
                    source ? static_cast<unsigned>(source->dds.format) : 0u,
                    haveSrv ? static_cast<unsigned>(m_textures[draw.descriptor - 1].srvFormat) : 0u,
                    source && source->alphaTest ? 1 : 0,
                    draw.vbPool, draw.vbase, draw.vcount,
                    static_cast<unsigned long long>(byteOffset), draw.vertexView.StrideInBytes,
                    draw.vertexView.SizeInBytes, draw.ibPool, draw.ibase, draw.icount,
                    static_cast<unsigned long long>(uint64_t{draw.ibase} * sizeof(uint16_t)),
                    static_cast<unsigned>(draw.indexView.Format));
            }
        }
        std::erase_if(m_draws, [](const DrawSource12& draw)
        {
            return draw.descriptor == kNullDescriptor && draw.surface != SurfaceMode::Opaque;
        });
        if (m_draws.empty())
        {
            ReleaseGpu();
            return Fail(reason, "level has no drawable static materials");
        }

        std::ranges::stable_sort(m_draws, {}, &DrawSource12::visualId);
        if (m_sunShadow != nullptr || m_localShadow != nullptr)
            BuildShadowCasterTrees();
        m_loaded = true;
        Msg("ph_dx12_f43f: material lightmap_draws=%u terrain_draws=%u terrain_sets=%u/%zu",
            lightmapDraws, terrainDraws, terrainReadyCount, terrainSets.size());
        Msg("ph_dx12_f41: scene loaded level='%s' session=%llu epoch=%llu "
            "visuals=%u drawable=%u rejected=%u draws=%zu vb_pools=%u ib_pools=%u "
            "geometry_bytes=%llu textures=%u/%u texture_bytes=%llu "
            "no_texture=%u alpha_test=%u upload_fence=%llu",
            m_levelName.c_str(), static_cast<unsigned long long>(m_levelSession),
            static_cast<unsigned long long>(m_levelEpoch),
            m_stats.visuals_total, m_stats.visuals_drawable,
            m_stats.visuals_rejected, m_draws.size(), m_stats.vertex_pools,
            m_stats.index_pools,
            static_cast<unsigned long long>(m_stats.geometry_bytes),
            m_stats.textures_uploaded, m_stats.textures_requested,
            static_cast<unsigned long long>(m_stats.texture_bytes),
            m_stats.draws_without_texture, m_stats.drawing_alpha_test,
            static_cast<unsigned long long>(m_uploadFenceValue));
        return true;
    }
    catch (const std::bad_alloc&)
    {
        if (m_gpuUnknown)
            QuarantineGpu();
        else
        {
            (void)owner.list->Close();
            ReleaseGpu();
        }
        return Fail(reason, "static scene allocation failed");
    }
    catch (const std::exception&)
    {
        if (m_gpuUnknown)
            QuarantineGpu();
        else
        {
            (void)owner.list->Close();
            ReleaseGpu();
        }
        return Fail(reason, "static scene exception");
    }
    catch (...)
    {
        if (m_gpuUnknown)
            QuarantineGpu();
        else
        {
            (void)owner.list->Close();
            ReleaseGpu();
        }
        return Fail(reason, "static scene unknown exception");
    }
}

bool GameDx12StaticScene12::PrepareLegacySky(const GameDx12StaticSceneOwner12& owner,
    const std::array<const char*, 2>& source, uint64_t frame, gamesky12::Frame& sky, std::string& reason)
{
    if (!m_loaded || !m_uploadConfirmed || m_gpuUnknown)
        return Fail(reason, "scene is unavailable for sky registration");

    std::array<std::string, 2> keys;
    std::vector<std::string> pending;
    const auto find = [&](const std::string& key)
    {
        const auto found = m_textureKeys.find(key);
        if (found != m_textureKeys.end() && found->second < m_textures.size() &&
            m_textures[found->second].image)
            return found->second + 1;
        return kNullDescriptor;
    };
    for (size_t slot = 0; slot < source.size(); ++slot)
    {
        if (!source[slot] || !*source[slot])
            return true;
        keys[slot] = std::string("@cube:") + source[slot];
        const auto& key = keys[slot];
        sky.descriptors[slot] = find(key);
        if (sky.descriptors[slot] || m_textureKeys.contains(key) ||
            (m_legacySkyRetry.contains(key) && frame < m_legacySkyRetry.at(key)) ||
            std::find(pending.begin(), pending.end(), source[slot]) != pending.end())
            continue;
        pending.emplace_back(source[slot]);
    }
    if (pending.empty())
        return true;
    if (pending.size() > kMaxTextures - m_textures.size() || m_auxResources.textureBytes >= kMaxAuxTextureBytes)
        return true;

    std::vector<GameDx12SceneTexture12> textures;
    GameDx12TextureReadStats12 stats;
    GameDx12J2ABatch_ReadTextureNames(pending, textures, stats,
        kMaxAuxTextureBytes - m_auxResources.textureBytes, true);
    for (const auto& name : pending)
        m_legacySkyRetry[std::string("@cube:") + name] = frame + 120;
    std::erase_if(textures, [](const auto& texture) { return texture.dds.data.empty(); });
    if (textures.empty())
        return true;
    for (auto& texture : textures)
        texture.name.insert(0, "@cube:");

    // Confirm upload on the existing scene queue before publishing an SRV to this frame.
    if (FAILED(owner.allocator->Reset()) || FAILED(owner.list->Reset(owner.allocator, nullptr)))
        return Fail(reason, "sky texture list reset failed");
    bool uploaded = false;
    try
    {
        uploaded = CreateTextures(owner, textures, true, reason);
    }
    catch (...)
    {
        if (!m_gpuUnknown)
            (void)owner.list->Close();
        throw;
    }
    if (!m_gpuUnknown && FAILED(owner.list->Close()) && uploaded)
        return Fail(reason, "sky texture list close failed");
    if (!uploaded)
        return false;
    for (size_t slot = 0; slot < keys.size(); ++slot)
        sky.descriptors[slot] = find(keys[slot]);
    return true;
}

bool GameDx12StaticScene12::RegisterMeshes(
    const GameDx12StaticSceneOwner12& owner,
    std::span<const gameaux12::Mesh* const> sources,
    std::vector<uint32_t>& handles, std::string& reason, bool requireAll)
{
    handles.assign(sources.size(), gameaux12::kInvalidMesh);
    if (!m_loaded || !m_uploadConfirmed || m_gpuUnknown)
        return Fail(reason, "scene is unavailable for mesh registration");

    struct PendingMesh
    {
        uint32_t source;
        uint32_t requiredBones;
        std::vector<gameaux12::IndexWindow> indexWindows;
    };
    uint64_t bytes = 0;
    std::vector<PendingMesh> pending;
    std::vector<std::string> textureNames;
    std::unordered_set<std::string> unique;
    for (size_t i = 0; i < sources.size(); ++i)
    {
        const auto& mesh = *sources[i];
        if (mesh.surface == SurfaceMode::Unsupported)
        {
            ++m_auxResources.unsupportedMaterial;
            continue;
        }
        if (mesh.vertices.empty() || mesh.indices.empty() ||
            mesh.vertices.size() > 65536 || mesh.indices.size() > UINT32_MAX / 2u)
            continue;
        if (!mesh.indexWindows.empty() && (mesh.indexWindows.front().indexCount == 0 ||
            std::any_of(mesh.indexWindows.begin(), mesh.indexWindows.end(), [&](const gameaux12::IndexWindow& window)
                { return !gameaux12::IndexWindowFits(window, mesh.indices.size(), mesh.vertices.size()); })))
            continue;
        if (mesh.texture.empty())
        {
            ++m_auxResources.missingMaterial;
            continue;
        }
        const auto meshBytes = mesh.vertices.size() * sizeof(gameaux12::Vertex) +
            ((mesh.indices.size() * sizeof(uint16_t) + 3u) & ~size_t{3});
        if (meshBytes > kMaxAuxGeometryBytes - m_auxResources.geometryBytes - bytes)
            continue;
        const uint32_t requiredBones = RequiredAuxBones(mesh);
        if (requiredBones == 0)
            continue;
        if (!m_textureKeys.contains(mesh.texture) && !unique.contains(mesh.texture))
        {
            if (textureNames.size() >= kMaxTextures - m_textures.size())
                continue;
            unique.emplace(mesh.texture);
            textureNames.push_back(mesh.texture);
        }
        pending.push_back({static_cast<uint32_t>(i), requiredBones, mesh.indexWindows});
        bytes += meshBytes;
    }
    if (requireAll && pending.size() != sources.size())
        return Fail(reason, "required mesh rejected");
    if (pending.empty())
        return true;

    const auto textureIndex = [&](const PendingMesh& candidate)
    {
        const auto key = m_textureKeys.find(sources[candidate.source]->texture);
        return (key != m_textureKeys.end() && key->second < m_textures.size() && m_textures[key->second].image)
            ? key->second : UINT32_MAX;
    };
    const auto allTexturesReady = [&]()
    {
        return std::all_of(pending.begin(), pending.end(),
            [&](const PendingMesh& candidate) { return textureIndex(candidate) != UINT32_MAX; });
    };
    if (!textureNames.empty())
    {
        std::vector<GameDx12SceneTexture12> textures;
        GameDx12TextureReadStats12 stats;
        GameDx12J2ABatch_ReadTextureNames(textureNames, textures, stats,
            kMaxAuxTextureBytes - m_auxResources.textureBytes);
        if (textures.size() != textureNames.size() || (requireAll && stats.decoded != textureNames.size()))
            return Fail(reason, "additional texture read failed");
        const auto textureStart = m_textures.size();
        const auto texturesBefore = m_auxResources.texturesUploaded;
        const auto bytesBefore = m_auxResources.textureBytes;
        const auto rollbackRequiredTextures = [&]()
        {
            // До публикации mesh handles новые дескрипторы никому не принадлежат.
            // При неизвестном fence Scene сохранит ресурсы в карантине.
            if (!requireAll || m_gpuUnknown)
                return;
            for (const auto& name : textureNames)
                m_textureKeys.erase(name);
            m_textures.resize(textureStart);
            m_auxResources.texturesUploaded = texturesBefore;
            m_auxResources.textureBytes = bytesBefore;
        };
        if (FAILED(owner.allocator->Reset()) ||
            FAILED(owner.list->Reset(owner.allocator, nullptr)))
            return Fail(reason, "additional texture list reset failed");
        bool uploaded = false;
        try
        {
            uploaded = CreateTextures(owner, textures, true, reason);
        }
        catch (...)
        {
            if (!m_gpuUnknown)
                (void)owner.list->Close();
            rollbackRequiredTextures();
            throw;
        }
        if (!m_gpuUnknown)
        {
            const HRESULT close = owner.list->Close();
            if (uploaded && FAILED(close))
            {
                rollbackRequiredTextures();
                return Fail(reason, "additional texture list close failed");
            }
        }
        if (!uploaded)
        {
            rollbackRequiredTextures();
            return false;
        }
        if (requireAll && !allTexturesReady())
        {
            rollbackRequiredTextures();
            return Fail(reason, "required mesh texture not resident");
        }
    }
    else if (requireAll && !allTexturesReady())
        return Fail(reason, "required mesh texture not resident");

    // Вместе храним VB и IB всех новых моделей. Редкие загрузки не
    // инвалидируют адреса уже записанных кадров или существующие дескрипторы.
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_UPLOAD;
    const auto desc = BufferDesc(bytes);
    ComPtr<ID3D12Resource> geometry;
    if (FAILED(owner.device->CreateCommittedResource(
            &heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_GENERIC_READ,
            nullptr, IID_PPV_ARGS(geometry.GetAddressOf()))))
        return Fail(reason, "additional mesh allocation failed");
    m_auxMeshes.reserve(m_auxMeshes.size() + pending.size());
    m_auxGeometry.reserve(m_auxGeometry.size() + 1);
    void* mapped = nullptr;
    const D3D12_RANGE noRead{};
    if (FAILED(geometry->Map(0, &noRead, &mapped)))
        return Fail(reason, "additional mesh map failed");
    const auto address = geometry->GetGPUVirtualAddress();
    uint64_t cursor = 0;
    for (auto& candidate : pending)
    {
        const uint32_t i = candidate.source;
        const auto& source = *sources[i];
        const uint32_t texture = textureIndex(candidate);
        if (texture == UINT32_MAX)
        {
            ++m_auxResources.missingMaterial;
            continue;
        }
        const uint32_t vbBytes = static_cast<uint32_t>(
            source.vertices.size() * sizeof(gameaux12::Vertex));
        const uint32_t ibBytes = static_cast<uint32_t>(
            source.indices.size() * sizeof(uint16_t));
        AuxMesh mesh;
        mesh.descriptor = texture + 1;
        mesh.surface = ResolveSurface(source.surface,
                                     source.cutout || m_textures[texture].alphaTest);
        mesh.wallmarkClamp = gameaux12::UsesWallmarkClamp(source.shader);
        mesh.transparency = source.transparency;
        mesh.indexWindows = std::move(candidate.indexWindows);
        mesh.childOrdinal = source.childOrdinal;
        mesh.indices = mesh.indexWindows.empty()
            ? static_cast<uint32_t>(source.indices.size()) : mesh.indexWindows.front().indexCount;
        mesh.requiredBones = candidate.requiredBones;
        mesh.skinned = source.skinned;
        mesh.linearWrapShadowAlpha = source.linearWrapShadowAlpha;
        mesh.allocation = static_cast<uint32_t>(m_auxGeometry.size());
        mesh.vbOffset = static_cast<uint32_t>(cursor);
        mesh.vb = {address + cursor, vbBytes, sizeof(gameaux12::Vertex)};
        std::memcpy(static_cast<uint8_t*>(mapped) + cursor, source.vertices.data(), vbBytes);
        cursor += vbBytes;
        mesh.ibOffset = static_cast<uint32_t>(cursor);
        mesh.ib = {address + cursor, ibBytes, DXGI_FORMAT_R16_UINT};
        std::memcpy(static_cast<uint8_t*>(mapped) + cursor, source.indices.data(), ibBytes);
        cursor += (static_cast<uint64_t>(ibBytes) + 3u) & ~uint64_t{3};
        for (const auto& vertex : source.vertices)
            mesh.radius = (std::max)(mesh.radius, std::hypot(
                vertex.position[0], vertex.position[1], vertex.position[2]));
        handles[i] = static_cast<uint32_t>(m_auxMeshes.size());
        m_auxMeshes.push_back(std::move(mesh));
        ++m_auxResources.meshesUploaded;
    }
    geometry->Unmap(0, nullptr);
    if (cursor != 0)
    {
        m_auxResources.geometryBytes += bytes;
        m_auxGeometry.push_back(std::move(geometry));
    }
    return true;
}

uint64_t GameDx12StaticScene12::TextureFootprintBytes(std::span<const uint32_t> meshes) const
{
    std::unordered_set<uint32_t> textures;
    uint64_t bytes = 0;
    for (const uint32_t mesh : meshes)
    {
        if (mesh >= m_auxMeshes.size())
            continue;
        const uint32_t texture = m_auxMeshes[mesh].descriptor - 1;
        if (textures.insert(texture).second)
            bytes += m_textures[texture].footprintBytes;
    }
    return bytes;
}

void GameDx12StaticScene12::FramePreparation::Clear()
{
    statics.clear();
    staticColor.clear();
    objects.clear();
    for (auto& shadow : shadows)
    {
        for (auto& layout : shadow.statics)
            layout.clear();
        shadow.objects.clear();
    }
}

GameDx12StaticScene12::SunFrame GameDx12StaticScene12::CaptureSunFrame(
    const GameDx12NativeFrame12::Recording& recording, const DirectX::XMFLOAT4X4& viewProjection,
    const float cameraPosition[3], const gamelight12::FrameSnapshot& lighting,
    gameaux12::LevelDetails* detailSource)
{
    SunFrame sun;
    sun.session = LevelSession();
    sun.epoch = LevelEpoch();
    sun.generation = Generation();
    sun.frame = lighting.frame;
    sun.slot = recording.slot;
    sun.width = recording.width;
    sun.height = recording.height;
    sun.direction = lighting.sunDirection;
    sun.viewMode = SceneViewMode();
    const auto filter = SceneSunFilter();
    const auto& settings = SceneSunSettings();
    sun.receiverPlane = SceneReceiverPlaneSunRequested();
    sun.filter = filter != 0 ? filter : !sun.receiverPlane ? 3u : m_sunShadowSlices > 1 ? 2u : 7u;
    sun.biasMask = settings.biasMask & 3u;
    sun.profile = settings.profile;
    sun.detailRequested = SceneDetailSunShadowsRequested();
    if (!m_sunShadow || !lighting.enabled || !lighting.sunEnabled || !lighting.shadowsEnabled ||
        lighting.levelSession != sun.session || lighting.levelEpoch != sun.epoch ||
        (sun.viewMode != 0 && sun.viewMode < 4))
    {
        sun.detailReason = "sun_disabled";
        return sun;
    }
    if (!FiniteMatrix(viewProjection) || !cameraPosition || !std::isfinite(cameraPosition[0]) ||
        !std::isfinite(cameraPosition[1]) || !std::isfinite(cameraPosition[2]))
    {
        sun.detailReason = "invalid_camera";
        return sun;
    }

    const bool fitRequested = settings.distance != 0 && m_sunShadowSlices == settings.count;
    sun.fitted = fitRequested && game_shadow12::MakeSunPlan(viewProjection, cameraPosition,
        {sun.direction.x, sun.direction.y, sun.direction.z},
        m_sunShadowSlices, m_sunShadowResolution, static_cast<float>(settings.distance), sun.plan,
        filter >= game_shadow12::FirstContinuousSunMode);
    for (uint32_t i = 0; i < sun.plan.count; ++i)
        sun.fitted &= BuildFrustum(sun.plan.cascades[i].viewProjection, sun.planes[i].data());
    if (!sun.fitted)
    {
        sun.plan = {};
        auto& fallback = sun.plan.cascades[0];
        fallback.viewProjection = SunShadowViewProjection(cameraPosition, viewProjection,
            sun.direction, m_sunShadowResolution);
        fallback.depthSpan = 192.0f - 0.1f;
        fallback.radius = kSunShadowRadius;
        fallback.texelWorld = 2.0f * kSunShadowRadius / m_sunShadowResolution;
        if (FiniteMatrix(fallback.viewProjection) && BuildFrustum(fallback.viewProjection, sun.planes[0].data()))
            sun.plan.count = 1;
        if (fitRequested && lighting.frame % 120 == 0)
            Msg("ph_dx12_csm: fallback=invalid_cascade_plan active=%u", sun.plan.count);
    }
    if (!sun.detailRequested)
        return sun;
    if (!sun.plan.count || !detailSource || !SunShadowPipelines().aux)
    {
        sun.detailReason = !sun.plan.count ? "no_cascade" : !detailSource ? "no_detail_source" : "no_pipeline";
        return sun;
    }

    std::array<gameaux12::DetailShadowRegion, game_shadow12::MaxSunCascades> regions{};
    for (uint32_t i = 0; i < sun.plan.count; ++i)
        if (!gameaux12::DetailCasterRegion(sun.plan.cascades[i].viewProjection, regions[i]))
        {
            sun.detailReason = "invalid_region";
            return sun;
        }

    sun.details.emplace();
    detailSource->CollectShadow(std::span(regions).first(sun.plan.count), kDetailShadowBudget,
        cameraPosition, *sun.details);
    if (!gameaux12::ValidDetailShadowCoverage(*sun.details, sun.plan.count))
    {
        sun.detailReason = "invalid_coverage";
        sun.details.reset();
    }
    return sun;
}

bool GameDx12StaticScene12::RecordNativeFrame(
    GameDx12NativeFrame12::Recording recording,
    const GameDx12NativeFrame12::Owner& owner, IDXGIAdapter3* adapter,
    const SceneFrameView& scene,
    FrameStats12& stats, AuxStats& auxStats, std::string& reason)
{
    const auto& [logicalViewProjection, cameraPosition, extras, sun, lighting, water, particles, hudEmissive,
        sky, worldEmissive, distortion, postprocess, gameDelta] = scene;
    auto* list = recording.list;
    const uint32_t frameSlot = recording.slot;
    stats = FrameStats12{};
    auxStats = AuxStats{};
    if (list == nullptr)
        return Fail(reason, "static scene null command list");
    if (!m_loaded || !m_uploadConfirmed || m_gpuUnknown)
        return Fail(reason, "static scene is not available");
    if (frameSlot >= kFrameConstantsSlots)
        return Fail(reason, "static scene frame slot out of range");
    if (recording.ColorFormat() != m_sceneColorFormat)
        return Fail(reason, "static scene RTV format differs from the scene pipelines");
    if (sun.session != LevelSession() || sun.epoch != LevelEpoch() || sun.generation != Generation() ||
        sun.session != lighting.levelSession || sun.epoch != lighting.levelEpoch ||
        sun.frame != lighting.frame || sun.slot != frameSlot || sun.width != recording.width ||
        sun.height != recording.height)
        return Fail(reason, "stale static scene sun snapshot");
    if (!FiniteMatrix(logicalViewProjection) || cameraPosition == nullptr ||
        !std::isfinite(cameraPosition[0]) || !std::isfinite(cameraPosition[1]) ||
        !std::isfinite(cameraPosition[2]))
        return Fail(reason, "static scene camera is not finite");

    const bool hasDistortion = distortion && !distortion->draws.empty() &&
        distortion->identity.domain == gameorder12::Domain::World && distortion->identity.frame == lighting.frame &&
        distortion->identity.session == LevelSession() && distortion->identity.epoch == LevelEpoch() &&
        distortion->identity.scene == Generation() &&
        std::memcmp(distortion->identity.viewProjection.data(), &logicalViewProjection, sizeof(logicalViewProjection)) == 0;
    const auto distortionTextures = hasDistortion ? std::span<const gamedistortion12::Draw>(distortion->draws) :
        std::span<const gamedistortion12::Draw>();
    gameparticle12::RenderFrame particleFrame;
    gameparticle12::RenderFrame hudParticleFrame;
    const gameaux12::Frame* hudMaterials = extras.session == LevelSession() && extras.epoch == LevelEpoch() &&
        extras.registryGeneration == Generation() && !extras.hudMaterials.empty() ? &extras : nullptr;
    const auto postprocessTextures = postprocess && postprocess->Active() ?
        std::span<const std::string>(postprocess->textures) : std::span<const std::string>{};
    if (particles)
    {
        if (particles->inventory.frame != lighting.frame ||
            (particles->submitted && std::memcmp(particles->submitted->frame.viewProjection.data(),
                &logicalViewProjection, sizeof(logicalViewProjection)) != 0) ||
            FAILED(PrepareParticles(recording, adapter, *particles, kMaxTextures, kStagingBytes,
                particleFrame, &hudParticleFrame, distortionTextures, hudMaterials, postprocessTextures)))
            return Fail(reason, "particle frame preparation failed");
    }
    else if (hasDistortion || hudMaterials || !postprocessTextures.empty())
    {
        gameparticle12::RenderInput empty;
        empty.inventory.session = LevelSession();
        empty.inventory.epoch = LevelEpoch();
        empty.inventory.frame = lighting.frame;
        empty.geometry.session = LevelSession();
        empty.geometry.epoch = LevelEpoch();
        empty.geometry.frame = lighting.frame;
        if (FAILED(PrepareParticles(recording, adapter, empty, kMaxTextures, kStagingBytes,
            particleFrame, nullptr, distortionTextures, hudMaterials, postprocessTextures)))
            return Fail(reason, "scene auxiliary texture preparation failed");
    }
    if (!postprocessTextures.empty())
    {
        std::array<gamecompose12::PostprocessTexture, 3> bindings{};
        for (size_t i = 0; i < postprocessTextures.size(); ++i)
        {
            if (postprocessTextures[i].empty())
                continue;
            const auto entry = m_textureKeys.find(postprocessTextures[i]);
            if (entry == m_textureKeys.end() || entry->second >= m_textures.size())
                continue;
            const auto& texture = m_textures[entry->second];
            if (texture.image && texture.image->GetDesc().DepthOrArraySize == 1)
                bindings[i] = {texture.image.Get(), texture.hudRawDescriptor ? texture.hudRawFormat : texture.srvFormat};
        }
        const HRESULT ppe = recording.StagePostprocess(*postprocess, bindings, gameDelta, LevelSession());
        if (FAILED(ppe))
            return Fail(reason, "camera postprocess staging failed");
    }

    const auto cullStart = Clock::now();
    SceneFrameConstants constants{};
    std::vector<LocalLightGpu> localLights;
    std::vector<LocalShadowGpuProjection> localProjections;
    if (m_localShadow && m_localShadowSlices > kLocalShadowLayers)
        return Fail(reason, "invalid legacy shadow slice count");
    if (m_localShadow)
    {
        localProjections.resize(m_localShadowSlices);
        for (uint32_t slice=0;slice<m_localShadowSlices;++slice)
            localProjections[slice].address = game_shadow12::LegacyShadowAddress(slice,kLocalShadowSize);
    }
    const auto& sunPlan = sun.plan;
    const auto& sunPlanes = sun.planes;
    const auto& solarOptions = GameDx12NativeFrame12::SolarProbeOptions();
    LocalShadowViews localShadowViews;
    game_shadow12::ShadowAddressPlan adaptiveAddresses;
    game_shadow12::ShadowDescriptors::Binding adaptiveBinding;
    std::vector<std::array<FrustumPlane, 6>> adaptiveFrusta;
    bool adaptive = false;
    stats.adaptiveRequested = game_shadow12::AdaptiveShadowRuntime::Enabled();
    stats.cacheRequested = gamewater12::Enabled("OGSR_DX12_GAME_SHADOW_CACHE");
    stats.staticCacheRequested = gamewater12::Enabled("OGSR_DX12_GAME_SHADOW_STATIC_CACHE");
    stats.batchingRequested = gamewater12::Enabled("OGSR_DX12_GAME_SHADOW_BATCHING");
    stats.casterPreparationRequested = gamewater12::Enabled("OGSR_DX12_GAME_SHADOW_CASTER_PREPARATION");
    if (stats.adaptiveRequested)
        stats.adaptive.fallback = !SceneLocalShadowsRequested() ? "local_shadows_disabled" :
            !m_shadowDescriptors ? "descriptor_heap_unavailable" : !adapter ? "dxgi_adapter_unavailable" : "lighting_inactive";
    const uint32_t viewMode = sun.viewMode;
    static const bool legacyWaterSsr = gamewater12::Enabled("OGSR_DX12_GAME_LEGACY_WATER_SSR");
    constants.legacyWaterSsr = legacyWaterSsr ? 1u : 0u;
    constants.sunFilter = sun.filter;
    constants.localFilterRadius = SceneLocalFilterRadius();
    constants.pointFaceBlendStart = game_shadow12::PointFaceBlendStart(game_shadow12::MinShadowMapResolution);
    stats.sunFilter = constants.sunFilter;
    stats.localFilterRadius = constants.localFilterRadius;
    stats.detailSunShadows = sun.detailRequested;
    constants.sunReceiverBiasMask = sun.biasMask;
    constants.sunShadowResolution = m_sunShadowResolution;
    constants.localShadowConfig[0] = m_localShadow ? m_localShadowSlices : 0;
    constants.localShadowConfig[1] = m_localShadow ? 1u : 0u;
    constants.localShadowConfig[2] = constants.localShadowConfig[0];
    constants.localShadowConfig[3] = m_localShadow ? static_cast<uint32_t>(m_localShadow->GetDesc().Width) : 0;
    constants.diagnosticLight[1] = lighting.tracedLightId != 0 ? 1u : 0u;
    constants.diagnosticLight[2] = frameSlot;
    constants.diagnosticLight[3] = static_cast<uint32_t>(lighting.frame);
    constants.diagnosticOrigin = {lighting.diagnosticOrigin.x, lighting.diagnosticOrigin.y,
        lighting.diagnosticOrigin.z, 0.0f};
    constants.viewProjection = Transpose(logicalViewProjection);
    constants.cameraPosition = {cameraPosition[0], cameraPosition[1], cameraPosition[2], 1.0f};
    if (lighting.levelSession == LevelSession() && lighting.levelEpoch == LevelEpoch())
    {
        constants.fogNear = lighting.fog.nearDistance;
        constants.fogInverseRange = lighting.fog.inverseRange;
        constants.fogColor = {lighting.fog.color.x, lighting.fog.color.y, lighting.fog.color.z, 0.0f};
    }
    if (lighting.enabled && lighting.levelSession == LevelSession() && lighting.levelEpoch == LevelEpoch())
    {
        constants.lightingFlags[0] = 1u;
        constants.lightingFlags[1] = lighting.sunEnabled ? 1u : 0u;
        constants.ambient = {lighting.ambient.x, lighting.ambient.y, lighting.ambient.z, 0.0f};
        if (lighting.hemiEnabled)
            constants.hemiColor = {lighting.hemi.x, lighting.hemi.y, lighting.hemi.z, 1.0f};
        constants.sunDirection = {sun.direction.x, sun.direction.y, sun.direction.z, 0.0f};
        constants.sunColor = {lighting.sunColor.x, lighting.sunColor.y, lighting.sunColor.z,
            sun.receiverPlane ? 1.0f : 0.0f};
        if (sunPlan.count)
        {
            const auto start = Clock::now();
            constants.lightingFlags[3] = sunPlan.count;
            constants.sunCameraForward = {sunPlan.cameraForward.x, sunPlan.cameraForward.y,
                sunPlan.cameraForward.z, sun.fitted ? 1.0f : 0.0f};
            for (uint32_t slice = 0; slice < sunPlan.count; ++slice)
            {
                const auto& cascade = sunPlan.cascades[slice];
                constants.sunShadowViewProjection[slice] = Transpose(cascade.viewProjection);
                constants.sunCascadeData[slice] = {cascade.splitNear, cascade.splitFar, cascade.blendStart, cascade.texelWorld};
                // Сохраняем смещение в метрах при изменении глубины ортообъёма.
                constants.sunDepthBias[slice] = (sun.biasMask & 2u) != 0
                    ? 0.000015f * (192.0f - 0.1f) / cascade.depthSpan : 0.0f;
            }
            stats.shadowCpuMs += Ms(start);
        }
        if (lighting.localEnabled)
        {
            if (lighting.localCount != lighting.localLights.size())
                return Fail(reason, "local light snapshot count mismatch");
            const uint32_t lightCount = lighting.localCount;
            localLights.resize(lightCount);
            localShadowViews.invalidProjection.resize(lightCount);
            localShadowViews.suppressed.resize(lightCount);
            constants.lightingFlags[2] = lightCount;
            for (uint32_t index = 0; index < lightCount; ++index)
            {
                const auto& light = lighting.localLights[index];
                const float range = light.range;
                auto& gpu = localLights[index];
                gpu.positionInverseRangeSquared = {light.position.x, light.position.y, light.position.z,
                    1.0f / (std::max)(range * range, 0.0001f)};
                gpu.directionOuterCos = {light.direction.x, light.direction.y, light.direction.z, light.outerCos};
                gpu.colorInnerCos = {light.color.x, light.color.y, light.color.z, light.innerCos};
                gpu.type[0] = static_cast<uint32_t>(light.type);
                if (light.id == lighting.tracedLightId)
                    constants.diagnosticLight[0] = index + 1;
            }
        }
        if (m_shadowDescriptors && adapter && SceneLocalShadowsRequested() && game_shadow12::AdaptiveShadowRuntime::Enabled())
        {
            const auto selectionStart = Clock::now();
            if (!m_adaptiveShadows)
                m_adaptiveShadows = std::make_unique<game_shadow12::AdaptiveShadowRuntime>();
            std::vector<game_shadow12::AdaptiveCandidate> candidates;
            std::vector<uint64_t> lightIds;
            lightIds.reserve(localLights.size());
            const bool renderLocal = lighting.shadowsEnabled && (viewMode == 0 || viewMode >= 4);
            const double pixelsPerRadian = (std::max)(
                std::hypot(double(logicalViewProjection._11), double(logicalViewProjection._21),
                    double(logicalViewProjection._31)) * recording.width,
                std::hypot(double(logicalViewProjection._12), double(logicalViewProjection._22),
                    double(logicalViewProjection._32)) * recording.height);
            for (size_t i = 0; i < localLights.size(); ++i)
            {
                const auto& light = lighting.localLights[i];
                lightIds.push_back(light.id);
                if (!renderLocal || !light.castsShadow)
                    continue;
                LocalProjection projection;
                if (!BuildLocalShadowProjection(light, projection))
                {
                    localShadowViews.invalidProjection[i] = true;
                    continue;
                }
                candidates.push_back(game_shadow12::AdaptiveShadowRuntime::Candidate(light, cameraPosition, pixelsPerRadian));
            }
            stats.adaptive.fallback = "none";
            if (lighting.localTraceCount != 0)
                stats.adaptive.tracedLight = lighting.tracedLightId;
            const auto hr = m_adaptiveShadows->Prepare(owner, *adapter, recording, *m_shadowDescriptors,
                candidates, LevelSession(), LevelEpoch(), lighting.frame, sunPlan.count, adaptiveAddresses, adaptiveBinding,
                UINT64_MAX, (stats.adaptive.tracedLight || recording.frame->Measuring() ||
                    (recording.frame->PresentCount() + 1) % 120 == 0 || recording.frame->PresentCount() == 0)
                    ? &stats.adaptive : nullptr, stats.batchingRequested ? 0u : UINT32_MAX);
            if (FAILED(hr))
                return Fail(reason, "adaptive local shadow preparation failed");
            adaptive = hr == S_OK;
            if (adaptive) stats.shadowMode = "adaptive";
            if (adaptive)
            {
                std::vector<uint32_t> mapping;
                if (!game_shadow12::ReconcileAdaptiveAddresses(lightIds, adaptiveAddresses, mapping))
                    return Fail(reason, "adaptive light and projection mapping differ");
                localProjections.assign(adaptiveAddresses.views.size(), {});
                adaptiveFrusta.resize(adaptiveAddresses.views.size());
                for (size_t i = 0; i < localLights.size(); ++i)
                {
                    const auto& light = lighting.localLights[i];
                    auto& gpu = localLights[i];
                    if (!mapping[i])
                    {
                        if (renderLocal && light.castsShadow)
                        {
                            gpu.colorInnerCos.x = gpu.colorInnerCos.y = gpu.colorInnerCos.z = 0.0f;
                            localShadowViews.suppressed[i] = true;
                        }
                        continue;
                    }
                    LocalProjection projection;
                    if (!BuildLocalShadowProjection(light, projection))
                        return Fail(reason, "published adaptive projection is invalid");
                    const auto first = mapping[i] - 1;
                    for (uint32_t face = 0; face < projection.count; ++face)
                    {
                        const auto index = first + face;
                        localProjections[index] = {projection.matrices[face], adaptiveAddresses.views[index]};
                        adaptiveFrusta[index] = projection.frusta[face];
                    }
                    gpu.type[1] = mapping[i];
                    gpu.type[2] = std::bit_cast<uint32_t>(light.shadowNear);
                    gpu.type[3] = std::bit_cast<uint32_t>(light.shadowFar);
                    ++stats.shadowedLights;
                }
                constants.localShadowConfig[0] = static_cast<uint32_t>(localProjections.size());
                constants.localShadowConfig[1] = adaptiveBinding.pageCount;
                constants.localShadowConfig[2] = constants.localShadowConfig[3] = 0;
            }
            stats.shadowCpuMs += Ms(selectionStart);
        }
        if (lighting.localEnabled)
        {
            const uint32_t lightCount = lighting.localCount;
            if (!adaptive && m_localShadow != nullptr && (viewMode == 0 || viewMode >= 4))
            {
                const auto selectionStart = Clock::now();
                stats.shadowMode = "banked";
                if (!SelectLocalShadowViews(lighting, m_localShadowSlices / game_shadow12::LayersPerBank,
                    m_localShadowAllocation, constants, localLights, localProjections, localShadowViews))
                    return Fail(reason, "invalid local shadow selection");
                for (uint32_t slot = 0; slot < lightCount; ++slot)
                {
                    const auto layerPlusOne = localLights[slot].type[1];
                    if (layerPlusOne != 0)
                    {
                        const uint32_t index = stats.shadowedLights++;
                        stats.shadowLightIds[index] = lighting.localLights[slot].id;
                        stats.shadowLightFirstSlices[index] = layerPlusOne - 1;
                    }
                }
                stats.shadowCpuMs += Ms(selectionStart);
            }
        }
    }
    if (lighting.diagnosticBurst || lighting.localTraceCount != 0)
    {
        gamelight12::Vec3 direction;
        gamelight12::NormalizeDirection(logicalViewProjection._14, logicalViewProjection._24,
            logicalViewProjection._34, direction);
        Msg("ph_dx12_f43fr2: frame=%llu slot=%u cb_offset=%llu view=%u probe_mode=%u "
            "camera=(%.4f,%.4f,%.4f) forward=(%.6f,%.6f,%.6f) light_count=%u "
            "candidate_count=%u sun=%u sun_map=%u sun_dir=(%.5f,%.5f,%.5f) sun_rgb=(%.5f,%.5f,%.5f) "
            "ambient=(%.5f,%.5f,%.5f) hemi=(%.5f,%.5f,%.5f)",
            static_cast<unsigned long long>(lighting.frame), frameSlot,
            static_cast<unsigned long long>(frameSlot * kFrameConstantsSize), viewMode,
            static_cast<unsigned>(lighting.probeMode), cameraPosition[0], cameraPosition[1], cameraPosition[2],
            direction.x, direction.y, direction.z, constants.lightingFlags[2], lighting.localCandidateCount,
            constants.lightingFlags[1], constants.lightingFlags[3],
            constants.sunDirection.x, constants.sunDirection.y, constants.sunDirection.z,
            constants.sunColor.x, constants.sunColor.y, constants.sunColor.z,
            constants.ambient.x, constants.ambient.y, constants.ambient.z,
            constants.hemiColor.x, constants.hemiColor.y, constants.hemiColor.z);
    }
    for (uint32_t index = 0; index < lighting.localTraceCount; ++index)
    {
        const auto& trace = lighting.localTrace[index];
        const bool selected = trace.gpuSlot >= 0 &&
            static_cast<uint32_t>(trace.gpuSlot) < constants.lightingFlags[2];
        const auto layer = selected ? localLights[trace.gpuSlot].type[1] : 0u;
        const bool observed = trace.inFrustumQuery || trace.inNearQuery;
        const char* shadowReason = "none";
        if (!selected)
            shadowReason = "not_selected_for_lighting";
        else if (!trace.shadowEligible)
            shadowReason = trace.sourceShadow ? "ineligible" : "source_unshadowed";
        else if (m_localShadow == nullptr)
            shadowReason = "map_unavailable_or_disabled";
        else if (viewMode > 0 && viewMode < 4)
            shadowReason = "view_disabled";
        else if (localShadowViews.invalidProjection[trace.gpuSlot])
            shadowReason = "invalid_projection";
        else if (layer == 0)
            shadowReason = localShadowViews.suppressed[trace.gpuSlot] ? "shadow_budget_suppressed" : "shadow_budget";
        const auto* gpu = selected ? &localLights[trace.gpuSlot].positionInverseRangeSquared : nullptr;
        Msg("ph_dx12_f43fr1: light_id=%llu frame=%llu distance=%.2f radius=%.2f active=%d "
            "type=%u frustum_query=%d near_query=%d near_volume=%d camera_inside=%d candidate=%d "
            "selected_for_lighting=%d source_shadow=%d shadow_eligible=%d selected_for_shadows=%d "
            "gpu_slot=%d shadow_layer=%d position=(%.3f,%.3f,%.3f) gpu_position=(%.3f,%.3f,%.3f) "
            "rejection_reason=%s shadow_rejection=%s",
            static_cast<unsigned long long>(trace.id), static_cast<unsigned long long>(lighting.frame),
            trace.distance, trace.radius, observed ? (trace.active ? 1 : 0) : -1,
            static_cast<unsigned>(trace.type), trace.inFrustumQuery ? 1 : 0, trace.inNearQuery ? 1 : 0,
            trace.nearVolume ? 1 : 0, trace.cameraInside ? 1 : 0, trace.candidate ? 1 : 0,
            selected ? 1 : 0, trace.sourceShadow ? 1 : 0, trace.shadowEligible ? 1 : 0, layer != 0 ? 1 : 0,
            trace.gpuSlot, layer != 0 ? static_cast<int>(layer - 1) : -1,
            trace.position.x, trace.position.y, trace.position.z,
            gpu ? gpu->x : 0.0f, gpu ? gpu->y : 0.0f, gpu ? gpu->z : 0.0f,
            gamelight12::LocalTraceReasonName(trace.rejection), shadowReason);
        const auto record = selected ? localLights[trace.gpuSlot] : LocalLightGpu{};
        const bool packedIdMatches = selected && lighting.localLights[trace.gpuSlot].id == trace.id;
        if (layer == 0)
            Msg("ph_dx12_shadow_assignment: frame=%llu slot=%u light=%llu admitted=0 requested_resolution=%u "
                "actual_resolution=0 reason=%s",
                static_cast<unsigned long long>(lighting.frame), frameSlot, static_cast<unsigned long long>(trace.id),
                trace.id == stats.adaptive.tracedLight ? stats.adaptive.tracedRequestedResolution : 0u, shadowReason);
        Msg("ph_dx12_f43fr2: light_record frame=%llu id=%llu production_slot=%d gpu_slot=%d packed_id_match=%d "
            "source_dir=(%.6g,%.6g,%.6g,%.6g) source_rgb=(%.6g,%.6g,%.6g,%.6g) "
            "gpu_pos_rsq=(%.6g,%.6g,%.6g,%.6g) gpu_dir=(%.6g,%.6g,%.6g,%.6g) "
            "gpu_rgb=(%.6g,%.6g,%.6g,%.6g) gpu_type=(%u,%u,%u,%u)",
            static_cast<unsigned long long>(lighting.frame), static_cast<unsigned long long>(trace.id),
            trace.productionSlot, trace.gpuSlot, packedIdMatches ? 1 : 0,
            trace.direction.x, trace.direction.y, trace.direction.z, trace.outerCos,
            trace.color.x, trace.color.y, trace.color.z, trace.innerCos,
            record.positionInverseRangeSquared.x, record.positionInverseRangeSquared.y,
            record.positionInverseRangeSquared.z, record.positionInverseRangeSquared.w,
            record.directionOuterCos.x, record.directionOuterCos.y, record.directionOuterCos.z, record.directionOuterCos.w,
            record.colorInnerCos.x, record.colorInnerCos.y, record.colorInnerCos.z, record.colorInnerCos.w,
            record.type[0], record.type[1], record.type[2], record.type[3]);
    }
    const auto normalTexture = m_textureKeys.find(gamewater12::WaterNormal);
    const bool waterView = gamewater12::IsWaterViewMode(viewMode) || viewMode == 19u;
    const bool waterReady = water.valid && (viewMode == 0 || waterView) && gameaux12::TransparencyEnabled() &&
        recording.opaqueColor != nullptr && normalTexture != m_textureKeys.end() &&
        normalTexture->second < m_textures.size() && m_textures[normalTexture->second].image != nullptr;
    if (waterReady)
    {
        using namespace DirectX;
        XMStoreFloat4x4(&constants.inverseViewProjection,
            XMMatrixTranspose(XMMatrixInverse(nullptr, XMLoadFloat4x4(&logicalViewProjection))));
        constants.waterWeather = water.weather;
        constants.waterSky = {water.sky.x, water.sky.y, water.sky.z, water.wetness};
    }
    const bool waterAvailable = waterReady && FiniteMatrix(constants.inverseViewProjection);
    // NativeFrame::Begin дождался fence перед повторным использованием слота.
    auto* frameDestination = static_cast<uint8_t*>(m_frameConstantsMapped) +
        static_cast<uint64_t>(frameSlot) * kFrameConstantsSize;
    if (!recording.device || localLights.size() != constants.lightingFlags[2] ||
        localProjections.size() != constants.localShadowConfig[0])
        return Fail(reason, "invalid structured lighting buffer counts");
    auto& lightUpload = m_localLightUploads[frameSlot];
    auto& projectionUpload = m_localProjectionUploads[frameSlot];
    const HRESULT lightHr = adaptive && localLights.empty() ? S_OK :
        lightUpload.Write(*recording.device, std::span<const LocalLightGpu>(localLights));
    if (FAILED(lightHr))
        return Fail(reason, "local light structured upload failed");
    const HRESULT projectionHr = adaptive && localProjections.empty() ? S_OK : projectionUpload.Write(*recording.device,
        std::span<const LocalShadowGpuProjection>(localProjections));
    if (FAILED(projectionHr))
        return Fail(reason, "local projection structured upload failed");
    stats.clusteredRequested = gamecluster12::Enabled();
    auto& clusterGridUpload = m_clusterGridUploads[frameSlot];
    auto& clusterIndexUpload = m_clusterIndexUploads[frameSlot];
    if (stats.clusteredRequested && !localLights.empty())
    {
        const auto clusterStart = Clock::now();
        try
        {
            float projection[16];
            std::memcpy(projection, &logicalViewProjection, sizeof(projection));
            const auto config = gamecluster12::PerspectiveConfig(recording.width, recording.height, projection);
            std::vector<gamecluster12::Light> lights;
            lights.reserve(localLights.size());
            for (const auto& light : localLights)
            {
                const auto& p = light.positionInverseRangeSquared;
                // Расширяем сферу относительно округления LocalFalloff в float.
                const auto radius = static_cast<float>(std::sqrt(1.0 / p.w) *
                    (1.0 + 32.0 * std::numeric_limits<float>::epsilon()));
                lights.push_back({p.x, p.y, p.z, radius});
            }
            gamecluster12::Result clusters;
            if (gamecluster12::Build(config, lights, clusters) &&
                SUCCEEDED(clusterGridUpload.Write(*recording.device, std::span<const gamecluster12::Entry>(clusters.grid))) &&
                SUCCEEDED(clusterIndexUpload.Write(*recording.device, std::span<const uint32_t>(clusters.indices))))
            {
                constants.clusterTiles[0] = config.width;
                constants.clusterTiles[1] = config.height;
                constants.clusterTiles[2] = config.tileWidth;
                constants.clusterTiles[3] = config.tileHeight;
                constants.clusterGrid[0] = clusters.tilesX;
                constants.clusterGrid[1] = clusters.tilesY;
                constants.clusterGrid[2] = config.slices;
                constants.clusterGrid[3] = static_cast<uint32_t>(clusters.indices.size());
                constants.clusterDepth[0] = config.nearDepth;
                constants.clusterDepth[1] = config.farDepth;
                constants.clusterDepth[2] = config.slices / std::log2(config.farDepth / config.nearDepth);
                stats.clusteredActive = true;
                stats.clusterCount = static_cast<uint32_t>(clusters.grid.size());
                stats.clusterIndices = static_cast<uint32_t>(clusters.indices.size());
            }
        }
        catch (const std::bad_alloc&)
        {
            // Нулевой ClusterGrid.z оставляет полный цикл без частичных списков.
        }
        stats.clusterBuildMs = Ms(clusterStart);
    }
    stats.clusterBufferBytes = clusterGridUpload.Capacity() + clusterIndexUpload.Capacity();
    std::memcpy(frameDestination, &constants, sizeof(constants));

    struct ShadowPass
    {
        D3D12_CPU_DESCRIPTOR_HANDLE dsv;
        uint32_t size;
        game_shadow12::View view;
        const FrustumPlane* planes;
        bool dynamic;
        bool spot;
        ID3D12Resource* resource;
        uint32_t slice;
        uint64_t page = 0, light = 0;
        uint32_t face = 0;
    };
    std::vector<ShadowPass> passes;
    passes.reserve(sunPlan.count + (adaptive ? adaptiveAddresses.views.size() : localShadowViews.count));
    const bool dynamicSun = SceneDynamicSunShadowsRequested();
    if (sunPlan.count != 0)
    {
        auto dsv = m_sunShadowDsv->GetCPUDescriptorHandleForHeapStart();
        for (uint32_t slice = 0; slice < sunPlan.count; ++slice, dsv.ptr += m_sunShadowDsvStride)
            passes.push_back({dsv, m_sunShadowResolution, {slice}, sunPlanes[slice].data(), dynamicSun, false, m_sunShadow.Get(), slice});
    }
    if (localShadowViews.count != 0)
    {
        auto dsv = m_localShadowDsv->GetCPUDescriptorHandleForHeapStart();
        for (uint32_t layer = 0; layer < m_localShadowSlices; ++layer, dsv.ptr += m_localShadowDsvStride)
            if (localShadowViews.active[layer])
                passes.push_back({dsv, kLocalShadowSize, {layer + game_shadow12::MaxSunCascades},
                    localShadowViews.frusta[layer].data(), true, layer % game_shadow12::LayersPerBank < 2,
                    m_localShadow.Get(), layer});
    }

    std::vector<game_shadow12::ScheduledShadowView> adaptiveSchedule;
    if (adaptive)
    {
        std::vector<game_shadow12::ShadowPacketRange> packets(adaptiveAddresses.views.size());
        for (uint32_t i = 0; i < packets.size(); ++i)
            packets[i] = {game_shadow12::ReservedCsmProjections + i, 1};
        if (!game_shadow12::PlanShadowViews(adaptiveAddresses, packets,
                game_shadow12::ReservedCsmProjections + packets.size(), adaptiveSchedule))
            return Fail(reason, "invalid adaptive shadow schedule");
        for (const auto& view : adaptiveSchedule)
        {
            game_shadow12::ShadowPageResources::View target;
            if (!m_adaptiveShadows->Pages(frameSlot).GetView(view.page, view.slice, target) ||
                target.resolution != view.resolution)
                return Fail(reason, "adaptive shadow view unavailable");
            const auto local = view.packets.first - game_shadow12::ReservedCsmProjections;
            passes.push_back({target.dsv, target.resolution, {view.projection}, adaptiveFrusta[local].data(),
                true, (adaptiveAddresses.views[local].group & 255) == 1, target.resource, target.slice,
                view.page, view.light, view.face});
        }
    }
    const uint32_t passCount = static_cast<uint32_t>(passes.size());
    stats.sunShadowViews = sunPlan.count;
    FrustumPlane planes[6] = {};
    const bool cull = !SceneCullDisabled() && BuildFrustum(logicalViewProjection, planes);
    stats.total = static_cast<uint32_t>(m_draws.size());
    const auto sceneGeometry = gameaux12::BorrowSceneGeometry(extras,
        {LevelSession(), LevelEpoch(), Generation(), lighting.frame});
    static const bool inspectRendering = gamewater12::Enabled("OGSR_DX12_GAME_RENDER_INSPECTOR");
    const bool inspectFrame = inspectRendering && sceneGeometry.identity.frame % 120 == 0;
    const bool validExtras = sceneGeometry.valid;
    if (sceneGeometry.poses.size() > gameaux12::kMaxFrameTransforms)
        return Fail(reason, "skeletal poses exceed frame transform capacity");
    const gameaux12::CameraVisibility cameraVisibility{planes, cull};

    // Общий снимок держит только неизменяемые представления опубликованных
    // данных. Регистрация ресурсов и захват объектов закончены до его создания.
    // Владелец не меняет регистр и снимок до выхода из всех GR-задач.
    const struct PreparationSnapshot
    {
        std::span<const DrawSource12> draws;
        std::span<const ShadowCasterTree, 2> casters;
        std::span<const AuxMesh> meshes;
    } snapshot{m_draws, m_shadowCasters, m_auxMeshes};
    const auto poseCount = static_cast<uint32_t>(sceneGeometry.poses.size());
    const gameaux12::ObjectGeometryView<AuxMesh> objectGeometry(sceneGeometry.parts, snapshot.meshes, poseCount);
    const size_t projectionCount = passes.empty() ? 0 : size_t(passes.back().view.projection) + 1;
    static_assert(std::tuple_size_v<decltype(ShadowPreparation::statics)> == std::tuple_size_v<decltype(ShadowPipelines::statics)>);
    // Эталон Verify использует тот же обход, что и исходная serial запись.
    const auto visitLegacyCasters = [&](const ShadowCasterTree& tree, const FrustumPlane* frustum, const auto& emit)
    {
        const auto visit = [&](const auto& self, uint32_t index) -> void
        {
            const auto& node = tree.nodes[index];
            if (!BoxInside(frustum, node.minimum, node.maximum))
                return;
            if (node.count == 0)
            {
                self(self, node.left);
                self(self, node.right);
                return;
            }
            for (uint32_t offset = 0; offset < node.count; ++offset)
            {
                const uint32_t drawIndex = tree.draws[node.first + offset];
                const auto& draw = m_draws[drawIndex];
                if (SphereInside(frustum, draw.center, draw.radius))
                    emit(drawIndex);
            }
        };
        visit(visit, 0);
    };
    const auto staticColorPacket = [](const DrawSource12& draw)
    {
        StaticColorPacket packet;
        packet.geometry = {draw.layout == 3 ? 1u : 0u, 0u,
            draw.layout == 3 ? std::bit_cast<uint32_t>(draw.treeHemiScale) : 0u,
            std::bit_cast<uint32_t>(draw.treeHemiBias)};
        packet.materialFlags = (draw.hemiDescriptor == kNullDescriptor ? 0u : kLightmapHemi) |
            (draw.terrainSet == 0 ? 0u : kTerrainDetail) |
            (draw.terrainBaseHemi ? kTerrainBaseHemi : 0u) |
            (draw.layout == 3 ? kTreeMaterial : 0u);
        return packet;
    };
    auto& prepared = m_preparedFrame;
    bool usePrepared = false;
    static const renderprep12::Mode grMode = []
    {
        const char* value = std::getenv("OGSR_DX12_GAME_GR");
        if (value && std::strcmp(value, "parallel") == 0)
            return renderprep12::Mode::Parallel;
        if (value && std::strcmp(value, "verify") == 0)
            return renderprep12::Mode::Verify;
        return renderprep12::Mode::Serial;
    }();
    const bool packForRecording = recording.UsesParallelShadowLists() && passCount > 1;
    uint32_t backgroundWorkers = 0;
    if (grMode != renderprep12::Mode::Serial || packForRecording || stats.casterPreparationRequested)
    {
        static const uint32_t grain = []
        {
            const char* value = std::getenv("OGSR_DX12_GAME_GR_GRAIN");
            if (!value || !*value)
                return 256u;
            char* end = nullptr;
            const auto parsed = std::strtoul(value, &end, 10);
            return *end == '\0' && parsed >= 32 && parsed <= 8192 ? static_cast<uint32_t>(parsed) : 256u;
        }();
        // Explicit cap on temporary masks and ordered caster indices.
        constexpr size_t maxSources = 1u << 20;
        const size_t objectCount = sceneGeometry.objects.size();
        const bool logPreparationStats = sceneGeometry.identity.frame % 120 == 0;
        std::string prepReason;
        GameDx12GRRangeStats12 grStats;
        uint32_t workCount = 0;
        uint32_t participantsUsed = 0;
        try
        {
            if (snapshot.draws.size() > maxSources || objectCount > maxSources || sceneGeometry.parts.size() > maxSources)
                throw std::runtime_error("GR native preparation exceeds source cap");
            const uint32_t staticBlocks = (static_cast<uint32_t>(snapshot.draws.size()) + grain - 1) / grain;
            const uint32_t objectBlocks = (static_cast<uint32_t>(objectCount) + grain - 1) / grain;
            if (passCount > UINT32_MAX - staticBlocks - objectBlocks)
                throw std::runtime_error("shadow preparation work count overflow");
            workCount = staticBlocks + objectBlocks + passCount;

            const auto prepStart = Clock::now();
            std::optional<game_shadow12::ShadowObjectSeeds> shadowObjectSeeds;
            if (stats.casterPreparationRequested)
            {
                ZoneScopedN("DX12 shadow object packet seed");
                ZoneValue(objectCount);
                // Список пригодных mesh-частей зависит от снимка объекта, но не от света.
                // Проверки bounds остаются в каждом проходе и используют frustum света.
                gameaux12::PrepareShadowObjectPackets(sceneGeometry.objects, objectGeometry, m_shadowObjectRanges, m_shadowObjectPackets);
                shadowObjectSeeds = game_shadow12::ShadowObjectSeeds{m_shadowObjectRanges, m_shadowObjectPackets};
            }
            prepared.Clear();
            prepared.shadows.resize(projectionCount);
            prepared.statics.resize(snapshot.draws.size());
            prepared.staticColor.resize(snapshot.draws.size());
            prepared.objects.resize(objectCount);
            auto& workers = m_preparationParticipants;
            workers.assign(workCount, UINT32_MAX);
            const auto process = [&](uint32_t begin, uint32_t end, uint32_t threadIndex)
            {
                // Маска допустима при round-to-nearest и постепенном underflow.
                const bool maskAllowed = stats.casterPreparationRequested && (_mm_getcsr() & 0xe040u) == 0;
                for (uint32_t task = begin; task < end; ++task)
                {
                    if (task < staticBlocks)
                    {
                        ZoneScopedN("DX12 static cull block");
                        const uint32_t first = task * grain;
                        const uint32_t last = (std::min)(first + grain, static_cast<uint32_t>(snapshot.draws.size()));
                        for (uint32_t i = first; i < last; ++i)
                        {
                            const auto& draw = snapshot.draws[i];
                            prepared.statics[i] = cameraVisibility.Includes(draw.center, draw.radius);
                            if (prepared.statics[i])
                                prepared.staticColor[i] = staticColorPacket(draw);
                        }
                    }
                    else if (task < staticBlocks + objectBlocks)
                    {
                        ZoneScopedN("DX12 dynamic cull block");
                        const uint32_t first = (task - staticBlocks) * grain;
                        const uint32_t last = (std::min)(first + grain, static_cast<uint32_t>(objectCount));
                        for (uint32_t i = first; i < last; ++i)
                        {
                            const auto& object = sceneGeometry.objects[i];
                            prepared.objects[i] = cameraVisibility.Includes(object.center, object.radius);
                        }
                    }
                    else
                    {
                        const auto& pass = passes[task - staticBlocks - objectBlocks];
                        const uint32_t projection = pass.view.projection;
                        ZoneScopedN("DX12 shadow view preparation");
                        ZoneValue(projection);
                        const auto* frustum = pass.planes;
                        auto& view = prepared.shadows[projection];
                        game_shadow12::PrepareStaticShadowView(frustum, snapshot.casters, snapshot.draws,
                            maskAllowed, BoxInside, view.statics);
                        game_shadow12::PrepareDynamicShadowView(pass.dynamic, frustum, sceneGeometry.objects, objectGeometry,
                            shadowObjectSeeds, maxSources, view.objects);
                    }
                    workers[task] = threadIndex;
                }
            };
            bool complete = true;
            if (grMode == renderprep12::Mode::Serial)
            {
                process(0, workCount, 0);
                stats.grSerialMs = Ms(prepStart);
            }
            else
            {
                complete = GameDx12GR_RunRanges(workCount, 1, process, grStats, prepReason);
                stats.grParallelMs = Ms(prepStart);
            }
            usePrepared = complete && std::find(workers.begin(), workers.end(), UINT32_MAX) == workers.end() &&
                sceneGeometry.identity.MatchesLevel(LevelSession(), LevelEpoch(), Generation());
            if (!usePrepared)
                throw std::runtime_error(prepReason.empty() ? "incomplete GR frame preparation" : prepReason);
            backgroundWorkers = grStats.backgroundWorkers;
            stats.grPrepJobs = grStats.submitted;
            stats.grPrepCompleted = grStats.completed;
            if (logPreparationStats)
            {
                std::sort(workers.begin(), workers.end());
                participantsUsed = static_cast<uint32_t>(std::unique(workers.begin(), workers.end()) - workers.begin());
            }
            if (grMode == renderprep12::Mode::Verify)
            {
                const auto serialStart = Clock::now();
                auto& reference = m_referenceFrame;
                reference.Clear();
                reference.shadows.resize(projectionCount);
                for (const auto& draw : m_draws)
                {
                    const bool visible = !cull || SphereInside(planes, draw.center, draw.radius);
                    reference.statics.push_back(visible);
                    reference.staticColor.push_back(visible ? staticColorPacket(draw) : StaticColorPacket{});
                }
                if (validExtras)
                    for (const auto& object : extras.objects)
                        reference.objects.push_back(!cull || SphereInside(planes, object.center, object.radius));
                for (uint32_t i = 0; i < passCount; ++i)
                {
                    const auto& pass = passes[i];
                    const uint32_t projection = pass.view.projection;
                    const auto* frustum = pass.planes;
                    auto& view = reference.shadows[projection];
                    for (uint32_t layout = 0; layout < m_shadowCasters.size(); ++layout)
                    {
                        const auto& tree = m_shadowCasters[layout];
                        if (!tree.nodes.empty())
                            visitLegacyCasters(tree, frustum, [&](uint32_t index) { view.statics[layout].push_back(index); });
                    }
                    if (pass.dynamic && validExtras)
                    {
                        for (const auto& object : extras.objects)
                        {
                            if (!SphereInside(frustum, object.center, object.radius))
                                continue;
                            for (const uint32_t handle : objectGeometry.Parts(object).value_or(std::span<const uint32_t>{}))
                            {
                                const auto* mesh = objectGeometry.Resolve(handle, object);
                                if (mesh && CastsSunShadow(mesh->surface))
                                    view.objects.push_back({static_cast<uint32_t>(&object - extras.objects.data()), handle});
                            }
                        }
                    }
                }
                if (!(reference == prepared))
                    return Fail(reason, "GR native preparation differs from legacy traversal");
                stats.grSerialMs = Ms(serialStart);
            }
            if (grMode == renderprep12::Mode::Verify)
                stats.grMode = "static-verify";
            else if (grMode == renderprep12::Mode::Parallel)
                stats.grMode = "static-parallel";
            else
                stats.grMode = "static-serial-packets";
        }
        catch (...)
        {
            if (grMode == renderprep12::Mode::Verify)
                return Fail(reason, "GR native verify failed; no partial frame submitted");
            // RunRanges drains before return; discard all temporary outputs.
            usePrepared = false;
            stats.grMode = "static-serial-fallback";
            static bool reported = false;
            if (!reported)
            {
                Msg("ph_dx12_mt: GR preparation failed; using legacy serial traversal reason=%s",
                    prepReason.empty() ? "exception_or_incomplete_plan" : prepReason.c_str());
                reported = true;
            }
        }
        if (logPreparationStats)
            Msg("ph_dx12_mt: frame=%llu mode=%s work_items=%u workers=%u participants_used=%u submitted=%llu completed=%llu "
                "failures=%llu unobserved=%llu grain=%u submit_ms=%.6f wait_ms=%.6f parallel_ms=%.6f serial_ms=%.6f",
                static_cast<unsigned long long>(sceneGeometry.identity.frame), stats.grMode, workCount, grStats.backgroundWorkers, participantsUsed,
                static_cast<unsigned long long>(grStats.submitted), static_cast<unsigned long long>(grStats.completed),
                static_cast<unsigned long long>(grStats.failures), static_cast<unsigned long long>(grStats.unobservedFailures),
                grain, grStats.submitMs, grStats.waitMs, stats.grParallelMs, stats.grSerialMs);
    }
    stats.casterPreparationActive = stats.casterPreparationRequested && usePrepared;
    stats.cull_ms = Ms(cullStart);

    const auto textureHeap = m_textureHeap.Get();
    const auto heapGpu = textureHeap->GetGPUDescriptorHandleForHeapStart();
    const auto frameCb = m_frameConstants->GetGPUVirtualAddress() +
        static_cast<uint64_t>(frameSlot) * kFrameConstantsSize;
    const auto transformOffset = frameSlot * kTransformSlotBytes;
    const auto transformSrv = validExtras ? m_frameTransforms->GetGPUVirtualAddress() + transformOffset : 0;
    const SceneFrameRootBindings frameBindings{frameCb, transformSrv,
        localLights.empty() ? frameCb : lightUpload.Address(),
        localProjections.empty() ? frameCb : projectionUpload.Address(),
        adaptiveBinding.shapes ? adaptiveBinding.shapes : frameCb,
        stats.clusteredActive ? clusterGridUpload.Address() : frameCb,
        stats.clusteredActive ? clusterIndexUpload.Address() : frameCb};
    const auto bindFrame = [&](ID3D12GraphicsCommandList* target, ID3D12RootSignature* root = nullptr)
    {
        BindSceneFrameRoot(*target, *(root ? root : m_rootSignature.Get()), frameBindings);
    };
    uint8_t* transformDestination = nullptr;
    if (validExtras)
    {
        transformDestination = static_cast<uint8_t*>(m_frameTransformsMapped) + transformOffset;
        if (poseCount != 0)
            std::memcpy(transformDestination, sceneGeometry.poses.data(), poseCount * sizeof(DirectX::XMFLOAT4X4));
    }

    const float threshold = ps_r_alphatest_threshold;
    const float modelShadowMipBias = std::isfinite(ps_r__tf_Mipbias_SMAP) ?
        std::clamp(ps_r__tf_Mipbias_SMAP, -3.0f, 3.0f) : 0.0f;
    const uint32_t modelShadowMipBiasBits = std::bit_cast<uint32_t>(modelShadowMipBias);
    const bool alphaTestDisabled = SceneAlphaTestDisabled();
    // Дамп ограничен тремя кадрами, как и на стороне R4.
    static uint32_t compareDumpFrames = 0;
    const bool dumpDraws = SceneCompareEnabled() && compareDumpFrames < 3;
    const auto recordStart = Clock::now();
    static const bool traceAuxEnabled = []
    {
        const char* value = std::getenv("OGSR_DX12_GAME_R1_OBJECT_ID");
        return value != nullptr && *value != '\0';
    }();
    const bool traceAux = traceAuxEnabled && sceneGeometry.traceId != UINT32_MAX;
    if (R1VisualSelection()[0] != UINT32_MAX || traceAux)
        ++m_visualTraceFrame;
    const auto traceStaticDraw = [&](const DrawSource12& draw, VisualTraceState state)
    {
        if (draw.traceSlot == UINT8_MAX)
            return;
        auto& trace = m_visualTrace[draw.traceSlot];
        if (trace.state == state || trace.messages >= kMaxVisualTraceMessages)
            return;
        trace.state = state;
        const bool submitted = state == VisualTraceState::Submitted;
        const bool overlay = IsOverlay(draw.surface);
        const bool deferredDepth = overlay || draw.surface == SurfaceMode::Translucent;
        Msg("ph_dx12_f43_r1: static visual_id=%u frame=%llu state=%s reason='%s' "
            "pso='%s' srv=%u alpha_clip=%d alpha_threshold=%.4f "
            "raster_cull=%s frustum=%d depth_func=%s depth_write=%d depth_bias=%d capped=%d",
            draw.visualId, static_cast<unsigned long long>(m_visualTraceFrame),
            submitted ? "submitted" : "culled", submitted ? "none" : "frustum",
            gameaux12::SurfaceModeName(draw.surface), draw.descriptor,
            IsCutout(draw.surface) && !alphaTestDisabled ? 1 : 0, threshold,
            m_cullEnabled ? "back" : "none", cull ? 1 : 0,
            deferredDepth ? "less_equal" : "less", deferredDepth ? 0 : 1, overlay ? 1 : 0,
            ++trace.messages == kMaxVisualTraceMessages ? 1 : 0);
    };

    struct DeferredDraw
    {
        const DrawSource12* draw;
        const AuxMesh* mesh;
        const gameaux12::ObjectDraw* object;
        SurfaceMode surface;
        gameaux12::TransparentMaterial transparency;
        float depth;
    };
    std::vector<DeferredDraw> deferred;
    const auto viewDepth = [&](const float center[3])
    {
        // При перспективной проекции clip.w пропорционален глубине камеры.
        const float depth = center[0] * logicalViewProjection._14 +
            center[1] * logicalViewProjection._24 + center[2] * logicalViewProjection._34 +
            logicalViewProjection._44;
        return std::isfinite(depth) ? depth : 0.0f;
    };

    ID3D12PipelineState* boundPipeline = nullptr;
    bool waterPass = false;
    const auto bindPipeline = [&](SurfaceMode surface, uint32_t layout, ID3D12PipelineState* regular,
                                  gameaux12::TransparentMaterial transparency = gameaux12::TransparentMaterial::None)
    {
        ID3D12PipelineState* pipeline = regular;
        if (IsOverlay(surface) || surface == SurfaceMode::Translucent)
        {
            if (waterPass && gamewater12::WaterEnabled() && surface == SurfaceMode::Translucent &&
                transparency == gameaux12::TransparentMaterial::Water && m_waterPipelines[layout])
            {
                pipeline = m_waterPipelines[layout].Get();
            }
            else
            {
                auto slot = DeferredPipelines::Solid;
                if (surface == SurfaceMode::OverlayBlend)
                    slot = DeferredPipelines::Blend;
                else if (surface == SurfaceMode::OverlayMultiply)
                    slot = DeferredPipelines::Multiply;
                else if (surface == SurfaceMode::Translucent)
                    slot = DeferredPipelines::Translucent;
                pipeline = m_deferredPipelines[layout].states[slot].Get();
            }
        }
        if (boundPipeline != pipeline)
        {
            list->SetPipelineState(pipeline);
            boundPipeline = pipeline;
        }
    };
    auto nullTerrainSrv = heapGpu;
    nullTerrainSrv.ptr += static_cast<UINT64>(kTerrainDescriptor) * m_textureDescriptorSize;
    auto nullWaterSrv = heapGpu;
    nullWaterSrv.ptr += static_cast<UINT64>(kNullWaterDescriptor) * m_textureDescriptorSize;
    gamescene12::DetailBindings detailBindings(heapGpu, nullTerrainSrv, m_textureDescriptorSize);
    const auto bindColorFrame = [&](ID3D12GraphicsCommandList* target, ID3D12RootSignature* root = nullptr)
    {
        bindFrame(target, root);
        target->SetGraphicsRootDescriptorTable(7, nullWaterSrv);
        detailBindings.Reset(*target);
    };
    const bool limitMaterialView = (viewMode == 1 || (viewMode >= 7 && viewMode <= 10) || viewMode >= 13) &&
        R1VisualSelection()[0] != UINT32_MAX;
    const auto bindMaterial = [&](uint32_t descriptor, uint32_t id, SurfaceMode surface,
                                  bool wallmarkClamp, gameaux12::TransparentMaterial transparency,
                                  bool twoSided = false, bool vertexHemi = false,
                                  uint32_t materialFlags = 0, bool selectedVisual = false)
    {
        auto gpu = m_textureHeap->GetGPUDescriptorHandleForHeapStart();
        gpu.ptr += static_cast<UINT64>(descriptor) * m_textureDescriptorSize;
        list->SetGraphicsRootDescriptorTable(1, gpu);
        uint32_t mode = materialFlags | (descriptor == kNullDescriptor ? 0u : kSampleBase);
        if (descriptor != kNullDescriptor && IsCutout(surface) && !alphaTestDisabled)
            mode |= kClipAlpha;
        // DEST_COLOR/SRC_COLOR модифицирует уже освещённый цвет стены.
        if (surface == SurfaceMode::OverlayMultiply || (IsOverlay(surface) && !SceneLitDecalsEnabled()))
            mode |= kUnlit;
        if (IsBlended(surface))
            mode |= kOutputAlpha;
        if (wallmarkClamp)
            mode |= kWallmarkClamp;
        if (twoSided)
            mode |= kTwoSidedNormal;
        if (transparency == gameaux12::TransparentMaterial::Water)
            mode |= waterPass && gamewater12::WaterEnabled() ? kAdvancedWater : kWaterAlpha;
        if (vertexHemi)
            mode |= kVertexHemi;
        const uint32_t materialView = limitMaterialView && !selectedVisual ? 0u : viewMode;
        const uint32_t material[] = {mode, id, materialView, std::bit_cast<uint32_t>(threshold)};
        list->SetGraphicsRoot32BitConstants(2, 4, material, 0);
    };

    const float identity[16] = {1.0f, 0.0f, 0.0f, 0.0f,
                                0.0f, 1.0f, 0.0f, 0.0f,
                                0.0f, 0.0f, 1.0f, 0.0f,
                                0.0f, 0.0f, 0.0f, 1.0f};
    bool worldIdentity = false;
    const auto submitStaticGeometry = [&](const DrawSource12& draw, float clipShift)
    {
        if (draw.layout == 3 || !worldIdentity)
        {
            worldIdentity = draw.layout != 3;
            list->SetGraphicsRoot32BitConstants(3, 16, worldIdentity ? identity : draw.world, 0);
        }
        const bool waves = waterPass && gamewater12::WaterEnabled() &&
            draw.surface == SurfaceMode::Translucent && draw.transparency == gameaux12::TransparentMaterial::Water;
        const auto index = static_cast<size_t>(&draw - m_draws.data());
        auto packet = usePrepared && prepared.statics[index] ?
            prepared.staticColor[index] : staticColorPacket(draw);
        packet.geometry[1] = std::bit_cast<uint32_t>(clipShift);
        if (waves && draw.layout != 3)
            packet.geometry[2] = 1u;
        list->SetGraphicsRoot32BitConstants(5, 4, packet.geometry.data(), 0);
        detailBindings.Apply(*list, draw.hemiDescriptor, draw.terrainSet, draw.terrainScale);
        bindMaterial(draw.descriptor, draw.visualId, draw.surface, draw.wallmarkClamp, draw.transparency,
            IsCutout(draw.surface), draw.vertexHemi, packet.materialFlags, draw.traceSlot != UINT8_MAX);
        list->IASetVertexBuffers(0, 1, &draw.vertexView);
        list->IASetIndexBuffer(&draw.indexView);
        list->DrawIndexedInstanced(draw.icount, 1, 0, 0, 0);
    };

    const auto submitAuxGeometry = [&](const AuxMesh& mesh, uint32_t id, SurfaceMode surface,
                                       uint32_t offset, uint32_t count, bool twoSided,
                                       float skyHemi = 0.0f, const float* hemiCube = nullptr,
                                       uint32_t hemiValidity = 0, bool skinned = false,
                                       const gameaux12::IndexWindow* selected = nullptr)
    {
        const auto objectLighting = gamelight12::PackObjectLighting(offset, twoSided, skyHemi, hemiCube, hemiValidity);
        list->SetGraphicsRoot32BitConstants(3, static_cast<UINT>(objectLighting.drawConstants.size()), objectLighting.drawConstants.data(), 0);
        const uint32_t hemiMode = (twoSided
            ? (kVertexHemi | kDetailMaterial)
            : (objectLighting.usesObjectHemi ? kObjectSkyHemi : 0u)) |
            (skinned ? kSkinnedMaterial : 0u) | (m_solarProbePipeline && !twoSided ? kSolarProbeObjectMaterial : 0u);
        bindMaterial(mesh.descriptor, id, surface, mesh.wallmarkClamp, mesh.transparency, false,
            twoSided, hemiMode);
        const bool waves = waterPass && gamewater12::WaterEnabled() &&
            surface == SurfaceMode::Translucent && mesh.transparency == gameaux12::TransparentMaterial::Water;
        const uint32_t geometry[] = {twoSided ? 1u : 0u,
            std::bit_cast<uint32_t>(IsOverlay(surface) ? kWallmarkClipShift : 0.0f),
            waves ? 1u : 0u, objectLighting.scalarBits};
        list->SetGraphicsRoot32BitConstants(5, static_cast<UINT>(std::size(geometry)), geometry, 0);
        worldIdentity = false;
        list->IASetVertexBuffers(0, 1, &mesh.vb);
        list->IASetIndexBuffer(&mesh.ib);
        list->DrawIndexedInstanced(selected ? selected->indexCount : mesh.indices, count,
            selected ? selected->firstIndex : mesh.DefaultStartIndex(), 0, 0);
    };

    // Слоты декодируются на потоке владельца. Работники записи получают
    // неизменяемые пакеты и адрес загрузки уже защищённого fence слота.
    std::array<std::vector<gameaux12::DetailShadowDraw>, game_shadow12::MaxSunCascades> sunDetails;
    std::array<uint32_t, game_shadow12::MaxSunCascades> preparedDetailCounts{};
    uint32_t preparedDetailCoverage = 0;
    D3D12_GPU_VIRTUAL_ADDRESS detailShadowSrv = 0;
    const bool logDetails = lighting.diagnosticBurst || lighting.frame == 1 || lighting.frame % 120 == 0;
    if (stats.detailSunShadows && logDetails &&
        (!validExtras || !sun.details))
        Msg("ph_dx12_shadow_details: frame=%llu slot=%u requested=1 actual=off complete=0 retained=0 placements=0 instances=0 pending_slots=0 reason=%s",
            static_cast<unsigned long long>(lighting.frame), frameSlot,
            !validExtras ? "invalid_snapshot" : sun.detailReason);
    if (!stats.detailSunShadows && logDetails)
        Msg("ph_dx12_shadow_details: frame=%llu slot=%u requested=0 actual=off complete=0 retained=0 placements=0 instances=0 pending_slots=0 reason=disabled",
            static_cast<unsigned long long>(lighting.frame), frameSlot);
    if (validExtras && sun.details)
    {
        ZoneScopedN("DX12 detail shadow prepare and upload");
        const char* detailStatus = "invalid_region";
        const gameaux12::DetailShadowSnapshot& candidate = *sun.details;
        std::vector<DirectX::XMFLOAT4X4> transforms;
        auto& upload = m_detailShadowUploads[frameSlot];
        try
        {
            detailStatus = candidate.complete ? "complete" : candidate.deniedSlots ? "budget_denied" :
                candidate.pendingSlots ? "pending" : "incomplete_source";

                std::vector<uint32_t> meshes;
                meshes.reserve(sceneGeometry.details.size());
                for (const auto& group : sceneGeometry.details)
                {
                    const auto* mesh = group.mesh < snapshot.meshes.size() ? &snapshot.meshes[group.mesh] : nullptr;
                    if (!mesh || !mesh->indices || !mesh->vb.BufferLocation || !mesh->vb.SizeInBytes ||
                        !mesh->ib.BufferLocation || !mesh->ib.SizeInBytes || mesh->descriptor == kNullDescriptor)
                        meshes.push_back(gameaux12::kInvalidMesh);
                    else if (mesh->skinned || mesh->requiredBones != 1 ||
                        (mesh->surface != SurfaceMode::Cutout && mesh->surface != SurfaceMode::Opaque))
                        meshes.push_back(gameaux12::kUnsupportedDetailShadowMesh);
                    else
                        meshes.push_back(group.mesh);
                }
                const auto placements = std::span<const gameaux12::DetailShadowPlacement>(candidate.placements);
                const auto bounds = gameaux12::DetailShadowBounds(placements);
                for (uint32_t i = 0; i < sunPlan.count; ++i)
                {
                    const auto bit = 1u << i;
                    const auto& spatial = candidate.cascadeEvidence[i];
                    gameaux12::DetailShadowDrawReport packets;
                    const char* cascadeReason = "spatial_incomplete";
                    if ((candidate.cascadeCompleteMask & bit) != 0)
                    {
                        std::array<gameaux12::DetailShadowPlane, 6> frustum;
                        for (uint32_t plane = 0; plane < frustum.size(); ++plane)
                        {
                            const auto& p = sunPlanes[i][plane];
                            frustum[plane] = {{p.nx, p.ny, p.nz}, p.d};
                        }
                        if (gameaux12::AppendDetailShadowDraws(placements, bounds, frustum, meshes,
                            kDetailShadowUploadBytes, transforms, sunDetails[i], &packets))
                        {
                            preparedDetailCoverage |= bit;
                            preparedDetailCounts[i] = static_cast<uint32_t>(packets.prepared);
                            cascadeReason = packets.prepared ? "packets_ready" : "no_casters";
                        }
                        else
                            cascadeReason = packets.missingMesh || packets.unsupportedMaterial ? "gpu_resources" :
                                packets.status == gameaux12::DetailShadowDrawStatus::UploadBudget ? "upload_budget" :
                                "invalid_packets";
                    }
                    if (logDetails)
                        Msg("ph_dx12_shadow_detail_cascade: frame=%llu slot=%u cascade=%u spatial_complete=%d "
                            "requested_slots=%zu pending_slots=%zu denied_slots=%zu spatial_reason=%s "
                            "selected=%zu prepared=%zu skipped_casters=%zu missing_mesh=%zu unsupported_material=%zu reason=%s",
                            static_cast<unsigned long long>(lighting.frame), frameSlot, i,
                            (candidate.cascadeCompleteMask & bit) != 0, spatial.requestedSlots, spatial.pendingSlots,
                            spatial.deniedSlots, gameaux12::DetailShadowCoverageLabel(spatial.reason), packets.selected, packets.prepared,
                            packets.selected - packets.prepared, packets.missingMesh, packets.unsupportedMaterial, cascadeReason);
                }
                if (!transforms.empty())
                {
                    ZoneScopedN("DX12 detail shadow transform upload");
                    ZoneValue(static_cast<uint64_t>(transforms.size() * sizeof(transforms.front())));
                    if (SUCCEEDED(upload.Write(*recording.device,
                        std::span<const DirectX::XMFLOAT4X4>(transforms), kDetailShadowUploadBytes)))
                        detailShadowSrv = upload.Address();
                    else
                    {
                        detailStatus = "upload_failed";
                        for (uint32_t i = 0; i < sunPlan.count; ++i)
                            if (preparedDetailCounts[i] != 0)
                                preparedDetailCoverage &= ~(1u << i);
                    }
                }
        }
        catch (const std::bad_alloc&)
        {
            detailStatus = "host_memory";
            preparedDetailCoverage = 0;
        }
        if (!detailShadowSrv)
            sunDetails = {};
        if (logDetails)
            Msg("ph_dx12_shadow_details: frame=%llu slot=%u requested=1 actual=%s complete=%d retained=%zu reason=%s "
                "placements=%zu instances=%zu pending_slots=%zu denied_slots=%zu spatial_mask=0x%x ready_mask=0x%x "
                "snapshot_generation=%llu resident_bytes=%zu upload_capacity_bytes=%llu",
                static_cast<unsigned long long>(lighting.frame), frameSlot,
                detailShadowSrv ? "uploaded" : preparedDetailCoverage ? "empty" : "off",
                candidate.complete, candidate.retainedSlots, detailStatus, candidate.placements.size(),
                detailShadowSrv ? transforms.size() : 0, candidate.pendingSlots, candidate.deniedSlots,
                candidate.cascadeCompleteMask, preparedDetailCoverage,
                static_cast<unsigned long long>(candidate.generation), candidate.cachedBytes,
                static_cast<unsigned long long>(upload.Capacity()));
    }

    struct ShadowDraws
    {
        uint32_t statics = 0;
        uint32_t rigid = 0;
        uint32_t skinned = 0;
        uint32_t detail = 0;
        uint32_t detailDraws = 0;
        uint64_t hash = 14695981039346656037ull;
    };
    struct SolarCasters
    {
        const DrawSource12* visual = nullptr;
        const gameaux12::ObjectDraw* object = nullptr;
        uint32_t visualDraws = 0, objectDraws = 0, objectMesh = 0;
    };
    std::array<SolarCasters, game_shadow12::MaxSunCascades> solarCasters{};
    const bool sampleCsm = lighting.frame % 120 == 0;
    if (!adaptive)
    {
        std::vector<uint32_t> timingIds;
        timingIds.reserve(passCount);
        for (const auto& pass : passes)
            timingIds.push_back(pass.view.projection);
        if (FAILED(recording.SetShadowTimingViews(timingIds)))
            return Fail(reason, "shadow timing registration failed");
    }
    const FramePreparation& preparedPackets = prepared;
    enum class ShadowDrawPart { All, Static, Dynamic };
    using ShadowPhase = GameDx12NativeFrame12::ShadowPhase;
    const auto recordShadowMap = [&](ID3D12GraphicsCommandList* shadowList,
        D3D12_CPU_DESCRIPTOR_HANDLE dsv, uint32_t size, uint32_t projection,
        const FrustumPlane* shadowPlanes, bool dynamic, ShadowDrawPart part = ShadowDrawPart::All)
    {
        ZoneScopedN("DX12 shadow view recording");
        ZoneValue(projection);
        if (!adaptive)
            recording.StampShadow(*shadowList, projection, false);
        const bool isSun = game_shadow12::View{projection}.IsSun();
        const auto& pipelines = isSun ? SunShadowPipelines() : m_shadowPipelines;
        // Один результат на солнечный projection ID, публикуется после join GR.
        auto* solar = sun.solarProbe && isSun ? &solarCasters[projection] : nullptr;
        const bool hashPackets = sampleCsm || solar;
        ShadowDraws draws;
        const auto mix = [&](uint32_t value)
        {
            draws.hash = (draws.hash ^ value) * 1099511628211ull;
        };
        if (hashPackets)
            mix(projection);
        bindFrame(shadowList);
        uint32_t boundDescriptor = UINT32_MAX;
        bool boundLinearWrap = false;
        bool identityBound = false;
        const auto bindShadowMaterial = [&](uint32_t descriptor, SurfaceMode surface, bool linearWrap = false)
        {
            if (!IsCutout(surface) || alphaTestDisabled)
                descriptor = kNullDescriptor;
            linearWrap = linearWrap && descriptor != kNullDescriptor;
            if (boundDescriptor == descriptor && boundLinearWrap == linearWrap)
                return;
            boundDescriptor = descriptor;
            boundLinearWrap = linearWrap;
            auto gpu = heapGpu;
            gpu.ptr += static_cast<UINT64>(descriptor) * m_textureDescriptorSize;
            shadowList->SetGraphicsRootDescriptorTable(1, gpu);
            const uint32_t mode = descriptor == kNullDescriptor ? 0u : kSampleBase | kClipAlpha;
            const uint32_t material[] = {mode, linearWrap ? 1u : 0u,
                linearWrap ? modelShadowMipBiasBits : 0u, std::bit_cast<uint32_t>(threshold)};
            shadowList->SetGraphicsRoot32BitConstants(2, 4, material, 0);
        };
        const auto submitStaticShadow = [&](const DrawSource12& draw)
        {
            if (hashPackets)
            {
                mix(static_cast<uint32_t>(&draw - snapshot.draws.data()));
                mix(draw.visualId);
                mix(draw.descriptor);
                mix(draw.icount);
            }
            if (solar && (!solar->visual || solar->visual->visualId == draw.visualId) &&
                (solarOptions.visual == UINT32_MAX || solarOptions.visual == draw.visualId))
            {
                if (!solar->visual)
                    solar->visual = &draw;
                ++solar->visualDraws;
            }
            if (draw.layout == 3 || !identityBound)
            {
                identityBound = draw.layout != 3;
                shadowList->SetGraphicsRoot32BitConstants(3, 16, identityBound ? identity : draw.world, 0);
            }
            shadowList->SetGraphicsRoot32BitConstant(5, draw.layout == 3 ? 1u : 0u, 0);
            bindShadowMaterial(draw.descriptor, draw.surface);
            shadowList->IASetVertexBuffers(0, 1, &draw.vertexView);
            shadowList->IASetIndexBuffer(&draw.indexView);
            shadowList->DrawIndexedInstanced(draw.icount, 1, 0, 0, 0);
        };
        const auto submitAuxShadow = [&](const AuxMesh& mesh, SurfaceMode surface, uint32_t first, uint32_t count)
        {
            if (hashPackets)
            {
                mix(static_cast<uint32_t>(&mesh - snapshot.meshes.data()));
                mix(mesh.descriptor);
                mix(first);
                mix(count);
            }
            shadowList->SetGraphicsRoot32BitConstant(3, first, 0);
            bindShadowMaterial(mesh.descriptor, surface, mesh.linearWrapShadowAlpha);
            shadowList->IASetVertexBuffers(0, 1, &mesh.vb);
            shadowList->IASetIndexBuffer(&mesh.ib);
            shadowList->DrawIndexedInstanced(mesh.indices, count, mesh.DefaultStartIndex(), 0, 0);
        };
        const auto submitObjectShadow = [&](const AuxMesh& mesh, const gameaux12::ObjectDraw& object)
        {
            if (solar)
            {
                mix(object.id);
                mix(object.visual);
                mix(static_cast<uint32_t>(object.generation));
                if ((!solar->object || solar->object->id == object.id) &&
                    (solarOptions.object == UINT32_MAX || solarOptions.object == object.id))
                {
                    if (!solar->object)
                    {
                        solar->object = &object;
                        solar->objectMesh = static_cast<uint32_t>(&mesh - snapshot.meshes.data());
                    }
                    ++solar->objectDraws;
                }
            }
            submitAuxShadow(mesh, mesh.surface, object.poseOffset, 1);
            ++(object.skinned ? draws.skinned : draws.rigid);
        };
        if (!adaptive)
        {
            const D3D12_VIEWPORT viewport{0.0f, 0.0f, static_cast<float>(size), static_cast<float>(size), 0.0f, 1.0f};
            const D3D12_RECT rect{0, 0, static_cast<LONG>(size), static_cast<LONG>(size)};
            shadowList->OMSetRenderTargets(0, nullptr, FALSE, &dsv);
            shadowList->RSSetViewports(1, &viewport);
            shadowList->RSSetScissorRects(1, &rect);
            shadowList->ClearDepthStencilView(dsv, D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0, nullptr);
        }
        shadowList->SetGraphicsRoot32BitConstant(kShadowLayerRoot, projection, 0);
        if (part != ShadowDrawPart::Dynamic)
        {
        recording.StampShadowPhase(*shadowList, projection, ShadowPhase::Static, false);
        for (uint32_t layout = 0; layout < static_cast<uint32_t>(pipelines.statics.size()); ++layout)
        {
            const auto& tree = m_shadowCasters[layout];
            if (tree.nodes.empty())
                continue;
            shadowList->SetPipelineState(pipelines.statics[layout].Get());
            if (usePrepared)
            {
                for (const uint32_t index : preparedPackets.shadows[projection].statics[layout])
                {
                    submitStaticShadow(m_draws[index]);
                    ++draws.statics;
                }
                continue;
            }
            visitLegacyCasters(tree, shadowPlanes, [&](uint32_t index)
            {
                submitStaticShadow(m_draws[index]);
                ++draws.statics;
            });
        }
        recording.StampShadowPhase(*shadowList, projection, ShadowPhase::Static, true);
        }
        if (part != ShadowDrawPart::Static && dynamic && validExtras && pipelines.aux)
        {
            recording.StampShadowPhase(*shadowList, projection, ShadowPhase::Dynamic, false);
            shadowList->SetPipelineState(pipelines.aux.Get());
            if (usePrepared)
            {
                for (const auto& packet : preparedPackets.shadows[projection].objects)
                {
                    const auto& object = sceneGeometry.objects[packet.objectIndex];
                    const auto& mesh = snapshot.meshes[packet.meshIndex];
                    submitObjectShadow(mesh, object);
                }
            }
            else
            {
                for (const auto& object : sceneGeometry.objects)
                {
                    if (!SphereInside(shadowPlanes, object.center, object.radius))
                        continue;
                    for (const uint32_t handle : objectGeometry.Parts(object).value_or(std::span<const uint32_t>{}))
                    {
                        const auto* mesh = objectGeometry.Resolve(handle, object);
                        if (!mesh || !CastsSunShadow(mesh->surface))
                            continue;
                        submitObjectShadow(*mesh, object);
                    }
                }
            }
            recording.StampShadowPhase(*shadowList, projection, ShadowPhase::Dynamic, true);
        }
        if (projection < sunDetails.size() && !sunDetails[projection].empty())
        {
            shadowList->SetPipelineState(pipelines.aux.Get());
            shadowList->SetGraphicsRootShaderResourceView(4, detailShadowSrv);
            for (const auto& packet : sunDetails[projection])
            {
                submitAuxShadow(snapshot.meshes[packet.mesh], SurfaceMode::Cutout, packet.first, packet.count);
                ++draws.rigid;
                draws.detail += packet.count;
                ++draws.detailDraws;
            }
        }
        if (!adaptive)
            recording.StampShadow(*shadowList, projection, true);
        return draws;
    };
    const auto shadowRecordStart = Clock::now();
    // Карты принадлежат уровню. Одна прямая очередь последовательно записывает
    // глубину и читает её в цветном проходе, начиная и завершая кадр в SRV.
    const auto activePasses = std::span<const ShadowPass>(passes.data(), passCount);
    std::array<ShadowDraws, game_shadow12::MaxSunCascades> sunDraws{};
    uint32_t recordedSunMask = 0;
    const auto accumulateShadows = [&](const ShadowPass& pass, const ShadowDraws& draws)
    {
        if (inspectFrame)
            Msg("ph_dx12_render_projection: frame=%llu projection=%u page=%llu slice=%u static=%u rigid=%u skinned=%u detail=%u detail_draws=%u",
                static_cast<unsigned long long>(sceneGeometry.identity.frame), pass.view.projection,
                static_cast<unsigned long long>(pass.page), pass.slice, draws.statics, draws.rigid - draws.detailDraws,
                draws.skinned, draws.detail, draws.detailDraws);
        stats.staticShadowDraws += draws.statics;
        stats.dynamicShadowDraws += draws.rigid + draws.skinned;
        if (pass.view.IsSun())
        {
            stats.sunRigidDraws += draws.rigid;
            stats.sunSkinnedDraws += draws.skinned;
            sunDraws[pass.view.Slice()] = draws;
            recordedSunMask |= 1u << pass.view.Slice();
            constants.sunCasterCounts[pass.view.Slice()] = draws.statics + draws.rigid + draws.skinned;
        }
        else
        {
            ++stats.localShadowMaps;
            ++(pass.spot ? stats.spotShadowMaps : stats.pointShadowFaces);
            stats.localShadowDraws += draws.statics + draws.rigid + draws.skinned;
        }
    };
    if (adaptive)
    {
        const auto drawCount = [&](const ShadowPass& pass) -> uint32_t
        {
            if (!usePrepared)
                return 1;
            const auto& prepared = preparedPackets.shadows[pass.view.projection];
            size_t draws = prepared.objects.size();
            for (const auto& layout : prepared.statics)
                draws += layout.size();
            if (pass.view.IsSun())
                draws += sunDetails[pass.view.Slice()].size();
            return static_cast<uint32_t>((std::min)(draws, size_t(UINT32_MAX)));
        };
        std::vector<size_t> dirtyPasses;
        dirtyPasses.reserve(passCount);
        const auto buildContentKey = [&](const ShadowPass& pass, bool withDynamic)
        {
            game_shadow12::ShadowContentView key;
            key.resource = reinterpret_cast<uintptr_t>(pass.resource);
            // Page ID монотонен в пределах арены и сессии. Уничтожение
            // арены также уничтожает её метаданные кеша.
            key.resourceGeneration = pass.page;
            key.session = LevelSession();
            key.epoch = LevelEpoch();
            key.slice = pass.slice;
            key.resolution = pass.size;
            key.light = key.lightGeneration = pass.light; // ID выдаётся один раз экземпляру света.
            key.face = pass.face;
            key.sceneGeneration = Generation();
            const auto& matrix = localProjections[pass.view.projection - game_shadow12::ReservedCsmProjections].matrix;
            std::memcpy(key.matrixBits.data(), &matrix, sizeof(matrix));
            const auto light = std::lower_bound(lighting.localLights.begin(), lighting.localLights.end(),
                pass.light, [](const auto& candidate, uint64_t id) { return candidate.id < id; });
            key.known = usePrepared && light != lighting.localLights.end() && light->id == pass.light;
            const auto bits = [](float value) { return std::bit_cast<uint32_t>(value); };
            if (key.known)
            {
                key.lightState = {bits(light->position.x), bits(light->position.y), bits(light->position.z),
                    bits(light->direction.x), bits(light->direction.y), bits(light->direction.z),
                    bits(light->range), bits(light->outerCos), bits(light->shadowNear), bits(light->shadowFar)};
                key.raster = {bits(threshold), alphaTestDisabled};
                const auto& prepared = preparedPackets.shadows[pass.view.projection];
                for (const auto& layout : prepared.statics)
                    key.staticCasters.insert(key.staticCasters.end(), layout.begin(), layout.end());
                if (withDynamic)
                {
                    for (const auto& packet : prepared.objects)
                    {
                        const auto& object = sceneGeometry.objects[packet.objectIndex];
                        const auto& mesh = snapshot.meshes[packet.meshIndex];
                        game_shadow12::ShadowContentCaster caster;
                        caster.identity = uint64_t(object.id) + 1;
                        caster.generation = object.generation;
                        // Mesh handles/texture descriptors are append-only within a scene generation.
                        caster.geometry = {packet.meshIndex, mesh.requiredBones, mesh.skinned};
                        caster.material = {mesh.descriptor, static_cast<uint32_t>(mesh.surface)};
                        if (mesh.linearWrapShadowAlpha && !alphaTestDisabled)
                            caster.raster = {modelShadowMipBiasBits};
                        caster.known = mesh.requiredBones <= object.boneCount;
                        game_shadow12::AppendShadowCasterPose(caster,
                            sceneGeometry.poses.subspan(object.poseOffset, object.boneCount));
                        key.casters.push_back(std::move(caster));
                    }
                }
            }
            return key;
        };
        const std::vector<uint32_t>* cacheReasons = nullptr;
        auto& cache = m_adaptiveShadows->Content(frameSlot);
        if (stats.cacheRequested)
        {
            const auto cacheStart = Clock::now();
            try
            {
                std::vector<game_shadow12::ShadowContentView> content;
                content.reserve(adaptiveSchedule.size());
                for (const auto& pass : passes)
                {
                    if (pass.view.IsSun())
                        continue;
                    content.push_back(buildContentKey(pass, true));
                }
                const auto fence = owner.fenceValue + 1;
                if (cache.Prepare(std::move(content), fence))
                {
                    if (SUCCEEDED(recording.StageShadowContentCache(cache, fence)))
                    {
                        cacheReasons = &cache.Reasons();
                        stats.cache = cache.Stats();
                        stats.cacheActive = true;
                    }
                    else
                        cache.CancelUnsubmitted();
                }
            }
            catch (const std::bad_alloc&)
            {
                if (cache.Prepared())
                    cache.CancelUnsubmitted();
            }
            stats.cacheValidationMs = Ms(cacheStart);
        }
        if (!cacheReasons)
            cache.DiscardContents(); // Полный проход может перезаписать ранее кешированный слой.
        std::vector<game_shadow12::ShadowRecordingPass> batch;
        batch.reserve(passCount);
        size_t local = 0;
        for (size_t i = 0; i < passes.size(); ++i)
        {
            const auto& pass = passes[i];
            const bool isLocal = !pass.view.IsSun();
            const uint32_t dirtyReason = isLocal && cacheReasons ? (*cacheReasons)[local++] : UINT32_MAX;
            if (isLocal && stats.adaptive.tracedLight != 0 && pass.light == stats.adaptive.tracedLight)
            {
                Msg("ph_dx12_shadow_assignment: frame=%llu slot=%u light=%llu admitted=1 requested_resolution=%u "
                    "actual_resolution=%u page=%llu slice=%u generation=%llu face=%u dirty_reason_mask=%u cache_active=%d",
                    static_cast<unsigned long long>(lighting.frame), frameSlot, static_cast<unsigned long long>(pass.light),
                    stats.adaptive.tracedRequestedResolution, pass.size, static_cast<unsigned long long>(pass.page),
                    pass.slice, static_cast<unsigned long long>(pass.page), pass.face, dirtyReason, cacheReasons != nullptr);
                if (usePrepared)
                {
                    const auto& casters = preparedPackets.shadows[pass.view.projection];
                    size_t staticCount = 0;
                    bool containsVisual = false;
                    const auto selectedVisual = R1VisualSelection()[0];
                    for (const auto& layout : casters.statics)
                    {
                        staticCount += layout.size();
                        if (selectedVisual != UINT32_MAX)
                            containsVisual |= std::any_of(layout.begin(), layout.end(), [&](uint32_t index)
                            {
                                return snapshot.draws[index].visualId == selectedVisual;
                            });
                    }
                    const bool containsObject = sceneGeometry.traceId != UINT32_MAX &&
                        std::any_of(casters.objects.begin(), casters.objects.end(), [&](const auto& packet)
                        {
                            return sceneGeometry.objects[packet.objectIndex].id == sceneGeometry.traceId;
                        });
                    Msg("ph_dx12_shadow_membership: frame=%llu slot=%u light=%llu face=%u static=%zu dynamic=%zu "
                        "visual=%u visual_member=%d object=%u object_member=%d",
                        static_cast<unsigned long long>(lighting.frame), frameSlot,
                        static_cast<unsigned long long>(pass.light), pass.face, staticCount, casters.objects.size(),
                        selectedVisual, containsVisual, sceneGeometry.traceId, containsObject);
                }
            }
            if (dirtyReason == game_shadow12::ShadowContentHit)
            {
                stats.cacheSkippedDraws += drawCount(pass);
                ++stats.localShadowMaps;
                ++(pass.spot ? stats.spotShadowMaps : stats.pointShadowFaces);
                continue;
            }
            dirtyPasses.push_back(i);
            batch.push_back({pass.view.projection, {pass.resource, pass.dsv, {}, pass.slice, pass.size},
                stats.batchingRequested ? drawCount(pass) : 1u});
        }
        struct StaticUpdate
        {
            game_shadow12::StaticShadowSlice scratch;
            size_t keyIndex = 0;
        };
        std::vector<StaticUpdate> staticUpdates;
        const std::vector<uint32_t>* staticReasons = nullptr;
        auto& staticCache = m_adaptiveShadows->StaticContent(frameSlot);
        if (stats.staticCacheRequested && stats.cacheActive && usePrepared)
        {
            const auto start = Clock::now();
            try
            {
                game_shadow12::StaticShadowScratch scratch(m_adaptiveShadows->Pages(frameSlot));
                std::vector<game_shadow12::ShadowContentView> keys;
                staticUpdates.resize(dirtyPasses.size());
                for (size_t index = 0; index < dirtyPasses.size(); ++index)
                {
                    const auto& pass = passes[dirtyPasses[index]];
                    if (pass.view.IsSun())
                        continue;
                    auto key = buildContentKey(pass, false);
                    if (!key.known || key.staticCasters.empty())
                        continue;
                    auto source = scratch.Take(pass.size);
                    if (!source.page)
                        continue;
                    key.resource = reinterpret_cast<uintptr_t>(source.view.resource);
                    key.resourceGeneration = source.page;
                    key.slice = source.view.slice;
                    staticUpdates[index] = {source, keys.size()};
                    keys.push_back(std::move(key));
                }
                const auto fence = owner.fenceValue + 1;
                if (!keys.empty() && staticCache.Prepare(std::move(keys), fence))
                {
                    if (SUCCEEDED(recording.StageShadowContentCache(staticCache, fence)))
                    {
                        staticReasons = &staticCache.Reasons();
                        stats.staticCacheCopies = staticCache.Stats().dirty + staticCache.Stats().hits;
                        stats.staticCacheHits = staticCache.Stats().hits;
                        for (const auto& update : staticUpdates)
                            if (update.scratch.page)
                                stats.staticCacheCopyBytes += 4ull * update.scratch.view.resolution *
                                    update.scratch.view.resolution;
                    }
                    else
                        staticCache.CancelUnsubmitted();
                }
            }
            catch (const std::bad_alloc&)
            {
                if (staticCache.Prepared())
                    staticCache.CancelUnsubmitted();
            }
            stats.cacheValidationMs += Ms(start);
        }
        if (!staticReasons)
            staticCache.DiscardContents();
        std::vector<ShadowDraws> results(dirtyPasses.size());
        const auto dispatch = [&](uint32_t count, const auto& work) -> HRESULT
        {
            if (!usePrepared)
            {
                work(0, count, 0);
                return S_OK;
            }
            GameDx12GRRangeStats12 recordStats;
            std::string taskReason;
            const bool succeeded = GameDx12GR_RunRanges(count, 1, work, recordStats, taskReason);
            stats.grRecordJobs = recordStats.submitted;
            stats.grRecordCompleted = recordStats.completed;
            stats.grRecordWaitMs = recordStats.waitMs;
            return succeeded ? S_OK : E_FAIL;
        };
        const auto hr = game_shadow12::RecordShadowPasses(recording, batch,
            [&](ID3D12GraphicsCommandList& target, uint32_t index)
        {
            const auto& pass = passes[dirtyPasses[index]];
            if (staticReasons && staticUpdates[index].scratch.page)
            {
                const auto& update = staticUpdates[index];
                const auto projection = pass.view.projection;
                const bool refresh = (*staticReasons)[update.keyIndex] != game_shadow12::ShadowContentHit;
                ShadowDraws statics;
                if (!refresh)
                    recording.StampShadowPhase(target, projection, ShadowPhase::Copy, false);
                game_shadow12::CopyStaticShadow(target, update.scratch.view, batch[index].target,
                    refresh, [&]
                {
                    statics = recordShadowMap(&target, update.scratch.view.dsv, pass.size,
                        projection, pass.planes, false, ShadowDrawPart::Static);
                    recording.StampShadowPhase(target, projection, ShadowPhase::Copy, false);
                });
                recording.StampShadowPhase(target, projection, ShadowPhase::Copy, true);
                results[index] = recordShadowMap(&target, pass.dsv, pass.size,
                    pass.view.projection, pass.planes, pass.dynamic, ShadowDrawPart::Dynamic);
                results[index].statics = statics.statics;
            }
            else
                results[index] = recordShadowMap(&target, pass.dsv, pass.size, pass.view.projection, pass.planes, pass.dynamic);
            return S_OK;
        }, dispatch, {stats.batchingRequested, usePrepared ? backgroundWorkers + 1 : 1,
            &stats.shadowBatches});
        if (FAILED(hr))
            return Fail(reason, "unified adaptive shadow recording failed");
        stats.batchingActive = stats.batchingRequested && recording.UsesShadowLists();
        list = recording.list;
        if (!dirtyPasses.empty() && recording.UsesShadowLists())
            stats.commandLists = stats.shadowBatches + 2;
        for (size_t i = 0; i < dirtyPasses.size(); ++i)
            accumulateShadows(passes[dirtyPasses[i]], results[i]);
    }
    else
    {
        using Stage = game_shadow12::FixedShadowStage;
        GameDx12GRRangeStats12 recordStats;
        std::string taskReason;
        const auto draw = [&](ID3D12GraphicsCommandList& target, uint32_t index)
        {
            const auto& pass = passes[index];
            return recordShadowMap(&target, pass.dsv, pass.size, pass.view.projection, pass.planes, pass.dynamic);
        };
        const auto report = [&](bool parallelRecording, const auto& results)
        {
            stats.grRecordJobs = recordStats.submitted;
            stats.grRecordCompleted = recordStats.completed;
            stats.grRecordWaitMs = recordStats.waitMs;
            if (sampleCsm)
            {
                uint32_t mask = 0;
                uint32_t overlap = 0;
                std::array<DWORD, GameDx12NativeFrame12::kShadowListCount> participants{};
                for (uint32_t index = 0; index < passCount; ++index)
                {
                    mask |= 1u << passes[index].view.projection;
                    participants[index] = results[index].thread;
                    for (uint32_t prior = 0; prior < index; ++prior)
                        if (results[index].thread != results[prior].thread &&
                            results[index].start < results[prior].end && results[prior].start < results[index].end)
                            ++overlap;
                }
                const auto end = participants.begin() + passCount;
                std::sort(participants.begin(), end);
                const auto used = static_cast<uint32_t>(std::unique(participants.begin(), end) - participants.begin());
                const char* effective = parallelRecording ? "parallel" : "multi";
                const char* fallback = recording.UsesParallelShadowLists() && !parallelRecording ?
                    (passCount < 2 ? "single_view" : "packets_unavailable") : "none";
                Msg("ph_dx12_mt_record: frame=%llu mode=%s fallback=%s lists=%u views=%u mask=0x%x participants=%u "
                    "overlapping_pairs=%u workers=%u submitted=%llu completed=%llu submit_ms=%.6f wait_ms=%.6f",
                    static_cast<unsigned long long>(lighting.frame), effective, fallback, passCount + 2, passCount, mask,
                    used, overlap, recordStats.backgroundWorkers, static_cast<unsigned long long>(recordStats.submitted),
                    static_cast<unsigned long long>(recordStats.completed), recordStats.submitMs, recordStats.waitMs);
            }
        };
        const auto stage = game_shadow12::RecordFixedShadowPasses(recording, activePasses, usePrepared, sampleCsm, draw,
            [&](uint32_t index, const ShadowDraws& draws) { accumulateShadows(passes[index], draws); }, report,
            [&](uint32_t count, const auto& work) { return GameDx12GR_RunRanges(count, 1, work, recordStats, taskReason); });
        switch (stage)
        {
        case Stage::Open: return Fail(reason, "failed to reset native shadow list");
        case Stage::Dispatch: return Fail(reason, "native shadow recording failed: " + taskReason);
        case Stage::Close: return Fail(reason, "failed to close native shadow list");
        case Stage::Color: return Fail(reason, "failed to start native color list");
        case Stage::None: break;
        }
        list = recording.list;
        if (passCount != 0 && recording.UsesShadowLists())
            stats.commandLists = passCount + 2;
    }
    std::memcpy(frameDestination + offsetof(SceneFrameConstants, sunCasterCounts),
        constants.sunCasterCounts, sizeof(constants.sunCasterCounts));
    if (sunPlan.count != 0 && sampleCsm)
    {
        const float distance = constants.sunCameraForward.w != 0.0f ? sunPlan.cascades[sunPlan.count - 1].splitFar : 0.0f;
        Msg("ph_dx12_csm: frame=%llu profile=%s cascade_count=%u active_cascades=%u resolution=%u shadow_distance=%.3f "
            "total_draws=%u cpu_prep_ms=%.4f cpu_record_ms=%.4f memory_bytes=%llu",
            static_cast<unsigned long long>(lighting.frame), sun.profile, m_sunShadowSlices, sunPlan.count,
            m_sunShadowResolution, distance, stats.staticShadowDraws + stats.dynamicShadowDraws,
            stats.cull_ms, Ms(shadowRecordStart), static_cast<unsigned long long>(m_sunShadowBytes));
        for (uint32_t slice = 0; slice < sunPlan.count; ++slice)
        {
            const auto& cascade = sunPlan.cascades[slice];
            const auto& draws = sunDraws[slice];
            const float normalOffsetMax = (constants.sunReceiverBiasMask & 1u) == 0 ? 0.0f
                : sun.fitted ? std::min(0.025f, 0.5f * cascade.texelWorld) : 0.025f;
            Msg("ph_dx12_csm: slice=%u split=%.3f/%.3f blend=%.3f texel_m=%.5f center=(%.3f,%.3f,%.3f) "
                "extent=%.3f depth_span=%.3f static=%u rigid=%u skinned=%u detail_instances=%u detail_draws=%u "
                "draws=%u hash=%016llx filter=%u receiver_bias_mask=%u receiver_depth_bias=%.8f "
                "receiver_normal_offset_max_m=%.8f receiver_plane=%u",
                slice, cascade.splitNear, cascade.splitFar, cascade.blendStart, cascade.texelWorld,
                cascade.lightCenter.x, cascade.lightCenter.y, cascade.lightCenter.z, cascade.radius, cascade.depthSpan,
                draws.statics, draws.rigid - draws.detailDraws, draws.skinned, draws.detail, draws.detailDraws,
                constants.sunCasterCounts[slice], static_cast<unsigned long long>(draws.hash),
                constants.sunFilter, constants.sunReceiverBiasMask, constants.sunDepthBias[slice],
                normalOffsetMax, sun.receiverPlane ? 1u : 0u);
        }
    }
    recording.StampSceneStart();
    if (sky && viewMode == 0 && recording.device)
    {
        const HRESULT result = m_legacySky.Record(*recording.device, *list, *textureHeap, m_textureDescriptorSize,
            logicalViewProjection, cameraPosition, *sky, lighting.frame, m_sceneColorFormat);
        if (FAILED(result))
            Msg("ph_dx12_sky: state=rejected reason=pipeline frame=%llu hr=0x%08X",
                static_cast<unsigned long long>(lighting.frame), static_cast<unsigned>(result));
    }
    bindColorFrame(list);
    const uint32_t solarPixel[] = {
        solarOptions.x == UINT32_MAX ? recording.width / 2 : solarOptions.x,
        solarOptions.y == UINT32_MAX ? recording.height / 2 : solarOptions.y
    };
    const uint32_t disabledSolarPixel[] = {UINT32_MAX, UINT32_MAX};
    D3D12_GPU_VIRTUAL_ADDRESS probeAddress = 0;
    if (m_solarProbePipeline)
    {
        if (FAILED(recording.BeginSolarProbe(sun.solarProbe, probeAddress)))
            return Fail(reason, "native solar probe buffer preparation failed");
        list->SetGraphicsRootUnorderedAccessView(kSolarProbeBufferRoot, probeAddress);
        list->SetGraphicsRoot32BitConstants(kSolarProbePixelRoot, 2,
            sun.solarProbe ? solarPixel : disabledSolarPixel, 0);
    }
    if (sun.solarProbe)
    {
        const auto frame = static_cast<unsigned long long>(sun.frame);
        const auto& direction = sun.direction;
        const auto& live = sun.liveDirection;
        Msg("ph_dx12_solar_plan: frame=%llu session=%llu epoch=%llu generation=%llu slot=%u elapsed_ms=%.3f "
            "fixed=%d direction=(%.9g,%.9g,%.9g) live=(%.9g,%.9g,%.9g) camera=(%.9g,%.9g,%.9g) "
            "pixel=(%u,%u) viewport=(%u,%u) width_texels=%u filter=%u bias_mask=%u "
            "cascades=%u recorded_mask=%u fitted=%d aux_snapshot_valid=%d",
            frame, static_cast<unsigned long long>(sun.session), static_cast<unsigned long long>(sun.epoch),
            static_cast<unsigned long long>(sun.generation), frameSlot, sun.solarMillis, sun.fixedDirection,
            direction.x, direction.y, direction.z, live.x, live.y, live.z,
            cameraPosition[0], cameraPosition[1], cameraPosition[2], solarPixel[0], solarPixel[1],
            recording.width, recording.height, m_sunShadowResolution, sun.filter, SceneSunSettings().biasMask,
            sunPlan.count, recordedSunMask, sun.fitted, validExtras);
        LogSolarMatrix(sun.frame, UINT32_MAX, "camera", 0, std::bit_cast<std::array<float, 16>>(logicalViewProjection));
        for (uint32_t slice = 0; slice < sunPlan.count; ++slice)
        {
            const auto& cascade = sunPlan.cascades[slice];
            const auto& draws = sunDraws[slice];
            const auto& casters = solarCasters[slice];
            const auto* visual = casters.visual;
            const auto* object = casters.object;
            uint64_t poseHash = 14695981039346656037ull;
            if (object)
            {
                const auto poses = sceneGeometry.poses.subspan(object->poseOffset, object->boneCount);
                for (const auto& pose : poses)
                    for (const auto value : std::bit_cast<std::array<uint32_t, 16>>(pose))
                        poseHash = (poseHash ^ value) * 1099511628211ull;
            }
            Msg("ph_dx12_solar_casters: frame=%llu slice=%u center=(%.9g,%.9g,%.9g) texel_m=%.9g "
                "static=%u rigid=%u skinned=%u details=%u packet_hash=%016llx "
                "visual_id=%u visual_draws=%u object_id=%u object_generation=%llu object_visual=%u "
                "object_mesh=%u object_draws=%u bones=%u pose_hash=%016llx",
                frame, slice, cascade.lightCenter.x, cascade.lightCenter.y, cascade.lightCenter.z,
                cascade.texelWorld, draws.statics, draws.rigid - draws.detailDraws, draws.skinned, draws.detail,
                static_cast<unsigned long long>(draws.hash), visual ? visual->visualId : UINT32_MAX, casters.visualDraws,
                object ? object->id : UINT32_MAX, static_cast<unsigned long long>(object ? object->generation : 0),
                object ? object->visual : UINT32_MAX, casters.objectMesh, casters.objectDraws,
                object ? object->boneCount : 0, static_cast<unsigned long long>(object ? poseHash : 0));
            LogSolarMatrix(sun.frame, slice, "cascade", 0, std::bit_cast<std::array<float, 16>>(cascade.viewProjection));
            if (visual)
                LogSolarMatrix(sun.frame, slice, "visual_world", visual->visualId, visual->layout == 3 ? visual->world : identity);
            if (object)
            {
                LogSolarMatrix(sun.frame, slice, "object_world", object->id, std::bit_cast<std::array<float, 16>>(object->world));
                LogSolarMatrix(sun.frame, slice, "caster_pose0", object->id,
                    std::bit_cast<std::array<float, 16>>(sceneGeometry.poses[object->poseOffset]));
            }
        }
    }
    if (passCount != 0)
    {
        list->OMSetRenderTargets(1, &recording.rtv, FALSE, &recording.dsv);
        const D3D12_VIEWPORT mainViewport{0.0f, 0.0f, static_cast<float>(recording.width),
            static_cast<float>(recording.height), 0.0f, 1.0f};
        const D3D12_RECT mainRect{0, 0, static_cast<LONG>(recording.width), static_cast<LONG>(recording.height)};
        list->RSSetViewports(1, &mainViewport);
        list->RSSetScissorRects(1, &mainRect);
    }
    for (uint32_t i = 0; i < sunPlan.count; ++i)
    {
        const uint32_t bit = 1u << i;
        if ((preparedDetailCoverage & recordedSunMask & bit) && sunDraws[i].detail == preparedDetailCounts[i])
        {
            if (sunDraws[i].detail != 0)
            {
                stats.detailShadowCoverage |= bit;
                stats.detailShadowInstances += sunDraws[i].detail;
            }
            else
                stats.detailShadowEmptyCoverage |= bit;
        }
    }
    const double shadowRecordMs = Ms(shadowRecordStart);
    stats.shadowCpuMs += shadowRecordMs;
    auto shadowSrv = m_textureHeap->GetGPUDescriptorHandleForHeapStart();
    shadowSrv.ptr += static_cast<UINT64>(kSunShadowDescriptor) * m_textureDescriptorSize;
    list->SetGraphicsRootDescriptorTable(6, shadowSrv);
    auto localShadowSrv = m_textureHeap->GetGPUDescriptorHandleForHeapStart();
    localShadowSrv.ptr += static_cast<UINT64>(adaptive ? kNullLocalShadowDescriptor : kLocalShadowDescriptor) * m_textureDescriptorSize;
    list->SetGraphicsRootDescriptorTable(kLocalShadowSrvRoot, adaptiveBinding.pageCount ? adaptiveBinding.table : localShadowSrv);

    const auto drawStatic = [&](const DrawSource12& draw)
    {
        const bool classic = draw.layout == 1;
        const bool cutout = IsCutout(draw.surface);
        ID3D12PipelineState* regular = classic
            ? (cutout && m_pipelineClassicCutout ? m_pipelineClassicCutout.Get() : m_pipelineState.Get())
            : (cutout && m_pipelineUv24Cutout ? m_pipelineUv24Cutout.Get() : m_pipelineUv24.Get());
        bindPipeline(draw.surface, classic ? 0u : 1u, regular, draw.transparency);
        submitStaticGeometry(draw, IsOverlay(draw.surface) ? kWallmarkClipShift : 0.0f);
        traceStaticDraw(draw, VisualTraceState::Submitted);
        CountSurfaceDraw(stats.surfaces, draw.surface);
        ++stats.draws;
        if (dumpDraws)
            Msg("ph_cmp: dx12draw id=%u variant=%u state=drawn shader_id=%u srv=%u surface='%s'",
                draw.visualId, draw.layout, draw.shaderId, draw.descriptor,
                gameaux12::SurfaceModeName(draw.surface));
    };
    const auto drawMesh = [&](const AuxMesh& mesh, uint32_t id, SurfaceMode surface,
                              uint32_t offset, uint32_t count, ID3D12PipelineState* regular,
                              float skyHemi = 0.0f, const float* hemiCube = nullptr, uint32_t hemiValidity = 0,
                              bool skinned = false, const gameaux12::IndexWindow* selected = nullptr)
    {
        bindPipeline(surface, 2, regular, mesh.transparency);
        submitAuxGeometry(mesh, id, surface, offset, count, regular == m_pipelineDetail.Get(),
            skyHemi, hemiCube, hemiValidity, skinned, selected);
        CountSurfaceDraw(auxStats.surfaces, surface);
    };
    const auto drawObjectPart = [&](const AuxMesh& mesh, const gameaux12::ObjectDraw& object,
                                    const gameaux12::IndexWindow* selected = nullptr)
    {
        drawMesh(mesh, object.id, mesh.surface, object.poseOffset, 1, m_pipelineSkeletal.Get(),
            object.skyHemi, object.hemiCube, object.hemiValidity, object.skinned, selected);
        if (traceAux && object.id == sceneGeometry.traceId && m_auxTraceMessages < kMaxVisualTraceMessages)
        {
            const auto handle = static_cast<uint32_t>(&mesh - m_auxMeshes.data());
            Msg("ph_dx12_f43_r1: aux_gpu object_id=%u generation=%llu frame=%llu handle=%u "
                "state=submitted pso='%s' srv=%u srv_format=%u allocation=%u vb_offset=%u "
                "vb_stride=%u vb_bytes=%u ib_offset=%u icount=%u ib_format=%u "
                "start_index=%u base_vertex=0 pose_offset=%u bone_count=%u capped=%d",
                static_cast<unsigned>(object.id), static_cast<unsigned long long>(object.generation),
                static_cast<unsigned long long>(m_visualTraceFrame), handle,
                gameaux12::SurfaceModeName(mesh.surface), mesh.descriptor,
                static_cast<unsigned>(m_textures[mesh.descriptor - 1].srvFormat), mesh.allocation,
                mesh.vbOffset, mesh.vb.StrideInBytes, mesh.vb.SizeInBytes, mesh.ibOffset,
                selected ? selected->indexCount : mesh.indices,
                static_cast<unsigned>(mesh.ib.Format), selected ? selected->firstIndex : mesh.DefaultStartIndex(),
                object.poseOffset, object.boneCount,
                ++m_auxTraceMessages == kMaxVisualTraceMessages ? 1 : 0);
        }
        ++(object.skinned ? auxStats.animatedDraws : auxStats.rigidDraws);
        if (object.id == sceneGeometry.traceId)
            ++auxStats.tracedDraws;
    };

    const auto* stockSubmissions = particles && particles->submitted &&
        particles->submitted->frame.scene == Generation() &&
        particles->submitted->frame.session == LevelSession() &&
        particles->submitted->frame.epoch == LevelEpoch() &&
        particles->submitted->frame.frame == lighting.frame &&
        particles->submitted->frame.domain == gameorder12::Domain::World ? &*particles->submitted : nullptr;
    const auto* worldSoft = particles && particles->worldSoft ? &*particles->worldSoft : nullptr;
    std::vector<gameorder12::Step> mixedOrder;
    std::vector<DeferredDraw> orderedSurfaces;
    std::unordered_set<uint32_t> verifiedStockVisuals;
    bool hasVerifiedOrder = false;
    using StockDraw = gamestockforward12::Draw;
    std::vector<StockDraw> stockDraws;
    const auto bindStockTextures = [&](const gameorder12::SelectedSurface& selection,
                                       const gamestockforward12::Pass& pass, StockDraw& draw) -> const char*
    {
        const bool glass = gamestockforward12::IsGlass(pass.pipeline.family);
        const std::array<const std::string*, 4> names{&selection.image,
            &pass.lightmapHemiEnv[glass ? 2 : 0], &pass.lightmapHemiEnv[1], &pass.lightmapHemiEnv[2]};
        draw.textureCount = gamestockforward12::TextureCount(pass.pipeline.family);
        for (uint32_t slot = 0; slot < draw.textureCount; ++slot)
        {
            const bool cube = slot == 3 || (glass && slot == 1);
            if (const char* rejected = BindStockTexture(*names[slot], cube, draw.textures[slot]))
                return rejected;
        }
        draw.glassLight = pass.glassLight;
        draw.glassHeightPlane = pass.glassHeightPlane;
        return nullptr;
    };
    const auto prepareStock = [&](const gameorder12::SelectedSurface& selection,
                                  const gamestockforward12::Pass& pass, StockDraw& output) -> const char*
    {
        const auto candidate = m_forwardVisualIndices.find(selection.draw.levelVisualId);
        if (candidate == m_forwardVisualIndices.end() || candidate->second >= m_poolRefs.visuals.size() ||
            selection.draw.placement != std::to_array(identity))
            return "stock_static_identity";
        const auto& visual = m_poolRefs.visuals[candidate->second];
        const auto& vb = m_vertexPools[visual.vb_id];
        const auto& ib = m_indexPools[visual.ib_id];
        const auto stride = m_poolRefs.vertex_pools[visual.vb_id].stride;
        gamestockforward12::StaticWindow expected{visual.vbase, visual.vcount, visual.ibase, visual.icount, stride};
        if (visual.type == xraylevel12::kMtProgressive)
        {
            if (pass.window.ordinal >= visual.progressive_windows.size())
                return "stock_progressive_ordinal";
            const auto& window = visual.progressive_windows[pass.window.ordinal];
            expected = {visual.vbase, window.num_verts, visual.progressive_ibase + window.offset,
                uint32_t{window.num_tris} * 3, stride, pass.window.ordinal};
        }
        if (pass.window != expected || !vb.resource || !ib.resource)
            return "stock_static_index_window";
        auto key = pass.pipeline;
        if ((selection.surface == gameorder12::Surface::Glass) != (key.family == gamestockforward12::Family::StaticGlass))
            return "stock_static_family";
        key.packedLightmap = visual.layout == xraylevel12::VertexLayout12::UvAt24;
        if ((key.family == gamestockforward12::Family::LightmapEnvironment &&
                !HasPackedLightmapUv(visual, m_poolRefs)) ||
            (key.family == gamestockforward12::Family::VertexColor && key.packedLightmap))
            return "stock_vertex_layout";
        StockDraw draw{};
        if (const char* rejected = bindStockTextures(selection, pass, draw))
            return rejected;
        const HRESULT result = m_stockForwardPipelines.Resolve(*recording.device, key,
            kStaticInputLayouts[key.packedLightmap ? 1 : 0], draw.binding, m_sceneColorFormat);
        if (FAILED(result))
            return "stock_forward_pso";
        draw.vb = {vb.resource->GetGPUVirtualAddress() + uint64_t{expected.firstVertex} * stride,
            expected.vertexCount * stride, stride};
        draw.ib = {ib.resource->GetGPUVirtualAddress() + uint64_t{expected.firstIndex} * sizeof(uint16_t),
            expected.indexCount * uint32_t{sizeof(uint16_t)}, DXGI_FORMAT_R16_UINT};
        draw.indexCount = expected.indexCount;
        output = draw;
        return nullptr;
    };
    if (stockSubmissions)
    {
        const auto& selected = *stockSubmissions;
        // Legacy-частицы записываются своим порядком; selected ranges принадлежат только soft-пути R4.
        const auto batches = worldSoft ? std::span<const gameparticle12::DrawBatch>(particleFrame.plan.batches) :
            std::span<const gameparticle12::DrawBatch>{};
        const char* joinRejection = selected.unmatchedTransparency ? "unsupported_selected_pass" : nullptr;
        std::vector<gameorder12::NativeSurface> native;
        native.reserve(selected.surfaces.size());
        orderedSurfaces.reserve(selected.surfaces.size());
        stockDraws.reserve(selected.stockPasses.size());
        std::vector<const char*> excluded(selected.surfaces.size(), nullptr);
        size_t visibleCandidates = 0;
        size_t recoveredCulling = 0;
        for (size_t i = 0; i < selected.surfaces.size(); ++i)
        {
            const auto& entry = selected.surfaces[i];
            const auto exactKey = gameorder12::Key(entry);
            if (entry.surface != gameorder12::Surface::Water && !entry.dynamic)
            {
                const auto pass = selected.stockPasses.find(entry.draw.ordinal);
                StockDraw stock{};
                excluded[i] = pass == selected.stockPasses.end() ? "stock_pass_identity" :
                    prepareStock(entry, pass->second, stock);
                if (!excluded[i])
                {
                    auto& candidate = native.emplace_back(entry.draw.levelVisualId, entry.surface, entry.image,
                        selected.surfaces.size() + stockDraws.size());
                    std::copy(std::begin(identity), std::end(identity), candidate.placement.begin());
                    stockDraws.push_back(stock);
                }
                continue;
            }

            // R4 уже выбрал visibility данного leaf. Берём точное geometry
            // из реестра, даже если более ранний Native frustum его отсёк.
            const DrawSource12* draw = nullptr;
            const AuxMesh* mesh = nullptr;
            const gameaux12::ObjectDraw* object = nullptr;
            bool visible = false;
            if (entry.dynamic)
            {
                for (const auto& candidate : sceneGeometry.objects)
                    if (candidate.id == exactKey.objectId && candidate.generation == exactKey.objectGeneration)
                    {
                        if (object)
                        {
                            excluded[i] = "ambiguous_object_generation";
                            break;
                        }
                        object = &candidate;
                    }
                if (excluded[i])
                    continue;
                if (!object)
                {
                    excluded[i] = "object_generation_not_published";
                    continue;
                }
                if (const auto parts = objectGeometry.Parts(*object))
                    for (const auto handle : *parts)
                        if (const auto* part = objectGeometry.Resolve(handle, *object);
                            part && part->childOrdinal == exactKey.part)
                        {
                            if (mesh)
                            {
                                excluded[i] = "ambiguous_child_ordinal";
                                break;
                            }
                            mesh = part;
                        }
                if (excluded[i])
                    continue;
                if (!mesh || !mesh->vb.StrideInBytes)
                {
                    excluded[i] = "child_geometry_or_pose_not_published";
                    continue;
                }
                visible = usePrepared ? prepared.objects[object - sceneGeometry.objects.data()] != 0 :
                    cameraVisibility.Includes(object->center, object->radius);
            }
            else
            {
                const auto candidate = std::ranges::lower_bound(m_draws, exactKey.part, {}, &DrawSource12::visualId);
                if (candidate == m_draws.end() || candidate->visualId != exactKey.part)
                {
                    excluded[i] = m_forwardVisualIndices.contains(exactKey.part) ?
                        "static_geometry_registered_no_color_packet" : "static_geometry_not_registered";
                    continue;
                }
                if (std::next(candidate) != m_draws.end() && std::next(candidate)->visualId == exactKey.part)
                {
                    excluded[i] = "ambiguous_static_visual";
                    continue;
                }
                if (candidate->layout == 3)
                {
                    excluded[i] = "static_tree_placement";
                    continue;
                }
                draw = &*candidate;
                visible = usePrepared ? prepared.statics[draw - m_draws.data()] != 0 :
                    cameraVisibility.Includes(draw->center, draw->radius);
            }
            if (entry.surface != gameorder12::Surface::Water)
            {
                using gamestockforward12::Family;
                const auto pass = selected.stockPasses.find(entry.draw.ordinal);
                if (!mesh || !object || !frameBindings.transforms || pass == selected.stockPasses.end())
                {
                    excluded[i] = "stock_dynamic_geometry_or_pass";
                    continue;
                }
                const auto family = pass->second.pipeline.family;
                const bool validRoute = entry.surface == gameorder12::Surface::Glass ?
                    family == Family::DynamicGlass && mesh->surface == SurfaceMode::Translucent &&
                        mesh->transparency == gameaux12::TransparentMaterial::Glass :
                    (mesh->surface == SurfaceMode::WorldForwardOnly && family == Family::DynamicLightplanes) ||
                    (mesh->surface == SurfaceMode::WorldDistortionOnly && gamestockforward12::IsDistortionColor(family));
                if (!validRoute)
                {
                    excluded[i] = "stock_dynamic_material_route";
                    continue;
                }
                const gameorder12::NativeDynamicSurface dynamic{exactKey, mesh->indexWindows,
                    mesh->ib.SizeInBytes / uint32_t{sizeof(uint16_t)}, mesh->vb.SizeInBytes / mesh->vb.StrideInBytes};
                if (!dynamic.Matches(entry.dynamic->window))
                {
                    excluded[i] = "stock_dynamic_index_window";
                    continue;
                }
                if (std::memcmp(entry.draw.placement.data(), &object->world, sizeof(object->world)) != 0)
                {
                    excluded[i] = "stock_dynamic_placement";
                    continue;
                }
                StockDraw stock{};
                if (const char* rejected = bindStockTextures(entry, pass->second, stock))
                {
                    excluded[i] = rejected;
                    continue;
                }
                if (FAILED(m_stockForwardPipelines.Resolve(*recording.device, pass->second.pipeline, kAuxInputLayout, stock.binding, m_sceneColorFormat)))
                {
                    excluded[i] = "stock_forward_pso";
                    continue;
                }
                stock.vb = mesh->vb;
                stock.ib = mesh->ib;
                stock.indexCount = entry.dynamic->window.geometry.indexCount;
                stock.firstIndex = entry.dynamic->window.geometry.firstIndex;
                stock.poseBuffer = frameBindings.transforms + uint64_t{object->poseOffset} * sizeof(DirectX::XMFLOAT4X4);
                stock.distortionVertex = pass->second.distortionVertex;
                auto& candidate = native.emplace_back(UINT32_MAX, entry.surface, entry.image,
                    selected.surfaces.size() + stockDraws.size());
                candidate.dynamic = dynamic;
                std::memcpy(candidate.placement.data(), &object->world, sizeof(object->world));
                stockDraws.push_back(stock);
                recoveredCulling += !visible;
                visibleCandidates += visible;
                continue;
            }

            const auto surface = mesh ? mesh->surface : draw->surface;
            const auto material = mesh ? mesh->transparency : draw->transparency;
            if (surface != SurfaceMode::Translucent || material != gameaux12::TransparentMaterial::Water)
            {
                excluded[i] = "registered_color_route_not_water";
                continue;
            }
            const uint32_t descriptor = mesh ? mesh->descriptor : draw->descriptor;
            std::string_view image;
            if (descriptor > 0 && descriptor <= m_textures.size() && m_textures[descriptor - 1].image)
                image = m_textures[descriptor - 1].sceneKey;
            else
            {
                excluded[i] = "selected_material_descriptor_unavailable";
                continue;
            }
            visibleCandidates += visible;
            recoveredCulling += !visible;
            auto& candidate = native.emplace_back(entry.draw.levelVisualId, entry.surface, image, orderedSurfaces.size());
            orderedSurfaces.push_back({draw, mesh, object, surface, material, 0});
            if (mesh)
            {
                candidate.dynamic = gameorder12::NativeDynamicSurface{exactKey, mesh->indexWindows,
                    mesh->ib.SizeInBytes / uint32_t{sizeof(uint16_t)}, mesh->vb.SizeInBytes / mesh->vb.StrideInBytes};
                static_assert(sizeof(object->world) == sizeof(candidate.placement));
                std::memcpy(candidate.placement.data(), &object->world, sizeof(object->world));
            }
            else
                std::memcpy(candidate.placement.data(), draw->world, sizeof(draw->world));
        }

        // Пропуск только при ожидаемой публикации ресурсов поддержанного
        // read-only color pass: для него нет Native fallback, а порядок всех
        // остальных проходов остаётся порядком захвата R4.
        std::vector<gameorder12::SelectedSurface> readySelection;
        std::vector<size_t> readyIndices;
        size_t unavailableDistortionColor = 0;
        size_t unavailableGlassColor = 0;
        for (size_t i = 0; i < selected.surfaces.size(); ++i)
        {
            const auto& surface = selected.surfaces[i];
            const std::string_view unavailable = excluded[i] ? excluded[i] : "";
            const bool awaitingTexture = unavailable == "stock_texture_pending";
            const bool glassPending = surface.surface == gameorder12::Surface::Glass && awaitingTexture;
            const bool distortionPending = surface.dynamic && surface.surface == gameorder12::Surface::StockForward &&
                (awaitingTexture || unavailable == "object_generation_not_published" ||
                    unavailable == "child_geometry_or_pose_not_published");
            if (glassPending || distortionPending)
            {
                const auto pass = selected.stockPasses.find(surface.draw.ordinal);
                if (pass != selected.stockPasses.end() && !pass->second.pipeline.depthWrite &&
                    ((glassPending && gamestockforward12::IsGlass(pass->second.pipeline.family)) ||
                        (distortionPending && gamestockforward12::IsDistortionColor(pass->second.pipeline.family))))
                {
                    if (unavailableDistortionColor + unavailableGlassColor == 0)
                    {
                        readySelection.reserve(selected.surfaces.size() - 1);
                        readyIndices.reserve(selected.surfaces.size() - 1);
                        for (size_t ready = 0; ready < i; ++ready)
                        {
                            readySelection.push_back(selected.surfaces[ready]);
                            readyIndices.push_back(ready);
                        }
                    }
                    if (glassPending)
                        ++unavailableGlassColor;
                    else
                        ++unavailableDistortionColor;
                    continue;
                }
            }
            if (unavailableDistortionColor || unavailableGlassColor)
            {
                readySelection.push_back(surface);
                readyIndices.push_back(i);
            }
        }
        const bool someColorPending = unavailableDistortionColor || unavailableGlassColor;
        const auto orderedSelection = someColorPending ? std::span<const gameorder12::SelectedSurface>(readySelection) :
            std::span<const gameorder12::SelectedSurface>(selected.surfaces);
        uint32_t rejectedEmitter = UINT32_MAX;
        std::vector<gameorder12::ParticleRange> ranges;
        for (size_t i = 0; !joinRejection && i < batches.size();)
        {
            const auto emitter = batches[i].emitter;
            if (emitter >= selected.particles.size())
            {
                joinRejection = "selected_emitter_index";
                rejectedEmitter = emitter;
                break;
            }
            size_t end = i + 1;
            while (end < batches.size() && batches[end].emitter == emitter)
                ++end;
            ranges.push_back({selected.particles[emitter].order, i, end - i});
            i = end;
        }
        gameorder12::RejectedSurface rejection;
        hasVerifiedOrder = !joinRejection && gameorder12::Build(orderedSelection, native, ranges, mixedOrder,
            &joinRejection, gameorder12::StaticMembership::SelectedVisibility, &rejection, batches.size());
        if (hasVerifiedOrder)
            for (const auto& surface : selected.surfaces)
                if (surface.surface != gameorder12::Surface::Water && !surface.dynamic)
                    verifiedStockVisuals.insert(surface.draw.levelVisualId);

        static uint64_t reportedOrderEpoch = 0;
        if ((!hasVerifiedOrder || recoveredCulling || someColorPending) &&
            (reportedOrderEpoch != lighting.levelEpoch || lighting.frame % 120 == 0))
        {
            reportedOrderEpoch = lighting.levelEpoch;
            const auto failedIndex = !someColorPending ? rejection.selected :
                rejection.selected < readyIndices.size() ? readyIndices[rejection.selected] : SIZE_MAX;
            const auto* failed = failedIndex < selected.surfaces.size() ? &selected.surfaces[failedIndex] : nullptr;
            const auto stock = failed ? selected.stockPasses.find(failed->draw.ordinal) : selected.stockPasses.end();
            const auto* window = failed && failed->dynamic ? &failed->dynamic->window : nullptr;
            const bool isStock = stock != selected.stockPasses.end();
            const char* registry = failed ? excluded[failedIndex] : nullptr;
            const auto candidate = std::ranges::find(native, rejection.native, &gameorder12::NativeSurface::index);
            constexpr const char* families[] = {"water", "glass", "stock_forward"};
            Msg("ph_dx12_particles: capture=ready draw=%s reason=mixed_transparency_order batches=%zu "
                "domain=world join_reject=%s frame=%llu session=%llu epoch=%llu scene=%llu "
                "r4_unmatched=%llu selected_surfaces=%zu native_visible_surfaces=%zu indexed_surfaces=%zu "
                "recovered_culling=%zu unavailable_distortion_color=%zu unavailable_glass_color=%zu "
                "selected_emitters=%zu rejected_emitter=%u "
                "object_id=%u object_generation=%llu level_visual=%u child=%u selected_ordinal=%llu phase=%u "
                "family='%s' texture='%s' window=%u first_index=%u index_count=%u vertices=%u "
                "registry='%s' native_candidate=%zu native_texture='%.*s'",
                hasVerifiedOrder ? (someColorPending ? "ordered_pending_color" : "ordered") : "unavailable", batches.size(),
                joinRejection ? joinRejection : "none",
                static_cast<unsigned long long>(lighting.frame),
                static_cast<unsigned long long>(lighting.levelSession), static_cast<unsigned long long>(lighting.levelEpoch),
                static_cast<unsigned long long>(selected.frame.scene), static_cast<unsigned long long>(selected.unmatchedTransparency),
                selected.surfaces.size(), visibleCandidates, native.size(), recoveredCulling,
                unavailableDistortionColor, unavailableGlassColor, selected.particles.size(), rejectedEmitter, rejection.key.objectId,
                static_cast<unsigned long long>(rejection.key.objectGeneration),
                rejection.key.objectId == UINT32_MAX ? rejection.key.part : UINT32_MAX,
                rejection.key.objectId == UINT32_MAX ? UINT32_MAX : rejection.key.part,
                failed ? static_cast<unsigned long long>(failed->draw.ordinal) : 0ull,
                failed ? static_cast<unsigned>(failed->draw.phase) : UINT32_MAX,
                failed ? families[static_cast<unsigned>(failed->surface)] : "-",
                failed ? failed->image.c_str() : "-",
                window ? window->ordinal : isStock ? stock->second.window.ordinal : UINT32_MAX,
                window ? window->geometry.firstIndex : isStock ? stock->second.window.firstIndex : 0u,
                window ? window->geometry.indexCount : isStock ? stock->second.window.indexCount : 0u,
                window ? window->geometry.vertexCount : isStock ? stock->second.window.vertexCount : 0u,
                registry ? registry : "none", rejection.native,
                candidate == native.end() ? 0 : static_cast<int>(candidate->image.size()),
                candidate == native.end() || candidate->image.empty() ? "" : candidate->image.data());
        }
    }

    const gameaux12::ColorGeometryVisibility colorVisibility{cameraVisibility,
        prepared.statics, prepared.objects, usePrepared};
    gameaux12::RecordStaticColorGeometry(std::span<const DrawSource12>(m_draws), colorVisibility,
        [&](const DrawSource12& draw, uint32_t variant)
        {
            ++stats.culled;
            traceStaticDraw(draw, VisualTraceState::Culled);
            if (dumpDraws)
                Msg("ph_cmp: dx12draw id=%u variant=%u state=culled shader_id=%u srv=%u surface='%s'",
                    draw.visualId, variant, draw.shaderId, draw.descriptor,
                    gameaux12::SurfaceModeName(draw.surface));
        },
        [&](const DrawSource12& draw, gameaux12::ColorPacketRoute route)
        {
            if (verifiedStockVisuals.contains(draw.visualId))
                return;
            if (route == gameaux12::ColorPacketRoute::Deferred)
                deferred.push_back({&draw, nullptr, nullptr, draw.surface, draw.transparency, viewDepth(draw.center)});
            else
                drawStatic(draw);
        });

    gameaux12::RecordObjectDetailColorGeometry(sceneGeometry, colorVisibility, objectGeometry,
        std::span<const AuxMesh>(m_auxMeshes), auxStats,
        [&](const AuxMesh& mesh, const gameaux12::ObjectDraw& object, bool deferredDraw)
        {
            if (deferredDraw)
                deferred.push_back({nullptr, &mesh, &object, mesh.surface, mesh.transparency, viewDepth(object.center)});
            else
                drawObjectPart(mesh, object);
        },
        [&](const AuxMesh& mesh, uint32_t meshIndex, uint32_t first, uint32_t count)
        {
            drawMesh(mesh, meshIndex, SurfaceMode::Cutout, first, count, m_pipelineDetail.Get());
        },
        [&](uint32_t next, const DirectX::XMFLOAT4X4& gpuInstance)
        {
            std::memcpy(transformDestination + next * sizeof(gpuInstance), &gpuInstance, sizeof(gpuInstance));
        });

    const auto particleRecordStart = particles ? Clock::now() : Clock::time_point{};
    gameparticle12::RecordedParticles particleRecorded;
    const auto restoreSceneColor = [&](ID3D12RootSignature* root = nullptr)
    {
        bindColorFrame(list, root);
        list->SetGraphicsRootDescriptorTable(6, shadowSrv);
        list->SetGraphicsRootDescriptorTable(kLocalShadowSrvRoot, adaptiveBinding.pageCount ? adaptiveBinding.table : localShadowSrv);
        boundPipeline = nullptr;
        worldIdentity = false;
        if (m_solarProbePipeline)
        {
            list->SetGraphicsRootUnorderedAccessView(kSolarProbeBufferRoot, probeAddress);
            list->SetGraphicsRoot32BitConstants(kSolarProbePixelRoot, 2, disabledSolarPixel, 0);
        }
    };
    if (worldEmissive && FAILED(RecordWorldEmissive(recording, scene, restoreSceneColor,
        limitMaterialView ? 0u : viewMode, auxStats)))
        return Fail(reason, "world emissive geometry recording failed");
    if (particles)
    {
        recording.StampParticles(true, false);
        particleRecorded = m_particleRenderer.Record(*list, particleFrame, true, *textureHeap,
            m_textureDescriptorSize, LiveParticleTextures(), &logicalViewProjection._11, threshold);
        if (particleRecorded.draws)
        {
            recording.StampParticles(true, true);
            restoreSceneColor();
        }
    }
    double particleRecordMs = particles ? Ms(particleRecordStart) : 0.0;
    std::vector<gamedistortion12::Renderer::Binding> distortionBindings;
    if (hasDistortion && recording.color && recording.depth)
    {
        distortionBindings = ResolveDistortion(*distortion, extras, validExtras ? frameBindings.transforms : 0);
        if (!distortionBindings.empty())
        {
            const HRESULT hr = m_distortion.Prepare(*recording.device, frameSlot, *recording.color,
                *recording.depth, *distortion);
            if (SUCCEEDED(hr))
                m_distortion.SaveOpaqueDepth(*list, frameSlot, *recording.depth);
            else
            {
                if (FAILED(recording.device->GetDeviceRemovedReason()))
                    return Fail(reason, "distortion device removed");
                if (lighting.frame % 120 == 0)
                    Msg("ph_dx12_distortion: state=unavailable prepare_hr=0x%08X", static_cast<unsigned>(hr));
                distortionBindings.clear();
            }
        }
    }
    recording.StampOpaqueEnd();
    if (sun.solarProbe)
    {
        recording.EndSolarProbe({sun.session, sun.epoch, sun.generation, sun.frame});
        list->SetGraphicsRoot32BitConstants(kSolarProbePixelRoot, 2, disabledSolarPixel, 0);
    }
    gameaux12::SortDeferredDraws(deferred, gameaux12::TransparencyEnabled());
    D3D12_GPU_DESCRIPTOR_HANDLE waterViews{};
    D3D12_GPU_DESCRIPTOR_HANDLE waterSurfaceViews{};
    const auto linearSurfaceTexture = [&](const char* name) -> gamewater12::SurfaceTexture
    {
        const auto found = m_textureKeys.find(name);
        if (found != m_textureKeys.end() && found->second < m_textures.size())
        {
            const auto& texture = m_textures[found->second];
            if (texture.image && texture.image->GetDesc().DepthOrArraySize == 1)
                return {texture.image.Get(), texture.srvFormat};
        }
        return {};
    };
    bool distortionResident = false;
    const auto beginWater = [&]()
    {
        if (waterPass)
            return;
        const auto copyStart = Clock::now();
        if (!waterViews.ptr)
        {
            const uint32_t slotDescriptor = kNullWaterDescriptor + kWaterSrvCount * (1 + frameSlot);
            const auto& normal = m_textures[normalTexture->second];
            waterViews = gamewater12::PublishSectionViews(recording, *textureHeap, m_textureDescriptorSize,
                slotDescriptor, *normal.image.Get(), normal.srvFormat);
            const auto ripples = water.weather.w > 0.0f ?
                linearSurfaceTexture(gamewater12::WaterRainRipple) : gamewater12::SurfaceTexture{};
            const auto distortion = linearSurfaceTexture(gamewater12::WaterDistortion);
            distortionResident = distortion.resource != nullptr;
            waterSurfaceViews = gamewater12::PublishSurfaceViews(*recording.device, *textureHeap, m_textureDescriptorSize,
                kWaterSurfaceFirst + gamewater12::SurfaceTextureCount * frameSlot, {ripples, distortion});
        }
        gamewater12::BeginSection(recording, waterViews);
        list->SetGraphicsRootDescriptorTable(gamewater12::SceneRainTable, waterSurfaceViews);
        const gamesky12::Frame missingSky{};
        const auto& environment = sky ? *sky : missingSky;
        gamewater12::BindEnvironment(*list, *textureHeap, m_textureDescriptorSize, environment.descriptors,
            environment.rotation, environment.weatherWeight, kNullWaterCubeDescriptor, distortionResident);
        waterPass = true;
        ++stats.sceneCopies;
        stats.waterCpuMs += Ms(copyStart);
    };
    const auto endWater = [&]()
    {
        if (!waterPass)
            return;
        const auto endStart = Clock::now();
        gamewater12::EndSection(recording, nullWaterSrv);
        waterPass = false;
        stats.waterCpuMs += Ms(endStart);
    };
    const auto drawPuddles = [&]()
    {
        if (!waterAvailable || !m_pipelinePuddle || water.wetness <= 0.0f)
            return;
        for (const auto& puddle : m_puddles)
        {
            if (!FiniteMatrix(puddle.world) || !std::isfinite(puddle.height) ||
                !std::isfinite(puddle.radius) || puddle.radius <= 0.0f)
                continue;
            const float center[] = {puddle.world._41, puddle.world._42, puddle.world._43};
            const float distance = std::hypot(center[0] - cameraPosition[0],
                center[1] - cameraPosition[1], center[2] - cameraPosition[2]);
            if (distance > 150.0f || (cull && !SphereInside(planes, center, puddle.radius)))
                continue;
            beginWater();
            if (stats.puddleDraws == 0)
            {
                list->SetPipelineState(m_pipelinePuddle.Get());
                bindMaterial(kNullDescriptor, 0, SurfaceMode::Translucent, false,
                             gameaux12::TransparentMaterial::None);
                list->SetGraphicsRoot32BitConstant(2, kAdvancedWater | kPuddleMaterial, 0);
            }
            const auto puddleStart = Clock::now();
            list->SetGraphicsRoot32BitConstants(3, 16, &puddle.world, 0);
            const uint32_t geometry[] = {0, 0, 0, std::bit_cast<uint32_t>(water.wetness * puddle.height)};
            list->SetGraphicsRoot32BitConstants(5, 4, geometry, 0);
            list->DrawInstanced(6, 1, 0, 0);
            ++stats.puddleDraws;
            stats.waterCpuMs += Ms(puddleStart);
        }
        if (stats.puddleDraws != 0)
        {
            worldIdentity = false;
            boundPipeline = nullptr;
        }
    };
    bool drewPuddlePass = false;
    uint32_t recordedStock = 0;
    const auto recordDeferred = [&](const DeferredDraw& entry, const gameaux12::IndexWindow* selected = nullptr)
    {
        // Для выбранного стекла требуется полный набор привязок model_env_lq.
        // В кадре без снимка R4 остаётся прежняя прозрачность Native.
        if (stockSubmissions && entry.transparency == gameaux12::TransparentMaterial::Glass)
            return;
        if (!drewPuddlePass && entry.surface == SurfaceMode::Translucent)
        {
            drawPuddles();
            drewPuddlePass = true;
        }
        if (waterAvailable && gamewater12::WaterEnabled() &&
            entry.surface == SurfaceMode::Translucent && entry.transparency == gameaux12::TransparentMaterial::Water)
        {
            beginWater();
            ++stats.waterDraws;
        }
        else
            endWater();

        const auto transparentDrawStart = waterPass ? Clock::now() : Clock::time_point{};
        if (entry.draw != nullptr)
            drawStatic(*entry.draw);
        else
            drawObjectPart(*entry.mesh, *entry.object, selected);
        if (waterPass)
            stats.waterCpuMs += Ms(transparentDrawStart);
    };
    bool particleDepthViewWritten = false;
    const auto recordTransparentParticles = [&](size_t first, size_t count, bool timed, bool restore)
    {
        endWater();
        uint32_t depthDescriptor = 0;
        if (worldSoft)
        {
            depthDescriptor = kSoftParticleDepthFirst + frameSlot;
            if (!particleDepthViewWritten)
            {
                auto cpu = textureHeap->GetCPUDescriptorHandleForHeapStart();
                cpu.ptr += static_cast<SIZE_T>(depthDescriptor) * m_textureDescriptorSize;
                D3D12_SHADER_RESOURCE_VIEW_DESC view{};
                view.Format = DXGI_FORMAT_R32_FLOAT;
                view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
                view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
                view.Texture2D.MipLevels = 1;
                recording.device->CreateShaderResourceView(recording.depth, &view, cpu);
                particleDepthViewWritten = true;
            }
            recording.SetParticleDepthSampling(true);
        }
        const auto start = Clock::now();
        if (timed)
            recording.StampParticles(false, false);
        const auto result = m_particleRenderer.Record(*list, particleFrame, false, *textureHeap,
            m_textureDescriptorSize, LiveParticleTextures(), &logicalViewProjection._11, threshold, worldSoft, depthDescriptor,
            first, count);
        if (worldSoft)
            recording.SetParticleDepthSampling(false);
        if (result.draws && timed)
            recording.StampParticles(false, true);
        if (result.draws && restore)
            restoreSceneColor();
        particleRecordMs += Ms(start);
        particleRecorded.draws += result.draws;
        particleRecorded.quads += result.quads;
    };
    if (hasVerifiedOrder)
    {
        if (worldSoft && kSoftParticleDepthFirst + frameSlot >= m_screenDescriptorFirst)
            return Fail(reason, "soft particle depth descriptor range");
        for (const auto& entry : deferred)
            if (entry.surface != SurfaceMode::Translucent)
                recordDeferred(entry);
        // R4 render_forward рисует ordered level.puddles до проходов
        // r_dsgraph_render_graph(1) и r_dsgraph_render_sorted.
        drawPuddles();
        drewPuddlePass = true;
        for (const auto& step : mixedOrder)
        {
            if (step.particles)
                recordTransparentParticles(step.first, step.count, false, true);
            else if (step.first < orderedSurfaces.size())
                recordDeferred(orderedSurfaces[step.first], step.indexWindow ? &*step.indexWindow : nullptr);
            else
            {
                endWater();
                const auto& stock = stockDraws[step.first - stockSubmissions->surfaces.size()];
                if (!gamestockforward12::Record(*list, stock, stockSubmissions->stockConstants,
                    heapGpu, m_textureDescriptorSize))
                    return Fail(reason, "stock forward recording rejected a prepared binding");
                ++recordedStock;
                ++stats.draws;
                CountSurfaceDraw(stats.surfaces, SurfaceMode::Translucent);
                restoreSceneColor();
            }
        }
    }
    else
        for (const auto& entry : deferred)
            recordDeferred(entry);
    if (!drewPuddlePass)
        drawPuddles();
    endWater();
    if (particles)
    {
        if (!worldSoft && !particleFrame.plan.batches.empty())
            recordTransparentParticles(0, SIZE_MAX, true, false);
        uint32_t eligible = 0;
        for (const auto& batch : particleFrame.plan.batches)
            eligible += batch.indexCount / 6;
        stats.draws += particleRecorded.draws;
        stats.particleDraws = particleRecorded.draws;
        stats.particleEligibleQuads = eligible;
        stats.particleRecordedQuads = particleRecorded.quads;
        if (lighting.frame % 120 == 0 || particles->counts.budget || particles->counts.truncatedQuads)
            Msg("ph_dx12_particles: frame=%llu source_quads=%llu truncated=%llu budget=%u captured=%zu "
                "eligible=%u unresolved=%u emitters=%zu batches=%zu recorded_quads=%u recorded_draws=%u "
                "stock_selected=%zu stock_ready=%zu stock_recorded=%u capture_ms=%.4f prepare_ms=%.4f record_ms=%.4f",
                static_cast<unsigned long long>(lighting.frame),
                static_cast<unsigned long long>(particles->counts.sourceQuads),
                static_cast<unsigned long long>(particles->counts.truncatedQuads), particles->counts.budget,
                particles->geometry.indices.size() / 6, eligible, particleFrame.plan.unresolvedQuads,
                particles->keys.size(), particleFrame.plan.batches.size(), particleRecorded.quads, particleRecorded.draws,
                stockSubmissions ? stockSubmissions->stockPasses.size() : size_t{0}, stockDraws.size(), recordedStock,
                particles->captureMs, particles->prepareMs, particleRecordMs);
    }
    size_t distortionRecorded = 0;
    if (!distortionBindings.empty())
    {
        distortionRecorded = m_distortion.Record(*list, frameSlot, *recording.color, recording.rtv,
            recording.dsv, *textureHeap, *distortion, distortionBindings);
        list->OMSetRenderTargets(1, &recording.rtv, FALSE, &recording.dsv);
        restoreSceneColor();
    }
    if (distortion && distortion->selected && lighting.frame % 120 == 0)
        Msg("ph_dx12_distortion: frame=%llu selected=%zu unsupported=%zu hud=%zu empty=%zu compatible=%zu recorded=%zu",
            static_cast<unsigned long long>(lighting.frame), distortion->selected, distortion->unsupported,
            distortion->hud, distortion->empty, distortion->draws.size(), distortionRecorded);
    const auto recordHudMuzzle = [&]()
    {
        if (hudParticleFrame.plan.batches.empty())
            return true;
        gameparticle12::RecordedParticles muzzle{};
        if (FAILED(RecordHudParticles(recording, *particles, hudParticleFrame, HudParticleDepthFirst() + 2 * frameSlot, muzzle)))
            return false;
        stats.draws += muzzle.draws;
        stats.particleDraws += muzzle.draws;
        stats.particleRecordedQuads += muzzle.quads;
        for (const auto& batch : hudParticleFrame.plan.batches)
            stats.particleEligibleQuads += batch.indexCount / 6;
        return true;
    };
    if (validExtras && !extras.hudObjects.empty() && FiniteMatrix(extras.hudViewProjection) &&
        recording.BeginHudDepth())
    {
        // Пишем в отдельный диапазон текущего fence-protected frame slot.
        auto hudConstants = constants;
        hudConstants.viewProjection = Transpose(extras.hudViewProjection);
        hudConstants.clusterGrid[2] = 0;
        hudConstants.fogInverseRange = 0.0f;
        hudConstants.diagnosticLight[0] = 0;
        bool contactReady = m_hudContactPrepass && m_hudContactShaded && hudConstants.lightingFlags[0] != 0;
        if (contactReady)
        {
            using namespace DirectX;
            XMStoreFloat4x4(&hudConstants.inverseViewProjection,
                XMMatrixTranspose(XMMatrixInverse(nullptr, XMLoadFloat4x4(&extras.hudViewProjection))));
            contactReady = FiniteMatrix(hudConstants.inverseViewProjection);
        }
        std::memcpy(frameDestination + kHudConstantsOffset, &hudConstants, sizeof(hudConstants));
        HudDrawBindings hudBindings{frameBindings, probeAddress, shadowSrv,
            adaptiveBinding.pageCount ? adaptiveBinding.table : localShadowSrv, nullWaterSrv,
            nullTerrainSrv, limitMaterialView ? 0u : viewMode, threshold, !alphaTestDisabled};
        hudBindings.frame.frame += kHudConstantsOffset;
        uint32_t unresolved = 0;
        const auto deviceFrame = static_cast<uint32_t>(lighting.frame);
        if (contactReady)
        {
            static_assert(gamehud12::kContactDepthTableSize == kWaterSrvCount);
            const uint32_t first = HudContactDepthFirst() + gamehud12::kContactDepthTableSize * frameSlot;
            auto* coverage = first + gamehud12::kContactDepthTableSize <= m_screenDescriptorFirst ?
                recording.BeginHudContactDepth() : nullptr;
            contactReady = coverage != nullptr;
            if (coverage)
            {
                if (FAILED(RecordHudParts(recording, extras, hudEmissive, deviceFrame,
                    hudBindings, true, false, auxStats, unresolved)))
                {
                    recording.EndHudDepth();
                    return Fail(reason, "HUD coverage geometry recording failed");
                }
                recording.SampleHudContactDepth(true);
                // NativeFrame проверил fence текущего слота перед записью.
                auto cpu = textureHeap->GetCPUDescriptorHandleForHeapStart();
                cpu.ptr += static_cast<SIZE_T>(first) * m_textureDescriptorSize;
                D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
                srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
                srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
                srv.Format = DXGI_FORMAT_R32_FLOAT;
                srv.Texture2D.MipLevels = 1;
                for (unsigned i = 0; i < gamehud12::kContactDepthTableSize; ++i)
                {
                    recording.device->CreateShaderResourceView(
                        i == gamehud12::kContactDepthTableOffset ? coverage : nullptr, &srv, cpu);
                    cpu.ptr += m_textureDescriptorSize;
                }
                hudBindings.water = {heapGpu.ptr + static_cast<UINT64>(first) * m_textureDescriptorSize};
            }
        }
        const auto hudDraw = RecordHudParts(recording, extras, hudEmissive, deviceFrame,
            hudBindings, false, contactReady, auxStats, unresolved);
        if (contactReady)
        {
            list->SetGraphicsRootDescriptorTable(7, nullWaterSrv);
            recording.SampleHudContactDepth(false);
        }
        if (FAILED(hudDraw))
        {
            recording.EndHudDepth();
            return Fail(reason, "HUD color geometry recording failed");
        }
        if (!recordHudMuzzle())
        {
            recording.EndHudDepth();
            return Fail(reason, "HUD particle depth recording failed");
        }
        HRESULT itemUi = S_FALSE;
        if (auxStats.hudDraws && gameui12::Enabled() && FiniteMatrix(extras.itemViewProjection) &&
            g_hud && g_hud->RenderActiveItemUIQuery())
            itemUi = m_screenRenderer.Render(*this, recording, LevelEpoch(), lighting.frame + 1, g_hud,
                [](void* hud) { static_cast<CCustomHUD*>(hud)->RenderActiveItemUI(); },
                &extras.itemViewProjection);
        recording.EndHudDepth();
        restoreSceneColor();
        const D3D12_RECT sceneScissor{0, 0, static_cast<LONG>(recording.width), static_cast<LONG>(recording.height)};
        list->RSSetScissorRects(1, &sceneScissor);
        list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        if (lighting.frame % 120 == 0)
            Msg("ph_dx12_hud: recorded_parts=%u unresolved_parts=%u selflight=%u selflight_rejected=%u contact=%d item_ui_hr=0x%08X",
                auxStats.hudDraws, unresolved, auxStats.hudSelflightDraws, auxStats.hudSelflightRejected,
                contactReady ? 1 : 0, static_cast<unsigned>(itemUi));
        if (FAILED(itemUi))
            return Fail(reason, "active item UI recording failed");
    }
    else if (!hudParticleFrame.plan.batches.empty())
    {
        if (!recording.BeginHudDepth())
            return Fail(reason, "HUD particle pass missing depth target");
        const bool recorded = recordHudMuzzle();
        recording.EndHudDepth();
        restoreSceneColor();
        if (!recorded)
            return Fail(reason, "HUD particle depth recording failed");
    }
    stats.record_ms = Ms(recordStart);
    stats.sceneCpuMs = (std::max)(0.0, stats.record_ms - shadowRecordMs - stats.waterCpuMs);
    if (inspectFrame)
    {
        const auto counts = gameaux12::DescribePreparedGeometry(prepared, usePrepared);
        size_t invalidRanges = 0, unresolvedParts = 0;
        for (const auto& object : sceneGeometry.objects)
        {
            const auto parts = objectGeometry.Parts(object);
            if (!parts)
            {
                ++invalidRanges;
                continue;
            }
            for (const uint32_t handle : *parts)
                unresolvedParts += objectGeometry.Resolve(handle, object) == nullptr;
        }
        const auto& identity = sceneGeometry.identity;
        Msg("ph_dx12_render_frame: frame=%llu session=%llu epoch=%llu generation=%llu slot=%u extras_valid=%d "
            "prepare=%s prepared=%d shadow_seeds=%d mask_static=%zu mask_object=%zu packets_static_shadow=%zu packets_object_shadow=%zu "
            "static_draws=%u rigid_draws=%u skinned_draws=%u detail_draws=%u detail_instances=%u "
            "invalid_object_ranges=%zu unresolved_parts=%zu detail_missing_material=%u detail_capacity_rejections=%u "
            "material_descriptors=%u transform_capacity=%u prep_ms=%.6f record_ms=%.6f",
            static_cast<unsigned long long>(identity.frame), static_cast<unsigned long long>(identity.session),
            static_cast<unsigned long long>(identity.epoch), static_cast<unsigned long long>(identity.generation),
            frameSlot, validExtras ? 1 : 0, stats.grMode, usePrepared ? 1 : 0, stats.casterPreparationActive ? 1 : 0,
            counts.visibleStatics, counts.visibleObjects, counts.staticCasterPackets, counts.objectCasterPackets,
            stats.draws, auxStats.rigidDraws, auxStats.animatedDraws, auxStats.detailDraws, auxStats.detailSubmitted,
            invalidRanges, unresolvedParts, auxStats.detailMissingMaterial, auxStats.detailBudget,
            textureHeap->GetDesc().NumDescriptors, static_cast<unsigned>(gameaux12::kMaxFrameTransforms),
            stats.cull_ms, stats.record_ms);
        const auto traceMaterials = [&](const char* geometry, const SurfaceStats& surfaces) {
            Msg("ph_dx12_render_material: frame=%llu geometry=%s opaque=%u cutout=%u overlay_opaque=%u overlay_cutout=%u "
                "overlay_blend=%u overlay_multiply=%u translucent=%u",
                static_cast<unsigned long long>(identity.frame), geometry, surfaces.opaque, surfaces.cutout,
                surfaces.overlayOpaque, surfaces.overlayCutout, surfaces.overlayBlend, surfaces.overlayMultiply,
                surfaces.translucent);
        };
        traceMaterials("static", stats.surfaces);
        traceMaterials("objects", auxStats.surfaces);
        if (stats.sceneCopies != 0)
            recording.TraceWaterGraph(identity.frame);
    }
    if (dumpDraws)
        ++compareDumpFrames;
    if (stats.draws == 0 && !m_limitLogged)
    {
        m_limitLogged = true;
        Msg("ph_dx12_f41: no visible static draws total=%u cull=%d",
            stats.total, cull ? 1 : 0);
    }
    return true;
}

void GameDx12StaticScene12::OnLevelTeardown(uint64_t nextEpoch)
{
    if (m_gpuUnknown)
        return;
    m_loaded = false;
    m_uploadConfirmed = false;
    m_passRecorded = false;
    m_passSubmitted = false;
    m_levelSession = 0;
    m_levelEpoch = nextEpoch;
    ReleaseGpu();
}

void GameDx12StaticScene12::OnDeviceReset(uint64_t nextEpoch)
{
    if (GpuCompletionUnknown())
        return;
    // Bridge вызывает это после Drain. Меняется размер окна/R4,
    // D3D12 device и level resources остаются теми же.
    m_levelEpoch = nextEpoch;
}

void GameDx12StaticScene12::ReleaseGpu()
{
    m_stockForwardPipelines.Reset();
    m_forwardVisualIndices.clear();
    m_legacySky.Reset();
    m_legacySkyRetry.clear();
    m_particleRenderer.Reset();
    m_distortion.Reset();
    m_particleTransfers = {};
    m_particleBindingTierDevice = nullptr;
    m_particleStockNamesScratch.clear();
    m_particleSeenNamesScratch.clear();
    m_particleBindingsScratch.clear();
    m_particleResidentBytes = 0;
    m_draws.clear();
    m_shadowCasters = {};
    for (auto& pool : m_vertexPools)
        pool.resource.Reset();
    m_vertexPools.clear();
    for (auto& pool : m_indexPools)
        pool.resource.Reset();
    m_indexPools.clear();
    for (auto& texture : m_textures)
    {
        texture.image.Reset();
        texture.upload.Reset();
    }
    m_textures.clear();
    std::erase_if(m_textureKeys, [](const auto& entry) { return !entry.first.starts_with('\n'); });
    m_auxGeometry.clear();
    m_auxMeshes.clear();
    m_auxResources = {};
    m_copyStaging.Reset();
    if (m_frameTransformsMapped != nullptr && m_frameTransforms != nullptr)
        m_frameTransforms->Unmap(0, nullptr);
    m_frameTransformsMapped = nullptr;
    m_frameTransforms.Reset();
    if (m_frameConstantsMapped != nullptr && m_frameConstants != nullptr)
        m_frameConstants->Unmap(0, nullptr);
    m_frameConstantsMapped = nullptr;
    m_frameConstants.Reset();
    for (auto& upload : m_localLightUploads) upload.Reset();
    for (auto& upload : m_detailShadowUploads) upload.Reset();
    for (auto& upload : m_localProjectionUploads) upload.Reset();
    for (auto& upload : m_clusterGridUploads) upload.Reset();
    for (auto& upload : m_clusterIndexUploads) upload.Reset();
    m_sunShadow.Reset();
    m_sunShadowDsv.Reset();
    m_localShadow.Reset();
    m_localShadowDsv.Reset();
    m_localShadowSlices = 0;
    m_localShadowBytes = 0;
    m_localShadowAllocation = {};
    m_shadowPipelines = {};
    m_sunBiasPipelines = {};
    m_shadowDescriptors.reset();
    m_adaptiveShadows.reset();
    if (!m_screenDescriptorCount)
        m_textureHeap.Reset();
    m_pipelineUv24.Reset();
    m_pipelineUv24Cutout.Reset();
    m_pipelineClassicCutout.Reset();
    m_pipelineSkeletal.Reset();
    m_hudContactPrepass.Reset();
    m_hudContactShaded.Reset();
    for (auto& pair : m_hudMaterialPsos)
        for (auto& pipeline : pair)
            pipeline.Reset();
    for (auto& pipeline : m_hudMaterialCoveragePsos)
        pipeline.Reset();
    m_hudSelflight.Reset();
    m_pipelineDetail.Reset();
    m_pipelinePuddle.Reset();
    for (auto& pipeline : m_waterPipelines)
        pipeline.Reset();
    m_puddles.clear();
    m_deferredPipelines = {};
    m_pipelineState.Reset();
    m_rootSignature.Reset();
    m_loaded = false;
}

void GameDx12StaticScene12::QuarantineGpu() noexcept
{
    m_stockForwardPipelines.Quarantine();
    m_legacySky.Quarantine();
    m_particleRenderer.Quarantine();
    m_distortion.Quarantine();
    m_particleTransfers = {};
    m_particleBindingTierDevice = nullptr;
    m_particleStockNamesScratch.clear();
    m_particleSeenNamesScratch.clear();
    m_particleBindingsScratch.clear();
    m_quarantined = true;
    m_loaded = false;
    // Ресурсы не освобождаются: их последнее использование не подтверждено.
    // Сырые указатели сохраняются в process-lifetime карантине, поэтому
    // декструкторы ComPtr не вызывают Release и объекты живут до exit.
    g_staticQuarantine.occupied = true;
    const auto park = [](IUnknown*& slot, IUnknown* object) noexcept
    {
        if (slot == nullptr)
            slot = object;
    };
    for (auto& pool : m_vertexPools)
    {
        if (g_staticQuarantine.bufferCount < kQuarantineBuffers)
            park(g_staticQuarantine.buffers[g_staticQuarantine.bufferCount++],
                 pool.resource.Detach());
        else
            pool.resource.Detach();
    }
    for (auto& pool : m_indexPools)
    {
        if (g_staticQuarantine.bufferCount < kQuarantineBuffers)
            park(g_staticQuarantine.buffers[g_staticQuarantine.bufferCount++],
                 pool.resource.Detach());
        else
            pool.resource.Detach();
    }
    for (auto& texture : m_textures)
    {
        if (g_staticQuarantine.textureCount < kQuarantineTextures)
            park(g_staticQuarantine.textures[g_staticQuarantine.textureCount++],
                 texture.image.Detach());
        else
            texture.image.Detach();
        texture.upload.Detach();
    }
    for (auto& geometry : m_auxGeometry)
        geometry.Detach();
    m_copyStaging.Detach();
    m_frameTransforms.Detach();
    for (auto& upload : m_detailShadowUploads) upload.Quarantine();
    m_frameTransformsMapped = nullptr;
    m_pipelineSkeletal.Detach();
    m_hudContactPrepass.Detach();
    m_hudContactShaded.Detach();
    for (auto& pair : m_hudMaterialPsos)
        for (auto& pipeline : pair)
            pipeline.Detach();
    for (auto& pipeline : m_hudMaterialCoveragePsos)
        pipeline.Detach();
    m_hudSelflight.Quarantine();
    m_pipelineClassicCutout.Detach();
    m_pipelineUv24Cutout.Detach();
    m_pipelineDetail.Detach();
    m_pipelinePuddle.Detach();
    for (auto& pipeline : m_waterPipelines)
        pipeline.Detach();
    m_puddles.clear();
    m_sunShadow.Detach();
    m_sunShadowDsv.Detach();
    m_localShadow.Detach();
    m_localShadowDsv.Detach();
    for (auto* pipelines : {&m_shadowPipelines, &m_sunBiasPipelines})
    {
        for (auto& pipeline : pipelines->statics)
            pipeline.Detach();
        pipelines->aux.Detach();
    }
    for (auto& pipelines : m_deferredPipelines)
        for (auto& pipeline : pipelines.states)
            pipeline.Detach();
    m_textureKeys.clear();
    m_auxGeometry.clear();
    m_auxMeshes.clear();
    if (m_frameConstantsMapped != nullptr && m_frameConstants != nullptr)
        m_frameConstants->Unmap(0, nullptr);
    m_frameConstantsMapped = nullptr;
    park(g_staticQuarantine.constants, m_frameConstants.Detach());
    for (auto& upload : m_localLightUploads) upload.Quarantine();
    for (auto& upload : m_localProjectionUploads) upload.Quarantine();
    for (auto& upload : m_clusterGridUploads) upload.Quarantine();
    for (auto& upload : m_clusterIndexUploads) upload.Quarantine();
    if (m_shadowDescriptors)
    {
        m_shadowDescriptors->Quarantine();
        m_shadowDescriptors.reset();
    }
    if (m_adaptiveShadows)
    {
        m_adaptiveShadows->Quarantine();
        m_adaptiveShadows.reset();
    }
    park(g_staticQuarantine.heap, m_textureHeap.Detach());
    for (auto& texture : m_screenTextures)
    {
        // Unknown completion, как у particle и shadow uploads.
        texture.image.Detach();
        texture.upload.Detach();
    }
    m_screenTextures.clear();
    m_screenSources.clear();
    m_screenMoviePending.clear();
    m_screenMovieActive = {};
    m_screenRenderer.Quarantine();
    park(g_staticQuarantine.pipelineState, m_pipelineState.Detach());
    if (g_staticQuarantine.pipelineState != nullptr)
        m_pipelineUv24.Detach();
    park(g_staticQuarantine.rootSignature, m_rootSignature.Detach());
    m_draws.clear();
    m_shadowCasters = {};
    m_vertexPools.clear();
    m_indexPools.clear();
    m_textures.clear();
}

void GameDx12StaticScene12::Shutdown(bool gpuCompletionConfirmed)
{
    if (gpuCompletionConfirmed && !m_gpuUnknown)
    {
        ReleaseGpu();
        m_screenTextures.clear();
        m_screenSources.clear();
        m_screenMoviePending.clear();
        m_screenMovieActive = {};
        m_screenRenderer.Reset();
        m_screenTransfers = {};
        m_screenDescriptorFirst = m_screenDescriptorCount = 0;
        m_textureKeys.clear();
        m_textureHeap.Reset();
        return;
    }
    QuarantineGpu();
}

void GameDx12StaticScene12_ResolveMaterials(
    std::span<const uint8_t> levelBytes, const xraylevel12::LevelPools& pools,
    std::vector<std::string>& uniqueTextureNames,
    std::vector<GameDx12StaticMaterial12>& materials)
{
    uniqueTextureNames.clear();
    materials.assign(pools.visuals.size(), GameDx12StaticMaterial12{});

    // Один и тот же shader_id встречается у тысяч визуалов, поэтому запись
    // level-шейдера разбирается один раз, а не на каждый visual.
    struct Binding12
    {
        GameDx12StaticMaterial12 material;
        bool emptyRecord = false;
        bool malformedRecord = false;
    };
    std::unordered_map<uint32_t, Binding12> bindings;
    std::unordered_map<std::string, uint32_t> textureIndex;
    const auto registerTexture = [&](const std::string& name)
    {
        if (name.empty())
            return GameDx12StaticMaterial12::kNoTexture;
        const auto [found, inserted] = textureIndex.emplace(name, static_cast<uint32_t>(uniqueTextureNames.size()));
        if (inserted)
            uniqueTextureNames.push_back(name);
        return found->second;
    };

    const auto resolve = [&](std::string_view shader, std::string_view textures)
    {
        GameDx12StaticMaterial12 material;
        const bool transparencyEnabled = gameaux12::TransparencyEnabled();
        const auto stock = gameaux12::ResolveStockMaterial(gameaux12::CanonicalShaderName(shader), transparencyEnabled);
        material.surface = stock.baseSurface;
        material.transparency = stock.transparency;
        static const bool sourceAlphaTest = []
        {
            const char* disabled = std::getenv("OGSR_DX12_GAME_SOURCE_ALPHA_TEST");
            return !disabled || std::strcmp(disabled, "0") != 0;
        }();
        if (!shader.empty() && shader.size() < 256)
        {
            const std::string sourceShader(shader);
            bool blended = false;
            if (transparencyEnabled && material.surface == SurfaceMode::Auto &&
                GameDx12UsesR4ForwardGlassBase(sourceShader.c_str()))
            {
                material.surface = SurfaceMode::Translucent;
                material.transparency = gameaux12::ClassifySelectedTransparency(true, "model_env_lq");
            }
            else if (sourceAlphaTest && GameDx12ReadR4TreeAlphaSource(sourceShader.c_str(), blended))
                material.surface = blended ? SurfaceMode::Cutout : SurfaceMode::Opaque;
            else if (sourceAlphaTest && material.surface == SurfaceMode::Auto &&
                GameDx12ReadR4DeferredAlphaSource(sourceShader.c_str(), blended))
            {
                if (blended)
                    material.checkAlphaCoverage = true;
                else
                    material.surface = SurfaceMode::Cutout;
            }
        }

        // R4 uber_deffer включает USE_LM_HEMI для третьей текстуры lmap*.
        // У таких материалов NORMAL.w не является источником hemi основного прохода.
        const auto firstComma = textures.find(',');
        if (firstComma != textures.npos)
        {
            const auto nextTextures = textures.substr(firstComma + 1);
            const auto secondComma = nextTextures.find(',');
            if (secondComma != nextTextures.npos)
            {
                const auto hemiName = gameaux12::CanonicalBaseTextureName(nextTextures.substr(secondComma + 1));
                material.usesHemiLightmap = hemiName.starts_with("lmap");
                if (material.usesHemiLightmap)
                    material.hemiTextureIndex = registerTexture(hemiName);
            }
        }
        material.wallmarkClamp = gameaux12::UsesWallmarkClamp(shader);
        if (material.surface != SurfaceMode::Unsupported)
        {
            const std::string texture = gameaux12::SurfaceBaseTextureName(stock, textures);
            material.textureIndex = registerTexture(texture);
            static const bool terrainDetail = []
            {
                const char* value = std::getenv("OGSR_DX12_GAME_TERRAIN_DETAIL");
                return value == nullptr || std::strcmp(value, "0") != 0;
            }();
            if (!texture.empty() && !shader.empty() && shader.size() < 256)
            {
                std::array<std::string, 4> names;
                float scale = 0.0f;
                const std::string sourceShader(shader);
                if (GameDx12ReadR4TerrainSource(sourceShader.c_str(), texture.c_str(), names, scale))
                {
                    material.terrainBaseHemi = true;
                    if (!terrainDetail)
                        return material;
                    material.terrainScale = scale;
                    material.terrainTextures[0] = registerTexture(
                        gameaux12::CanonicalBaseTextureName(texture + "_mask"));
                    for (size_t i = 0; i < names.size(); ++i)
                        material.terrainTextures[i + 1] =
                            registerTexture(gameaux12::CanonicalBaseTextureName(names[i]));
                }
            }
        }
        return material;
    };

    uint32_t withTexture = 0;
    uint32_t withoutRecord = 0;
    uint32_t withoutSlash = 0;
    const auto& selected = R1VisualSelection();
    for (size_t index = 0; index < pools.visuals.size(); ++index)
    {
        const auto& visual = pools.visuals[index];
        if (R1VisualTraceSlot(selected, visual.id) != UINT8_MAX)
        {
            const bool hasOverride = !visual.shader_override.empty();
            const auto record = hasOverride ? std::string_view{} :
                xraylevel12::FindShaderBinding(levelBytes, visual.shader_id);
            const size_t slash = record.find('/');
            const std::string_view shader = hasOverride ? std::string_view(visual.shader_override) :
                record.substr(0, slash);
            const std::string_view textureList = hasOverride ? std::string_view(visual.texture_override) :
                slash == record.npos ? std::string_view{} : record.substr(slash + 1);
            const auto baseTexture = textureList.substr(0, textureList.find(','));
            Msg("ph_dx12_f43_r1: static visual_id=%u type=%u state=source shader_id=%u "
                "binding='%s' shader='%.*s' source_texture='%.*s' "
                "swi=%d swi_id=%u world=%d",
                visual.id, static_cast<unsigned>(visual.type), visual.shader_id,
                hasOverride ? "ogf_texture" : "level_shaders",
                static_cast<int>((std::min)(shader.size(), size_t{255})), shader.empty() ? "" : shader.data(),
                static_cast<int>((std::min)(baseTexture.size(), size_t{255})),
                baseTexture.empty() ? "" : baseTexture.data(),
                visual.has_swi ? 1 : 0, visual.swi_id, visual.has_world ? 1 : 0);
            Msg("ph_dx12_f43e: geometry visual=%u class=static type=%u drawable=%d "
                "vb=%u base=%u count=%u ib=%u start=%u count=%u "
                "lod_swi=%d swi_id=%u world=[%.5f %.5f %.5f %.5f; "
                "%.5f %.5f %.5f %.5f; %.5f %.5f %.5f %.5f; %.5f %.5f %.5f %.5f]",
                visual.id, static_cast<unsigned>(visual.type), visual.drawable ? 1 : 0,
                visual.vb_id, visual.vbase, visual.vcount, visual.ib_id, visual.ibase, visual.icount,
                visual.has_swi ? 1 : 0, visual.swi_id,
                visual.world[0], visual.world[1], visual.world[2], visual.world[3],
                visual.world[4], visual.world[5], visual.world[6], visual.world[7],
                visual.world[8], visual.world[9], visual.world[10], visual.world[11],
                visual.world[12], visual.world[13], visual.world[14], visual.world[15]);
        }
        if (!visual.drawable)
            continue;

        auto& material = materials[index];
        if (!visual.shader_override.empty())
        {
            // FBasicVisual::Load применяет парный OGF_TEXTURE конкретного
            // visual поверх shader_id, даже если другие части делят shader_id.
            material = resolve(visual.shader_override, visual.texture_override);
            material.hasOverride = true;
        }
        else
        {
            const auto [found, inserted] = bindings.try_emplace(visual.shader_id);
            auto& binding = found->second;
            if (inserted)
            {
                const std::string_view record =
                    xraylevel12::FindShaderBinding(levelBytes, visual.shader_id);
                // R4 LevelLoad делит запись по первым '/'.
                const size_t slash = record.find('/');
                binding.emptyRecord = record.empty();
                binding.malformedRecord = !record.empty() && slash == record.npos;
                if (slash != record.npos)
                    binding.material = resolve(record.substr(0, slash), record.substr(slash + 1));
            }
            material = binding.material;
            withoutRecord += binding.emptyRecord;
            withoutSlash += binding.malformedRecord;
        }
        if (material.textureIndex != GameDx12StaticMaterial12::kNoTexture)
            ++withTexture;
    }
    Msg("ph_dx12_f41: materials drawable=%u textured=%u no_texture=%u "
        "distinct_shader_ids=%zu empty_record=%u record_without_slash=%u",
        pools.visuals_drawable, withTexture, pools.visuals_drawable - withTexture,
        bindings.size(), withoutRecord, withoutSlash);
}

void GameDx12StaticScene12_LogDeclarationInventory(
    const xraylevel12::LevelPools& pools)
{
    Msg("ph_dx12_f41: pools vb=%zu ib=%zu visuals=%zu drawable=%u rejected=%u "
        "vertex_payload_bytes=%llu",
        pools.vertex_pools.size(), pools.index_pools.size(),
        pools.visuals.size(), pools.visuals_drawable, pools.visuals_rejected,
        static_cast<unsigned long long>(pools.vertex_payload_bytes));

    for (const auto& pool : pools.vertex_pools)
    {
        char signature[192] = {};
        size_t used = 0;
        for (uint32_t element = 0;
             element < pool.declaration_count &&
             element < xraylevel12::kMaxDeclarationElements;
             ++element)
        {
            const auto& decl = pool.declaration[element];
            if (decl.stream == 0xFF)
                break;
            const int written = std::snprintf(
                signature + used, sizeof(signature) - used, "[%u/%u t%u u%u/%u]",
                static_cast<unsigned>(decl.stream), static_cast<unsigned>(decl.offset),
                static_cast<unsigned>(decl.type), static_cast<unsigned>(decl.usage),
                static_cast<unsigned>(decl.usage_index));
            if (written <= 0 || static_cast<size_t>(written) >= sizeof(signature) - used)
                break;
            used += static_cast<size_t>(written);
        }
        Msg("ph_dx12_f41: vb_pool id=%u count=%u stride=%u supported=%d "
            "layout='%s' decl=%s",
            pool.id, pool.count, pool.stride, pool.supported ? 1 : 0,
            xraylevel12::VertexLayoutName(pool.layout), signature);
    }

    uint32_t classicVisuals = 0;
    uint32_t uv24Visuals = 0;
    for (const auto& visual : pools.visuals)
    {
        if (!visual.drawable)
            continue;
        if (visual.layout == xraylevel12::VertexLayout12::Classic)
            ++classicVisuals;
        else if (visual.layout == xraylevel12::VertexLayout12::UvAt24)
            ++uv24Visuals;
    }
    Msg("ph_dx12_f41: layout_visuals classic=%u uv24=%u", classicVisuals,
        uv24Visuals);

    // Сводка причин отказа по фактическим данным уровня.
    uint32_t unsupportedType = 0;
    uint32_t unsupportedDeclaration = 0;
    uint32_t missingContainer = 0;
    uint32_t invalidRange = 0;
    uint32_t other = 0;
    for (const auto& visual : pools.visuals)
    {
        if (visual.drawable)
            continue;
        switch (visual.reject)
        {
        case xraylevel12::ReadError::UnsupportedVisualType:
            ++unsupportedType;
            break;
        case xraylevel12::ReadError::UnsupportedDeclaration:
            ++unsupportedDeclaration;
            break;
        case xraylevel12::ReadError::MissingOgfGcContainer:
        case xraylevel12::ReadError::UnsupportedOgfSubchunk:
            ++missingContainer;
            break;
        case xraylevel12::ReadError::InvalidVisualCounts:
        case xraylevel12::ReadError::VertexRangeOutsideVb:
            ++invalidRange;
            break;
        default:
            ++other;
            break;
        }
    }
    Msg("ph_dx12_f41: rejected_type=%u rejected_declaration=%u "
        "rejected_container=%u rejected_range=%u rejected_other=%u",
        unsupportedType, unsupportedDeclaration, missingContainer, invalidRange,
        other);

    for (const auto& entry : pools.rejected_chunks)
    {
        Msg("ph_dx12_f41: rejected_chunk type=%u chunk=%u count=%u",
            entry.type, entry.chunkId, entry.count);
    }
}

#endif // OGSR_ENABLE_EXPERIMENTAL_DX12_GAME_BRIDGE
