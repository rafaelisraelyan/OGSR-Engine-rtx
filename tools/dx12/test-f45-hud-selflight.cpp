#include "GameDx12HudSelflight.h"

#include <d3d12sdklayers.h>
#include <d3dcompiler.h>
#include <dxgi1_6.h>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <optional>
#include <stdexcept>

namespace gamehud12 {
struct SelflightPipelineCacheTestAccess
{
    using Stage = SelflightPipelineCache::CreateStage;

    template <class Create>
    static auto Find(SelflightPipelineCache& cache, ID3D12Device& device, const SelflightPipelineKey& key,
        const Create& create)
    {
        return cache.Find(device, key, create);
    }
};
}

namespace {
using Microsoft::WRL::ComPtr;

void Require(bool condition, const char* message)
{
    if (!condition)
        throw std::runtime_error(message);
}

void Check(HRESULT result, const char* operation)
{
    if (FAILED(result))
    {
        std::fprintf(stderr, "%s hr=0x%08lx\n", operation, static_cast<unsigned long>(result));
        throw std::runtime_error(operation);
    }
}

ComPtr<ID3DBlob> Compile(const std::string& source, const char* entry, const char* target)
{
    ComPtr<ID3DBlob> binary, errors;
    const auto hr = D3DCompile(source.data(), source.size(), "hud-selflight", nullptr, nullptr,
        entry, target, D3DCOMPILE_ENABLE_STRICTNESS, 0, binary.GetAddressOf(), errors.GetAddressOf());
    if (errors)
        std::fprintf(stderr, "%s", static_cast<const char*>(errors->GetBufferPointer()));
    Check(hr, entry);
    return binary;
}

ComPtr<ID3D12Resource> Resource(ID3D12Device& device, D3D12_HEAP_TYPE type,
    D3D12_RESOURCE_DESC desc, D3D12_RESOURCE_STATES state)
{
    const D3D12_HEAP_PROPERTIES heap{type, D3D12_CPU_PAGE_PROPERTY_UNKNOWN, D3D12_MEMORY_POOL_UNKNOWN, 1, 1};
    ComPtr<ID3D12Resource> resource;
    Check(device.CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr,
        IID_PPV_ARGS(resource.GetAddressOf())), "resource");
    return resource;
}

ComPtr<ID3D12DescriptorHeap> Heap(ID3D12Device& device, D3D12_DESCRIPTOR_HEAP_TYPE type)
{
    const D3D12_DESCRIPTOR_HEAP_DESC desc{type, 1, type == D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV
        ? D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE : D3D12_DESCRIPTOR_HEAP_FLAG_NONE, 0};
    ComPtr<ID3D12DescriptorHeap> result;
    Check(device.CreateDescriptorHeap(&desc, IID_PPV_ARGS(result.GetAddressOf())), "heap");
    return result;
}

void Transition(ID3D12GraphicsCommandList& list, ID3D12Resource& resource,
    D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after)
{
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition = {&resource, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, before, after};
    list.ResourceBarrier(1, &barrier);
}

gamehud12::EmissiveSource StockSource()
{
    gamehud12::EmissiveSource source;
    source.family = gamehud12::EmissiveFamily::Selflight;
    auto& normal = source.normal.state;
    normal.raster.FillMode = D3D11_FILL_SOLID;
    normal.raster.CullMode = D3D11_CULL_NONE;
    normal.raster.DepthClipEnable = TRUE;
    normal.depth.DepthEnable = TRUE;
    normal.depth.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
    normal.depth.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;
    normal.depth.StencilEnable = TRUE;
    normal.stencilReference = 1;
    normal.depth.StencilReadMask = 255;
    normal.depth.StencilWriteMask = 127;
    normal.depth.FrontFace = normal.depth.BackFace = {D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_KEEP,
        D3D11_STENCIL_OP_REPLACE, D3D11_COMPARISON_ALWAYS};
    normal.blend.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    normal.sampler.Filter = D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT;
    normal.sampler.AddressU = normal.sampler.AddressV = normal.sampler.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    normal.sampler.ComparisonFunc = D3D11_COMPARISON_ALWAYS;
    normal.sampler.MaxLOD = D3D11_FLOAT32_MAX;
    source.special.state = normal;
    source.special.state.depth.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    // models\\selflightl l_special не меняет stencil, ResetDescription оставляет ALWAYS/KEEP.
    source.special.state.depth.StencilReadMask = 255;
    source.special.state.depth.StencilWriteMask = 255;
    source.special.state.depth.FrontFace = source.special.state.depth.BackFace =
        {D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_KEEP, D3D11_COMPARISON_ALWAYS};
    source.special.state.stencilReference = UINT32_MAX;
    return source;
}

gamehud12::SelflightPipelineKey CheckSelectedStates()
{
    const auto source = StockSource();
    gamehud12::SelflightPipelineKey key, spare;
    const char* reason = nullptr;
    Require(gamehud12::ResolveSelflightPipelineKey(source, false, key, &reason) && !reason,
        "reject r3 models/selflightl default special stencil");
    auto changed = source;
    changed.special.state.depth.StencilEnable = FALSE;
    Require(gamehud12::ResolveSelflightPipelineKey(changed, false, spare) && key == spare,
        "equivalent disabled stencil changed the pipeline key");
    changed = source;
    changed.special.state.depth.FrontFace.StencilFunc = D3D11_COMPARISON_EQUAL;
    Require(!gamehud12::ResolveSelflightPipelineKey(changed, false, spare, &reason) &&
        reason && std::strcmp(reason, "special_stencil") == 0, "stencil coverage test was ignored");
    changed = source;
    changed.special.state.depth.BackFace.StencilDepthFailOp = D3D11_STENCIL_OP_REPLACE;
    Require(!gamehud12::ResolveSelflightPipelineKey(changed, false, spare, &reason) &&
        reason && std::strcmp(reason, "special_stencil") == 0, "special stencil side effect was ignored");
    changed = source;
    changed.family = gamehud12::EmissiveFamily::Detector3;
    Require(!gamehud12::ResolveSelflightPipelineKey(changed, false, spare), "Detector3 passed stock gate");
    changed = source;
    changed.special.state.sampler.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT;
    Require(!gamehud12::ResolveSelflightPipelineKey(changed, false, spare), "mismatched sampler passed stock gate");
    std::puts("PASS r3 models/selflightl special stencil, depth and sampler contract; stencil test/write controls");
    return key;
}

int Encode(double linear)
{
    const auto result = linear <= 0.0031308 ? 12.92 * linear : 1.055 * std::pow(linear, 1.0 / 2.4) - 0.055;
    return static_cast<int>(std::lround(255 * result));
}

class LifetimeMarker final : public IUnknown
{
public:
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** object) override
    {
        if (!object)
            return E_POINTER;
        if (id == __uuidof(IUnknown))
        {
            *object = static_cast<IUnknown*>(this);
            AddRef();
            return S_OK;
        }
        *object = nullptr;
        return E_NOINTERFACE;
    }

    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
    ULONG STDMETHODCALLTYPE Release() override { return --refs; }

    std::atomic<ULONG> refs{1};
};

void VerifyLevelPrewarm(ID3D12Device& device, const D3D12_GRAPHICS_PIPELINE_STATE_DESC& blueprint,
    ID3DBlob& serialized, ID3DBlob& vertex, ID3DBlob& pixel, ID3DBlob& coverage,
    const gamehud12::SelflightPipelineKey& normal)
{
    using Cache = gamehud12::SelflightPipelineCache;
    using Access = gamehud12::SelflightPipelineCacheTestAccess;
    Cache cache;
    cache.Configure(blueprint, serialized, vertex, pixel, &pixel, &coverage);
    auto prepass = normal;
    prepass.coverage = true;
    auto shaded = normal;
    shaded.contact = true;
    unsigned blockedCreations = 0;
    const auto drawLookup = [&](const auto& requested)
    {
        return Access::Find(cache, device, requested, [&](Access::Stage, auto&&)
        {
            ++blockedCreations;
            return E_OUTOFMEMORY;
        });
    };
    Require(!drawLookup(normal).pipeline && blockedCreations == 1,
        "first equip without prewarm must reach the creation-stage oracle");
    Require(cache.Prewarm(device, normal, true), "level prewarm must prepare selected PSOs");
    blockedCreations = 0;
    const auto warm = drawLookup(normal);
    const auto warmPrepass = drawLookup(prepass);
    const auto warmShaded = drawLookup(shaded);
    Require(warm.pipeline && warmPrepass.pipeline && warmShaded.pipeline && blockedCreations == 0 &&
            warm.root == warmPrepass.root && warm.root == warmShaded.root,
        "warm equip must bind all selected variants without creation");
    auto otherSampler = normal;
    otherSampler.sampler.address[0] = normal.sampler.address[0] == D3D12_TEXTURE_ADDRESS_MODE_WRAP
        ? D3D12_TEXTURE_ADDRESS_MODE_CLAMP : D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    Require(!drawLookup(otherSampler).pipeline && blockedCreations != 0,
        "different sampler must miss the level-prewarmed entry");
    cache.Reset();
    Require(!drawLookup(normal).pipeline, "level reset must drop prewarmed entries");
    std::puts("level_prewarm cold_create_oracle=PASS equip_without_creation=PASS contact_variants=3 distinct_sampler=PASS reset=PASS");
}

void VerifyCache(ID3D12Device& device, const D3D12_GRAPHICS_PIPELINE_STATE_DESC& blueprint,
    ID3DBlob& serialized, ID3DBlob& vertex, ID3DBlob& pixel, const gamehud12::SelflightPipelineKey& key)
{
    using Cache = gamehud12::SelflightPipelineCache;
    using Access = gamehud12::SelflightPipelineCacheTestAccess;
    using Stage = Access::Stage;
    constexpr const char* names[]{"deserialize", "serialize", "root", "pipeline"};
    constexpr GUID markerId{0xc38e591d, 0x9008, 0x4ea0, {0xb6, 0xcb, 0x16, 0xa8, 0x0d, 0x76, 0xd8, 0x26}};
    const auto both = [](Cache::Binding binding) { return binding.root && binding.pipeline; };
    const auto neither = [](Cache::Binding binding) { return !binding.root && !binding.pipeline; };

    LifetimeMarker rootMarker, pipelineMarker;
    Cache cache;
    auto other = key;
    other.cull = D3D12_CULL_MODE_FRONT;
    other.sampler.address[0] = key.sampler.address[0] == D3D12_TEXTURE_ADDRESS_MODE_WRAP
        ? D3D12_TEXTURE_ADDRESS_MODE_CLAMP : D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    std::optional<Stage> failAt;
    HRESULT simulatedFailure = E_OUTOFMEMORY;
    std::array<unsigned, 4> calls{};
    const auto intercept = [&](Stage stage, auto&& create) -> HRESULT
    {
        ++calls[static_cast<size_t>(stage)];
        return failAt == stage ? simulatedFailure : create();
    };
    const auto find = [&](auto& requested) { return Access::Find(cache, device, requested, intercept); };
    const auto configure = [&] { cache.Configure(blueprint, serialized, vertex, pixel, &pixel); };

    configure();
    const auto normal = find(key);
    Require(both(normal), "cold normal pipeline");
    auto contactKey = key;
    contactKey.contact = true;
    contactKey.cull = key.cull == D3D12_CULL_MODE_FRONT ? D3D12_CULL_MODE_BACK : D3D12_CULL_MODE_FRONT;
    failAt = Stage::Root;
    calls.fill(0);
    const auto contact = find(contactKey);
    Require(both(contact) && contact.root == normal.root && contact.pipeline != normal.pipeline &&
            calls == std::array<unsigned, 4>{0, 0, 0, 1},
        "same sampler must reuse root and create only the distinct PSO");
    failAt.reset();
    calls.fill(0);
    const auto distinct = find(other);
    Require(both(distinct) && distinct.root != normal.root && calls == std::array<unsigned, 4>{1, 1, 1, 1},
        "different sampler inherited another root");
    cache.Reset();
    std::puts("cache same_sampler_root_reuse=PASS different_sampler_isolated=PASS");

    for (size_t step = 0; step < std::size(names); ++step)
    {
        configure();
        const auto ready = find(key);
        Require(both(ready), "ready key");
        calls.fill(0);
        failAt = static_cast<Stage>(step);
        Require(neither(find(other)), "failed candidate returned a binding");
        for (size_t i = 0; i < calls.size(); ++i)
            Require(calls[i] == (i <= step ? 1u : 0u), "creation continued beyond injected failure");
        calls.fill(0);
        Require(find(key).root == ready.root && find(key).pipeline == ready.pipeline,
            "failure damaged previously published key");
        Require(calls == std::array<unsigned, 4>{}, "existing key recreated after another key failed");
        failAt.reset();
        const auto recovered = find(other);
        Require(both(recovered) && calls == std::array<unsigned, 4>{1, 1, 1, 1},
            "transient creation failure did not recover in one retry");
        calls.fill(0);
        const auto hit = find(other);
        Require(hit.root == recovered.root && hit.pipeline == recovered.pipeline && calls == std::array<unsigned, 4>{},
            "retry did not publish a stable cache hit");
        cache.Reset();
        std::printf("cache injected_stage=%s hr=E_OUTOFMEMORY retry=PASS subsequent_hit=PASS other_key=PASS\n", names[step]);
    }

    configure();
    failAt = Stage::Pipeline;
    simulatedFailure = E_INVALIDARG;
    calls.fill(0);
    Require(neither(find(other)) && calls == std::array<unsigned, 4>{1, 1, 1, 1}, "invalid key not tested");
    failAt.reset();
    calls.fill(0);
    Require(neither(find(other)) && calls == std::array<unsigned, 4>{}, "immutable invalid key recreated");
    Require(both(find(key)), "invalid key denied another key");
    cache.Reset();
    calls.fill(0);
    Require(neither(find(other)) && calls == std::array<unsigned, 4>{}, "reset left a usable configuration");
    std::puts("cache invalid_key=PASS no_repeat=PASS other_key=PASS reset_rejects_unconfigured=PASS");

    const auto checkRefs = [&](ULONG expected)
    {
        Require(rootMarker.refs == expected && pipelineMarker.refs == expected, "GPU object ownership");
    };
    const auto track = [&](Cache::Binding binding)
    {
        Require(both(binding), "lifetime candidate");
        Check(binding.root->SetPrivateDataInterface(markerId, &rootMarker), "root marker");
        Check(binding.pipeline->SetPrivateDataInterface(markerId, &pipelineMarker), "pipeline marker");
        checkRefs(2);
    };
    configure();
    const auto final = find(other);
    track(final);
    cache.Reset();
    checkRefs(1);
    std::puts("cache reset_confirmed_completion=released_root_and_pso");

    configure();
    const auto quarantined = find(other);
    track(quarantined);
    cache.Quarantine();
    Require(neither(find(other)), "quarantine left a reusable binding");
    checkRefs(2);
    // В стенде эти два объекта не попадали в очередь, поэтому возвращаем отделённые ссылки.
    quarantined.pipeline->Release();
    quarantined.root->Release();
    checkRefs(1);
    std::puts("cache quarantine_unknown_completion=retained_root_and_pso lookup=empty");
}
}

int wmain(int argc, wchar_t** argv)
try
{
    const bool warp = argc == 2 && std::wcscmp(argv[1], L"warp") == 0;
    const bool cpu = argc == 2 && std::wcscmp(argv[1], L"cpu") == 0;
    Require(argc == 2 && (warp || cpu || std::wcscmp(argv[1], L"rtx") == 0), "usage: cpu|warp|rtx");
    const auto key = CheckSelectedStates();
    if (cpu)
        return 0;
    ComPtr<ID3D12Debug1> debug;
    Check(D3D12GetDebugInterface(IID_PPV_ARGS(debug.GetAddressOf())), "debug layer");
    debug->EnableDebugLayer();
    debug->SetEnableGPUBasedValidation(TRUE);
    ComPtr<IDXGIFactory4> factory;
    Check(CreateDXGIFactory2(0, IID_PPV_ARGS(factory.GetAddressOf())), "factory");
    ComPtr<IDXGIAdapter1> adapter;
    if (warp)
        Check(factory->EnumWarpAdapter(IID_PPV_ARGS(adapter.GetAddressOf())), "WARP");
    else
    {
        for (UINT index = 0; factory->EnumAdapters1(index, adapter.ReleaseAndGetAddressOf()) == S_OK; ++index)
        {
            DXGI_ADAPTER_DESC1 desc{};
            Check(adapter->GetDesc1(&desc), "adapter desc");
            if (desc.VendorId == 0x10de && !(desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE))
                break;
        }
    }
    Require(adapter.Get() != nullptr, "requested adapter missing");
    DXGI_ADAPTER_DESC1 adapterInfo{};
    Check(adapter->GetDesc1(&adapterInfo), "adapter name");
    std::printf("adapter=%ls DebugLayer=1 GBV=1\n", adapterInfo.Description);
    ComPtr<ID3D12Device> device;
    Check(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(device.GetAddressOf())), "device");

    D3D12_ROOT_PARAMETER root[2]{};
    root[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    root[0].Constants = {1, 0, 4};
    const D3D12_DESCRIPTOR_RANGE textureRange{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 0, 0, 0};
    root[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    root[1].DescriptorTable = {1, &textureRange};
    root[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    auto initialSampler = key.sampler.Static();
    initialSampler.Filter = D3D12_FILTER_MIN_MAG_MIP_POINT;
    const D3D12_ROOT_SIGNATURE_DESC rootDesc{2, root, 1, &initialSampler};
    ComPtr<ID3DBlob> serialized;
    Check(D3D12SerializeRootSignature(&rootDesc, D3D_ROOT_SIGNATURE_VERSION_1, serialized.GetAddressOf(), nullptr),
        "root serialization");

    const std::string shader = std::string(gamehud12::kHudSelflightMathHlsl) + R"(
Texture2D base : register(t0);
SamplerState selected : register(s0);
cbuffer State : register(b1) { float accumAlpha; float z; uint mode; uint pad; }
float4 vs(uint id : SV_VertexID) : SV_Position
{
    const float2 a[3] = { float2(-1, -1), float2(-1, 3), float2(3, -1) };
    return float4(a[id], z, 1);
}
float4 ps() : SV_Target
{
    if (mode == 0) return float4(1, 0, 1, 1);
    if (mode == 3) return float4(0, 1, 0, 1);
    const float3 sampleLinear = DecodeHudSelflight(base.SampleLevel(selected, float2(.5, .5), 0).rgb);
    const float3 lit = sampleLinear * .25;
    const float3 color = saturate(mode == 2 ? lit : ComposeHudSelflight(lit, sampleLinear, accumAlpha));
    return float4(max(min(12.92f * color, 0.04045f), 1.055f * pow(color, 1.0f / 2.4f) - 0.055f), 1);
}
)";
    auto vs = Compile(shader, "vs", "vs_5_0");
    auto ps = Compile(shader, "ps", "ps_5_0");
    D3D12_GRAPHICS_PIPELINE_STATE_DESC blueprint{};
    blueprint.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    blueprint.SampleMask = UINT_MAX;
    blueprint.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    blueprint.DepthStencilState.DepthEnable = TRUE;
    blueprint.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
    blueprint.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    blueprint.NumRenderTargets = 1;
    blueprint.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
    blueprint.DSVFormat = DXGI_FORMAT_D32_FLOAT;
    blueprint.SampleDesc.Count = 1;
    auto coverage = Compile("void main() {}", "main", "ps_5_0");
    VerifyLevelPrewarm(*device.Get(), blueprint, *serialized.Get(), *vs.Get(), *ps.Get(), *coverage.Get(), key);
    VerifyCache(*device.Get(), blueprint, *serialized.Get(), *vs.Get(), *ps.Get(), key);
    gamehud12::SelflightPipelineCache cache;
    cache.Configure(blueprint, *serialized.Get(), *vs.Get(), *ps.Get());
    const auto pipelines = cache.Find(*device.Get(), key);
    Require(pipelines.root && pipelines.pipeline, "selected sampler PSO");
    Require(cache.Find(*device.Get(), key).pipeline == pipelines.pipeline, "PSO warm cache");

    constexpr UINT width = 6;
    D3D12_RESOURCE_DESC buffer{D3D12_RESOURCE_DIMENSION_BUFFER, 0, 256, 1, 1, 1,
        DXGI_FORMAT_UNKNOWN, {1, 0}, D3D12_TEXTURE_LAYOUT_ROW_MAJOR, D3D12_RESOURCE_FLAG_NONE};
    auto upload = Resource(*device.Get(), D3D12_HEAP_TYPE_UPLOAD, buffer, D3D12_RESOURCE_STATE_GENERIC_READ);
    auto readback = Resource(*device.Get(), D3D12_HEAP_TYPE_READBACK, buffer, D3D12_RESOURCE_STATE_COPY_DEST);
    const D3D12_RANGE noRead{};
    void* data = nullptr;
    Check(upload->Map(0, &noRead, &data), "source map");
    const uint8_t texels[]{16, 48, 80, 255, 160, 128, 96, 255};
    std::memcpy(data, texels, sizeof(texels));
    upload->Unmap(0, nullptr);
    D3D12_RESOURCE_DESC image{D3D12_RESOURCE_DIMENSION_TEXTURE2D, 0, 2, 1, 1, 1,
        DXGI_FORMAT_R8G8B8A8_TYPELESS, {1, 0}, D3D12_TEXTURE_LAYOUT_UNKNOWN, D3D12_RESOURCE_FLAG_NONE};
    auto texture = Resource(*device.Get(), D3D12_HEAP_TYPE_DEFAULT, image, D3D12_RESOURCE_STATE_COPY_DEST);
    image.Width = width;
    image.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    image.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    auto color = Resource(*device.Get(), D3D12_HEAP_TYPE_DEFAULT, image, D3D12_RESOURCE_STATE_RENDER_TARGET);
    image.Format = DXGI_FORMAT_D32_FLOAT;
    image.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
    auto depth = Resource(*device.Get(), D3D12_HEAP_TYPE_DEFAULT, image, D3D12_RESOURCE_STATE_DEPTH_WRITE);
    auto srvHeap = Heap(*device.Get(), D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    auto rtvHeap = Heap(*device.Get(), D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    auto dsvHeap = Heap(*device.Get(), D3D12_DESCRIPTOR_HEAP_TYPE_DSV);
    const auto rtv = rtvHeap->GetCPUDescriptorHandleForHeapStart();
    const auto dsv = dsvHeap->GetCPUDescriptorHandleForHeapStart();
    device->CreateRenderTargetView(color.Get(), nullptr, rtv);
    device->CreateDepthStencilView(depth.Get(), nullptr, dsv);
    D3D12_SHADER_RESOURCE_VIEW_DESC srv{DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_SRV_DIMENSION_TEXTURE2D,
        D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING};
    srv.Texture2D.MipLevels = 1;
    device->CreateShaderResourceView(texture.Get(), &srv, srvHeap->GetCPUDescriptorHandleForHeapStart());

    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> list;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12Fence> fence;
    const D3D12_COMMAND_QUEUE_DESC queueDesc{};
    Check(device->CreateCommandQueue(&queueDesc, IID_PPV_ARGS(queue.GetAddressOf())), "queue");
    Check(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(allocator.GetAddressOf())), "allocator");
    Check(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), nullptr,
        IID_PPV_ARGS(list.GetAddressOf())), "command list");
    Check(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(fence.GetAddressOf())), "fence");
    D3D12_TEXTURE_COPY_LOCATION src{upload.Get(), D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
    src.PlacedFootprint = {0, {DXGI_FORMAT_R8G8B8A8_UNORM, 2, 1, 1, 256}};
    D3D12_TEXTURE_COPY_LOCATION dst{texture.Get(), D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
    list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
    Transition(*list.Get(), *texture.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    const D3D12_VIEWPORT viewport{0, 0, width, 1, 0, 1};
    list->RSSetViewports(1, &viewport);
    list->OMSetRenderTargets(1, &rtv, FALSE, &dsv);
    const float empty[]{0, 0, 0, 0};
    list->ClearRenderTargetView(rtv, empty, 0, nullptr);
    list->ClearDepthStencilView(dsv, D3D12_CLEAR_FLAG_DEPTH, 1, 0, 0, nullptr);
    list->SetGraphicsRootSignature(pipelines.root);
    list->SetPipelineState(pipelines.pipeline);
    list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ID3D12DescriptorHeap* heaps[]{srvHeap.Get()};
    list->SetDescriptorHeaps(1, heaps);
    list->SetGraphicsRootDescriptorTable(1, srvHeap->GetGPUDescriptorHandleForHeapStart());
    const auto draw = [&](LONG x, float pda, float z, uint32_t mode)
    {
        const D3D12_RECT region{x, 0, x + 1, 1};
        const struct { float alpha, z; uint32_t mode, pad; } constants{gamehud12::SelflightAccumulatorAlpha(pda), z, mode, 0};
        list->RSSetScissorRects(1, &region);
        list->SetGraphicsRoot32BitConstants(0, 4, &constants, 0);
        list->DrawInstanced(3, 1, 0, 0);
    };
    draw(1, 0, .5f, 1);
    draw(2, .5f, .5f, 1);
    draw(3, 0, .2f, 0);
    draw(3, 0, .5f, 1);
    draw(4, 0, .5f, 2);
    draw(5, 0, .5f, 1);
    draw(5, 0, .25f, 3);
    Transition(*list.Get(), *color.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE);
    src = {color.Get(), D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
    dst = {readback.Get(), D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
    dst.PlacedFootprint = {0, {DXGI_FORMAT_R8G8B8A8_UNORM, width, 1, 1, 256}};
    list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
    Check(list->Close(), "close");
    ID3D12CommandList* lists[]{list.Get()};
    queue->ExecuteCommandLists(1, lists);
    Check(queue->Signal(fence.Get(), 1), "signal");
    HANDLE event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    Require(event != nullptr, "fence event");
    Check(fence->SetEventOnCompletion(1, event), "completion event");
    const auto completed = WaitForSingleObject(event, 15000);
    CloseHandle(event);
    Require(completed == WAIT_OBJECT_0 && fence->GetCompletedValue() == 1, "fence timeout");
    Check(device->GetDeviceRemovedReason(), "device availability");

    const D3D12_RANGE cpuRead{0, width * 4};
    Check(readback->Map(0, &cpuRead, &data), "readback");
    std::array<uint8_t, width * 4> pixels{};
    std::memcpy(pixels.data(), data, pixels.size());
    readback->Unmap(0, &noRead);
    FILE* file = nullptr;
    Require(fopen_s(&file, "hud-selflight.rgba", "wb") == 0 && file, "raw evidence file");
    const auto bytes = std::fwrite(pixels.data(), 1, pixels.size(), file);
    std::fclose(file);
    Require(bytes == pixels.size(), "raw evidence write");
    for (UINT x = 0; x < width; ++x)
        std::printf("x=%u RGBA=%u,%u,%u,%u\n", x, pixels[4 * x], pixels[4 * x + 1], pixels[4 * x + 2], pixels[4 * x + 3]);
    Require(pixels[3] == 0 && pixels[15] == 255 && pixels[12] == 255 && pixels[13] == 0 && pixels[14] == 255,
        "absent/occluded oracle");
    Require(pixels[20] == 0 && pixels[21] == 255 && pixels[22] == 0, "near overlay oracle");
    for (UINT channel = 0; channel < 3; ++channel)
    {
        const double linear = std::pow((texels[channel] + texels[channel + 4]) / 510.0, 2.2);
        Require(std::abs(pixels[4 + channel] - Encode(2.25 * linear)) <= 1, "filtered raw bright");
        Require(std::abs(pixels[8 + channel] - Encode(1.25 * linear)) <= 1, "filtered raw dim");
        Require(std::abs(pixels[16 + channel] - Encode(.25 * linear)) <= 1, "source without emittance");
    }
    ComPtr<ID3D12InfoQueue> info;
    Check(device.As(&info), "info queue");
    for (UINT64 i = 0; i < info->GetNumStoredMessages(); ++i)
    {
        SIZE_T size = 0;
        Check(info->GetMessage(i, nullptr, &size), "message length");
        std::vector<uint8_t> messageBytes(size);
        auto* message = reinterpret_cast<D3D12_MESSAGE*>(messageBytes.data());
        Check(info->GetMessage(i, message, &size), "message");
        std::printf("severity=%d id=%u %s\n", message->Severity, message->ID, message->pDescription);
        Require(message->Severity > D3D12_MESSAGE_SEVERITY_ERROR, "Debug Layer error");
    }
    std::puts("PASS selected UNORM sampler, stock source math, depth, absent, two brightness values and nearer overlay");
    return 0;
}
catch (const std::exception& error)
{
    std::fprintf(stderr, "FAIL %s\n", error.what());
    return 1;
}
