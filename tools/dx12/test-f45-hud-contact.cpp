#include <Windows.h>
#include <DirectXMath.h>
#include <d3d12sdklayers.h>
#include <d3dcompiler.h>
#include <psapi.h>
#include <array>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>
#include "GameDx12NativeFrame.h"
#include "GameDx12HudContact.h"
#include "GameDx12Hud.h"
#include "GameDx12ObjectLighting.h"
#include "GameDx12Lighting.h"
#include "GameDx12PsoDiagnostics.h"
#include "GameDx12ShadowFilterHlsl.h"
#ifdef OGSR_TEST_HUD_CONTACT_PRODUCTION
#include <algorithm>
#include <charconv>
#include "GameDx12StaticScene.h"
#include "GameDx12ShadowFilter.h"
void Msg(const char* format, ...)
{
    va_list args;
    va_start(args, format);
    std::vprintf(format, args);
    va_end(args);
    std::puts("");
}
void GameDx12CollectStockDetectorSelflight(std::vector<gamehud12::EmissiveSource>&) {}
#include "pso/production-pso.inc"
GameDx12StaticScene12::~GameDx12StaticScene12() = default;
#else
#include "contact-scene-source.inc"
void Msg(const char*, ...) {} // Адаптер логирования standalone NativeFrame.
#endif

using Microsoft::WRL::ComPtr;
using namespace DirectX;
using Frame = GameDx12NativeFrame12;

#ifdef OGSR_TEST_HUD_CONTACT_PRODUCTION
struct GameDx12ProductionPsoProbe
{
    bool Create(ID3D12Device& device, std::string& reason) { return scene.CreatePipeline(&device, reason); }
    ID3D12RootSignature* Root() const { return scene.m_rootSignature.Get(); }
    ID3D12PipelineState* Coverage() const { return scene.m_hudContactPrepass.Get(); }
    ID3D12PipelineState* Baseline() const { return scene.m_pipelineSkeletal.Get(); }
    ID3D12PipelineState* Shaded() const { return scene.m_hudContactShaded.Get(); }
    bool HasShadowPageTable() const { return scene.m_shadowPageSampling; }

private:
    GameDx12StaticScene12 scene;
};
#endif

namespace
{
void Check(bool valid, const char* message)
{
    if (!valid)
        throw std::runtime_error(message);
}
void CheckHr(HRESULT hr, const char* message)
{
    if (FAILED(hr))
    {
        std::fprintf(stderr, "%s hr=0x%08x\n", message, unsigned(hr));
        throw std::runtime_error(message);
    }
}

void SampleMemory(IDXGIAdapter3* adapter, const char* stage)
{
    PERFORMANCE_INFORMATION system{};
    if (K32GetPerformanceInfo(&system, sizeof(system)))
        std::printf("%s ram_total=%zu ram_available=%zu commit=%zu commit_limit=%zu commit_peak=%zu\n", stage,
            system.PhysicalTotal * system.PageSize, system.PhysicalAvailable * system.PageSize,
            system.CommitTotal * system.PageSize, system.CommitLimit * system.PageSize, system.CommitPeak * system.PageSize);
    else
        std::printf("%s GetPerformanceInfo error=%lu\n", stage, GetLastError());
    PROCESS_MEMORY_COUNTERS_EX process{};
    if (K32GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&process), sizeof(process)))
        std::printf("%s private_commit=%zu peak_commit=%zu working_set=%zu peak_working_set=%zu\n", stage,
            process.PrivateUsage, process.PeakPagefileUsage, process.WorkingSetSize, process.PeakWorkingSetSize);
    if (!adapter)
        return;
    for (const auto segment : {DXGI_MEMORY_SEGMENT_GROUP_LOCAL, DXGI_MEMORY_SEGMENT_GROUP_NON_LOCAL})
    {
        DXGI_QUERY_VIDEO_MEMORY_INFO info{};
        const auto hr = adapter->QueryVideoMemoryInfo(0, segment, &info);
        std::printf("%s segment=%s hr=0x%08x budget=%llu usage=%llu reserved=%llu\n", stage,
            segment == DXGI_MEMORY_SEGMENT_GROUP_LOCAL ? "local" : "nonlocal",
            unsigned(hr), info.Budget, info.CurrentUsage, info.CurrentReservation);
    }
}

void ReportDeviceRemoval(ID3D12Device& device)
{
    const auto reason = device.GetDeviceRemovedReason();
    std::fprintf(stderr, "GetDeviceRemovedReason hr=0x%08x\n", unsigned(reason));
    if (SUCCEEDED(reason))
        return;
    ComPtr<ID3D12DeviceRemovedExtendedData1> dred;
    if (FAILED(device.QueryInterface(IID_PPV_ARGS(&dred))))
        return;
    D3D12_DRED_AUTO_BREADCRUMBS_OUTPUT1 breadcrumbs{};
    D3D12_DRED_PAGE_FAULT_OUTPUT1 fault{};
    const auto breadcrumbsHr = dred->GetAutoBreadcrumbsOutput1(&breadcrumbs);
    const auto faultHr = dred->GetPageFaultAllocationOutput1(&fault);
    std::fprintf(stderr, "DRED breadcrumbs=0x%08x page_fault=0x%08x va=0x%llx\n",
        unsigned(breadcrumbsHr), unsigned(faultHr), fault.PageFaultVA);
    if (SUCCEEDED(breadcrumbsHr))
        for (auto* node = breadcrumbs.pHeadAutoBreadcrumbNode; node; node = node->pNext)
            std::fprintf(stderr, "DRED list=%s commands=%u last=%u\n",
                node->pCommandListDebugNameA ? node->pCommandListDebugNameA : "",
                node->BreadcrumbCount, node->pLastBreadcrumbValue ? *node->pLastBreadcrumbValue : 0);
}

constexpr UINT size = 64;
constexpr float nearZ = .10f, farZ = 10.0f, receiverZ = .65f;
constexpr float lightX = .8f, lightZ = .6f;
constexpr UINT readbackPitch = D3D12_TEXTURE_DATA_PITCH_ALIGNMENT;

struct Case
{
    const char* name;
    D3D12_RECT coverage;
    float depth;
    LONG receiver;
    float cameraX;
    bool spot, masked, dark;
};

// Независимый эталон. Для pinhole fov=90° экранное положение X вычисляется
// как X/Z. Геометрический луч пересекает форму [34,44) у z=.68 м.
// Чистый depth, одиночный receiver, дальний слой и форма за экраном не затеняют.
constexpr Case cases[] = {
    {"sun-hit", {34,30,44,35}, .68f, 32, 0.f, false, false, true},
    {"sun-miss", {34,10,44,15}, .68f, 32, 0.f, false, false, false},
    {"self-pixel", {32,32,33,33}, .65f, 32, 0.f, false, false, false},
    {"past-thickness", {34,30,44,35}, .40f, 32, 0.f, false, false, false},
    {"viewport-edge", {0,30,8,35}, .68f, 62, 0.f, false, false, false},
    {"translated-hud", {34,30,44,35}, .68f, 32, .35f, false, false, true},
    {"flashlight-hit", {34,30,44,35}, .68f, 32, .35f, true, false, true},
    {"flashlight-miss", {34,10,44,15}, .68f, 32, .35f, true, false, false},
    {"cutout-no-coverage", {34,30,44,35}, .68f, 32, 0.f, false, true, false},
};

void ReferenceGeometry()
{
    const float receiverX = receiverZ / 64.0f;
    const float hitDistance = (.68f - receiverZ) / lightZ;
    const float hitPixel = (1.0f + (receiverX + lightX * hitDistance) / .68f) * 32.f;
    Check(hitDistance > 0.0f && hitDistance < .18f && hitPixel > 34.f && hitPixel < 44.f, "reference geometry");
    const float edgeX = receiverZ * ((62.5f / 64.f) * 2.f - 1.f);
    Check((edgeX + lightX * .18f) / (receiverZ + lightZ * .18f) > 1.f, "reference exits viewport");
    Check(.65f - .40f > .024f, "reference thickness");
    std::printf("oracle hit_distance=%.6f hit_pixel=%.6f edge_outside=1\n", hitDistance, hitPixel);
}

constexpr char kWitnessVertex[] = R"(
cbuffer Fixture : register(b2) { float4 WorldAndDepth; }
struct Out {
    float4 position : SV_Position;
    float3 normal : NORMAL;
    float2 uv : TEXCOORD0;
    float3 world : TEXCOORD1;
    float hemi : TEXCOORD2;
    float2 lmapUv : TEXCOORD3;
};
Out main(uint vertex : SV_VertexID) {
    const float2 ndc[3] = {float2(-1,-1), float2(-1,3), float2(3,-1)};
    Out result;
    result.position = float4(ndc[vertex], WorldAndDepth.w, 1);
    result.normal = float3(.8, 0, .6);
    result.world = WorldAndDepth.xyz;
    result.uv = .5;
    result.hemi = 0;
    result.lmapUv = 0;
    return result;
}
)";

constexpr char kWitnessLighting[] = R"(
Texture2D<float> OpaqueDepth : register(t5);
)";

constexpr char kWitnessReceiver[] = R"(
float4 main(float4 screen : SV_Position, float3 normal : NORMAL,
            float2 uv : TEXCOORD0, float3 world : TEXCOORD1) : SV_Target
{
    const float3 lightDir = LightingFlags.y ? -SunDirection.xyz : float3(.8f, 0, .6f);
    float visible = 1.0f;
#if OGSR_DX12_HUD_CONTACT
    visible = HudContactVisibility(world, normal, lightDir, LightingFlags.y ? 1.0f : .2f, screen.xy);
#endif
    const float linearRgb = .72f * (.09f + (LightingFlags.y ? .4f : .4f * pow(.9994f, 2.2f)) * visible);
    return float4((1.055f * pow(linearRgb, 1.0f / 2.4f) - .055f).xxx, 1.0f);
}
)";

ComPtr<ID3DBlob> Compile(const std::string& source, const char* entry, const char* profile, bool contact = true,
    bool pageTable = false, bool material = false)
{
    const auto legacyLightScale = std::to_string(gamelight12::LegacyDiagnosticLightScale);
    const D3D_SHADER_MACRO macros[] = {{"OGSR_DX12_HUD_CONTACT", contact ? "1" : "0"},
        {"LEGACY_DIAGNOSTIC_LIGHT_SCALE", legacyLightScale.c_str()},
        {"OGSR_DX12_HUD_MATERIAL", material ? "1" : "0"},
        {"OGSR_DX12_SOLAR_PROBE", "0"}, {"OGSR_DX12_CONTINUOUS_SUN", "1"}, {"OGSR_DX12_CONTINUOUS_LOCAL", "1"},
        {pageTable ? "OGSR_DX12_SHADOW_PAGE_TABLE" : nullptr, pageTable ? "1" : nullptr}, {nullptr, nullptr}};
    ComPtr<ID3DBlob> result, errors;
    const auto hr = D3DCompile(source.data(), source.size(), nullptr, macros, nullptr, entry, profile,
        gamepso12::ShaderConfig{unsigned(gamelight12::LegacyDiagnosticLightScale), 1, 1, pageTable}.Flags(),
        0, &result, &errors);
    if (errors)
        std::fprintf(stderr, "%s %s\n", entry, static_cast<const char*>(errors->GetBufferPointer()));
    CheckHr(hr, entry);
    return result;
}

ComPtr<ID3D12RootSignature> CreateRoot(ID3D12Device& device)
{
    D3D12_DESCRIPTOR_RANGE range{ D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 13, 0, 0, 0 };
    std::array<D3D12_ROOT_PARAMETER, 9> params{};
    params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    params[1].Constants = {1, 0, 4};
    params[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    params[2].Constants = {2, 0, 4};
    params[3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    params[3].DescriptorTable = {1, &range};
    constexpr UINT shaderRegisters[]{13, 14, 16, 17};
    for (size_t i = 0; i < std::size(shaderRegisters); ++i)
    {
        params[4 + i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
        params[4 + i].Descriptor.ShaderRegister = shaderRegisters[i];
    }
    params[8].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    params[8].Constants = {7, 0, 1};
    std::array<D3D12_STATIC_SAMPLER_DESC, 4> samplers{};
    for (UINT i = 0; i < samplers.size(); ++i)
    {
        auto& s = samplers[i];
        s.Filter = i < 2 ? D3D12_FILTER_MIN_MAG_MIP_LINEAR : D3D12_FILTER_COMPARISON_MIN_MAG_MIP_POINT;
        s.AddressU = s.AddressV = s.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        s.ComparisonFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
        s.MaxLOD = D3D12_FLOAT32_MAX;
        s.ShaderRegister = i;
    }
    const D3D12_ROOT_SIGNATURE_DESC desc{UINT(params.size()), params.data(), UINT(samplers.size()), samplers.data()};
    ComPtr<ID3DBlob> serialized;
    CheckHr(D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &serialized, nullptr), "serialize fixture root");
    ComPtr<ID3D12RootSignature> root;
    CheckHr(device.CreateRootSignature(0, serialized->GetBufferPointer(), serialized->GetBufferSize(),
        IID_PPV_ARGS(&root)), "create root");
    return root;
}

ComPtr<ID3D12Resource> Buffer(ID3D12Device& device, D3D12_HEAP_TYPE type, UINT64 bytes)
{
    const D3D12_HEAP_PROPERTIES heap{type};
    const D3D12_RESOURCE_DESC desc{D3D12_RESOURCE_DIMENSION_BUFFER, 0, bytes, 1, 1, 1,
        DXGI_FORMAT_UNKNOWN, {1, 0}, D3D12_TEXTURE_LAYOUT_ROW_MAJOR, D3D12_RESOURCE_FLAG_NONE};
    const auto state = type == D3D12_HEAP_TYPE_UPLOAD ? D3D12_RESOURCE_STATE_GENERIC_READ : D3D12_RESOURCE_STATE_COPY_DEST;
    ComPtr<ID3D12Resource> result;
    CheckHr(device.CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, IID_PPV_ARGS(&result)),
        "buffer");
    return result;
}

ComPtr<ID3D12PipelineState> Pipeline(ID3D12Device& device, IDXGIAdapter3* adapter,
    ID3D12RootSignature& root, ID3DBlob& vs, ID3DBlob& ps,
    bool depthOnly, const char* name)
{
    D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
    desc.pRootSignature = &root;
    desc.VS = {vs.GetBufferPointer(), vs.GetBufferSize()};
    desc.PS = {ps.GetBufferPointer(), ps.GetBufferSize()};
    desc.SampleMask = UINT_MAX;
    desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    desc.RasterizerState.DepthClipEnable = TRUE;
    desc.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    desc.DepthStencilState.DepthEnable = TRUE;
    desc.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS;
    desc.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
    desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    if (!depthOnly)
    {
        desc.NumRenderTargets = 1;
        desc.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
    }
    desc.DSVFormat = DXGI_FORMAT_D32_FLOAT;
    desc.SampleDesc = {1, 0};
    ComPtr<ID3D12PipelineState> result;
    std::fprintf(stderr, "create pso=%s vs_bytes=%zu ps_bytes=%zu rtv_count=%u rtv=%u dsv=%u sample_count=%u\n",
        name, desc.VS.BytecodeLength, desc.PS.BytecodeLength, desc.NumRenderTargets, unsigned(desc.RTVFormats[0]),
        unsigned(desc.DSVFormat), desc.SampleDesc.Count);
    SampleMemory(adapter, "before_pso");
    const HRESULT hr = device.CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(&result));
    std::fprintf(stderr, "create pso=%s hr=0x%08x\n", name, unsigned(hr));
    SampleMemory(adapter, "after_pso");
    if (FAILED(hr))
    {
        ComPtr<ID3D12InfoQueue> queue;
        if (SUCCEEDED(device.QueryInterface(IID_PPV_ARGS(&queue))))
        {
            for (UINT64 i = 0; i < queue->GetNumStoredMessages(); ++i)
            {
                SIZE_T sizeInBytes = 0;
                if (FAILED(queue->GetMessage(i, nullptr, &sizeInBytes)) || !sizeInBytes)
                    continue;
                std::vector<unsigned char> storage(sizeInBytes);
                auto* message = reinterpret_cast<D3D12_MESSAGE*>(storage.data());
                if (SUCCEEDED(queue->GetMessage(i, message, &sizeInBytes)))
                    std::fprintf(stderr, "pipeline debug id=%u %s\n", unsigned(message->ID), message->pDescription);
            }
        }
    }
    CheckHr(hr, name);
    return result;
}

float Encoded(float linear)
{
    return linear < .0031308f ? linear * 12.92f : 1.055f * std::pow(linear, 1.0f / 2.4f) - .055f;
}

struct ContactShaders
{
    ComPtr<ID3DBlob> vertex, contact, baseline, coverage;
};

ContactShaders CompileShaders(bool kernelOnly)
{
    const auto source = kFrameShaderConstants + kScenePixelShader;
    const auto receiver = kernelOnly ? std::string(kFrameShaderConstants) + kWitnessLighting +
        gamehud12::kContactShadowsHlsl + kWitnessReceiver : source;
    ContactShaders shaders{Compile(kWitnessVertex, "main", "vs_5_0"),
        Compile(receiver, "main", "ps_5_0"), Compile(receiver, "main", "ps_5_0", false),
        Compile(source, "hudCoverageMain", "ps_5_0", false)};
    const auto paged = Compile(source, "main", "ps_5_1", true, true);
    std::printf("receiver=%s shader bytecode legacy=%zu contact=%zu depth=%zu page_table_contact=%zu\n",
        kernelOnly ? "witness_with_exact_production_kernel" : "production_scene",
        shaders.baseline->GetBufferSize(), shaders.contact->GetBufferSize(), shaders.coverage->GetBufferSize(),
        paged->GetBufferSize());
    return shaders;
}

void CompileHudMaterials()
{
    const auto source = kFrameShaderConstants + kScenePixelShader;
    const auto vertex = Compile(std::string(kFrameShaderConstants) + kAuxVertexShader, "main", "vs_5_0", false, false, true);
    const auto color = Compile(source, "main", "ps_5_0", false, false, true);
    const auto paged = Compile(source, "main", "ps_5_1", true, true, true);
    const auto coverage = Compile(source, "hudCoverageMain", "ps_5_0", false, false, true);
    std::printf("HUD material shaders VS=%zu color=%zu page_table_contact=%zu coverage=%zu\n",
        vertex->GetBufferSize(), color->GetBufferSize(), paged->GetBufferSize(), coverage->GetBufferSize());
}

void RunBaseline(ID3D12Device& device, IDXGIAdapter3* adapter)
{
    const auto source = kFrameShaderConstants + kScenePixelShader;
    const auto vs = Compile(kWitnessVertex, "main", "vs_5_0");
    const auto ps = Compile(source, "main", "ps_5_0", false);
    const auto root = CreateRoot(device);
    Pipeline(device, adapter, *root.Get(), *vs.Get(), *ps.Get(), false, "skeletal_baseline");
    std::puts("PASS isolated baseline PSO");
}

enum class HudProbe { None, Ambient, NearSun };

void Run(Frame::Owner& owner, IDXGIAdapter3* adapter, IDXGIFactory6& factory, HWND window,
    bool wrongDomain, bool kernelOnly, bool normalOnly, HudProbe probe)
{
    auto& device = owner.device;
    const bool hudAmbient = probe == HudProbe::Ambient;
    const bool hudSunNear = probe == HudProbe::NearSun;
    normalOnly |= probe != HudProbe::None;
#ifdef OGSR_TEST_HUD_CONTACT_PRODUCTION
    Check(!kernelOnly, "kernel-only witness requires the diagnostic binary");
    GameDx12ProductionPsoProbe production;
    std::string reason;
    _putenv_s("OGSR_DX12_PSO_TRACE", "1");
    SampleMemory(adapter, "before_production_psos");
    const bool pipelineReady = production.Create(device, reason);
    SampleMemory(adapter, "after_production_psos");
    Check(pipelineReady, reason.c_str());
    auto* root = production.Root();
    auto* shape = production.Coverage();
    auto* regular = production.Baseline();
    auto* shaded = production.Shaded();
    Check(root && shape && regular && shaded, "production contact PSOs");
    std::printf("shadow_srv_table=%s normal_only=%d\n",
        production.HasShadowPageTable() ? "unbounded" : "single", normalOnly);
    constexpr uint64_t matrixOffset = 1024, vertexOffset = 1280;
    constexpr UINT64 uploadBytes = vertexOffset + 6 * sizeof(gameaux12::Vertex);
    constexpr UINT localPageDescriptor = 13;
    constexpr UINT descriptorCount = localPageDescriptor + 1;
#else
    Check(!normalOnly, "normal-only draw requires production PSOs");
    const auto shaders = CompileShaders(kernelOnly);
    auto& vs = *shaders.vertex.Get();
    const auto witnessRoot = CreateRoot(device);
    auto* root = witnessRoot.Get();
    const auto witnessShape = Pipeline(device, adapter, *root, vs, *shaders.coverage.Get(), true, "hud_contact_depth");
    const auto witnessRegular = Pipeline(device, adapter, *root, vs, *shaders.baseline.Get(), false, "skeletal_baseline");
    const auto witnessShaded = Pipeline(device, adapter, *root, vs, *shaders.contact.Get(), false, "hud_contact_shaded");
    auto* shape = witnessShape.Get();
    auto* regular = witnessRegular.Get();
    auto* shaded = witnessShaded.Get();
    constexpr UINT64 uploadBytes = 1024;
    constexpr UINT localPageDescriptor = 6;
    constexpr UINT descriptorCount = 13;
#endif
    auto params = Buffer(device, D3D12_HEAP_TYPE_UPLOAD, uploadBytes);
    constexpr UINT64 timestampOffset = size * readbackPitch;
    auto readback = Buffer(device, D3D12_HEAP_TYPE_READBACK, timestampOffset + 2 * sizeof(UINT64));
    const D3D12_QUERY_HEAP_DESC timestampDesc{D3D12_QUERY_HEAP_TYPE_TIMESTAMP, 2, 0};
    ComPtr<ID3D12QueryHeap> timestamps;
    CheckHr(device.CreateQueryHeap(&timestampDesc, IID_PPV_ARGS(&timestamps)), "contact timestamps");
    UINT64 timestampFrequency = 0;
    CheckHr(owner.queue.GetTimestampFrequency(&timestampFrequency), "timestamp frequency");
    const D3D12_DESCRIPTOR_HEAP_DESC descriptors{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, descriptorCount,
        D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, 0};
    ComPtr<ID3D12DescriptorHeap> heap;
    CheckHr(device.CreateDescriptorHeap(&descriptors, IID_PPV_ARGS(&heap)), "descriptor heap");
    const UINT stride = device.GetDescriptorHandleIncrementSize(descriptors.Type);
    const auto srv = [&](UINT index, ID3D12Resource* resource)
    {
        const auto cpu = D3D12_CPU_DESCRIPTOR_HANDLE{heap->GetCPUDescriptorHandleForHeapStart().ptr + stride * index};
        D3D12_SHADER_RESOURCE_VIEW_DESC desc{};
        desc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        const bool array = index == 2 || index == 6 || index == localPageDescriptor;
        desc.Format = array || index == 5 ? DXGI_FORMAT_R32_FLOAT : DXGI_FORMAT_R8G8B8A8_UNORM;
        if (array)
        {
            desc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
            desc.Texture2DArray.ArraySize = 1;
            desc.Texture2DArray.MipLevels = 1;
        }
        else
        {
            desc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
            desc.Texture2D.MipLevels = 1;
        }
        device.CreateShaderResourceView(resource, &desc, cpu);
    };
    for (UINT i = 0; i < descriptors.NumDescriptors; ++i)
        srv(i, nullptr);
    Frame frame;
    CheckHr(frame.Initialize(window, factory, owner), "initialize isolated NativeFrame");
    frame.SetPresentationConfig({false, true, true, 0});

    constexpr std::array ambientInput{.09f, .16f, .25f};
    constexpr std::array hemiTint{.30f, .40f, .50f};
    constexpr std::array hemiFaces{.125f, .0f, .50f, .0f, .0f, .0f};
    constexpr uint32_t objectHemi = 8192u;
    unsigned probeFrames = 0;
    for (const auto& test : cases)
    {
        Frame::Recording recording;
        Check(frame.Begin(window, owner, recording) == S_OK && recording.width == size && recording.height == size,
            "begin contact frame");
        auto& list = *recording.list;
        const D3D12_VIEWPORT viewport{0, 0, float(size), float(size), 0, 1};
        list.RSSetViewports(1, &viewport);
        if (wrongDomain)
            recording.SetParticleDepthSampling(true);
        Check(recording.BeginHudDepth(), "begin original HUD D32");
        auto* contactDepth = normalOnly ? nullptr : recording.BeginHudContactDepth();
        if (!normalOnly)
            Check(contactDepth && contactDepth != recording.depth, "distinct HUD coverage");
        const auto perspective = XMMatrixTranslation(-test.cameraX, 0, 0) * XMMatrixPerspectiveFovLH(XM_PIDIV2, 1, nearZ, farZ);
        SceneFrameConstants constants{};
        XMStoreFloat4x4(&constants.viewProjection, XMMatrixTranspose(perspective));
        XMStoreFloat4x4(&constants.inverseViewProjection, XMMatrixTranspose(XMMatrixInverse(nullptr, perspective)));
        const float receiverDepth = hudSunNear ? (probeFrames ? .26f : .12f) : receiverZ;
        const float worldX = test.cameraX + receiverDepth * (2.f * (test.receiver + .5f) / size - 1.f);
        const float worldY = receiverDepth * (1.f - 2.f * 32.5f / size);
        constants.ambient = {.09f, .09f, .09f, 0};
        constants.sunDirection = {-lightX, 0, -lightZ, 0};
        constants.sunColor = {.40f, .40f, .40f, 0};
        constants.lightingFlags[0] = 1;
        constants.lightingFlags[1] = !test.spot;
        constants.lightingFlags[2] = test.spot;
        if (hudAmbient)
        {
            constants.ambient = {ambientInput[0], ambientInput[1], ambientInput[2], 0};
            constants.hemiColor = {hemiTint[0], hemiTint[1], hemiTint[2], float(probeFrames)};
            constants.lightingFlags[1] = constants.lightingFlags[2] = 0;
        }
        if (hudSunNear)
        {
            constants.sunCameraForward = {0, 0, 1, 1};
            constants.sunCascadeData[0] = {.2f, 15.f, 12.f, .016f};
            constants.lightingFlags[3] = 1;
            constants.sunShadowResolution = 1;
            XMStoreFloat4x4(&constants.sunShadowViewProjection[0], XMMatrixIdentity());
        }
        const LocalLightGpu spot{{worldX + .2f * lightX, worldY, receiverZ + .2f * lightZ, .01f},
            {-lightX, 0.f, -lightZ, .7f}, {.40f, .40f, .40f, .95f}, {1, 0, 0, 0}};
        void* mapped = nullptr;
        CheckHr(params->Map(0, nullptr, &mapped), "constants map");
        std::memcpy(mapped, &constants, sizeof(constants));
        std::memcpy(static_cast<char*>(mapped) + 768, &spot, sizeof(spot));
#ifdef OGSR_TEST_HUD_CONTACT_PRODUCTION
        static_assert(sizeof(SceneFrameConstants) <= 768);
        XMFLOAT4X4 bones[2];
        XMStoreFloat4x4(&bones[0], XMMatrixTranslation(-.15f, 0, 0));
        XMStoreFloat4x4(&bones[1], XMMatrixTranslation(.05f, 0, 0));
        std::memcpy(static_cast<char*>(mapped) + matrixOffset, bones, sizeof(bones));
        const auto makeTriangle = [&](float z)
        {
            return std::array{
                gameaux12::Vertex{{test.cameraX-z,-z,z},{lightX,0,lightZ},{.5f,.5f},{0,1},{.25f,.75f}},
                gameaux12::Vertex{{test.cameraX-z,3*z,z},{lightX,0,lightZ},{.5f,.5f},{0,1},{.25f,.75f}},
                gameaux12::Vertex{{test.cameraX+3*z,-z,z},{lightX,0,lightZ},{.5f,.5f},{0,1},{.25f,.75f}}};
        };
        const auto occluder = makeTriangle(test.depth);
        const auto receiver = makeTriangle(receiverDepth);
        std::memcpy(static_cast<char*>(mapped) + vertexOffset, occluder.data(), sizeof(occluder));
        std::memcpy(static_cast<char*>(mapped) + vertexOffset + sizeof(occluder), receiver.data(), sizeof(receiver));
#endif
        params->Unmap(0, nullptr);
        ID3D12DescriptorHeap* heaps[] = {heap.Get()};
        list.SetDescriptorHeaps(1, heaps);
        list.SetGraphicsRootSignature(root);
        list.SetGraphicsRootConstantBufferView(0, params->GetGPUVirtualAddress());
#ifdef OGSR_TEST_HUD_CONTACT_PRODUCTION
        const auto gpu = [&](UINT index)
        {
            return D3D12_GPU_DESCRIPTOR_HANDLE{heap->GetGPUDescriptorHandleForHeapStart().ptr + uint64_t(stride) * index};
        };
        const UINT zeroDraw[16]{};
        const UINT zeroGeometry[4]{};
        list.SetGraphicsRootDescriptorTable(1, gpu(0));
        list.SetGraphicsRoot32BitConstants(3, 16, zeroDraw, 0);
        if (hudAmbient)
        {
            const auto binding = gamelight12::PackObjectLighting(0, false, 0.0f,
                hemiFaces.data(), gamelight12::kR4HudHemi);
            list.SetGraphicsRoot32BitConstants(3, static_cast<UINT>(binding.drawConstants.size()),
                binding.drawConstants.data(), 0);
        }
        list.SetGraphicsRootShaderResourceView(4, params->GetGPUVirtualAddress() + matrixOffset);
        list.SetGraphicsRoot32BitConstants(5, 4, zeroGeometry, 0);
        list.SetGraphicsRootDescriptorTable(6, gpu(2));
        list.SetGraphicsRootDescriptorTable(gamewater12::SceneWaterTable, gpu(3));
        list.SetGraphicsRoot32BitConstant(kShadowLayerRoot, 0, 0);
        list.SetGraphicsRootDescriptorTable(kLocalShadowSrvRoot, gpu(production.HasShadowPageTable() ? localPageDescriptor : 6));
        list.SetGraphicsRootDescriptorTable(kHemiSrvRoot, gpu(7));
        list.SetGraphicsRootDescriptorTable(kTerrainSrvRoot, gpu(8));
        list.SetGraphicsRoot32BitConstant(kTerrainScaleRoot, 0, 0);
        for (const UINT slot : {kLocalLightBufferRoot, kLocalProjectionBufferRoot, kLocalPageShapesRoot,
                               kClusterGridRoot, kClusterIndicesRoot})
            list.SetGraphicsRootShaderResourceView(slot, params->GetGPUVirtualAddress() + 768);
        const D3D12_VERTEX_BUFFER_VIEW vb{params->GetGPUVirtualAddress() + vertexOffset,
            6 * sizeof(gameaux12::Vertex), sizeof(gameaux12::Vertex)};
        list.IASetVertexBuffers(0, 1, &vb);
#else
        list.SetGraphicsRootDescriptorTable(3, heap->GetGPUDescriptorHandleForHeapStart());
        for (UINT srvIndex = 4; srvIndex < 8; ++srvIndex)
            list.SetGraphicsRootShaderResourceView(srvIndex, params->GetGPUVirtualAddress() + 768);
        list.SetGraphicsRoot32BitConstant(8, 0, 0);
#endif
        list.IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        const auto draw = [&](ID3D12PipelineState& pso, D3D12_RECT rect, float z, UINT textureMode)
        {
            struct { UINT mode, id, view; float alpha; } material{textureMode, 0, hudSunNear ? 27u : 0u, .5f};
            list.SetPipelineState(&pso);
            list.RSSetScissorRects(1, &rect);
#ifdef OGSR_TEST_HUD_CONTACT_PRODUCTION
            list.SetGraphicsRoot32BitConstants(2, 4, &material, 0);
            list.DrawInstanced(3, 1, &pso == shape ? 0 : 3, 0);
#else
            const float deviceDepth = (farZ - nearZ * farZ / z) / (farZ - nearZ);
            const float vertex[4]{worldX, worldY, receiverZ, deviceDepth};
            list.SetGraphicsRoot32BitConstants(1, 4, &material, 0);
            list.SetGraphicsRoot32BitConstants(2, 4, vertex, 0);
            list.DrawInstanced(3, 1, 0, 0);
#endif
        };
        list.EndQuery(timestamps.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 0);
        if (!normalOnly)
        {
            draw(*shape, test.coverage, test.depth, test.masked ? 3 : 0);
            recording.SampleHudContactDepth(true);
            srv(5, wrongDomain ? recording.depth : contactDepth);
            draw(*shaded, {test.receiver,32,test.receiver+1,33}, receiverZ, 0);
        }
        list.EndQuery(timestamps.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 1);
        list.ResolveQueryData(timestamps.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 0, 2, readback.Get(), timestampOffset);
        // Переставляем эталонный пиксель, оставляя ту же точку и прямой свет.
#ifdef OGSR_TEST_HUD_CONTACT_PRODUCTION
        auto baselineViewport = viewport;
        baselineViewport.TopLeftX = float(10 - test.receiver);
        list.RSSetViewports(1, &baselineViewport);
#endif
        const uint32_t baseMode = hudAmbient ? objectHemi : hudSunNear ? 65536u : 0u;
        draw(*regular, {10,32,11,33}, receiverDepth, baseMode);
        if (probe != HudProbe::None)
            draw(*regular, {11,32,12,33}, receiverDepth, baseMode | gamehud12::kStockHudLighting);
        if (!normalOnly)
            recording.SampleHudContactDepth(false);
        recording.EndHudDepth();
        if (wrongDomain)
            recording.SetParticleDepthSampling(false);
        list.OMSetRenderTargets(0, nullptr, FALSE, nullptr);
        D3D12_RESOURCE_BARRIER barrier{D3D12_RESOURCE_BARRIER_TYPE_TRANSITION};
        barrier.Transition = {recording.color, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
            D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE};
        list.ResourceBarrier(1, &barrier);
        D3D12_TEXTURE_COPY_LOCATION src{recording.color, D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
        D3D12_TEXTURE_COPY_LOCATION dst{readback.Get(), D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
        dst.PlacedFootprint = {0, {DXGI_FORMAT_R8G8B8A8_UNORM, size, size, 1, readbackPitch}};
        list.CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
        std::swap(barrier.Transition.StateBefore, barrier.Transition.StateAfter);
        list.ResourceBarrier(1, &barrier);
        if (normalOnly)
            std::puts("phase=submit one production skeletal draw");
        CheckHr(frame.Present(owner, 0), "submit test frame");
        CheckHr(frame.Drain(owner), "fence completed");
        CheckHr(readback->Map(0, nullptr, &mapped), "readback map");
        const auto* row = static_cast<const unsigned char*>(mapped) + 32 * readbackPitch;
        char name[96]{};
        std::snprintf(name, sizeof(name), "%s.rgba", test.name);
        auto* raw = std::fopen(name, "wb");
        Check(raw != nullptr, "raw file");
        std::fwrite(mapped, 1, size * readbackPitch, raw);
        std::fclose(raw);
        const int actual = row[test.receiver * 4], base = row[10 * 4];
        if (hudSunNear)
        {
            // ViewMode 27 возвращает глубину в карте солнца. Для единичной
            // матрицы это world Z, а magenta означает отказ выбора каскада.
            const int projected = int(std::lround(255.f * receiverDepth));
            const int hudPixel = row[11 * 4], hudGreen = row[11 * 4 + 1], legacyGreen = row[10 * 4 + 1];
            std::printf("hud_sun_near slot=%u depth=%.3f hud=%d,%d legacy=%d,%d expected=%d\n",
                recording.slot, receiverDepth, hudPixel, hudGreen, base, legacyGreen, projected);
            Check(std::abs(hudPixel - projected) <= 1 && std::abs(hudGreen - projected) <= 1,
                "HUD should select a containing sun cascade before and beyond the world near cutoff");
            if (probeFrames == 0)
                Check(base == 255 && legacyGreen == 0, "world near rejection negative control");
            else
                Check(std::abs(base - projected) <= 1 && std::abs(legacyGreen - projected) <= 1,
                    "world receiver beyond near cutoff");
        }
        if (hudAmbient)
        {
            // hmodel R4: ambient и вклад среды смешиваются до SRGBToLinear.
            // Постоянный tint из таблицы заменяет только выборку карты среды.
            constexpr std::array albedo{.72f, .72f, .76f};
            const float hemi = probeFrames ? lightX * hemiFaces[0] + lightZ * hemiFaces[2] : 0.0f;
            for (size_t channel = 0; channel < albedo.size(); ++channel)
            {
                const float source = ambientInput[channel];
                const float combined = std::pow(source + hemiTint[channel] * hemi, 2.2f);
                const float legacy = source + combined - std::pow(source, 2.2f);
                const int hudExpected = int(std::lround(255.f * Encoded(albedo[channel] * combined)));
                const int legacyExpected = int(std::lround(255.f * Encoded(albedo[channel] * legacy)));
                const int hudPixel = row[11 * 4 + channel];
                const int legacyPixel = row[10 * 4 + channel];
                std::printf("hud_ambient slot=%u hemi=%.3f channel=%zu hud=%d expected=%d legacy=%d expected_legacy=%d\n",
                    recording.slot, hemi, channel, hudPixel, hudExpected, legacyPixel, legacyExpected);
                Check(std::abs(hudPixel - hudExpected) <= 1 && std::abs(legacyPixel - legacyExpected) <= 1 &&
                    std::abs(hudPixel - legacyPixel) > 5, "HUD ambient transfer and unchanged legacy negative control");
            }
        }
        if (probe != HudProbe::None)
        {
            readback->Unmap(0, nullptr);
            if (++probeFrames == Frame::kFrameCount)
            {
                std::puts(hudAmbient ? "PASS HUD ambient transfer" : "PASS HUD near sun receiver");
                frame.Release();
                return;
            }
            continue;
        }
        const auto* gpuTicks = reinterpret_cast<const UINT64*>(static_cast<const unsigned char*>(mapped) + timestampOffset);
        const double gpuUs = timestampFrequency && gpuTicks[1] >= gpuTicks[0]
            ? double(gpuTicks[1] - gpuTicks[0]) * 1000000.0 / double(timestampFrequency) : 0.0;
        readback->Unmap(0, nullptr);
        const float energy = test.spot ? .4f * std::pow(.999f, 2.2f) : .4f;
        const int lit = int(std::lround(255.f * Encoded(.72f * (.09f + energy))));
        const int ambient = int(std::lround(255.f * Encoded(.72f * .09f)));
        const int expected = test.dark ? ambient : lit;
        if (normalOnly)
        {
            std::printf("normal_only slot=%u actual=%d expected=%d\n", recording.slot, base, lit);
            Check(std::abs(base - lit) <= 1, "production skeletal pixel oracle");
            std::puts("PASS one production skeletal draw");
            frame.Release();
            return;
        }
        std::printf("case=%s slot=%u actual=%d expected=%d baseline=%d expected_baseline=%d gpu_us=%.3f\n",
            test.name, recording.slot, actual, expected, base, lit, gpuUs);
        Check(std::abs(actual - expected) <= 1 && std::abs(base - lit) <= 1, "HUD contact oracle");
    }
#ifdef OGSR_TEST_HUD_CONTACT_PRODUCTION
    using Outcome = Frame::ParticleUploadOutcome;
    struct ScreenUploadWitness
    {
        unsigned submitted = 0;
        unsigned cancelled = 0;
        unsigned unexpected = 0;
    } callbacks;
    const auto stage = Frame::ParticleUploadBatch{&callbacks, [](void* context, Outcome outcome) noexcept
    {
        auto& counts = *static_cast<ScreenUploadWitness*>(context);
        if (outcome == Outcome::Submitted)
            ++counts.submitted;
        else if (outcome == Outcome::Cancelled)
            ++counts.cancelled;
        else
            ++counts.unexpected;
    }};
    constexpr UINT resizedWidth = 80, resizedHeight = 72;
    Check(SetWindowPos(window, nullptr, 0, 0, resizedWidth, resizedHeight,
        SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE) != FALSE, "resize fixture window");
    const auto beforeRetry = owner.fenceValue;
    for (const bool submit : {false, true})
    {
        Frame::Recording rec{};
        Check(frame.Begin(window, owner, rec) == S_OK && rec.width == resizedWidth && rec.height == resizedHeight,
            "begin resized frame");
        Check(rec.BeginHudDepth(), "resized HUD depth");
        auto* coverage = rec.BeginHudContactDepth();
        Check(coverage != nullptr, "resized coverage");
        const auto coverageDesc = coverage->GetDesc();
        Check(coverageDesc.Width == resizedWidth && coverageDesc.Height == resizedHeight, "resized coverage extent");
        rec.SampleHudContactDepth(true);
        rec.SampleHudContactDepth(false);
        rec.EndHudDepth();
        CheckHr(rec.StageScreenUploads(stage), "stage screen upload witness after HUD");
        if (submit)
        {
            CheckHr(frame.Present(owner, 0), "submit resized retry");
            CheckHr(frame.Drain(owner), "drain resized retry");
            Check(owner.fenceValue > beforeRetry && owner.fence.GetCompletedValue() >= owner.fenceValue,
                "resized submission fence");
        }
        else
        {
            CheckHr(frame.Cancel(), "cancel resized frame");
            Check(owner.fenceValue == beforeRetry, "cancel signalled no fence");
        }
    }
    Check(callbacks.cancelled == 1 && callbacks.submitted == 1 && !callbacks.unexpected, "resized transaction outcomes");
    std::puts("PASS production HUD contact, resize, cancel/retry and screen transaction");
#endif
    frame.Release();
}
}

int wmain(int argc, wchar_t** argv)
{
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    ComPtr<ID3D12Device> device;
    ComPtr<IDXGIAdapter3> memoryAdapter;
    try
    {
        ReferenceGeometry();
        if (argc == 2 && wcscmp(argv[1], L"cpu") == 0)
            return 0;
        if (argc == 2 && wcscmp(argv[1], L"memory") == 0)
        {
            SampleMemory(nullptr, "host");
            return 0;
        }
        if (argc == 2 && wcscmp(argv[1], L"shader-compile") == 0)
        {
            CompileShaders(false);
            CompileShaders(true);
            CompileHudMaterials();
            return 0;
        }
        Check(argc >= 2 && argc <= 5, "test [warp|RTX] [normal|world-depth|baseline|normal-only|hud-ambient|hud-sun-near] [kernel] [no-gbv]");
        const std::wstring_view mode = argc >= 3 ? argv[2] : L"normal";
        Check(mode == L"normal" || mode == L"world-depth" || mode == L"baseline" || mode == L"normal-only" ||
            mode == L"hud-ambient" || mode == L"hud-sun-near", "unknown test mode");
        if (mode == L"normal-only" || mode == L"hud-ambient" || mode == L"hud-sun-near")
            SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
        bool kernelOnly = false, gbv = true;
        for (int arg = 3; arg < argc; ++arg)
        {
            const std::wstring_view flag = argv[arg];
            if (flag == L"kernel" && mode != L"baseline")
                kernelOnly = true;
            else if (flag == L"no-gbv")
                gbv = false;
            else
                Check(false, "unknown test option");
        }
        _putenv_s("OGSR_DX12_GAME_HUD3D", "1");
        _putenv_s("OGSR_DX12_GAME_HUD_CONTACT_SHADOWS", "1");
        ComPtr<ID3D12Debug1> debug;
        CheckHr(D3D12GetDebugInterface(IID_PPV_ARGS(&debug)), "debug layer");
        debug->EnableDebugLayer();
        debug->SetEnableGPUBasedValidation(gbv);
        ComPtr<IDXGIFactory6> factory;
        CheckHr(CreateDXGIFactory2(0, IID_PPV_ARGS(&factory)), "factory");
        ComPtr<IDXGIAdapter1> adapter;
        if (wcscmp(argv[1], L"warp") == 0)
            CheckHr(factory->EnumWarpAdapter(IID_PPV_ARGS(&adapter)), "WARP adapter");
        else
            for (UINT i = 0;; ++i)
            {
                CheckHr(factory->EnumAdapters1(i, adapter.ReleaseAndGetAddressOf()), "RTX adapter");
                DXGI_ADAPTER_DESC1 desc{};
                CheckHr(adapter->GetDesc1(&desc), "adapter name");
                if (wcsstr(desc.Description, argv[1]))
                    break;
            }
        DXGI_ADAPTER_DESC1 desc{};
        CheckHr(adapter->GetDesc1(&desc), "adapter description");
        std::printf("adapter=%ls DebugLayer=1 GBV=%d\n", desc.Description, gbv);
        CheckHr(adapter.As(&memoryAdapter), "DXGI budget interface");
        SampleMemory(memoryAdapter.Get(), "before_device");
        CheckHr(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device)), "device");
        if (mode == L"baseline")
        {
            RunBaseline(*device.Get(), memoryAdapter.Get());
            return 0;
        }
        ComPtr<ID3D12InfoQueue> info;
        CheckHr(device.As(&info), "info queue");
        const D3D12_COMMAND_QUEUE_DESC q{};
        ComPtr<ID3D12CommandQueue> queue;
        CheckHr(device->CreateCommandQueue(&q, IID_PPV_ARGS(&queue)), "queue");
        ComPtr<ID3D12Fence> fence;
        CheckHr(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)), "fence");
        const auto event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        const auto window = CreateWindowExW(0, L"STATIC", L"F4.5 HUD depth fixture", WS_POPUP,
            0, 0, size, size, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
        Check(event && window, "test window");
        ShowWindow(window, SW_SHOWNOACTIVATE);
        uint64_t value = 0;
        Frame::Owner owner{*device.Get(), *queue.Get(), *fence.Get(), event, value};
        const auto probe = mode == L"hud-ambient" ? HudProbe::Ambient :
            mode == L"hud-sun-near" ? HudProbe::NearSun : HudProbe::None;
        Run(owner, memoryAdapter.Get(), *factory.Get(), window,
            mode == L"world-depth", kernelOnly, mode == L"normal-only", probe);
        DestroyWindow(window);
        CloseHandle(event);
        for (UINT64 i = 0; i < info->GetNumStoredMessages(); ++i)
        {
            SIZE_T bytes = 0;
            CheckHr(info->GetMessage(i, nullptr, &bytes), "message size");
            std::vector<char> storage(bytes);
            auto* message = reinterpret_cast<D3D12_MESSAGE*>(storage.data());
            CheckHr(info->GetMessage(i, message, &bytes), "message");
            std::printf("severity=%d %s\n", message->Severity, message->pDescription);
            Check(message->Severity > D3D12_MESSAGE_SEVERITY_ERROR, "Debug Layer error");
        }
        return 0;
    }
    catch (const std::exception& error)
    {
        std::fprintf(stderr, "FAIL %s\n", error.what());
        if (device)
            ReportDeviceRemoval(*device.Get());
        return 1;
    }
}
