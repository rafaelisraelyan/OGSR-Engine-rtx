#include "GameDx12ParticleRenderer.h"
#include "GameDx12SceneDetailBindings.h"
#include "GameDx12TextureUpload.h"

#include <d3d12sdklayers.h>
#include <dxgi1_6.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <optional>
#include <stdexcept>

namespace
{
using Microsoft::WRL::ComPtr;
using namespace gameparticle12;
using Color = std::array<float, 4>;
constexpr uint32_t size = 16;
constexpr Color background{57 / 255.0f, 113 / 255.0f, 204 / 255.0f, 92 / 255.0f};
constexpr float threshold = 200 / 255.0f;
constexpr float nativeTolerance = 2.0f / 255.0f;
constexpr float floatTolerance = 0.001f;

void Check(bool ok, const char* label)
{
    if (!ok) throw std::runtime_error(label);
}
void Hr(HRESULT hr, const char* label)
{
    if (FAILED(hr))
    {
        std::fprintf(stderr, "%s HRESULT=0x%08x\n", label, static_cast<unsigned>(hr));
        throw std::runtime_error(label);
    }
}

D3D12_RESOURCE_DESC Buffer(uint64_t bytes)
{
    D3D12_RESOURCE_DESC result{};
    result.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    result.Width = bytes;
    result.Height = result.DepthOrArraySize = result.MipLevels = 1;
    result.SampleDesc.Count = 1;
    result.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    return result;
}

D3D12_RESOURCE_DESC Image(DXGI_FORMAT format, D3D12_RESOURCE_FLAGS flags)
{
    auto result = Buffer(size);
    result.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    result.Height = size;
    result.Format = format;
    result.Flags = flags;
    result.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
    return result;
}

ComPtr<ID3D12Resource> Resource(ID3D12Device& device, D3D12_HEAP_TYPE type,
    const D3D12_RESOURCE_DESC& desc, D3D12_RESOURCE_STATES state)
{
    const D3D12_HEAP_PROPERTIES heap{type};
    ComPtr<ID3D12Resource> resource;
    Hr(device.CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr,
        IID_PPV_ARGS(resource.GetAddressOf())), "resource");
    return resource;
}

std::vector<uint8_t> Dds(bool stripe)
{
    const uint32_t blocks = stripe ? 3 : 1;
    std::vector<uint8_t> file(128 + blocks * 16);
    const auto u32 = [&](size_t at, uint32_t value) { std::memcpy(file.data() + at, &value, 4); };
    u32(0, 0x20534444); u32(4, 124); u32(8, 0x21007); u32(12, 4);
    u32(16, stripe ? 8 : 4); u32(28, stripe ? 2 : 1);
    u32(76, 32); u32(80, 4); u32(84, 0x35545844); u32(108, 0x1000);
    const uint16_t colors[3]{stripe ? uint16_t{0xFBE0} : uint16_t{0xFFFF}, 0x03EF, 0x001F};
    for (uint32_t i = 0; i < blocks; ++i)
    {
        auto* block = file.data() + 128 + i * 16;
        block[0] = block[1] = 255;
        std::memcpy(block + 8, &colors[i], 2);
        std::memcpy(block + 10, &colors[i], 2);
    }
    return file;
}

void Barrier(ID3D12GraphicsCommandList& list, ID3D12Resource& image,
    D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to)
{
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Transition = {&image, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, from, to};
    list.ResourceBarrier(1, &barrier);
}

struct Draw
{
    uint32_t mode;
    uint32_t argb;
    float depth = .5f;
    float u = .25f;
    uint32_t texture = 0;
    bool clamp = false;
    float uvScale = 0.0f;
};

Color Source(uint32_t argb)
{
    return {((argb >> 16) & 255) / 255.0f, ((argb >> 8) & 255) / 255.0f,
        (argb & 255) / 255.0f, (argb >> 24) / 255.0f};
}

// Эталон по формулам R4. PSO builder в расчёте не участвует.
Color Over(uint32_t mode, Color source, Color dest, bool unorm)
{
    Color out{};
    for (uint32_t i = 0; i < 4; ++i)
    {
        switch (mode)
        {
        case 0: out[i] = source[i]; break;
        case 1: out[i] = source[i] * source[3] + dest[i] * (1 - source[3]); break;
        case 2: out[i] = source[i] + dest[i]; break;
        case 3: out[i] = source[i] * dest[i]; break;
        case 4: out[i] = 2 * source[i] * dest[i]; break;
        case 5: out[i] = source[i] * source[3] + dest[i]; break;
        }
        if (unorm) out[i] = std::round(std::clamp(out[i], 0.0f, 1.0f) * 255) / 255;
    }
    return out;
}

void CheckColor(const char* name, Color actual, Color expected, float tolerance)
{
    std::printf("%s readback=%.8f,%.8f,%.8f,%.8f expected=%.8f,%.8f,%.8f,%.8f\n",
        name, actual[0], actual[1], actual[2], actual[3], expected[0], expected[1], expected[2], expected[3]);
    for (uint32_t i = 0; i < 4; ++i)
        Check(std::abs(actual[i] - expected[i]) <= tolerance, name);
}

enum class BindingCase { None, Reference, ParticleSwitch };

struct SceneBindingProbe
{
    ComPtr<ID3D12RootSignature> root;
    ComPtr<ID3D12PipelineState> pipeline;
    gamescene12::DetailBindings bindings;

    SceneBindingProbe(ID3D12Device& device, D3D12_GPU_DESCRIPTOR_HANDLE heap, uint32_t step)
        : bindings(heap, {heap.ptr + 5 * step}, step)
    {
        using namespace gamescene12;
        constexpr char shader[] = R"(
Texture2D<float4> Hemi : register(t7);
Texture2D<float4> Terrain : register(t8);
cbuffer DetailScale : register(b7) { float Scale; };
float4 VS(uint id : SV_VertexID) : SV_Position {
    const float2 corners[] = {float2(-1, 1), float2(3, 1), float2(-1, -3)};
    return float4(corners[id], 0.3f, 1.0f);
}
float4 PS() : SV_Target {
    return float4(Hemi.Load(int3(0,0,0)).g, Terrain.Load(int3(6,0,0)).b, Scale, 1);
}
)";
        std::array<D3D12_ROOT_PARAMETER, kTerrainScaleRoot + 1> params{};
        for (uint32_t i = 0; i < kHemiSrvRoot; ++i)
        {
            params[i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
            params[i].Constants = {i + 8, 0, 1};
        }
        D3D12_DESCRIPTOR_RANGE hemi{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 7, 0, 0};
        D3D12_DESCRIPTOR_RANGE terrain{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, kTerrainTextureCount, 8, 0, 0};
        params[kHemiSrvRoot] = {D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE};
        params[kHemiSrvRoot].DescriptorTable = {1, &hemi};
        params[kTerrainSrvRoot] = {D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE};
        params[kTerrainSrvRoot].DescriptorTable = {1, &terrain};
        params[kTerrainScaleRoot].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        params[kTerrainScaleRoot].Constants = {7, 0, 1};
        D3D12_ROOT_SIGNATURE_DESC desc{static_cast<UINT>(params.size()), params.data(), 0, nullptr,
            D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT};
        ComPtr<ID3DBlob> bytes, vs, ps;
        Hr(D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, bytes.GetAddressOf(), nullptr), "scene probe signature");
        Hr(device.CreateRootSignature(0, bytes->GetBufferPointer(), bytes->GetBufferSize(),
            IID_PPV_ARGS(root.GetAddressOf())), "scene probe root");
        Hr(D3DCompile(shader, sizeof(shader) - 1, nullptr, nullptr, nullptr, "VS", "vs_5_0", 0, 0,
            vs.GetAddressOf(), nullptr), "scene probe VS");
        Hr(D3DCompile(shader, sizeof(shader) - 1, nullptr, nullptr, nullptr, "PS", "ps_5_0", 0, 0,
            ps.GetAddressOf(), nullptr), "scene probe PS");
        D3D12_GRAPHICS_PIPELINE_STATE_DESC pso{};
        pso.pRootSignature = root.Get();
        pso.VS = {vs->GetBufferPointer(), vs->GetBufferSize()};
        pso.PS = {ps->GetBufferPointer(), ps->GetBufferSize()};
        pso.SampleMask = UINT_MAX;
        pso.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        pso.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        pso.RasterizerState.DepthClipEnable = TRUE;
        pso.BlendState.RenderTarget[0] = Renderer::BlendDescription(0);
        pso.DepthStencilState.DepthEnable = TRUE;
        pso.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
        pso.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
        pso.DepthStencilState.FrontFace = pso.DepthStencilState.BackFace =
            {D3D12_STENCIL_OP_KEEP, D3D12_STENCIL_OP_KEEP, D3D12_STENCIL_OP_KEEP, D3D12_COMPARISON_FUNC_ALWAYS};
        pso.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        pso.NumRenderTargets = 1;
        pso.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
        pso.DSVFormat = DXGI_FORMAT_D32_FLOAT;
        pso.SampleDesc.Count = 1;
        Hr(device.CreateGraphicsPipelineState(&pso, IID_PPV_ARGS(pipeline.GetAddressOf())), "scene probe PSO");
    }

    void Bind(ID3D12GraphicsCommandList& list, ID3D12DescriptorHeap& heap)
    {
        list.SetGraphicsRootSignature(root.Get());
        ID3D12DescriptorHeap* heaps[]{&heap};
        list.SetDescriptorHeaps(1, heaps);
        list.IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        bindings.Reset(list);
    }

    void Draw(ID3D12GraphicsCommandList& list, LONG left, LONG right)
    {
        const D3D12_RECT scissor{left, 0, right, size};
        list.RSSetScissorRects(1, &scissor);
        list.SetPipelineState(pipeline.Get());
        bindings.Apply(list, 2, 1, .25f);
        list.DrawInstanced(3, 1, 0, 0);
    }
};

class Fixture
{
    ID3D12Device& device_;
    ComPtr<ID3D12CommandQueue> queue_;
    ComPtr<ID3D12CommandAllocator> allocator_;
    ComPtr<ID3D12GraphicsCommandList> list_;
    ComPtr<ID3D12Fence> fence_;
    ComPtr<ID3D12DescriptorHeap> textures_, rtv_, dsv_;
    ComPtr<ID3D12QueryHeap> timestamps_;
    std::array<ComPtr<ID3D12Resource>, 2> images_, staging_;
    ComPtr<ID3D12Resource> color_, depth_, readback_, timing_;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint_{};
    Renderer renderer_;
    uint64_t fenceValue_ = 0, frame_ = 0, readbackBytes_ = 0, frequency_ = 0;
    DXGI_FORMAT format_;
    uint32_t step_ = 0;

    ComPtr<ID3D12DescriptorHeap> Heap(D3D12_DESCRIPTOR_HEAP_TYPE type, uint32_t count,
        D3D12_DESCRIPTOR_HEAP_FLAGS flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE)
    {
        const D3D12_DESCRIPTOR_HEAP_DESC desc{type, count, flags, 0};
        ComPtr<ID3D12DescriptorHeap> heap;
        Hr(device_.CreateDescriptorHeap(&desc, IID_PPV_ARGS(heap.GetAddressOf())), "descriptor heap");
        return heap;
    }
    void Submit()
    {
        Hr(list_->Close(), "close");
        ID3D12CommandList* lists[]{list_.Get()};
        queue_->ExecuteCommandLists(1, lists);
        Hr(queue_->Signal(fence_.Get(), ++fenceValue_), "signal");
        HANDLE event = CreateEventW(nullptr, false, false, nullptr);
        Check(event != nullptr, "event");
        const auto result = fence_->SetEventOnCompletion(fenceValue_, event);
        const auto wait = SUCCEEDED(result) ? WaitForSingleObject(event, 30000) : WAIT_FAILED;
        CloseHandle(event);
        Check(wait == WAIT_OBJECT_0 && fence_->GetCompletedValue() == fenceValue_, "fence completion");
    }
    void Begin()
    {
        Hr(allocator_->Reset(), "reset allocator");
        Hr(list_->Reset(allocator_.Get(), nullptr), "reset list");
    }
public:
    Fixture(ID3D12Device& device, DXGI_FORMAT format, bool soft = false) : device_(device), format_(format)
    {
        const D3D12_COMMAND_QUEUE_DESC queueDesc{};
        Hr(device_.CreateCommandQueue(&queueDesc, IID_PPV_ARGS(queue_.GetAddressOf())), "queue");
        Hr(queue_->GetTimestampFrequency(&frequency_), "timestamp frequency");
        const D3D12_QUERY_HEAP_DESC query{D3D12_QUERY_HEAP_TYPE_TIMESTAMP, 2, 0};
        Hr(device_.CreateQueryHeap(&query, IID_PPV_ARGS(timestamps_.GetAddressOf())), "draw timestamps");
        timing_ = Resource(device_, D3D12_HEAP_TYPE_READBACK, Buffer(2 * sizeof(uint64_t)), D3D12_RESOURCE_STATE_COPY_DEST);
        Hr(device_.CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(allocator_.GetAddressOf())), "allocator");
        Hr(device_.CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator_.Get(), nullptr,
            IID_PPV_ARGS(list_.GetAddressOf())), "list");
        Hr(device_.CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(fence_.GetAddressOf())), "fence");
        Hr(renderer_.Initialize(device_, format, DXGI_FORMAT_D32_FLOAT, soft), "particle root/PSOs");
        textures_ = Heap(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 15, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE);
        step_ = device_.GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        const auto textureStart = textures_->GetCPUDescriptorHandleForHeapStart();
        const auto nullView = gametexture12::Srv(DXGI_FORMAT_R8G8B8A8_UNORM, 1);
        for (uint32_t i = 0; i < 15; ++i)
            device_.CreateShaderResourceView(nullptr, &nullView, {textureStart.ptr + i * step_});
        for (uint32_t i = 0; i < 2; ++i)
        {
            const auto file = Dds(i != 0);
            XrayTextureData12 dds;
            Check(DecodeXrayDds12(file, dds, nullptr, true) && dds.mipCount == i + 1, "DDS decode");
            XrayTextureData12 invalid;
            Check(!DecodeXrayDds12(std::span(file).first(file.size() - 1), invalid, nullptr, true), "truncated DDS");
            gametexture12::UploadLayout upload;
            Check(gametexture12::Layout(device_, dds, upload), "DDS footprints");
            images_[i] = Resource(device_, D3D12_HEAP_TYPE_DEFAULT, upload.image, D3D12_RESOURCE_STATE_COPY_DEST);
            staging_[i] = Resource(device_, D3D12_HEAP_TYPE_UPLOAD, Buffer(upload.bytes), D3D12_RESOURCE_STATE_GENERIC_READ);
            void* mapped = nullptr;
            const D3D12_RANGE noRead{};
            Hr(staging_[i]->Map(0, &noRead, &mapped), "map texture");
            Check(gametexture12::RecordUpload(*list_.Get(), *images_[i].Get(), *staging_[i].Get(),
                mapped, 0, dds, upload), "DDS upload");
            staging_[i]->Unmap(0, nullptr);
            const auto view = gametexture12::Srv(dds.format, dds.mipCount);
            device_.CreateShaderResourceView(images_[i].Get(), &view, {textureStart.ptr + (1 + i) * step_});
            if (i == 1)
            {
                const auto srgb = gametexture12::Srv(upload.srgb, dds.mipCount);
                device_.CreateShaderResourceView(images_[i].Get(), &srgb, {textureStart.ptr + 3 * step_});
                device_.CreateShaderResourceView(images_[i].Get(), &view, {textureStart.ptr + 10 * step_});
            }
        }
        const auto colorDesc = Image(format, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET);
        color_ = Resource(device_, D3D12_HEAP_TYPE_DEFAULT, colorDesc, D3D12_RESOURCE_STATE_RENDER_TARGET);
        depth_ = Resource(device_, D3D12_HEAP_TYPE_DEFAULT, Image(DXGI_FORMAT_D32_FLOAT,
            D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL), D3D12_RESOURCE_STATE_DEPTH_WRITE);
        rtv_ = Heap(D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 1);
        dsv_ = Heap(D3D12_DESCRIPTOR_HEAP_TYPE_DSV, 1);
        device_.CreateRenderTargetView(color_.Get(), nullptr, rtv_->GetCPUDescriptorHandleForHeapStart());
        device_.CreateDepthStencilView(depth_.Get(), nullptr, dsv_->GetCPUDescriptorHandleForHeapStart());
        device_.GetCopyableFootprints(&colorDesc, 0, 1, 0, &footprint_, nullptr, nullptr, &readbackBytes_);
        readback_ = Resource(device_, D3D12_HEAP_TYPE_READBACK, Buffer(readbackBytes_), D3D12_RESOURCE_STATE_COPY_DEST);
        Submit();
        for (auto& upload : staging_) upload.Reset();
    }

    Color RenderHud(float worldDepth, float hudDepth, bool wrongDomain = false, bool joined = false)
    {
        Begin();
        auto sourceDepth = Heap(D3D12_DESCRIPTOR_HEAP_TYPE_DSV, 4);
        const auto dsvStep = device_.GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_DSV);
        const auto dsv = sourceDepth->GetCPUDescriptorHandleForHeapStart();
        const D3D12_CPU_DESCRIPTOR_HANDLE hudDsv{dsv.ptr + dsvStep}, sampledHud{dsv.ptr + 2 * dsvStep},
            sampledWorld{dsv.ptr + 3 * dsvStep};
        const auto target = rtv_->GetCPUDescriptorHandleForHeapStart();
        const auto depthImage = Image(DXGI_FORMAT_R32_TYPELESS, D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL);
        auto world = Resource(device_, D3D12_HEAP_TYPE_DEFAULT, depthImage, D3D12_RESOURCE_STATE_DEPTH_WRITE);
        auto hud = Resource(device_, D3D12_HEAP_TYPE_DEFAULT, depthImage, D3D12_RESOURCE_STATE_DEPTH_WRITE);
        D3D12_DEPTH_STENCIL_VIEW_DESC depthView{};
        depthView.Format = DXGI_FORMAT_D32_FLOAT;
        depthView.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
        device_.CreateDepthStencilView(world.Get(), &depthView, dsv);
        device_.CreateDepthStencilView(hud.Get(), &depthView, hudDsv);
        depthView.Flags = D3D12_DSV_FLAG_READ_ONLY_DEPTH;
        device_.CreateDepthStencilView(hud.Get(), &depthView, sampledHud);
        device_.CreateDepthStencilView(world.Get(), &depthView, sampledWorld);
        constexpr uint32_t depthTable = 11;
        const auto textureStart = textures_->GetCPUDescriptorHandleForHeapStart();
        const auto depthSrv = gametexture12::Srv(DXGI_FORMAT_R32_FLOAT, 1);
        device_.CreateShaderResourceView(world.Get(), &depthSrv, {textureStart.ptr + depthTable * step_});
        device_.CreateShaderResourceView(hud.Get(), &depthSrv, {textureStart.ptr + (depthTable + 1) * step_});
        list_->ClearRenderTargetView(target, background.data(), 0, nullptr);
        list_->ClearDepthStencilView(dsv, D3D12_CLEAR_FLAG_DEPTH, worldDepth, 0, 0, nullptr);
        list_->ClearDepthStencilView(hudDsv, D3D12_CLEAR_FLAG_DEPTH, hudDepth, 0, 0, nullptr);
        const auto sampled = D3D12_RESOURCE_STATE_DEPTH_READ | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
        Barrier(*list_.Get(), *world.Get(), D3D12_RESOURCE_STATE_DEPTH_WRITE,
            joined ? sampled : D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        Barrier(*list_.Get(), *hud.Get(), D3D12_RESOURCE_STATE_DEPTH_WRITE,
            sampled);
        const D3D12_VIEWPORT viewport{0, 0, size, size, 0, 1};
        const D3D12_RECT rect{0, 0, size, size};
        list_->RSSetViewports(1, &viewport);
        list_->RSSetScissorRects(1, &rect);

        HudRenderInput input;
        constexpr float q = 1.001f, nearHud = 0.1f;
        auto& view = input.submitted.view;
        view.identity = {4, 7, ++frame_, 3, gameorder12::Domain::Hud,
            {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, q, 1, 0, 0, -q * nearHud, 0}};
        view.projectionDepth = {q, -q * nearHud, 1, 0};
        const WorldSoftSurface worldBasis{{q, -q * 0.3f, 1, 0}, {0, 0, 0, 1}};
        gameorder12::Draw ordered;
        ordered.phase = gameorder12::Phase::ForwardDynamic;
        ordered.pass = ordered.part = 1;
        ordered.ordinal = 1;
        const ClassicMaterialSource material{1, 1, true, false};
        const gamepass12::Sampler sampler;
        input.submitted.particles.push_back({ordered, material, sampler});
        input.inventory = {4, 7, frame_, {{material, 0}}, {"white"}};
        input.keys.push_back({"particle/particle", "white", 1, 1, Cull::None, true, false, sampler});
        input.geometry.session = 4;
        input.geometry.epoch = 7;
        input.geometry.frame = frame_;
        const auto vertex = [](float x, float y) { return Vertex{x, y, 0.4f, 0xffffffff, 0.5f, 0.5f}; };
        input.geometry.vertices = {vertex(-0.4f, 0.4f), vertex(0.4f, 0.4f), vertex(-0.4f, -0.4f), vertex(0.4f, -0.4f)};
        input.geometry.indices.assign(QuadIndices.begin(), QuadIndices.end());
        input.geometry.packets = {{0, 0, 6}};
        const TextureBinding atlas{Residency::Ready, 1, 1, DXGI_FORMAT_BC3_UNORM};
        const LiveTextureBindings live{&atlas, [](const void* source, uint32_t descriptor) noexcept
        {
            return descriptor == 1 ? *static_cast<const TextureBinding*>(source) : TextureBinding{};
        }};
        const auto slot = static_cast<uint32_t>(frame_ % 2);
        RenderFrame worldFrame;
        constexpr float worldVp[16]{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, q, 1, 0, 0, -q * 0.3f, 0};
        if (joined)
        {
            RenderInput worldInput;
            worldInput.inventory = input.inventory;
            worldInput.keys = input.keys;
            worldInput.geometry = input.geometry;
            worldInput.worldSoft = worldBasis;
            for (auto& v : worldInput.geometry.vertices)
                v.color = 0xffff0000;
            Hr(renderer_.Prepare(device_, slot, 3, worldInput, std::span<const TextureBinding>(&atlas, 1),
                worldFrame), "joined World preparation");
        }
        RenderFrame frame;
        Hr(renderer_.PrepareHud(device_, slot, 3, input,
            std::span<const TextureBinding>(&atlas, 1), frame), "HUD particle PSO and frame preparation");
        if (joined)
        {
            Check(worldFrame.vertices.BufferLocation != frame.vertices.BufferLocation &&
                worldFrame.indices.BufferLocation != frame.indices.BufferLocation,
                "World and HUD upload ranges in a single fence slot");
            const D3D12_RECT worldRect{0, 0, size / 2, size};
            list_->RSSetScissorRects(1, &worldRect);
            list_->OMSetRenderTargets(1, &target, false, &sampledWorld);
            const auto worldRendered = renderer_.Record(*list_.Get(), worldFrame, false, *textures_.Get(),
                step_, live, worldVp, 0, &worldBasis, depthTable);
            Check(worldRendered.draws == 1 && worldRendered.quads == 1, "joined World draw");
            const D3D12_RECT hudRect{size / 2, 0, size, size};
            list_->RSSetScissorRects(1, &hudRect);
        }
        list_->OMSetRenderTargets(1, &target, false, &sampledHud);
        if (wrongDomain)
            view.identity.domain = gameorder12::Domain::World;
        const auto rendered = renderer_.Record(*list_.Get(), frame, false, *textures_.Get(), step_, live,
            nullptr, 0, &worldBasis, depthTable, 0, SIZE_MAX, &view);
        Check(rendered.draws == (wrongDomain ? 0u : 1u), "HUD particle record expected draw count");
        Barrier(*list_.Get(), *color_.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE);
        D3D12_TEXTURE_COPY_LOCATION output{};
        output.pResource = readback_.Get();
        output.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        output.PlacedFootprint = footprint_;
        D3D12_TEXTURE_COPY_LOCATION src{};
        src.pResource = color_.Get();
        list_->CopyTextureRegion(&output, 0, 0, 0, &src, nullptr);
        Barrier(*list_.Get(), *color_.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
        Submit();
        const D3D12_RANGE read{0, static_cast<SIZE_T>(readbackBytes_)}, written{};
        void* mapped = nullptr;
        Hr(readback_->Map(0, &read, &mapped), "HUD particle readback");
        const auto* pixel = static_cast<const uint8_t*>(mapped) + 8 * footprint_.Footprint.RowPitch + 8 * 4;
        const Color result{pixel[0] / 255.0f, pixel[1] / 255.0f, pixel[2] / 255.0f, pixel[3] / 255.0f};
        if (joined)
        {
            const auto* left = pixel - 4 * 4;
            const Color worldPixel{left[0] / 255.0f, left[1] / 255.0f, left[2] / 255.0f, left[3] / 255.0f};
            CheckColor("joined world soft draw", worldPixel, {1, 0, 0, 1}, nativeTolerance);
            std::FILE* rgba = nullptr;
            Check(fopen_s(&rgba, "hud-joined-readback.rgba", "wbx") == 0 && rgba, "create raw joined readback");
            bool wrote = true;
            for (uint32_t row = 0; row < size; ++row)
                wrote &= std::fwrite(static_cast<const uint8_t*>(mapped) + row * footprint_.Footprint.RowPitch,
                    1, size * 4, rgba) == size * 4;
            Check(std::fclose(rgba) == 0 && wrote, "write raw joined readback");
        }
        readback_->Unmap(0, &written);
        std::printf("hud_particle slot=%llu world=%f hud=%f wrong_domain=%d rgb=%u,%u,%u\n",
            static_cast<unsigned long long>(frame_ % 2), worldDepth, hudDepth, wrongDomain,
            static_cast<unsigned>(std::round(result[0] * 255)), static_cast<unsigned>(std::round(result[1] * 255)),
            static_cast<unsigned>(std::round(result[2] * 255)));
        return result;
    }

    Color Render(std::initializer_list<Draw> draws, float depth = 1, bool stale = false, uint32_t quads = 1,
        BindingCase bindingCase = BindingCase::None)
    {
        Begin();
        const auto target = rtv_->GetCPUDescriptorHandleForHeapStart();
        const auto depthTarget = dsv_->GetCPUDescriptorHandleForHeapStart();
        list_->ClearRenderTargetView(target, background.data(), 0, nullptr);
        list_->ClearDepthStencilView(depthTarget, D3D12_CLEAR_FLAG_DEPTH, depth, 0, 0, nullptr);
        list_->OMSetRenderTargets(1, &target, false, &depthTarget);
        const D3D12_VIEWPORT viewport{0, 0, size, size, 0, 1};
        const D3D12_RECT rect{0, 0, size, size};
        list_->RSSetViewports(1, &viewport);
        list_->RSSetScissorRects(1, &rect);
        constexpr float identity[16]{1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};

        Snapshot snapshot;
        snapshot.session = 4; snapshot.epoch = 7; snapshot.frame = ++frame_;
        snapshot.mode = CaptureMode::Native;
        RenderInput input;
        auto& inventory = input.inventory;
        inventory.session = snapshot.session; inventory.epoch = snapshot.epoch; inventory.frame = snapshot.frame;
        std::vector<TextureBinding> bindings;
        using FixtureTextures = std::array<TextureBinding, 3>;
        const FixtureTextures textures{{
            {Residency::Ready, 1, 1, DXGI_FORMAT_BC3_UNORM},
            {Residency::Ready, 2, 2, DXGI_FORMAT_BC3_UNORM},
            {Residency::Ready, 3, 2, DXGI_FORMAT_BC3_UNORM_SRGB}}};
        const LiveTextureBindings live{&textures, [](const void* context, uint32_t descriptor) noexcept
        {
            const auto& entries = *static_cast<const FixtureTextures*>(context);
            return descriptor && descriptor <= entries.size() ? entries[descriptor - 1] : TextureBinding{};
        }};
        const std::array<const char*, 3> names{"white", "stripe", "stripe_srgb"};
        for (const auto& draw : draws)
        {
            auto match = std::find(inventory.names.begin(), inventory.names.end(), names[draw.texture]);
            const auto texture = static_cast<uint32_t>(match - inventory.names.begin());
            if (match == inventory.names.end())
            {
                inventory.names.emplace_back(names[draw.texture]);
                bindings.push_back(textures[draw.texture]);
            }
            snapshot.emitters.push_back({"particle_fx", "particle_shader", names[draw.texture], 0, Cull::None,
                static_cast<uint32_t>(snapshot.quads.size()), quads});
            const auto v = [&](float x, float y, float u, float v) { return Vertex{x, y, draw.depth, draw.argb, u, v}; };
            const Quad quad{v(-1,1,draw.u,0), v(1,1,draw.u+draw.uvScale,0),
                v(-1,-1,draw.u,draw.uvScale), v(1,-1,draw.u+draw.uvScale,draw.uvScale)};
            // Только последний quad виден в проверке роста. Потеря хвоста
            // даёт цвет фона, даже если первые batches отрисованы.
            const Quad offscreen{v(2,1,0,0), v(3,1,1,0), v(2,-1,0,1), v(3,-1,1,1)};
            for (uint32_t i = 0; i < quads; ++i)
                snapshot.quads.push_back(i + 1 == quads ? quad : offscreen);
            inventory.bindings.push_back({{draw.mode, 1, draw.clamp, false}, texture});
            input.keys.push_back({"particle_shader", names[draw.texture], draw.mode, 1, Cull::None, draw.clamp, false});
        }
        std::vector<uint8_t> valid(snapshot.quads.size());
        ClassifyRange(snapshot.quads, valid, 0, static_cast<uint32_t>(valid.size()));
        Check(BuildPackets(snapshot, snapshot.session, snapshot.epoch, valid, input.geometry), "A1 packets");
        RenderFrame prepared;
        Hr(renderer_.Prepare(device_, static_cast<uint32_t>(frame_ % 2), 3, input, bindings, prepared), "geometry and bindings");
        const auto expectedBatches = draws.size() * ((quads + 4095u) / 4096u);
        Check(prepared.plan.batches.size() == expectedBatches, "draw count");
        if (stale) ++prepared.materials[0].stamp.registry;
        list_->EndQuery(timestamps_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 0);
        std::optional<SceneBindingProbe> sceneProbe;
        if (bindingCase != BindingCase::None)
        {
            sceneProbe.emplace(device_, textures_->GetGPUDescriptorHandleForHeapStart(), step_);
            sceneProbe->Bind(*list_.Get(), *textures_.Get());
            sceneProbe->Draw(*list_.Get(), 0, 4);
            const D3D12_RECT particleScissor{4, 0, 8, size};
            list_->RSSetScissorRects(1, &particleScissor);
        }
        const auto set = renderer_.Record(*list_.Get(), prepared, true, *textures_.Get(), step_, live, identity, threshold);
        const auto transparent = renderer_.Record(*list_.Get(), prepared, false, *textures_.Get(), step_, live, identity, threshold);
        const auto recorded = set.draws + transparent.draws;
        if (sceneProbe)
        {
            if (bindingCase == BindingCase::ParticleSwitch)
                sceneProbe->Bind(*list_.Get(), *textures_.Get());
            sceneProbe->Draw(*list_.Get(), 8, size);
        }
        list_->EndQuery(timestamps_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 1);
        list_->ResolveQueryData(timestamps_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 0, 2, timing_.Get(), 0);
        Check(recorded == (stale ? 0u : expectedBatches), "production record count");
        Check(set.quads + transparent.quads == (stale ? 0u : draws.size() * quads), "production quad count");
        Barrier(*list_.Get(), *color_.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE);
        D3D12_TEXTURE_COPY_LOCATION output{};
        output.pResource = readback_.Get();
        output.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        output.PlacedFootprint = footprint_;
        D3D12_TEXTURE_COPY_LOCATION src{};
        src.pResource = color_.Get();
        list_->CopyTextureRegion(&output, 0, 0, 0, &src, nullptr);
        Barrier(*list_.Get(), *color_.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
        Submit();
        const D3D12_RANGE timingRange{0, 2 * sizeof(uint64_t)}, written{};
        void* ticks = nullptr;
        Hr(timing_->Map(0, &timingRange, &ticks), "map timing");
        const auto* time = static_cast<const uint64_t*>(ticks);
        Check(frequency_ && time[1] >= time[0], "GPU timestamp order");
        std::printf("timing format=%u frame=%llu draws=%u ticks=%llu frequency=%llu gpu_ms=%.6f\n",
            static_cast<unsigned>(format_), static_cast<unsigned long long>(frame_), recorded,
            static_cast<unsigned long long>(time[1] - time[0]), static_cast<unsigned long long>(frequency_),
            1000.0 * static_cast<double>(time[1] - time[0]) / static_cast<double>(frequency_));
        timing_->Unmap(0, &written);
        const D3D12_RANGE read{0, static_cast<SIZE_T>(readbackBytes_)};
        void* mapped = nullptr;
        Hr(readback_->Map(0, &read, &mapped), "map readback");
        const uint32_t pixelBytes = format_ == DXGI_FORMAT_R8G8B8A8_UNORM ? 4 : 16;
        const auto* pixel = static_cast<const uint8_t*>(mapped) + 8 * footprint_.Footprint.RowPitch + 8 * pixelBytes;
        Color result{};
        if (pixelBytes == 16) std::memcpy(result.data(), pixel, 16);
        else for (uint32_t i = 0; i < 4; ++i) result[i] = pixel[i] / 255.0f;
        Color before{}, middle{};
        if (sceneProbe)
            for (uint32_t i = 0; i < 4; ++i)
            {
                before[i] = (pixel - 6 * pixelBytes)[i] / 255.0f;
                middle[i] = (pixel - 2 * pixelBytes)[i] / 255.0f;
            }
        readback_->Unmap(0, &written);
        if (sceneProbe)
        {
            CheckColor("opaque-before", before, {125 / 255.0f, 123 / 255.0f, .25f, 1}, nativeTolerance);
            if (bindingCase == BindingCase::ParticleSwitch)
                CheckColor("SET-between-scene-draws", middle, Source(0xff554422), nativeTolerance);
        }
        return result;
    }
};

void Run(ID3D12Device& device, bool unorm)
{
    Fixture fixture(device, unorm ? DXGI_FORMAT_R8G8B8A8_UNORM : DXGI_FORMAT_R32G32B32A32_FLOAT);
    const auto tolerance = unorm ? nativeTolerance : floatTolerance;
    const uint32_t source = 0x9e3dbeb4, newer = 0x77608329, opaque = 0xe16d2daa;
    CheckColor("SET below", fixture.Render({{0, source}}), background, tolerance);
    CheckColor("SET above", fixture.Render({{0, opaque}}), Source(opaque), tolerance);
    for (uint32_t mode = 1; mode < 6; ++mode)
    {
        char label[20];
        std::snprintf(label, sizeof(label), "blend-%u", mode);
        CheckColor(label, fixture.Render({{mode, source}}), Over(mode, Source(source), background, unorm), tolerance);
    }
    CheckColor("depth-occlusion", fixture.Render({{1, source, .75f}}, .5f), background, tolerance);
    CheckColor("depth-equal", fixture.Render({{1, source, .5f}}, .5f),
        Over(1, Source(source), background, unorm), tolerance);
    CheckColor("SET-depth-write", fixture.Render({{0, opaque, .25f}, {1, source, .75f}}), Source(opaque), tolerance);
    CheckColor("transparent-no-depth-write", fixture.Render({{1, source, .25f}, {1, newer, .75f}}),
        Over(1, Source(newer), Over(1, Source(source), background, unorm), unorm), tolerance);
    CheckColor("transparent-reverse-order", fixture.Render({{1, newer, .75f}, {1, source, .25f}}),
        Over(1, Source(source), Over(1, Source(newer), background, unorm), unorm), tolerance);
    CheckColor("stale-material", fixture.Render({{0, opaque}}, 1, true), background, tolerance);
    const auto linear = [](float v) { return v <= .04045f ? v / 12.92f : std::pow((v + .055f) / 1.055f, 2.4f); };
    const Color red{1, 125 / 255.0f, 0, 1};
    const Color green{0, 125 / 255.0f, 123 / 255.0f, 1};
    CheckColor("wrap", fixture.Render({{0, 0xffffffff, .5f, -.25f, 1}}), green, tolerance);
    CheckColor("clamp", fixture.Render({{0, 0xffffffff, .5f, -.25f, 1, true}}), red, tolerance);
    CheckColor("srgb", fixture.Render({{0, 0xffffffff, .5f, .25f, 2}}), {1, unorm ? red[1] : linear(red[1]), 0, 1}, tolerance);
    CheckColor("mip-1", fixture.Render({{0, 0xffffffff, .5f, 0, 1, false, 64}}), {0,0,1,1}, tolerance);
    CheckColor("slot-grow-tail-40001", fixture.Render({{0, opaque}}, 1, false, 40001), Source(opaque), tolerance);
    CheckColor("slot-grow-peer-tail-42003", fixture.Render({{0, opaque}}, 1, false, 42003), Source(opaque), tolerance);
    CheckColor("slot-reuse-peer", fixture.Render({{0, opaque}}), Source(opaque), tolerance);
    CheckColor("slot-reuse-grown", fixture.Render({{0, opaque}}), Source(opaque), tolerance);
}
}

int wmain(int argc, wchar_t** argv)
{
    try
    {
        const bool bindingsOnly = argc == 3 && std::wcscmp(argv[2], L"bindings") == 0;
        const bool hudOnly = argc == 3 && std::wcscmp(argv[2], L"hud") == 0;
        const bool hudJoined = argc == 3 && std::wcscmp(argv[2], L"hud-joined") == 0;
        Check(argc == 2 || bindingsOnly || hudOnly || hudJoined, "adapter warp or RTX, optional bindings or hud or hud-joined");
        ComPtr<ID3D12Debug1> debug;
        Hr(D3D12GetDebugInterface(IID_PPV_ARGS(debug.GetAddressOf())), "Debug Layer");
        debug->EnableDebugLayer();
        debug->SetEnableGPUBasedValidation(TRUE);
        ComPtr<IDXGIFactory6> factory;
        Hr(CreateDXGIFactory2(0, IID_PPV_ARGS(factory.GetAddressOf())), "DXGI factory");
        ComPtr<IDXGIAdapter1> adapter;
        if (std::wcscmp(argv[1], L"warp") == 0)
            Hr(factory->EnumWarpAdapter(IID_PPV_ARGS(adapter.GetAddressOf())), "WARP");
        else
            for (uint32_t i = 0;; ++i)
            {
                Hr(factory->EnumAdapters1(i, adapter.ReleaseAndGetAddressOf()), "requested hardware");
                DXGI_ADAPTER_DESC1 d{};
                Hr(adapter->GetDesc1(&d), "adapter description");
                if (std::wcsstr(d.Description, argv[1])) break;
            }
        DXGI_ADAPTER_DESC1 d{};
        Hr(adapter->GetDesc1(&d), "adapter description");
        std::printf("adapter=%ls debug=enabled gbv=enabled\n", d.Description);
        ComPtr<ID3D12Device> device;
        Hr(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(device.GetAddressOf())), "D3D12 device");
        ComPtr<ID3D12InfoQueue> info;
        Hr(device.As(&info), "info queue");
        try
        {
            if (hudJoined)
            {
                Fixture fixture(*device.Get(), DXGI_FORMAT_R8G8B8A8_UNORM, true);
                CheckColor("joined HUD draw", fixture.RenderHud(0.9f, 1, false, true), {1, 1, 1, 1}, nativeTolerance);
            }
            else if (hudOnly)
            {
                Fixture fixture(*device.Get(), DXGI_FORMAT_R8G8B8A8_UNORM, true);
                CheckColor("hud sky", fixture.RenderHud(1, 1), {1, 1, 1, 1}, nativeTolerance);
                CheckColor("hud occluded by hands", fixture.RenderHud(1, 0.7f), background, nativeTolerance);
                CheckColor("hud occluded by near world", fixture.RenderHud(0.01f, 1), background, nativeTolerance);
                CheckColor("hud visible in front of world", fixture.RenderHud(0.9f, 1), {1, 1, 1, 1}, nativeTolerance);
                const float fade = 2 * (0.5f - 0.3003f - 0.1f) * (0.5f - 0.3003f - 0.1f) * 1.3f * 1.3f;
                CheckColor("hud hand intersection fade", fixture.RenderHud(1, 0.8008f),
                    Over(1, {fade, fade, fade, fade}, background, true), nativeTolerance);
                CheckColor("hud world domain rejected", fixture.RenderHud(1, 1, true), background, nativeTolerance);
            }
            else if (bindingsOnly)
            {
                Fixture fixture(*device.Get(), DXGI_FORMAT_R8G8B8A8_UNORM);
                const auto reference = fixture.Render({}, 1, false, 1, BindingCase::Reference);
                CheckColor("scene-without-switch", reference, {125 / 255.0f, 123 / 255.0f, .25f, 1}, nativeTolerance);
                const auto restored = fixture.Render({{0, 0xff554422}}, 1, false, 1, BindingCase::ParticleSwitch);
                CheckColor("scene-restored-bindings", restored, reference, nativeTolerance);
            }
            else
            {
                Run(*device.Get(), true);
                Run(*device.Get(), false);
            }
        }
        catch (const std::exception& e)
        {
            std::fprintf(stderr, "fixture: %s\n", e.what());
            throw;
        }
        uint32_t errors = 0;
        for (UINT64 i = 0; i < info->GetNumStoredMessages(); ++i)
        {
            SIZE_T bytes = 0;
            Hr(info->GetMessage(i, nullptr, &bytes), "debug message length");
            std::vector<uint8_t> data(bytes);
            auto* message = reinterpret_cast<D3D12_MESSAGE*>(data.data());
            Hr(info->GetMessage(i, message, &bytes), "debug message");
            std::printf("D3D12 severity=%u id=%u %s\n", message->Severity, message->ID, message->pDescription);
            errors += message->Severity <= D3D12_MESSAGE_SEVERITY_ERROR;
        }
        Check(errors == 0, "Debug Layer errors");
        std::puts(hudJoined ? "PASS joined World and HUD, one renderer, fence slot and command list, separate uploads" :
            hudOnly ? "PASS production HUD particle PSO, separate depth occlusion, intersection fade and domain rejection" :
            bindingsOnly ? "PASS scene root binding restoration" :
            "PASS particle production PSOs, renderer and generated DDS upload");
        return 0;
    }
    catch (const std::exception& e)
    {
        std::fprintf(stderr, "FAIL %s\n", e.what());
        return 1;
    }
}
