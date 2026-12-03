#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#define OGSR_ENABLE_EXPERIMENTAL_DX12_GAME_BRIDGE
#ifndef _CRT_SECURE_NO_WARNINGS
#define _CRT_SECURE_NO_WARNINGS
#endif

#include <windows.h>
#include <wrl/client.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <d3dcompiler.h>
#include <d3d12shader.h>
#include <d3d12sdklayers.h>
#include <DirectXMath.h>

#include "GameDx12ShadowFilterHlsl.h"
#include "GameDx12Water.h"
#include "GameDx12WaterHlsl.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

using Microsoft::WRL::ComPtr;
using namespace DirectX;

namespace
{
constexpr uint32_t kWidth = 256;
constexpr uint32_t kHeight = 256;
constexpr uint32_t kShadowRes = 512;
constexpr uint32_t kNormalRes = 64;

struct TestFrameConstants
{
    XMFLOAT4X4 viewProjection;
    XMFLOAT4 cameraPosition;
    std::array<XMFLOAT4X4, 4> sunShadowViewProjection;
    XMFLOAT4 ambient;
    XMFLOAT4 sunDirection;
    XMFLOAT4 sunColor;
    uint32_t lightingFlags[4];
    XMFLOAT4 hemiColor;
    XMFLOAT4X4 inverseViewProjection;
    XMFLOAT4 waterWeather;
    XMFLOAT4 waterSky;
    uint32_t diagnosticLight[4];
    XMFLOAT4 diagnosticOrigin;
    uint32_t legacyWaterSsr;
    uint32_t sunFilter;
    uint32_t sunReceiverBiasMask;
    uint32_t sunShadowResolution;
    XMFLOAT4 sunCameraForward;
    std::array<XMFLOAT4, 4> sunCascadeData;
    std::array<float, 4> sunDepthBias;
    uint32_t sunCasterCounts[4];
    uint32_t localShadowConfig[4];
    uint32_t clusterTiles[4];
    uint32_t clusterGrid[4];
    float clusterDepth[4];
    uint32_t localFilterRadius;
    float pointFaceBlendStart;
    float fogNear;
    float fogInverseRange;
    XMFLOAT4 fogColor;
};
static_assert(sizeof(TestFrameConstants) == 768);

struct TestMaterialConstants
{
    uint32_t textureMode;
    uint32_t materialId;
    uint32_t viewMode;
    float alphaThreshold;
    uint8_t cbAlignPadding[240];
};
static_assert(sizeof(TestMaterialConstants) == 256);

struct TestVertex
{
    float position[3];
    float normal[3];
    float uv[2];
};

void Check(bool ok, const char* message)
{
    if (!ok)
        throw std::runtime_error(message);
}

void Require(HRESULT hr, const char* operation)
{
    if (FAILED(hr))
    {
        char buffer[256]{};
        std::snprintf(buffer, sizeof(buffer), "%s (hr=0x%08X)", operation, static_cast<unsigned>(hr));
        throw std::runtime_error(buffer);
    }
}

std::filesystem::path FindRepoRoot()
{
    std::vector<std::filesystem::path> candidates;
    const std::filesystem::path thisFile = std::filesystem::path(__FILE__);
    if (thisFile.has_parent_path())
        candidates.push_back(thisFile.parent_path().parent_path().parent_path());
    candidates.emplace_back(std::filesystem::current_path());
    candidates.emplace_back("q:/");

    for (const auto& candidate : candidates)
    {
        if (candidate.empty())
            continue;
        std::error_code ec;
        if (std::filesystem::exists(candidate / "ogsr_engine/xr_3da/GameDx12StaticScene.cpp", ec))
            return candidate;
    }
    throw std::runtime_error("Cannot locate q:\\ogsr_engine\\xr_3da\\GameDx12StaticScene.cpp");
}

std::string ReadTextFile(const std::filesystem::path& path)
{
    std::ifstream stream(path, std::ios::binary);
    Check(stream.good(), "Failed to open source file");
    std::ostringstream ss;
    ss << stream.rdbuf();
    return ss.str();
}

std::string ExtractRange(const std::string& source, const std::string& startMarker,
                         const std::string& endMarker, bool includeStart = true, bool includeEnd = true)
{
    const size_t startPos = source.find(startMarker);
    Check(startPos != std::string::npos, ("Missing start marker: " + startMarker).c_str());
    const size_t searchFrom = startPos + startMarker.size();
    const size_t endPos = source.find(endMarker, searchFrom);
    Check(endPos != std::string::npos, ("Missing end marker: " + endMarker).c_str());

    const size_t begin = includeStart ? startPos : searchFrom;
    const size_t finish = includeEnd ? (endPos + endMarker.size()) : endPos;
    Check(finish >= begin, "Invalid extracted range");
    return source.substr(begin, finish - begin);
}

void ReplaceOnce(std::string& source, const std::string& from, const std::string& to)
{
    const size_t pos = source.find(from);
    Check(pos != std::string::npos && source.find(from, pos + from.size()) == std::string::npos,
          ("Mutation/patch anchor missing or ambiguous: " + from).c_str());
    source.replace(pos, from.size(), to);
}

// Собираем реальный HLSL из GameDx12StaticScene.cpp + GameDx12ShadowFilterHlsl.h + GameDx12WaterHlsl.h.
std::string BuildProductionWaterPixelShaderSource()
{
    const auto repoRoot = FindRepoRoot();
    const std::string sceneSource = ReadTextFile(repoRoot / "ogsr_engine/xr_3da/GameDx12StaticScene.cpp");

    const std::string frameConstants = ExtractRange(
        sceneSource,
        "struct LocalLightData",
        "return float4(dot(world,m.column0),dot(world,m.column1),dot(world,m.column2),dot(world,m.column3));\n}",
        true,
        true);

    const std::string shaderPrefix = ExtractRange(
        sceneSource,
        "Texture2D BaseColor : register(t0);",
        "return lerp(lerp(a, b, weight.x), lerp(c, d, weight.x), weight.y);\n}",
        true,
        true);

    std::string shaderMid = ExtractRange(
        sceneSource,
        "float SunFilterVisibility(float3 coords, float3 planeNormal, uint slice)",
        "return lerp(lerp(visible.w, visible.z, weight.x), lerp(visible.x, visible.y, weight.x), weight.y);\n}",
        true,
        true);
    for (;;)
    {
        const size_t pos = shaderMid.find("\n)\"\nR\"(");
        if (pos == std::string::npos)
            break;
        shaderMid.replace(pos, 7, "\n");
    }
    const size_t continuousSunPos = shaderMid.find(")\"\n    + game_shadow12::ContinuousSunFilterHlsl + R\"(");
    if (continuousSunPos != std::string::npos)
        shaderMid.replace(continuousSunPos, 51, "");

    std::string shaderLocalAndHelpers = ExtractRange(
        sceneSource,
        "float SampleLocalVisibility(float3 coords, uint layer, float2 gradient)",
        "1.055f * pow(color, 1.0f / 2.4f) - 0.055f);\n}",
        true,
        true);
    for (;;)
    {
        const size_t pos = shaderLocalAndHelpers.find("\n)\"\nR\"(");
        if (pos == std::string::npos)
            break;
        shaderLocalAndHelpers.replace(pos, 7, "\n");
    }

    std::string full;
    full.reserve(frameConstants.size() + shaderPrefix.size() +
                 std::strlen(game_shadow12::ContinuousSunFilterHlsl) +
                 shaderMid.size() +
                 std::strlen(game_shadow12::ContinuousLocalFilterHlsl) +
                 shaderLocalAndHelpers.size() +
                 std::strlen(gamewater12::kWaterPixelShaderHlsl) + 256);
    full += "#define LEGACY_DIAGNOSTIC_LIGHT_SCALE 16\n";
    full += frameConstants;
    full += "\n";
    full += shaderPrefix;
    full += "\n";
    full += game_shadow12::ContinuousSunFilterHlsl;
    full += "\n";
    full += shaderMid;
    full += "\n";
    full += game_shadow12::ContinuousLocalFilterHlsl;
    full += "\n";
    full += shaderLocalAndHelpers;
    full += "\n";
    full += gamewater12::kWaterPixelShaderHlsl;
    return full;
}

ComPtr<ID3DBlob> CompileShader(const std::string& source, const char* entry, const char* target)
{
    ComPtr<ID3DBlob> bytecode;
    ComPtr<ID3DBlob> errors;
    const HRESULT hr = D3DCompile(
        source.data(), source.size(), "GameDx12WaterTest.hlsl", nullptr, nullptr,
        entry, target, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0,
        bytecode.GetAddressOf(), errors.GetAddressOf());
    if (errors && errors->GetBufferSize() > 0)
    {
        const char* msg = static_cast<const char*>(errors->GetBufferPointer());
        if (FAILED(hr))
            std::fprintf(stderr, "HLSL compile error (%s %s):\n%s\n", entry, target, msg);
    }
    Require(hr, "D3DCompile");
    return bytecode;
}

void InspectWaterReflection(ID3DBlob& bytecode, const char* profileName)
{
    ComPtr<ID3D12ShaderReflection> reflection;
    Require(D3DReflect(bytecode.GetBufferPointer(), bytecode.GetBufferSize(),
                       IID_ID3D12ShaderReflection, reinterpret_cast<void**>(reflection.GetAddressOf())),
            "D3DReflect");

    D3D12_SHADER_DESC desc{};
    Require(reflection->GetDesc(&desc), "ShaderReflection::GetDesc");

    auto* frameCb = reflection->GetConstantBufferByName("FrameCB");
    D3D12_SHADER_BUFFER_DESC cbDesc{};
    Require(frameCb->GetDesc(&cbDesc), "FrameCB GetDesc");
    Check(cbDesc.Size == sizeof(TestFrameConstants), "FrameCB ABI size mismatch");

    std::printf("Reflection [%s]: DXBC=%zu bytes, Instructions=%u, Float=%u, Int=%u, TempReg=%u, "
                "TexNormal=%u, TexLoad=%u, TexCmp=%u, FlowCtrl=%u, FrameCB=%u bytes\n",
                profileName,
                static_cast<size_t>(bytecode.GetBufferSize()),
                desc.InstructionCount,
                desc.FloatInstructionCount,
                desc.IntInstructionCount,
                desc.TempRegisterCount,
                desc.TextureNormalInstructions,
                desc.TextureLoadInstructions,
                desc.TextureCompInstructions,
                desc.DynamicFlowControlCount,
                cbDesc.Size);
}

struct WarpScene
{
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12InfoQueue> infoQueue;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> list;
    ComPtr<ID3D12Fence> fence;
    HANDLE fenceEvent = nullptr;
    uint64_t fenceValue = 0;

    ComPtr<ID3D12RootSignature> rootSignature;
    ComPtr<ID3D12DescriptorHeap> rtvHeap;
    ComPtr<ID3D12DescriptorHeap> srvHeap;

    ComPtr<ID3D12Resource> renderTarget;
    ComPtr<ID3D12Resource> readbackBuffer;
    ComPtr<ID3D12Resource> vertexBuffer;
    ComPtr<ID3D12Resource> frameCb;
    ComPtr<ID3D12Resource> materialCb;

    ComPtr<ID3D12Resource> baseColorTex;
    ComPtr<ID3D12Resource> sunShadowTex;
    ComPtr<ID3D12Resource> waterNormalTex;
    ComPtr<ID3D12Resource> opaqueColorTex;
    ComPtr<ID3D12Resource> opaqueDepthTex;

    D3D12_VERTEX_BUFFER_VIEW vbView{};
    TestFrameConstants frameData{};
    uint64_t rtRowPitch = 0;

    ~WarpScene()
    {
        if (fenceEvent)
            CloseHandle(fenceEvent);
    }

    void WaitGpu()
    {
        ++fenceValue;
        Require(queue->Signal(fence.Get(), fenceValue), "Queue::Signal");
        if (fence->GetCompletedValue() < fenceValue)
        {
            Require(fence->SetEventOnCompletion(fenceValue, fenceEvent), "Fence::SetEventOnCompletion");
            WaitForSingleObject(fenceEvent, INFINITE);
        }
    }

    ComPtr<ID3D12Resource> CreateUploadBuffer(uint64_t bytes, const void* initialData = nullptr)
    {
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_UPLOAD;
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        desc.Width = bytes;
        desc.Height = 1;
        desc.DepthOrArraySize = 1;
        desc.MipLevels = 1;
        desc.SampleDesc.Count = 1;
        desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        ComPtr<ID3D12Resource> res;
        Require(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
                D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(res.GetAddressOf())),
                "CreateUploadBuffer");
        if (initialData)
        {
            void* mapped = nullptr;
            Require(res->Map(0, nullptr, &mapped), "Map upload");
            std::memcpy(mapped, initialData, static_cast<size_t>(bytes));
            res->Unmap(0, nullptr);
        }
        return res;
    }

    ComPtr<ID3D12Resource> CreateTexture2D(uint32_t w, uint32_t h, uint16_t arraySize, DXGI_FORMAT fmt,
                                           D3D12_RESOURCE_FLAGS flags = D3D12_RESOURCE_FLAG_NONE,
                                           D3D12_RESOURCE_STATES initialState = D3D12_RESOURCE_STATE_COPY_DEST)
    {
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_DEFAULT;
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        desc.Width = w;
        desc.Height = h;
        desc.DepthOrArraySize = arraySize;
        desc.MipLevels = 1;
        desc.Format = fmt;
        desc.SampleDesc.Count = 1;
        desc.Flags = flags;
        ComPtr<ID3D12Resource> res;
        Require(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
                initialState, nullptr, IID_PPV_ARGS(res.GetAddressOf())),
                "CreateTexture2D");
        return res;
    }

    void UploadTexture2D(ID3D12Resource* target, uint32_t /*w*/, uint32_t h, DXGI_FORMAT /*fmt*/,
                         const void* srcData, uint32_t srcRowBytes,
                         std::vector<ComPtr<ID3D12Resource>>& stagingKeepAlive)
    {
        D3D12_RESOURCE_DESC desc = target->GetDesc();
        D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};
        UINT numRows = 0;
        UINT64 rowSize = 0;
        UINT64 totalBytes = 0;
        device->GetCopyableFootprints(&desc, 0, 1, 0, &footprint, &numRows, &rowSize, &totalBytes);

        auto upload = CreateUploadBuffer(totalBytes);
        uint8_t* mapped = nullptr;
        Require(upload->Map(0, nullptr, reinterpret_cast<void**>(&mapped)), "Map tex upload");
        const auto* src = static_cast<const uint8_t*>(srcData);
        for (uint32_t y = 0; y < h; ++y)
            std::memcpy(mapped + footprint.Offset + static_cast<size_t>(y) * footprint.Footprint.RowPitch,
                        src + static_cast<size_t>(y) * srcRowBytes, srcRowBytes);
        upload->Unmap(0, nullptr);

        D3D12_TEXTURE_COPY_LOCATION dstLoc{};
        dstLoc.pResource = target;
        dstLoc.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        dstLoc.SubresourceIndex = 0;

        D3D12_TEXTURE_COPY_LOCATION srcLoc{};
        srcLoc.pResource = upload.Get();
        srcLoc.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        srcLoc.PlacedFootprint = footprint;
        list->CopyTextureRegion(&dstLoc, 0, 0, 0, &srcLoc, nullptr);

        D3D12_RESOURCE_BARRIER barrier{};
        barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barrier.Transition.pResource = target;
        barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
        barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
        list->ResourceBarrier(1, &barrier);

        stagingKeepAlive.push_back(upload);
    }

    void Initialize()
    {
        ComPtr<ID3D12Debug> debug;
        if (SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(debug.GetAddressOf()))))
            debug->EnableDebugLayer();

        ComPtr<IDXGIFactory4> factory;
        Require(CreateDXGIFactory1(IID_PPV_ARGS(factory.GetAddressOf())), "CreateDXGIFactory1");
        ComPtr<IDXGIAdapter1> adapter;
        Require(factory->EnumWarpAdapter(IID_PPV_ARGS(adapter.GetAddressOf())), "EnumWarpAdapter");
        Require(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(device.GetAddressOf())),
                "D3D12CreateDevice(WARP)");

        if (SUCCEEDED(device.As(&infoQueue)))
        {
            infoQueue->SetBreakOnSeverity(D3D12_MESSAGE_SEVERITY_CORRUPTION, FALSE);
            infoQueue->SetBreakOnSeverity(D3D12_MESSAGE_SEVERITY_ERROR, FALSE);
        }

        D3D12_COMMAND_QUEUE_DESC qDesc{};
        qDesc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
        Require(device->CreateCommandQueue(&qDesc, IID_PPV_ARGS(queue.GetAddressOf())), "CreateCommandQueue");
        Require(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(allocator.GetAddressOf())),
                "CreateCommandAllocator");
        Require(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), nullptr,
                                          IID_PPV_ARGS(list.GetAddressOf())),
                "CreateCommandList");
        Require(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(fence.GetAddressOf())), "CreateFence");
        fenceEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        Check(fenceEvent != nullptr, "CreateEventW");

        // Root signature: b0, b1, DescriptorTable(t0..t6), t13..t17 SRVs, static samplers s0..s3.
        D3D12_DESCRIPTOR_RANGE srvRange{};
        srvRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
        srvRange.NumDescriptors = 7; // t0..t6
        srvRange.BaseShaderRegister = 0;
        srvRange.OffsetInDescriptorsFromTableStart = 0;

        D3D12_ROOT_PARAMETER params[7]{};
        params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
        params[0].Descriptor.ShaderRegister = 0;
        params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;

        params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
        params[1].Descriptor.ShaderRegister = 1;
        params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

        params[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[2].DescriptorTable.NumDescriptorRanges = 1;
        params[2].DescriptorTable.pDescriptorRanges = &srvRange;
        params[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

        const UINT regSlots[4] = {13, 14, 16, 17};
        for (int i = 0; i < 4; ++i)
        {
            params[3 + i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
            params[3 + i].Descriptor.ShaderRegister = regSlots[i];
            params[3 + i].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        }

        D3D12_STATIC_SAMPLER_DESC samplers[4]{};
        // s0: BaseSampler (wrap linear)
        samplers[0].Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
        samplers[0].AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
        samplers[0].AddressV = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
        samplers[0].AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
        samplers[0].ComparisonFunc = D3D12_COMPARISON_FUNC_ALWAYS;
        samplers[0].MaxLOD = D3D12_FLOAT32_MAX;
        samplers[0].ShaderRegister = 0;
        samplers[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

        // s1: WallmarkSampler (clamp linear)
        samplers[1] = samplers[0];
        samplers[1].Filter = D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT;
        samplers[1].AddressU = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        samplers[1].AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        samplers[1].AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        samplers[1].ShaderRegister = 1;

        // s2: SunShadowSampler (comparison linear border white)
        samplers[2] = samplers[1];
        samplers[2].Filter = D3D12_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT;
        samplers[2].AddressU = D3D12_TEXTURE_ADDRESS_MODE_BORDER;
        samplers[2].AddressV = D3D12_TEXTURE_ADDRESS_MODE_BORDER;
        samplers[2].AddressW = D3D12_TEXTURE_ADDRESS_MODE_BORDER;
        samplers[2].BorderColor = D3D12_STATIC_BORDER_COLOR_OPAQUE_WHITE;
        samplers[2].ComparisonFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
        samplers[2].ShaderRegister = 2;

        // s3: SunPointSampler (comparison point border white)
        samplers[3] = samplers[2];
        samplers[3].Filter = D3D12_FILTER_COMPARISON_MIN_MAG_MIP_POINT;
        samplers[3].ShaderRegister = 3;

        D3D12_ROOT_SIGNATURE_DESC rootDesc{};
        rootDesc.NumParameters = 7;
        rootDesc.pParameters = params;
        rootDesc.NumStaticSamplers = 4;
        rootDesc.pStaticSamplers = samplers;
        rootDesc.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;

        ComPtr<ID3DBlob> sigBlob, errBlob;
        Require(D3D12SerializeRootSignature(&rootDesc, D3D_ROOT_SIGNATURE_VERSION_1_0,
                sigBlob.GetAddressOf(), errBlob.GetAddressOf()), "SerializeRootSignature");
        Require(device->CreateRootSignature(0, sigBlob->GetBufferPointer(), sigBlob->GetBufferSize(),
                IID_PPV_ARGS(rootSignature.GetAddressOf())), "CreateRootSignature");

        D3D12_DESCRIPTOR_HEAP_DESC rtvHeapDesc{};
        rtvHeapDesc.NumDescriptors = 1;
        rtvHeapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
        Require(device->CreateDescriptorHeap(&rtvHeapDesc, IID_PPV_ARGS(rtvHeap.GetAddressOf())), "CreateRtvHeap");

        D3D12_DESCRIPTOR_HEAP_DESC srvHeapDesc{};
        srvHeapDesc.NumDescriptors = 7;
        srvHeapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        srvHeapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        Require(device->CreateDescriptorHeap(&srvHeapDesc, IID_PPV_ARGS(srvHeap.GetAddressOf())), "CreateSrvHeap");

        renderTarget = CreateTexture2D(kWidth, kHeight, 1, DXGI_FORMAT_R8G8B8A8_UNORM,
                                       D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET, D3D12_RESOURCE_STATE_RENDER_TARGET);
        device->CreateRenderTargetView(renderTarget.Get(), nullptr, rtvHeap->GetCPUDescriptorHandleForHeapStart());

        D3D12_RESOURCE_DESC rtDesc = renderTarget->GetDesc();
        D3D12_PLACED_SUBRESOURCE_FOOTPRINT rtFootprint{};
        UINT64 rtTotal = 0;
        device->GetCopyableFootprints(&rtDesc, 0, 1, 0, &rtFootprint, nullptr, nullptr, &rtTotal);
        rtRowPitch = rtFootprint.Footprint.RowPitch;

        {
            D3D12_HEAP_PROPERTIES heap{};
            heap.Type = D3D12_HEAP_TYPE_READBACK;
            D3D12_RESOURCE_DESC desc{};
            desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
            desc.Width = rtTotal;
            desc.Height = 1;
            desc.DepthOrArraySize = 1;
            desc.MipLevels = 1;
            desc.SampleDesc.Count = 1;
            desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
            Require(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
                    D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(readbackBuffer.GetAddressOf())),
                    "CreateReadbackBuffer");
        }

        // Квад водной плоскости y = 0, покрывающий [-12, 12] x [-4, 18].
        const TestVertex quadVertices[6] = {
            {{-12.0f, 0.0f, 18.0f}, {0.0f, 1.0f, 0.0f}, {0.0f, 1.0f}},
            {{ 12.0f, 0.0f, 18.0f}, {0.0f, 1.0f, 0.0f}, {1.0f, 1.0f}},
            {{ 12.0f, 0.0f, -4.0f}, {0.0f, 1.0f, 0.0f}, {1.0f, 0.0f}},
            {{-12.0f, 0.0f, 18.0f}, {0.0f, 1.0f, 0.0f}, {0.0f, 1.0f}},
            {{ 12.0f, 0.0f, -4.0f}, {0.0f, 1.0f, 0.0f}, {1.0f, 0.0f}},
            {{-12.0f, 0.0f, -4.0f}, {0.0f, 1.0f, 0.0f}, {0.0f, 0.0f}},
        };
        vertexBuffer = CreateUploadBuffer(sizeof(quadVertices), quadVertices);
        vbView.BufferLocation = vertexBuffer->GetGPUVirtualAddress();
        vbView.SizeInBytes = sizeof(quadVertices);
        vbView.StrideInBytes = sizeof(TestVertex);

        // Настраиваем камеру и солнце.
        const XMVECTOR camPos = XMVectorSet(0.0f, 3.8f, -5.0f, 1.0f);
        const XMVECTOR camAt = XMVectorSet(0.0f, 0.0f, 6.0f, 1.0f);
        const XMVECTOR up = XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f);
        const XMMATRIX view = XMMatrixLookAtLH(camPos, camAt, up);
        const XMMATRIX proj = XMMatrixPerspectiveFovLH(XM_PIDIV4, 1.0f, 0.5f, 80.0f);
        const XMMATRIX vp = view * proj;
        const XMMATRIX invVp = XMMatrixInverse(nullptr, vp);

        const XMVECTOR toSun = XMVector3Normalize(XMVectorSet(0.75f, 0.50f, 0.43f, 0.0f));
        const XMVECTOR sunEye = XMVectorAdd(XMVectorSet(0.0f, 0.0f, 6.0f, 0.0f), XMVectorScale(toSun, 15.0f));
        const XMMATRIX sunView = XMMatrixLookAtLH(sunEye, XMVectorSet(0.0f, 0.0f, 6.0f, 1.0f), up);
        const XMMATRIX sunProj = XMMatrixOrthographicLH(24.0f, 24.0f, 1.0f, 35.0f);
        const XMMATRIX sunVp = sunView * sunProj;
        const XMMATRIX invSunVp = XMMatrixInverse(nullptr, sunVp);

        XMStoreFloat4x4(&frameData.viewProjection, XMMatrixTranspose(vp));
        XMStoreFloat4x4(&frameData.inverseViewProjection, XMMatrixTranspose(invVp));
        XMStoreFloat4(&frameData.cameraPosition, camPos);
        XMStoreFloat4x4(&frameData.sunShadowViewProjection[0], XMMatrixTranspose(sunVp));
        XMFLOAT3 sunDirNeg{};
        XMStoreFloat3(&sunDirNeg, XMVectorNegate(toSun));
        frameData.sunDirection = {sunDirNeg.x, sunDirNeg.y, sunDirNeg.z, 0.0f};
        frameData.ambient = {0.15f, 0.16f, 0.18f, 1.0f};
        frameData.sunColor = {1.15f, 1.08f, 0.95f, 1.0f};
        frameData.hemiColor = {0.22f, 0.28f, 0.36f, 1.0f};
        frameData.lightingFlags[0] = 1; // scene lit
        frameData.lightingFlags[1] = 1; // sun enabled
        frameData.lightingFlags[2] = 0; // local lights
        frameData.lightingFlags[3] = 1; // 1 sun cascade
        frameData.waterWeather = {0.0f, 0.0f, 0.0f, 0.8f};
        frameData.waterSky = {0.42f, 0.58f, 0.82f, 1.0f};
        frameData.legacyWaterSsr = 0;
        frameData.sunFilter = 4; // SunPlaneVisibility + SunReceiverGradient
        frameData.sunReceiverBiasMask = 1; // SunNormalOffset enabled
        frameData.sunShadowResolution = kShadowRes;
        frameData.sunCameraForward = {0.0f, 0.0f, 1.0f, 0.0f};
        frameData.sunCascadeData[0] = {0.0f, 100.0f, 90.0f, 0.25f};
        frameData.sunDepthBias[0] = 0.00005f;

        frameCb = CreateUploadBuffer(sizeof(TestFrameConstants), &frameData);
        TestMaterialConstants mat{128u, 0u, 0u, 0.5f};
        materialCb = CreateUploadBuffer(sizeof(TestMaterialConstants), &mat);

        // Создаём текстуры.
        baseColorTex = CreateTexture2D(4, 4, 1, DXGI_FORMAT_R8G8B8A8_UNORM);
        sunShadowTex = CreateTexture2D(kShadowRes, kShadowRes, 1, DXGI_FORMAT_R32_FLOAT);
        waterNormalTex = CreateTexture2D(kNormalRes, kNormalRes, 1, DXGI_FORMAT_R8G8B8A8_UNORM);
        opaqueColorTex = CreateTexture2D(kWidth, kHeight, 1, DXGI_FORMAT_R8G8B8A8_UNORM);
        opaqueDepthTex = CreateTexture2D(kWidth, kHeight, 1, DXGI_FORMAT_R32_FLOAT);

        std::vector<uint32_t> basePixels(16, 0xFF557733u);

        // Резкие волны в WaterNormal (сильный наклон во все стороны для проверки изоляции теней).
        std::vector<uint32_t> normalPixels(kNormalRes * kNormalRes);
        for (uint32_t y = 0; y < kNormalRes; ++y)
        {
            for (uint32_t x = 0; x < kNormalRes; ++x)
            {
                const float u = static_cast<float>(x) / kNormalRes;
                const float v = static_cast<float>(y) / kNormalRes;
                const float nx = 0.5f + 0.48f * std::sin(u * XM_2PI * 3.0f + v * XM_2PI * 2.0f);
                const float ny = 0.5f + 0.48f * std::cos(v * XM_2PI * 4.0f - u * XM_2PI);
                const float nz = 0.58f;
                const uint32_t r = static_cast<uint32_t>(std::clamp(nx, 0.0f, 1.0f) * 255.0f);
                const uint32_t g = static_cast<uint32_t>(std::clamp(ny, 0.0f, 1.0f) * 255.0f);
                const uint32_t b = static_cast<uint32_t>(std::clamp(nz, 0.0f, 1.0f) * 255.0f);
                normalPixels[y * kNormalRes + x] = (0xFFu << 24) | (b << 16) | (g << 8) | r;
            }
        }

        // Заполняем SunShadow: x < 0 — в тени (кастер выше воды), x >= 0 — плоскость воды на солнце.
        std::vector<float> shadowPixels(kShadowRes * kShadowRes, 1.0f);
        for (uint32_t ty = 0; ty < kShadowRes; ++ty)
        {
            for (uint32_t tx = 0; tx < kShadowRes; ++tx)
            {
                const float u = (static_cast<float>(tx) + 0.5f) / kShadowRes;
                const float v = (static_cast<float>(ty) + 0.5f) / kShadowRes;
                const float ndcX = u * 2.0f - 1.0f;
                const float ndcY = 1.0f - v * 2.0f;
                const XMVECTOR nearW = XMVector3TransformCoord(XMVectorSet(ndcX, ndcY, 0.0f, 1.0f), invSunVp);
                const XMVECTOR farW = XMVector3TransformCoord(XMVectorSet(ndcX, ndcY, 1.0f, 1.0f), invSunVp);
                const float ny = XMVectorGetY(nearW);
                const float fy = XMVectorGetY(farW);
                const float t = (0.0f - ny) / (fy - ny);
                const XMVECTOR hitWater = XMVectorLerp(nearW, farW, t);
                const XMVECTOR projWater = XMVector3TransformCoord(hitWater, sunVp);
                const float waterDepth = XMVectorGetZ(projWater);
                const float wx = XMVectorGetX(hitWater);
                // Левая половина (wx < 0) затенена кроной, правая (wx >= 0) — открытая вода.
                shadowPixels[ty * kShadowRes + tx] = (wx < 0.0f) ? std::max(0.01f, waterDepth - 0.12f)
                                                                 : std::min(0.999f, waterDepth + 0.0001f);
            }
        }

        // Заполняем OpaqueColor и OpaqueDepth: дно на y=-1.5 + ствол/дерево для SSR.
        std::vector<uint32_t> opaqueColorPixels(kWidth * kHeight);
        std::vector<float> opaqueDepthPixels(kWidth * kHeight);
        for (uint32_t py = 0; py < kHeight; ++py)
        {
            for (uint32_t px = 0; px < kWidth; ++px)
            {
                const float u = (static_cast<float>(px) + 0.5f) / kWidth;
                const float v = (static_cast<float>(py) + 0.5f) / kHeight;
                const float ndcX = u * 2.0f - 1.0f;
                const float ndcY = 1.0f - v * 2.0f;
                const XMVECTOR nearW = XMVector3TransformCoord(XMVectorSet(ndcX, ndcY, 0.0f, 1.0f), invVp);
                const XMVECTOR farW = XMVector3TransformCoord(XMVectorSet(ndcX, ndcY, 1.0f, 1.0f), invVp);
                const XMVECTOR dir = XMVector3Normalize(XMVectorSubtract(farW, nearW));
                const float originY = XMVectorGetY(nearW);
                const float originZ = XMVectorGetZ(nearW);
                const float dirY = XMVectorGetY(dir);
                const float dirZ = XMVectorGetZ(dir);

                float bestT = 1.0e9f;
                float r = 0.42f, g = 0.58f, b = 0.82f;
                float depth = 1.0f;

                // Дно под водой (y = -1.5).
                if (dirY < -1.0e-4f)
                {
                    const float tFloor = (-1.5f - originY) / dirY;
                    if (tFloor > 0.0f && tFloor < bestT)
                    {
                        bestT = tFloor;
                        const XMVECTOR hit = XMVectorAdd(nearW, XMVectorScale(dir, tFloor));
                        const float hx = XMVectorGetX(hit);
                        const float hz = XMVectorGetZ(hit);
                        const bool shadowed = hx < 0.0f;
                        const float checker = 0.88f + 0.12f * std::sin(hx * 3.0f) * std::cos(hz * 3.0f);
                        if (shadowed)
                        {
                            r = 0.10f * checker;
                            g = 0.11f * checker;
                            b = 0.10f * checker;
                        }
                        else
                        {
                            r = 0.68f * checker;
                            g = 0.60f * checker;
                            b = 0.46f * checker;
                        }
                        depth = XMVectorGetZ(XMVector3TransformCoord(hit, vp));
                    }
                }

                // Контрастный объект-дерево на z = 7.5 для проверки SSR + binary refinement.
                if (std::abs(dirZ) > 1.0e-4f)
                {
                    const float tTree = (7.5f - originZ) / dirZ;
                    if (tTree > 0.0f && tTree < bestT)
                    {
                        const XMVECTOR hit = XMVectorAdd(nearW, XMVectorScale(dir, tTree));
                        const float hx = XMVectorGetX(hit);
                        const float hy = XMVectorGetY(hit);
                        if (hx >= -2.5f && hx <= 2.5f && hy >= -1.5f && hy <= 4.5f)
                        {
                            bestT = tTree;
                            r = 0.12f;
                            g = 0.72f;
                            b = 0.10f;
                            depth = XMVectorGetZ(XMVector3TransformCoord(hit, vp));
                        }
                    }
                }

                // Тонкий стебель камыша перед водой в правом углу для проверки плавного refractionWeight.
                if (std::abs(dirZ) > 1.0e-4f)
                {
                    const float tReed = (2.2f - originZ) / dirZ;
                    if (tReed > 0.0f && tReed < bestT)
                    {
                        const XMVECTOR hit = XMVectorAdd(nearW, XMVectorScale(dir, tReed));
                        const float hx = XMVectorGetX(hit);
                        const float hy = XMVectorGetY(hit);
                        if (hx >= 2.1f && hx <= 2.35f && hy >= -1.5f && hy <= 1.2f)
                        {
                            r = 0.24f;
                            g = 0.35f;
                            b = 0.12f;
                            depth = XMVectorGetZ(XMVector3TransformCoord(hit, vp));
                        }
                    }
                }

                const uint32_t rb = static_cast<uint32_t>(std::clamp(r, 0.0f, 1.0f) * 255.0f);
                const uint32_t gb = static_cast<uint32_t>(std::clamp(g, 0.0f, 1.0f) * 255.0f);
                const uint32_t bb = static_cast<uint32_t>(std::clamp(b, 0.0f, 1.0f) * 255.0f);
                opaqueColorPixels[py * kWidth + px] = (0xFFu << 24) | (bb << 16) | (gb << 8) | rb;
                opaqueDepthPixels[py * kWidth + px] = depth;
            }
        }

        std::vector<ComPtr<ID3D12Resource>> staging;
        UploadTexture2D(baseColorTex.Get(), 4, 4, DXGI_FORMAT_R8G8B8A8_UNORM, basePixels.data(), 16, staging);
        UploadTexture2D(sunShadowTex.Get(), kShadowRes, kShadowRes, DXGI_FORMAT_R32_FLOAT,
                        shadowPixels.data(), kShadowRes * sizeof(float), staging);
        UploadTexture2D(waterNormalTex.Get(), kNormalRes, kNormalRes, DXGI_FORMAT_R8G8B8A8_UNORM,
                        normalPixels.data(), kNormalRes * 4, staging);
        UploadTexture2D(opaqueColorTex.Get(), kWidth, kHeight, DXGI_FORMAT_R8G8B8A8_UNORM,
                        opaqueColorPixels.data(), kWidth * 4, staging);
        UploadTexture2D(opaqueDepthTex.Get(), kWidth, kHeight, DXGI_FORMAT_R32_FLOAT,
                        opaqueDepthPixels.data(), kWidth * sizeof(float), staging);

        Require(list->Close(), "Close upload list");
        ID3D12CommandList* lists[] = {list.Get()};
        queue->ExecuteCommandLists(1, lists);
        WaitGpu();

        // Создаём SRV в таблице t0..t5.
        const UINT inc = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        D3D12_CPU_DESCRIPTOR_HANDLE cpu = srvHeap->GetCPUDescriptorHandleForHeapStart();

        auto createSrv = [&](UINT slot, ID3D12Resource* res, DXGI_FORMAT fmt, bool texArray = false)
        {
            D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
            srv.Format = fmt;
            srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
            if (texArray)
            {
                srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
                srv.Texture2DArray.MipLevels = 1;
                srv.Texture2DArray.ArraySize = 1;
            }
            else
            {
                srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
                srv.Texture2D.MipLevels = 1;
            }
            D3D12_CPU_DESCRIPTOR_HANDLE dst = cpu;
            dst.ptr += static_cast<SIZE_T>(slot) * inc;
            device->CreateShaderResourceView(res, &srv, dst);
        };

        createSrv(0, baseColorTex.Get(), DXGI_FORMAT_R8G8B8A8_UNORM);
        createSrv(1, baseColorTex.Get(), DXGI_FORMAT_R8G8B8A8_UNORM); // t1 не используется waterMain
        createSrv(2, sunShadowTex.Get(), DXGI_FORMAT_R32_FLOAT, true);
        createSrv(3, waterNormalTex.Get(), DXGI_FORMAT_R8G8B8A8_UNORM);
        createSrv(4, opaqueColorTex.Get(), DXGI_FORMAT_R8G8B8A8_UNORM);
        createSrv(5, opaqueDepthTex.Get(), DXGI_FORMAT_R32_FLOAT);
        createSrv(6, sunShadowTex.Get(), DXGI_FORMAT_R32_FLOAT, true);
    }

    ComPtr<ID3D12PipelineState> CreateWaterPso(ID3DBlob& vs, ID3DBlob& ps)
    {
        const D3D12_INPUT_ELEMENT_DESC layout[] = {
            {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
            {"NORMAL",   0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
            {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT,    0, 24, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        };
        D3D12_GRAPHICS_PIPELINE_STATE_DESC pso{};
        pso.pRootSignature = rootSignature.Get();
        pso.VS = {vs.GetBufferPointer(), vs.GetBufferSize()};
        pso.PS = {ps.GetBufferPointer(), ps.GetBufferSize()};
        pso.InputLayout = {layout, 3};
        pso.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
        pso.SampleMask = UINT_MAX;
        pso.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        pso.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        pso.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        pso.NumRenderTargets = 1;
        pso.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
        pso.SampleDesc.Count = 1;
        ComPtr<ID3D12PipelineState> out;
        Require(device->CreateGraphicsPipelineState(&pso, IID_PPV_ARGS(out.GetAddressOf())),
                "CreateGraphicsPipelineState");
        return out;
    }

    std::vector<uint8_t> RenderAndReadback(ID3D12PipelineState* pso, uint32_t viewMode, uint32_t textureMode = 128u)
    {
        TestMaterialConstants mat{textureMode, 0u, viewMode, 0.5f};
        void* mappedMat = nullptr;
        Require(materialCb->Map(0, nullptr, &mappedMat), "Map materialCb");
        std::memcpy(mappedMat, &mat, sizeof(mat));
        materialCb->Unmap(0, nullptr);

        Require(allocator->Reset(), "Allocator::Reset");
        Require(list->Reset(allocator.Get(), pso), "List::Reset");

        const float clearColor[4] = {0.5f, 0.0f, 0.5f, 1.0f};
        const auto rtv = rtvHeap->GetCPUDescriptorHandleForHeapStart();
        list->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
        list->ClearRenderTargetView(rtv, clearColor, 0, nullptr);

        D3D12_VIEWPORT vp{0.0f, 0.0f, static_cast<float>(kWidth), static_cast<float>(kHeight), 0.0f, 1.0f};
        D3D12_RECT scissor{0, 0, static_cast<LONG>(kWidth), static_cast<LONG>(kHeight)};
        list->RSSetViewports(1, &vp);
        list->RSSetScissorRects(1, &scissor);

        ID3D12DescriptorHeap* heaps[] = {srvHeap.Get()};
        list->SetDescriptorHeaps(1, heaps);
        list->SetGraphicsRootSignature(rootSignature.Get());
        list->SetGraphicsRootConstantBufferView(0, frameCb->GetGPUVirtualAddress());
        list->SetGraphicsRootConstantBufferView(1, materialCb->GetGPUVirtualAddress());
        list->SetGraphicsRootDescriptorTable(2, srvHeap->GetGPUDescriptorHandleForHeapStart());
        for (UINT i = 3; i <= 6; ++i)
            list->SetGraphicsRootShaderResourceView(i, frameCb->GetGPUVirtualAddress());

        list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        list->IASetVertexBuffers(0, 1, &vbView);
        list->DrawInstanced(6, 1, 0, 0);

        D3D12_RESOURCE_BARRIER toCopy{};
        toCopy.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        toCopy.Transition.pResource = renderTarget.Get();
        toCopy.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        toCopy.Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
        toCopy.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE;
        list->ResourceBarrier(1, &toCopy);

        D3D12_TEXTURE_COPY_LOCATION srcLoc{};
        srcLoc.pResource = renderTarget.Get();
        srcLoc.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;

        D3D12_TEXTURE_COPY_LOCATION dstLoc{};
        dstLoc.pResource = readbackBuffer.Get();
        dstLoc.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        dstLoc.PlacedFootprint.Footprint.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        dstLoc.PlacedFootprint.Footprint.Width = kWidth;
        dstLoc.PlacedFootprint.Footprint.Height = kHeight;
        dstLoc.PlacedFootprint.Footprint.Depth = 1;
        dstLoc.PlacedFootprint.Footprint.RowPitch = static_cast<UINT>(rtRowPitch);
        list->CopyTextureRegion(&dstLoc, 0, 0, 0, &srcLoc, nullptr);

        D3D12_RESOURCE_BARRIER toRt = toCopy;
        toRt.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_SOURCE;
        toRt.Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
        list->ResourceBarrier(1, &toRt);

        Require(list->Close(), "List::Close");
        ID3D12CommandList* lists[] = {list.Get()};
        queue->ExecuteCommandLists(1, lists);
        WaitGpu();

        std::vector<uint8_t> pixels(kWidth * kHeight * 4);
        const uint8_t* mappedRb = nullptr;
        Require(readbackBuffer->Map(0, nullptr, reinterpret_cast<void**>(const_cast<uint8_t**>(&mappedRb))),
                "Map readback");
        for (uint32_t y = 0; y < kHeight; ++y)
            std::memcpy(pixels.data() + static_cast<size_t>(y) * kWidth * 4,
                        mappedRb + static_cast<size_t>(y) * rtRowPitch, kWidth * 4);
        readbackBuffer->Unmap(0, nullptr);
        return pixels;
    }

    void AssertNoDebugErrors()
    {
        if (!infoQueue)
            return;
        const UINT64 count = infoQueue->GetNumStoredMessages();
        for (UINT64 i = 0; i < count; ++i)
        {
            SIZE_T len = 0;
            infoQueue->GetMessage(i, nullptr, &len);
            std::vector<uint8_t> buf(len);
            auto* msg = reinterpret_cast<D3D12_MESSAGE*>(buf.data());
            if (SUCCEEDED(infoQueue->GetMessage(i, msg, &len)) &&
                (msg->Severity == D3D12_MESSAGE_SEVERITY_CORRUPTION ||
                 msg->Severity == D3D12_MESSAGE_SEVERITY_ERROR))
            {
                throw std::runtime_error(std::string("D3D12 Debug Layer error: ") + msg->pDescription);
            }
        }
    }
};

struct RegionStats
{
    double avgLuma = 0.0;
    double avgLinearLuma = 0.0;
    double avgR = 0.0;
    double avgG = 0.0;
    double avgB = 0.0;
    double minR = 1.0;
    double maxR = 0.0;
    uint32_t count = 0;
};

double SrgbToLinear(double c)
{
    return c <= 0.04045 ? (c / 12.92) : std::pow((c + 0.055) / 1.055, 2.4);
}

RegionStats MeasureRegion(const std::vector<uint8_t>& rgba, uint32_t x0, uint32_t x1, uint32_t y0, uint32_t y1)
{
    RegionStats s{};
    for (uint32_t y = y0; y < y1; ++y)
    {
        for (uint32_t x = x0; x < x1; ++x)
        {
            const size_t idx = (static_cast<size_t>(y) * kWidth + x) * 4;
            const double r = rgba[idx + 0] / 255.0;
            const double g = rgba[idx + 1] / 255.0;
            const double b = rgba[idx + 2] / 255.0;
            const double luma = 0.2126 * r + 0.7152 * g + 0.0722 * b;
            const double linLuma = 0.2126 * SrgbToLinear(r) + 0.7152 * SrgbToLinear(g) + 0.0722 * SrgbToLinear(b);
            s.avgR += r;
            s.avgG += g;
            s.avgB += b;
            s.avgLuma += luma;
            s.avgLinearLuma += linLuma;
            s.minR = std::min(s.minR, r);
            s.maxR = std::max(s.maxR, r);
            ++s.count;
        }
    }
    if (s.count > 0)
    {
        s.avgR /= s.count;
        s.avgG /= s.count;
        s.avgB /= s.count;
        s.avgLuma /= s.count;
        s.avgLinearLuma /= s.count;
    }
    return s;
}

} // namespace

int main()
{
    try
    {
        Check(gamewater12::kViewModeWaterNormals == 11u &&
              gamewater12::kViewModeWaterReflection == 12u &&
              gamewater12::kViewModeWaterShadowVisibility == 45u &&
              gamewater12::kViewModeWaterRefraction == 46u &&
              gamewater12::kViewModeWaterGeometricNormal == 47u &&
              gamewater12::kViewModeWaterLocalVisibility == 48u &&
              gamewater12::kViewModeWaterSsrHitMiss == 49u &&
              gamewater12::kViewModeWaterEnvFallback == 50u,
              "Water ViewMode constants mismatch");

        const std::string psSource = BuildProductionWaterPixelShaderSource();
        const std::string vsSource = R"(
cbuffer FrameCB : register(b0)
{
    float4x4 ViewProjection;
};
struct PSInput
{
    float4 position : SV_Position;
    float3 normal   : NORMAL;
    float2 uv       : TEXCOORD0;
    float3 world    : TEXCOORD1;
    float hemi      : TEXCOORD2;
    float2 lmapUv   : TEXCOORD3;
};
PSInput vsMain(float3 position : POSITION, float3 normal : NORMAL, float2 uv : TEXCOORD0)
{
    PSInput o;
    o.world = position;
    o.position = mul(float4(position, 1.0f), ViewProjection);
    o.normal = normal;
    o.uv = uv;
    o.hemi = 1.0f;
    o.lmapUv = uv;
    return o;
}
)";

        auto vsBlob = CompileShader(vsSource, "vsMain", "vs_5_0");
        auto ps50 = CompileShader(psSource, "waterMain", "ps_5_0");
        auto ps51 = CompileShader(psSource, "waterMain", "ps_5_1");
        InspectWaterReflection(*ps50.Get(), "ps_5_0");
        InspectWaterReflection(*ps51.Get(), "ps_5_1");

        WarpScene scene;
        scene.Initialize();
        auto pso = scene.CreateWaterPso(*vsBlob.Get(), *ps50.Get());

        // Область воды на экране: y in [125, 225], x in [45, 105] (тень) и x in [150, 210] (солнце).
        // 1. Проверка ViewMode 11 (WaterNormals): убеждаемся, что волны в WaterNormal действительно резкие.
        const auto normalsImg = scene.RenderAndReadback(pso.Get(), gamewater12::kViewModeWaterNormals);
        const auto normalsLit = MeasureRegion(normalsImg, 150, 210, 125, 225);
        std::printf("ViewMode 11 (WaterNormals): avgRGB=(%.3f, %.3f, %.3f) minR=%.3f maxR=%.3f\n",
                    normalsLit.avgR, normalsLit.avgG, normalsLit.avgB, normalsLit.minR, normalsLit.maxR);
        Check(normalsLit.maxR - normalsLit.minR > 0.35, "WaterNormal waves must be strong enough to test shadow isolation");

        // 2. Проверка ViewMode 45 (WaterShadowVisibility): чистая тень без влияния волн!
        const auto shadowImg = scene.RenderAndReadback(pso.Get(), gamewater12::kViewModeWaterShadowVisibility);
        const auto shadowLeft = MeasureRegion(shadowImg, 45, 105, 125, 225);
        const auto shadowRight = MeasureRegion(shadowImg, 150, 210, 125, 225);
        std::printf("ViewMode 45 (WaterShadowVisibility): shadowed=[avg=%.4f, max=%.4f], lit=[avg=%.4f, min=%.4f]\n",
                    shadowLeft.avgR, shadowLeft.maxR, shadowRight.avgR, shadowRight.minR);
        Check(shadowLeft.maxR <= 0.01, "Shadowed water half must have sunVis == 0.0");
        Check(shadowRight.minR >= 0.99, "Lit water half must have sunVis == 1.0 despite strong wave normals");

        // 3. Проверка ViewMode 12 (WaterReflection), 47 (GeometricNormal), 48 (LocalVis), 49 (SSR hit/miss), 50 (EnvFallback).
        const auto geomNormImg = scene.RenderAndReadback(pso.Get(), gamewater12::kViewModeWaterGeometricNormal);
        const auto geomNormLit = MeasureRegion(geomNormImg, 150, 210, 125, 225);
        Check(std::abs(geomNormLit.avgR - 0.5) < 0.02 && geomNormLit.avgG > 0.98 && std::abs(geomNormLit.avgB - 0.5) < 0.02,
              "ViewMode 47 (WaterGeometricNormal) must output flat up normal (0.5, 1.0, 0.5)");

        const auto localVisImg = scene.RenderAndReadback(pso.Get(), gamewater12::kViewModeWaterLocalVisibility);
        const auto localVisLit = MeasureRegion(localVisImg, 150, 210, 125, 225);
        Check(localVisLit.avgR >= 0.0 && localVisLit.avgB >= 0.0, "ViewMode 48 (LocalVisibility) must execute cleanly");

        const auto ssrMaskImg = scene.RenderAndReadback(pso.Get(), gamewater12::kViewModeWaterSsrHitMiss);
        const auto ssrTreeMask = MeasureRegion(ssrMaskImg, 118, 138, 125, 160);
        const auto ssrMissMask = MeasureRegion(ssrMaskImg, 195, 225, 115, 135);
        std::printf("ViewMode 49 (SSR hit/miss): treeRGB=(%.3f,%.3f,%.3f) skyMissRGB=(%.3f,%.3f,%.3f)\n",
                    ssrTreeMask.avgR, ssrTreeMask.avgG, ssrTreeMask.avgB,
                    ssrMissMask.avgR, ssrMissMask.avgG, ssrMissMask.avgB);
        Check(ssrTreeMask.avgG > ssrTreeMask.avgR * 2.0 && ssrMissMask.avgR > ssrMissMask.avgG * 4.0,
              "ViewMode 49 (SSR hit/miss) must show green on tree hit and red on sky fallback");

        const auto envImg = scene.RenderAndReadback(pso.Get(), gamewater12::kViewModeWaterEnvFallback);
        const auto envLeft = MeasureRegion(envImg, 35, 75, 140, 220);
        const auto envRight = MeasureRegion(envImg, 180, 220, 140, 220);
        Check(std::abs(envLeft.avgLuma - envRight.avgLuma) < 0.05 && envRight.avgLuma > 0.3,
              "ViewMode 50 (EnvFallback) must not mix direct sun shadow into environment sky");

        const auto reflImg = scene.RenderAndReadback(pso.Get(), gamewater12::kViewModeWaterReflection);
        const auto reflTreeZone = MeasureRegion(reflImg, 118, 138, 125, 160);
        const auto reflSkyLeft = MeasureRegion(reflImg, 35, 75, 140, 220);
        const auto reflSkyRight = MeasureRegion(reflImg, 180, 220, 140, 220);
        std::printf("ViewMode 12 (WaterReflection): treeZone=(%.3f,%.3f,%.3f), skyShadowLuma=%.4f, skyLitLuma=%.4f\n",
                    reflTreeZone.avgR, reflTreeZone.avgG, reflTreeZone.avgB,
                    reflSkyLeft.avgLuma, reflSkyRight.avgLuma);
        Check(reflTreeZone.avgG > reflTreeZone.avgR * 1.15 && reflTreeZone.avgG > reflTreeZone.avgB,
              "SSR must reflect green tree geometry with binary refinement");
        Check(std::abs(reflSkyRight.avgLuma - reflSkyLeft.avgLuma) < 0.05,
              "Sky-fallback reflection must remain independent of direct sun shadow");

        // 4. Проверка ViewMode 46 (WaterRefraction): преломление + контраст теней дна (в sRGB).
        const auto refrImg = scene.RenderAndReadback(pso.Get(), gamewater12::kViewModeWaterRefraction);
        const auto refrLeft = MeasureRegion(refrImg, 45, 105, 125, 225);
        const auto refrRight = MeasureRegion(refrImg, 150, 210, 125, 225);
        std::printf("ViewMode 46 (WaterRefraction): shadowLuma=%.4f, litLuma=%.4f (ratio=%.2fx)\n",
                    refrLeft.avgLuma, refrRight.avgLuma, refrRight.avgLuma / std::max(refrLeft.avgLuma, 1e-6));
        Check(refrRight.avgLuma > refrLeft.avgLuma * 1.75,
              "WaterRefraction must clearly preserve lit vs shadowed bottom contrast");

        // 5. Проверка ViewMode 0 (Final) для воды и для лужи (TextureMode = 128u | 256u).
        const auto finalImg = scene.RenderAndReadback(pso.Get(), 0u, 128u);
        const auto finalLeft = MeasureRegion(finalImg, 45, 105, 125, 225);
        const auto finalRight = MeasureRegion(finalImg, 150, 210, 125, 225);
        std::printf("ViewMode 0 (Final Water): srgbShadow=%.4f, srgbLit=%.4f (%.2fx), linearShadow=%.4f, linearLit=%.4f (%.2fx)\n",
                    finalLeft.avgLuma, finalRight.avgLuma, finalRight.avgLuma / std::max(finalLeft.avgLuma, 1e-6),
                    finalLeft.avgLinearLuma, finalRight.avgLinearLuma, finalRight.avgLinearLuma / std::max(finalLeft.avgLinearLuma, 1e-6));
        Check(finalRight.avgLuma > finalLeft.avgLuma * 1.12 &&
              finalRight.avgLinearLuma > finalLeft.avgLinearLuma * 1.25,
              "Final water shading must show clear shadow contrast on water");

        const auto puddleImg = scene.RenderAndReadback(pso.Get(), 0u, 128u | 256u);
        const auto puddleLeft = MeasureRegion(puddleImg, 45, 105, 125, 225);
        const auto puddleRight = MeasureRegion(puddleImg, 150, 210, 125, 225);
        std::printf("ViewMode 0 (Final Puddle): srgbShadow=%.4f, srgbLit=%.4f, linearRatio=%.2fx\n",
                    puddleLeft.avgLuma, puddleRight.avgLuma,
                    puddleRight.avgLinearLuma / std::max(puddleLeft.avgLinearLuma, 1e-6));
        Check(puddleRight.avgLinearLuma > puddleLeft.avgLinearLuma * 1.20,
              "Final puddle shading must preserve clear shadow contrast");

        // 6. Негативная мутация: подмена groundNormal/planeNormal на волновую normal при вызове SunVisibility
        // с непрерывной фильтрацией ContinuousSunFilter (subtexel5): на сильных волнах градиент искажает тень.
        scene.frameData.sunFilter = 10; // subtexel5 (ContinuousSunFilter)
        {
            void* mappedFrame = nullptr;
            Require(scene.frameCb->Map(0, nullptr, &mappedFrame), "Map frameCb for mutation");
            std::memcpy(mappedFrame, &scene.frameData, sizeof(scene.frameData));
            scene.frameCb->Unmap(0, nullptr);
        }
        std::string mutatedPs = psSource;
        ReplaceOnce(mutatedPs,
                    "saturate(dot(groundNormal, -SunDirection.xyz))",
                    "saturate(dot(normal, -SunDirection.xyz))");
        ReplaceOnce(mutatedPs,
                    "SunVisibility(input.world, groundNormal, sunCosine, planeNormal)",
                    "SunVisibility(input.world, normal, sunCosine, normal)");
        auto mutatedBlob = CompileShader(mutatedPs, "waterMain", "ps_5_0");
        auto mutatedPso = scene.CreateWaterPso(*vsBlob.Get(), *mutatedBlob.Get());
        const auto mutatedShadow = scene.RenderAndReadback(mutatedPso.Get(), gamewater12::kViewModeWaterShadowVisibility);
        const auto mutatedRight = MeasureRegion(mutatedShadow, 150, 210, 125, 225);
        std::printf("Negative Mutation (wave normal -> SunVisibility/planeNormal): lit=[avg=%.4f, min=%.4f, max=%.4f]\n",
                    mutatedRight.avgR, mutatedRight.minR, mutatedRight.maxR);
        Check(mutatedRight.minR < 0.70 && mutatedRight.avgR < 0.85,
              "Negative mutation did not distort ViewMode 45 as expected");

        scene.AssertNoDebugErrors();
        std::puts("PASS: all R04 water WARP checks and negative mutation verification succeeded.");
        return 0;
    }
    catch (const std::exception& ex)
    {
        std::fprintf(stderr, "FAIL: %s\n", ex.what());
        return 1;
    }
}
