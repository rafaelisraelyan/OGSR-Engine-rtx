#pragma once
#include <optional>

#include "GameDx12FrameStructuredUpload.h"
#include "GameDx12HudParticleCapture.h"
#include "GameDx12ParticleMaterials.h"
#include "GameDx12SelectedPass.h"
#include "GameDx12SubmissionOrder.h"
#include "GameDx12StockForward.h"
#include <unordered_map>

#include <d3dcompiler.h>

namespace gameparticle12
{
enum class Residency : uint8_t { Missing, Unsupported, Pending, Ready, Failed };

struct TextureBinding
{
    Residency state = Residency::Missing;
    uint32_t descriptor = 0;
    uint64_t version = 0;
    DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
    bool operator==(const TextureBinding&) const = default;
};

// Заимствованный доступ к текущей записи владельца дескриптора.
struct LiveTextureBindings
{
    const void* context;
    TextureBinding (*lookup)(const void*, uint32_t descriptor) noexcept;

    bool Contains(const TextureBinding& texture) const noexcept
    {
        return lookup && texture == lookup(context, texture.descriptor);
    }
};

struct RecordedParticles
{
    uint32_t draws = 0, quads = 0;
};

struct MaterialKey
{
    std::string shader, image;
    uint32_t blend = UINT32_MAX, priority = 0;
    Cull cull = Cull::None;
    bool clamp = false, strict = false;
    std::optional<gamepass12::Sampler> selectedSampler;
    bool operator==(const MaterialKey&) const = default;
};

struct MaterialStamp
{
    uint64_t session = 0, epoch = 0, registry = 0, material = 0, texture = 0;
    bool operator==(const MaterialStamp&) const = default;
};

struct WorldSoftSurface
{
    // Coefficients of clip z and w from the actual row-vector projection.
    std::array<float, 4> projectionDepth;
    std::array<float, 4> fogPlane;
};

struct SelectedDraw
{
    gameorder12::Draw order;
    ClassicMaterialSource material;
    gamepass12::Sampler sampler;
};

// Разрешённые source blend state для обычного legacy particle VS/PS.
bool ReadSelectedSoftBlend(const gamepass12::State& state, uint32_t& blend) noexcept;

struct WorldSubmissions
{
    gameorder12::Frame frame;
    std::vector<SelectedDraw> particles;
    std::vector<gameorder12::SelectedSurface> surfaces;
    std::unordered_map<uint64_t, gamestockforward12::Pass> stockPasses;
    gamestockforward12::Constants stockConstants;
    uint64_t unmatchedTransparency = 0;
};

struct HudSubmissions
{
    HudParticleView view;
    std::vector<SelectedDraw> particles;
};

struct HudCapture
{
    Snapshot snapshot;
    HudSubmissions submitted;
};

struct HudRenderInput
{
    HudSubmissions submitted;
    Prepared geometry;
    MaterialInventory inventory;
    std::vector<MaterialKey> keys;
};

struct RenderInput
{
    Prepared geometry;
    MaterialInventory inventory;
    std::vector<MaterialKey> keys;
    CaptureCounts counts;
    double captureMs = 0, prepareMs = 0;
    std::optional<WorldSoftSurface> worldSoft;
    std::optional<WorldSubmissions> submitted;
    std::optional<HudRenderInput> hud;
};

struct ResolvedMaterial
{
    MaterialStamp stamp;
    TextureBinding texture;
    Cull cull = Cull::None;
    bool clamp = false;
    uint32_t pipeline = 0;
};

struct RenderFrame
{
    DrawPlan plan;
    std::vector<ResolvedMaterial> materials;
    D3D12_VERTEX_BUFFER_VIEW vertices{};
    D3D12_INDEX_BUFFER_VIEW indices{};
    uint32_t slot = UINT32_MAX;
    gameorder12::Domain domain = gameorder12::Domain::World;
};

// Буферы слота доступны после NativeFrame::Begin и удерживаются до его fence.
class Renderer
{
public:
    static constexpr uint32_t SlotCount = 2;
    HRESULT Prepare(ID3D12Device& device, uint32_t slot, uint64_t registry,
        const RenderInput& source, std::span<const TextureBinding> textures, RenderFrame& frame);
    HRESULT PrepareHud(ID3D12Device& device, uint32_t slot, uint64_t registry,
        const HudRenderInput& source, std::span<const TextureBinding> textures, RenderFrame& frame);
    RecordedParticles Record(ID3D12GraphicsCommandList& list, const RenderFrame& frame, bool cutout,
        ID3D12DescriptorHeap& heap, uint32_t descriptorSize, LiveTextureBindings live, const float* viewProjection,
        float alphaTest, const WorldSoftSurface* worldSoft = nullptr, uint32_t depthDescriptor = 0,
        size_t firstBatch = 0, size_t batchCount = SIZE_MAX,
        const HudParticleView* hudView = nullptr) const noexcept;
    void Reset() noexcept;
    void Quarantine() noexcept;
    uint64_t GeometryCapacity(uint32_t slot) const noexcept;

    static D3D12_RENDER_TARGET_BLEND_DESC BlendDescription(uint32_t mode) noexcept;
    HRESULT Initialize(ID3D12Device& device, DXGI_FORMAT color, DXGI_FORMAT depth, bool worldSoft = false);

private:
    struct DomainBuffer
    {
        game_shadow12::FrameStructuredUpload vertices, indices;
        uint64_t frame = UINT64_MAX;
    };
    struct MaterialRecord
    {
        MaterialKey key;
        TextureBinding texture;
    };
    struct PipelineSet
    {
        std::optional<gamepass12::Sampler> sampler;
        Microsoft::WRL::ComPtr<ID3D12RootSignature> root;
        std::array<Microsoft::WRL::ComPtr<ID3D12PipelineState>, 18> states;
        gameorder12::Domain domain = gameorder12::Domain::World;
    };
    HRESULT PrepareDomain(ID3D12Device& device, uint32_t slot, uint64_t registry, gameorder12::Domain domain,
        const Prepared& geometry, const MaterialInventory& inventory, std::span<const MaterialKey> keys,
        const gameorder12::Frame* selectedFrame, std::span<const SelectedDraw> selected,
        std::span<const TextureBinding> textures, RenderFrame& frame);
    HRESULT BuildPipelines(ID3D12Device& device, DXGI_FORMAT color, DXGI_FORMAT depth, bool worldSoft, PipelineSet& out);
    // По два неделимых диапазона на одном fence слота. Подготовка HUD
    // никогда не перезаписывает upload, указанный в World RenderFrame.
    std::array<std::array<DomainBuffer, 2>, SlotCount> slots_;
    std::vector<MaterialRecord> materials_;
    uint64_t registry_ = 0;
    bool worldSoft_ = false;
    DXGI_FORMAT color_ = DXGI_FORMAT_UNKNOWN, depth_ = DXGI_FORMAT_UNKNOWN;
    std::vector<PipelineSet> pipelines_;
    std::vector<uint8_t> readyScratch_;
};
}
