#pragma once

#include "GameDx12FrameStructuredUpload.h"
#include "GameDx12ParticlePackets.h"
#include "GameDx12SelectedPass.h"
#include "GameDx12SubmissionOrder.h"
#include <string_view>

namespace gamedistortion12
{
enum class Program : uint32_t { Particle, Model, Inverted, Glass, Ghost };

inline bool ClassifyVertex(std::string_view vs, Program& program) noexcept
{
    if (vs == "particle")
        program = Program::Particle;
    else
    {
        if (vs.size() >= 2 && vs[vs.size() - 2] == '_' && vs.back() >= '0' && vs.back() <= '4')
            vs.remove_suffix(2);
        if (vs == "model_distort") program = Program::Model;
        else if (vs == "model_distort_inv") program = Program::Inverted;
        else if (vs == "model_distort4glass") program = Program::Glass;
        else if (vs == "model_distort4ghost") program = Program::Ghost;
        else return false;
    }
    return true;
}

inline bool Classify(std::string_view vs, std::string_view ps, Program& program) noexcept
{
    return (ps == "particle_distort" || ps == "particle_distort_hard") && ClassifyVertex(vs, program);
}

struct State
{
    D3D12_CULL_MODE cull = D3D12_CULL_MODE_BACK;
    bool sourceColor = false, depthWrite = false;
    float mipBias = 0;
};

inline bool ReadState(const gamepass12::State& pass, State& out) noexcept
{
    const auto& d = pass.depth;
    const auto& r = pass.raster;
    const auto& b = pass.blend.RenderTarget[0];
    const auto inert = [](const D3D11_DEPTH_STENCILOP_DESC& face)
    {
        return face.StencilFunc == D3D11_COMPARISON_ALWAYS && face.StencilFailOp == D3D11_STENCIL_OP_KEEP &&
            face.StencilDepthFailOp == D3D11_STENCIL_OP_KEEP && face.StencilPassOp == D3D11_STENCIL_OP_KEEP;
    };
    gamepass12::Sampler sampler;
    if (!d.DepthEnable || d.DepthFunc != D3D11_COMPARISON_LESS_EQUAL ||
        (d.StencilEnable && (!inert(d.FrontFace) || !inert(d.BackFace))) ||
        r.FillMode != D3D11_FILL_SOLID || !r.DepthClipEnable || r.FrontCounterClockwise ||
        r.DepthBias || r.DepthBiasClamp != 0 || r.SlopeScaledDepthBias != 0 || r.ScissorEnable ||
        r.MultisampleEnable || r.AntialiasedLineEnable ||
        r.CullMode < D3D11_CULL_NONE || r.CullMode > D3D11_CULL_BACK ||
        pass.blend.AlphaToCoverageEnable || pass.blend.IndependentBlendEnable || !b.BlendEnable ||
        b.RenderTargetWriteMask != D3D11_COLOR_WRITE_ENABLE_ALL || b.BlendOp != D3D11_BLEND_OP_ADD ||
        b.BlendOpAlpha != D3D11_BLEND_OP_ADD || b.SrcBlendAlpha != D3D11_BLEND_SRC_ALPHA ||
        b.DestBlendAlpha != D3D11_BLEND_INV_SRC_ALPHA || b.DestBlend != D3D11_BLEND_INV_SRC_ALPHA ||
        (b.SrcBlend != D3D11_BLEND_SRC_ALPHA && b.SrcBlend != D3D11_BLEND_SRC_COLOR) ||
        !gamepass12::ConvertSampler(pass.sampler, sampler) ||
        sampler.filter != D3D12_FILTER_MIN_MAG_MIP_LINEAR || sampler.minLOD != 0 ||
        sampler.maxLOD != D3D12_FLOAT32_MAX ||
        !std::ranges::all_of(sampler.address, [](auto mode) { return mode == D3D12_TEXTURE_ADDRESS_MODE_WRAP; }))
        return false;
    out = {static_cast<D3D12_CULL_MODE>(r.CullMode), b.SrcBlend == D3D11_BLEND_SRC_COLOR,
        d.DepthWriteMask == D3D11_DEPTH_WRITE_MASK_ALL, sampler.bias};
    return true;
}

struct Draw
{
    Program program = Program::Particle;
    State state;
    std::string texture;
    // Вектор проходит в фактическом порядке bucket/item. Для меша сохраняется
    // identity реестра и точное окно selected draw.
    gameorder12::SurfaceKey identity;
    gameorder12::SelectedWindow window;
    std::array<float, 16> placement{};
    uint32_t firstQuad = 0, quadCount = 0;
};

struct Frame
{
    gameorder12::Frame identity;
    std::array<float, 4> camera{}, fogPlane{}, projectionDepth{};
    std::vector<Draw> draws;
    gameparticle12::Snapshot particles;
    size_t selected = 0, unsupported = 0, hud = 0, empty = 0;
};

class Capture
{
public:
    explicit Capture(Frame& frame, bool enabled) noexcept : previous_(current_)
    {
        current_ = enabled ? &frame : nullptr;
    }
    ~Capture() { current_ = previous_; }
    Capture(const Capture&) = delete;
    Capture& operator=(const Capture&) = delete;
    static Frame* Current() noexcept { return current_; }
private:
    Frame* previous_;
    static inline thread_local Frame* current_ = nullptr;
};

// Буферы и представления принадлежат тому же fence slot, что и команды
// NativeFrame. Ни один ресурс не покидает этот объект без Drain или quarantine.
class Renderer
{
public:
    static constexpr uint32_t SlotCount = 2;
    struct IndexedGeometry
    {
        D3D12_VERTEX_BUFFER_VIEW vertices{};
        D3D12_INDEX_BUFFER_VIEW indices{};
        D3D12_GPU_VIRTUAL_ADDRESS pose = 0;
        uint32_t start = 0, count = 0;
    };
    struct Binding
    {
        const Draw* draw = nullptr;
        D3D12_GPU_DESCRIPTOR_HANDLE texture{};
        IndexedGeometry mesh;
    };
    HRESULT Initialize(ID3D12Device& device, D3D12_INPUT_LAYOUT_DESC meshLayout,
        DXGI_FORMAT sceneFormat = DXGI_FORMAT_R8G8B8A8_UNORM);
    HRESULT Prepare(ID3D12Device& device, uint32_t slot, ID3D12Resource& color, ID3D12Resource& depth,
        const Frame& frame);
    void SaveOpaqueDepth(ID3D12GraphicsCommandList& list, uint32_t slot, ID3D12Resource& depth) noexcept;
    size_t Record(ID3D12GraphicsCommandList& list, uint32_t slot, ID3D12Resource& color,
        D3D12_CPU_DESCRIPTOR_HANDLE target, D3D12_CPU_DESCRIPTOR_HANDLE depth, ID3D12DescriptorHeap& textures,
        const Frame& frame, std::span<const Binding> bindings) noexcept;
    void Reset() noexcept;
    void Quarantine() noexcept;

private:
    template<class T> using Ptr = Microsoft::WRL::ComPtr<T>;
    struct Slot
    {
        Ptr<ID3D12Resource> sceneCopy, depthCopy, mask;
        Ptr<ID3D12DescriptorHeap> rtv, views;
        game_shadow12::FrameStructuredUpload vertices, indices;
        D3D12_VERTEX_BUFFER_VIEW vb{};
        D3D12_INDEX_BUFFER_VIEW ib{};
        uint64_t width = 0;
        uint32_t height = 0;
        uint32_t quadCapacity = 0;
    };
    Ptr<ID3D12RootSignature> writerRoot_, compositeRoot_;
    std::array<std::array<Ptr<ID3D12PipelineState>, 12>, 2> writers_;
    DXGI_FORMAT sceneFormat_ = DXGI_FORMAT_UNKNOWN;
    Ptr<ID3D12PipelineState> composite_;
    std::vector<uint32_t> quadIndices_;
    std::array<Slot, SlotCount> slots_;
};
}
