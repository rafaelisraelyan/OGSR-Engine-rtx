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

#include "GameDx12HudContact.h"
#include "GameDx12ShadowFilterHlsl.h"
#include "GameDx12Water.h"
#include "GameDx12WaterHlsl.h"
#include "GameDx12WaterRecording.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#ifdef OGSR_TEST_WATER_DISTORTION_AB
#include "GameDx12Distortion.h"
#include <functional>
#endif
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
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
static_assert(offsetof(TestFrameConstants, waterWeather) == 30 * sizeof(XMFLOAT4));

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

    const std::string shaderPrefix = ExtractRange(sceneSource, "Texture2D BaseColor : register(t0);",
        "\n)\")\n    + game_shadow12::ContinuousSunFilterHlsl", true, false);
    std::string shaderBody = ExtractRange(sceneSource, "float SunContinuousVisibility(float2 uv",
        "float3 TerrainAlbedo", true, false);
    ReplaceOnce(shaderBody, ")\"\n    + game_shadow12::ContinuousLocalFilterHlsl + R\"(",
        std::string("\n") + game_shadow12::ContinuousLocalFilterHlsl + "\n");
    ReplaceOnce(shaderBody, ")\"\n+ gamehud12::kContactShadowsHlsl + R\"(",
        std::string("\n") + gamehud12::kContactShadowsHlsl + "\n");
    const std::string delimiter = "\n)\"\nR\"(";
    for (size_t pos = shaderBody.find(delimiter); pos != std::string::npos;
        pos = shaderBody.find(delimiter, pos + 1))
        shaderBody.replace(pos, delimiter.size(), "\n");

    return std::string("#define LEGACY_DIAGNOSTIC_LIGHT_SCALE 16\n#define OGSR_DX12_WATER_SURFACE 1\n") + frameConstants + "\n" + shaderPrefix + "\n" +
        game_shadow12::ContinuousSunFilterHlsl + game_shadow12::IxRayPcf5Hlsl + shaderBody +
        gamewater12::kWaterPixelShaderHlsl;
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
    for (uint32_t slot = 0; slot < 2; ++slot)
    {
        D3D12_SHADER_INPUT_BIND_DESC binding{};
        Require(reflection->GetResourceBindingDescByName(slot == 0 ? "WaterEnvironmentA" : "WaterEnvironmentB",
            &binding), "water environment reflection");
        Check(binding.Type == D3D_SIT_TEXTURE && binding.Dimension == D3D_SRV_DIMENSION_TEXTURECUBE &&
            binding.BindPoint == gamewater12::EnvironmentTextureRegister + slot && binding.BindCount == 1,
            "water environment cubemap ABI mismatch");
    }
    D3D12_SHADER_INPUT_BIND_DESC distortionBinding{};
    Require(reflection->GetResourceBindingDescByName("WaterDistortion", &distortionBinding), "water DuDv binding");
    Check(distortionBinding.BindPoint == gamewater12::RainTextureRegister + 1 &&
          distortionBinding.BindCount == 1 && distortionBinding.Dimension == D3D_SRV_DIMENSION_TEXTURE2D,
          "water DuDv linear texture ABI");
    D3D12_SHADER_INPUT_BIND_DESC environmentCb{};
    Require(reflection->GetResourceBindingDescByName("WaterEnvironmentCB", &environmentCb), "water environment CB binding");
    D3D12_SHADER_BUFFER_DESC environmentDesc{};
    Require(reflection->GetConstantBufferByName("WaterEnvironmentCB")->GetDesc(&environmentDesc), "water environment CB ABI");
    Check(environmentCb.BindPoint == gamewater12::EnvironmentConstantRegister &&
        environmentDesc.Size == sizeof(gamewater12::EnvironmentConstants), "water environment constants ABI mismatch");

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
    ComPtr<ID3D12Resource> waterNormalTex, waterDistortionTex;
    ComPtr<ID3D12Resource> opaqueColorTex;
    ComPtr<ID3D12Resource> opaqueDepthTex;
    std::array<ComPtr<ID3D12Resource>, 3> weatherCubes;

    D3D12_VERTEX_BUFFER_VIEW vbView{};
    TestFrameConstants frameData{};
    uint64_t rtRowPitch = 0;
#ifdef OGSR_TEST_WATER_DISTORTION_AB
    std::function<void(D3D12_CPU_DESCRIPTOR_HANDLE)> beforeWater, afterWater;
#endif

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
                         std::vector<ComPtr<ID3D12Resource>>& stagingKeepAlive, uint32_t slice = 0)
    {
        D3D12_RESOURCE_DESC desc = target->GetDesc();
        D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};
        UINT numRows = 0;
        UINT64 rowSize = 0;
        UINT64 totalBytes = 0;
        device->GetCopyableFootprints(&desc, slice, 1, 0, &footprint, &numRows, &rowSize, &totalBytes);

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
        dstLoc.SubresourceIndex = slice;

        D3D12_TEXTURE_COPY_LOCATION srcLoc{};
        srcLoc.pResource = upload.Get();
        srcLoc.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        srcLoc.PlacedFootprint = footprint;
        list->CopyTextureRegion(&dstLoc, 0, 0, 0, &srcLoc, nullptr);

        D3D12_RESOURCE_BARRIER barrier{};
        barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barrier.Transition.pResource = target;
        barrier.Transition.Subresource = slice;
        barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
        barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
        list->ResourceBarrier(1, &barrier);

        stagingKeepAlive.push_back(upload);
    }

    void Initialize(bool useRtx)
    {
        ComPtr<ID3D12Debug1> debug;
        Require(D3D12GetDebugInterface(IID_PPV_ARGS(debug.GetAddressOf())), "D3D12 debug layer is required");
        debug->EnableDebugLayer();
        if (useRtx)
            debug->SetEnableGPUBasedValidation(TRUE);

        ComPtr<IDXGIFactory4> factory;
        Require(CreateDXGIFactory1(IID_PPV_ARGS(factory.GetAddressOf())), "CreateDXGIFactory1");
        ComPtr<IDXGIAdapter1> adapter;
        if (useRtx)
        {
            ComPtr<IDXGIAdapter1> candidate;
            for (UINT index = 0; SUCCEEDED(factory->EnumAdapters1(index,
                candidate.ReleaseAndGetAddressOf())); ++index)
            {
                DXGI_ADAPTER_DESC1 desc{};
                if (SUCCEEDED(candidate->GetDesc1(&desc)) && desc.VendorId == 0x10deu &&
                    !(desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE))
                {
                    adapter = candidate;
                    break;
                }
            }
            Check(adapter != nullptr, "NVIDIA hardware adapter not found");
        }
        else
            Require(factory->EnumWarpAdapter(IID_PPV_ARGS(adapter.GetAddressOf())), "EnumWarpAdapter");
        DXGI_ADAPTER_DESC1 desc{};
        Require(adapter->GetDesc1(&desc), "Adapter description");
        std::printf("adapter=%ls DebugLayer=1 GBV=%d\n", desc.Description, useRtx);
        Require(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(device.GetAddressOf())),
                "D3D12CreateDevice");
        Require(device.As(&infoQueue), "D3D12 info queue is required");
        infoQueue->SetBreakOnSeverity(D3D12_MESSAGE_SEVERITY_CORRUPTION, FALSE);
        infoQueue->SetBreakOnSeverity(D3D12_MESSAGE_SEVERITY_ERROR, FALSE);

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

        D3D12_ROOT_PARAMETER params[gamewater12::SceneRainTable + 1]{};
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

        // Слоты вне минимального стенда остаются отдельными vertex-константами.
        // Так код привязки читает те же root slots, что и в production.
        for (UINT slot = 7; slot < gamewater12::SceneEnvironmentTable; ++slot)
        {
            params[slot].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
            params[slot].Constants = {slot - 6, 0, 1};
            params[slot].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
        }
        std::array<D3D12_DESCRIPTOR_RANGE, 2> environmentRanges{};
        gamewater12::DescribeEnvironmentRoot(params, environmentRanges);
        D3D12_DESCRIPTOR_RANGE rainRange{};
        gamewater12::DescribeRainRoot(params[gamewater12::SceneRainTable], rainRange);
        D3D12_STATIC_SAMPLER_DESC samplers[5]{};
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

        // s5: WaterRainSampler (wrap linear)
        samplers[4] = samplers[0];
        samplers[4].ShaderRegister = 5;
        samplers[4].Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
        samplers[4].MaxAnisotropy = 1;

        D3D12_ROOT_SIGNATURE_DESC rootDesc{};
        rootDesc.NumParameters = static_cast<UINT>(std::size(params));
        rootDesc.pParameters = params;
        rootDesc.NumStaticSamplers = 5;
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
        srvHeapDesc.NumDescriptors = 13;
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
                // Сохраняем физичный наклон tangent-space волны при R4-сумме (first + second - 0.9) для SSR и ViewMode 45.
                const float nx = 0.45f + 0.22f * std::sin(u * XM_2PI * 3.0f + v * XM_2PI * 2.0f);
                const float ny = 0.45f + 0.22f * std::cos(v * XM_2PI * 4.0f - u * XM_2PI);
                const float nz = 0.90f;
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

        // A/B имеют различные средние цвета. Третья карта кодирует ориентацию граней.
        constexpr std::array<uint32_t, 6> directional{
            0xff2020e0u, 0xff20e020u, 0xffe02020u, 0xff20c0d0u, 0xffc040a0u, 0xffd0c020u};
        for (uint32_t cube = 0; cube < weatherCubes.size(); ++cube)
        {
            weatherCubes[cube] = CreateTexture2D(4, 4, 6, DXGI_FORMAT_R8G8B8A8_UNORM);
            for (uint32_t face = 0; face < directional.size(); ++face)
            {
                std::array<uint32_t, 16> pixels;
                pixels.fill(cube == 0 ? 0xffbf9e66u : cube == 1 ? 0xffd9b299u : directional[face]);
                UploadTexture2D(weatherCubes[cube].Get(), 4, 4, DXGI_FORMAT_R8G8B8A8_UNORM,
                    pixels.data(), 16, staging, face);
            }
        }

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
        D3D12_SHADER_RESOURCE_VIEW_DESC cubeSrv{};
        cubeSrv.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        cubeSrv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBE;
        cubeSrv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        cubeSrv.TextureCube.MipLevels = 1;
        for (uint32_t cube = 0; cube < weatherCubes.size(); ++cube)
            device->CreateShaderResourceView(weatherCubes[cube].Get(), &cubeSrv, {cpu.ptr + SIZE_T(7 + cube) * inc});
        device->CreateShaderResourceView(nullptr, &cubeSrv, {cpu.ptr + SIZE_T(10) * inc});
        createSrv(11, nullptr, DXGI_FORMAT_R8G8B8A8_UNORM);
        createSrv(12, nullptr, DXGI_FORMAT_R8G8B8A8_UNORM);
    }

    void SetRefractionInputs(const std::vector<uint32_t>& colors, const std::vector<float>& depths)
    {
        auto color = CreateTexture2D(kWidth, kHeight, 1, DXGI_FORMAT_R8G8B8A8_TYPELESS);
        auto depth = CreateTexture2D(kWidth, kHeight, 1, DXGI_FORMAT_R32_FLOAT);
        Require(allocator->Reset(), "Reset refraction input allocator");
        Require(list->Reset(allocator.Get(), nullptr), "Reset refraction input list");
        std::vector<ComPtr<ID3D12Resource>> staging;
        UploadTexture2D(color.Get(), kWidth, kHeight, DXGI_FORMAT_R8G8B8A8_UNORM,
            colors.data(), kWidth * sizeof(uint32_t), staging);
        UploadTexture2D(depth.Get(), kWidth, kHeight, DXGI_FORMAT_R32_FLOAT,
            depths.data(), kWidth * sizeof(float), staging);
        Require(list->Close(), "Close refraction input list");
        ID3D12CommandList* lists[] = {list.Get()};
        queue->ExecuteCommandLists(1, lists);
        WaitGpu();

        const auto start = srvHeap->GetCPUDescriptorHandleForHeapStart().ptr;
        const auto stride = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        D3D12_SHADER_RESOURCE_VIEW_DESC view{};
        view.Format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
        view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        view.Texture2D.MipLevels = 1;
        device->CreateShaderResourceView(color.Get(), &view, {start + 4ull * stride});
        view.Format = DXGI_FORMAT_R32_FLOAT;
        device->CreateShaderResourceView(depth.Get(), &view, {start + 5ull * stride});
        opaqueColorTex = std::move(color);
        opaqueDepthTex = std::move(depth);
    }

    ComPtr<ID3D12PipelineState> CreateWaterPso(ID3DBlob& vs, ID3DBlob& ps, bool readDepth = false)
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
        if (readDepth)
        {
            pso.DSVFormat = DXGI_FORMAT_D32_FLOAT;
            pso.DepthStencilState.DepthEnable = TRUE;
            pso.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
            pso.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
        }
        ComPtr<ID3D12PipelineState> out;
        Require(device->CreateGraphicsPipelineState(&pso, IID_PPV_ARGS(out.GetAddressOf())),
                "CreateGraphicsPipelineState");
        return out;
    }

    std::vector<uint8_t> RenderAndReadback(ID3D12PipelineState* pso, uint32_t viewMode, uint32_t textureMode = 128u,
        std::array<uint32_t, 2> cubes = {7, 8}, float weight = 0.5f, float rotation = 0.0f)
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
#ifdef OGSR_TEST_WATER_DISTORTION_AB
        if (beforeWater)
            beforeWater(rtv);
#endif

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
        gamewater12::BindEnvironment(*list.Get(), *srvHeap.Get(),
            device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV),
            cubes, rotation, weight, 10, waterDistortionTex.Get() != nullptr);
        const D3D12_GPU_DESCRIPTOR_HANDLE rainDesc{
            srvHeap->GetGPUDescriptorHandleForHeapStart().ptr +
            11ull * device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV)};
        list->SetGraphicsRootDescriptorTable(gamewater12::SceneRainTable, rainDesc);

        list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        list->IASetVertexBuffers(0, 1, &vbView);
        list->DrawInstanced(6, 1, 0, 0);
#ifdef OGSR_TEST_WATER_DISTORTION_AB
        if (afterWater)
            afterWater(rtv);
#endif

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

void WriteEnvironmentCrop(const char* name, const std::vector<uint8_t>& image)
{
    std::ofstream output(name, std::ios::binary);
    for (uint32_t y = 125; y < 200; ++y)
        output.write(reinterpret_cast<const char*>(image.data() + (y * kWidth + 100) * 4), 60 * 4);
    Check(bool(output), "cannot write water readback crop");
}

} // namespace

#ifdef OGSR_TEST_WATER_DISTORTION_AB
#include "test-f43-r3-water-composition.h"
#endif

int main(int argc, char** argv)
{
    try
    {
        std::setvbuf(stdout, nullptr, _IONBF, 0);
        bool useRtx = false;
        bool environmentOnly = false;
        bool readbacks = false;
#ifdef OGSR_TEST_WATER_DISTORTION_AB
        bool composition = false;
        std::filesystem::path dudvArchive;
        uint64_t dudvOffset = 0;
#endif
        for (int index = 1; index < argc; ++index)
        {
            const std::string_view argument = argv[index];
            if (argument == "--rtx")
                useRtx = true;
            else if (argument == "--environment-only")
                environmentOnly = true;
            else if (argument == "--readbacks")
                readbacks = true;
#ifdef OGSR_TEST_WATER_DISTORTION_AB
            else if (argument == "--composition")
                composition = true;
            else if (argument == "--dudv-archive" && index + 2 < argc)
            {
                dudvArchive = argv[++index];
                dudvOffset = std::stoull(argv[++index]);
            }
#endif
            else
                throw std::runtime_error("unknown water fixture argument");
        }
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
    float4x4 ViewProjection : packoffset(c0);
    float4 WaterWeather : packoffset(c30);
};
struct PSInput
{
    float4 position : SV_Position;
    float3 normal   : NORMAL;
    float2 uv       : TEXCOORD0;
    float3 world    : TEXCOORD1;
    float hemi      : TEXCOORD2;
    float2 lmapUv   : TEXCOORD3;
    float4 waterWaveUv : TEXCOORD4;
    float3 waterTangent : TEXCOORD5;
    float3 waterBinormal : TEXCOORD6;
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
    o.waterWaveUv = float4(uv * 6.0f, uv * 6.6f) + WaterWeather.x * float4(0.13f, -0.07f, -0.16f, 0.11f);
    o.waterTangent = float3(-1.0f, 0.0f, 0.0f);
    o.waterBinormal = float3(0.0f, 0.0f, 1.0f);
    return o;
}
)";

        auto vsBlob = CompileShader(vsSource, "vsMain", "vs_5_0");
#ifdef OGSR_TEST_WATER_DISTORTION_AB
        if (composition)
        {
            WarpScene scene;
            scene.Initialize(useRtx);
            if (!dudvArchive.empty())
                LoadWaterDistortionArchiveEntry(scene, dudvArchive, dudvOffset);
            TestWaterComposition(scene, psSource, *vsBlob.Get(), readbacks);
            return 0;
        }
#endif
        auto ps50 = CompileShader(psSource, "waterMain", "ps_5_0");
        auto ps51 = CompileShader(psSource, "waterMain", "ps_5_1");
        InspectWaterReflection(*ps50.Get(), "ps_5_0");
        InspectWaterReflection(*ps51.Get(), "ps_5_1");

        WarpScene scene;
        scene.Initialize(useRtx);
        auto pso = scene.CreateWaterPso(*vsBlob.Get(), *ps50.Get());

        const uint32_t environmentView = gamewater12::kViewModeWaterEnvFallback;
        const auto environmentA = scene.RenderAndReadback(pso.Get(), environmentView, 128u, {7, 8}, 0.0f);
        const auto environmentB = scene.RenderAndReadback(pso.Get(), environmentView, 128u, {7, 8}, 1.0f);
        const auto environmentMix = scene.RenderAndReadback(pso.Get(), environmentView, 128u, {7, 8}, 0.5f);
        const auto onlyA = scene.RenderAndReadback(pso.Get(), environmentView, 128u, {7, 0}, 1.0f);
        const auto onlyB = scene.RenderAndReadback(pso.Get(), environmentView, 128u, {0, 8}, 0.0f);
        const auto noEnvironment = scene.RenderAndReadback(pso.Get(), environmentView, 128u, {0, 0}, 0.5f);
        const auto directionalA = scene.RenderAndReadback(pso.Get(), environmentView, 128u, {9, 0}, 0.0f);
        const auto directionalB = scene.RenderAndReadback(pso.Get(), environmentView, 128u, {9, 0}, 0.0f, XM_PIDIV2);
        const auto endpointA = MeasureRegion(environmentA, 100, 160, 125, 200);
        const auto endpointB = MeasureRegion(environmentB, 100, 160, 125, 200);
        const auto mean = MeasureRegion(environmentMix, 100, 160, 125, 200);
        const auto missing = MeasureRegion(noEnvironment, 100, 160, 125, 200);
        size_t rotatedPixels = 0;
        for (uint32_t y = 125; y < 200; ++y)
            for (uint32_t x = 100; x < 160; ++x)
            {
                const size_t offset = (y * kWidth + x) * 4;
                if (std::abs(int(directionalA[offset]) - int(directionalB[offset])) > 8 ||
                    std::abs(int(directionalA[offset + 1]) - int(directionalB[offset + 1])) > 8 ||
                    std::abs(int(directionalA[offset + 2]) - int(directionalB[offset + 2])) > 8)
                    ++rotatedPixels;
            }
        std::printf("Water cubemap endpoints: R_A=%.4f R_B=%.4f R_blend=%.4f absent_luma=%.4f rotated_pixels=%zu\n",
            endpointA.avgR, endpointB.avgR, mean.avgR, missing.avgLuma, rotatedPixels);
        Check(endpointB.avgR - endpointA.avgR > 0.15 && std::abs(mean.avgR -
            (endpointA.avgR + endpointB.avgR) * 0.5) < 0.01, "water environment must blend resolved A/B");
        Check(environmentA == onlyA && environmentB == onlyB && missing.avgLuma < 0.001,
            "single or unavailable weather cubemap binding");
        Check(rotatedPixels > 20, "weather yaw must change directional cube face readback");

        const auto uploadFrameConstants = [&]
        {
            void* mappedFrame = nullptr;
            Require(scene.frameCb->Map(0, nullptr, &mappedFrame), "Map water frame CB");
            std::memcpy(mappedFrame, &scene.frameData, sizeof(scene.frameData));
            scene.frameCb->Unmap(0, nullptr);
        };
        scene.frameData.fogInverseRange = 0.045f;
        uploadFrameConstants();
        const auto fogOnce = scene.RenderAndReadback(pso.Get(), 0u, 128u | 256u, {0, 0});
        std::string doubleFogSource = psSource;
        ReplaceOnce(doubleFogSource,
            "const float3 composite = transmitted * transmittedWeight +\n"
            "        lerp(FogColor.rgb * (1.0f - transmittedWeight), waterSurface, visibility);",
            "const float3 composite = lerp(FogColor.rgb, transmitted * transmittedWeight + waterSurface, visibility);");
        auto doubleFogBlob = CompileShader(doubleFogSource, "waterMain", "ps_5_0");
        auto doubleFogPso = scene.CreateWaterPso(*vsBlob.Get(), *doubleFogBlob.Get());
        const auto fogTwice = scene.RenderAndReadback(doubleFogPso.Get(), 0u, 128u | 256u, {0, 0});
        const auto correctedFog = MeasureRegion(fogOnce, 100, 160, 125, 200);
        const auto repeatedFog = MeasureRegion(fogTwice, 100, 160, 125, 200);
        std::printf("Water transmitted fog: corrected_luma=%.4f duplicate_luma=%.4f\n",
            correctedFog.avgLuma, repeatedFog.avgLuma);
        Check(correctedFog.avgLuma > repeatedFog.avgLuma + 0.01, "duplicate fog mutation must darken refraction");
        scene.frameData.fogInverseRange = 0.0f;
        uploadFrameConstants();

        if (readbacks)
        {
            WriteEnvironmentCrop("weather-a.rgba", environmentA);
            WriteEnvironmentCrop("weather-b.rgba", environmentB);
            WriteEnvironmentCrop("weather-blend.rgba", environmentMix);
            WriteEnvironmentCrop("weather-missing.rgba", noEnvironment);
            WriteEnvironmentCrop("weather-direction.rgba", directionalA);
            WriteEnvironmentCrop("weather-yaw.rgba", directionalB);
            WriteEnvironmentCrop("fog-transmitted.rgba", fogOnce);
            WriteEnvironmentCrop("fog-duplicate-negative.rgba", fogTwice);
        }
        scene.AssertNoDebugErrors();
        if (environmentOnly)
        {
            std::puts("PASS: water cubemap ABI, direction, weather A/B, missing resources and transmitted fog.");
            return 0;
        }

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
        uploadFrameConstants();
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

        doubleFogPso.Reset();
        mutatedPso.Reset();
        // Диагностический PSO исполняет тот же путь ViewMode 46, но исключает прочие
        // режимы при компиляции. Это ограничивает размер GBV-инструментированных вариантов.
        constexpr uint32_t skipTexelDepth = 1u << 17;
        constexpr uint32_t disableOffset = 1u << 18;
        constexpr uint32_t reportDepth = 1u << 19;
        constexpr uint32_t reportUvWeight = 1u << 20;
        auto probeSource = psSource;
        ReplaceOnce(probeSource, "float4 ShadeWater(PSInput input)",
            "#define ViewMode 46u\nfloat4 ShadeWater(PSInput input)");
        ReplaceOnce(probeSource, "if (depth < waterDepth)",
            "if (depth < waterDepth && (TextureMode & 131072u) == 0u)");
        ReplaceOnce(probeSource, "if (!tapSky)",
            "if (!tapSky && (TextureMode & 131072u) == 0u)");
        ReplaceOnce(probeSource, "lerp(screenUv, distortedUv, refractionWeight)",
            "(TextureMode & 262144u) != 0u ? screenUv : lerp(screenUv, distortedUv, refractionWeight)");
        if (readbacks)
        {
            ReplaceOnce(probeSource, "return float4(ToDisplay(transmitted), 1.0f);", R"hlsl(
    {
        if ((TextureMode & 1048576u) != 0u)
        {
            const uint2 uv = uint2(round(saturate(refractionUv) * 4095.0f));
            return float4(float3(uv.x >> 4, uv.y >> 4, (uv.x & 15u) | ((uv.y & 15u) << 4)) /
                          255.0f, refractionWeight);
        }
        if ((TextureMode & 524288u) != 0u)
        {
            const OpaqueDepthSample shifted = ReadOpaqueDepth(distortedUv, dimensions);
            const uint waterEyeZ = uint(round(saturate(WaterEyeDepth(screenUv, input.position.z) / 160.0f) * 65535.0f));
            const uint shiftedEyeZ = uint(round(saturate(WaterEyeDepth(shifted.uv, shifted.depth) / 160.0f) * 65535.0f));
            return float4(waterEyeZ >> 8, waterEyeZ & 255u, shiftedEyeZ >> 8, shiftedEyeZ & 255u) / 255.0f;
        }
        return float4(ToDisplay(transmitted), 1.0f);
    }
)hlsl");
        }
        const auto probeBlob = CompileShader(probeSource, "waterMain", "ps_5_0");
        const auto probePso = scene.CreateWaterPso(*vsBlob.Get(), *probeBlob.Get());

        for (const bool moved : {false, true})
        {
            const XMVECTOR camera = moved ? XMVectorSet(1.0f, 4.2f, -6.0f, 1.0f)
                                         : XMVectorSet(0.0f, 3.8f, -5.0f, 1.0f);
            const float nearPlane = moved ? 0.1f : 0.5f;
            const float farPlane = moved ? 160.0f : 80.0f;
            const auto view = XMMatrixLookAtLH(camera, XMVectorSet(0.0f, 0.0f, 6.0f, 1.0f),
                                              XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f));
            const auto projection = XMMatrixPerspectiveFovLH(XM_PIDIV4, 1.0f, nearPlane, farPlane);
            const auto viewProjection = view * projection;
            const auto inverseViewProjection = XMMatrixInverse(nullptr, viewProjection);
            XMStoreFloat4x4(&scene.frameData.viewProjection, XMMatrixTranspose(viewProjection));
            XMStoreFloat4x4(&scene.frameData.inverseViewProjection, XMMatrixTranspose(inverseViewProjection));
            XMStoreFloat4(&scene.frameData.cameraPosition, camera);
            scene.frameData.waterWeather.x = moved ? 1.5f : 0.0f;
            uploadFrameConstants();

            // Красный есть только на переднем плане. Подводная шахматная текстура
            // отличает правильное преломление от полной отмены смещения.
            constexpr uint32_t foreground = 0xff0000ffu;
            std::vector<uint32_t> colors(kWidth * kHeight);
            std::vector<float> depths(kWidth * kHeight);
            for (uint32_t y = 0; y < kHeight; ++y)
            {
                for (uint32_t x = 0; x < kWidth; ++x)
                {
                    const auto index = y * kWidth + x;
                    const float ndcX = 2.0f * (float(x) + 0.5f) / kWidth - 1.0f;
                    const float ndcY = 1.0f - 2.0f * (float(y) + 0.5f) / kHeight;
                    const auto rayNear = XMVector3TransformCoord(XMVectorSet(ndcX, ndcY, 0.0f, 1.0f),
                                                                 inverseViewProjection);
                    const auto rayFar = XMVector3TransformCoord(XMVectorSet(ndcX, ndcY, 1.0f, 1.0f),
                                                                inverseViewProjection);
                    const auto ray = XMVectorSubtract(rayFar, rayNear);
                    const float dy = XMVectorGetY(ray);
                    const float t = dy < 0.0f ? -XMVectorGetY(rayNear) / dy : 2.0f;
                    if (t <= 0.0f || t >= 1.0f)
                    {
                        colors[index] = 0xff90b000u;
                        depths[index] = 1.0f;
                        continue;
                    }
                    const auto water = XMVectorMultiplyAdd(ray, XMVectorReplicate(t), rayNear);
                    const float waterEyeZ = XMVectorGetZ(XMVector3TransformCoord(water, view));
                    const uint32_t stripe = x % 19;
                    const bool aboveWater = stripe == 0 || (stripe == 6 && y < kHeight * 3 / 4) ||
                        (stripe >= 11 && stripe <= 13 && y >= kHeight * 5 / 8);
                    const float sceneEyeZ = waterEyeZ + (aboveWater ? -0.75f : stripe == 5 ? 0.025f : 0.8f);
                    colors[index] = aboveWater ? foreground :
                        ((x / 3 + y / 3) % 2 ? 0xff409000u : 0xffb03000u);
                    depths[index] = farPlane / (farPlane - nearPlane) * (1.0f - nearPlane / sceneEyeZ);
                }
            }

            scene.SetRefractionInputs(colors, depths);
            const auto refractView = gamewater12::kViewModeWaterRefraction;
            const auto actual = scene.RenderAndReadback(pso.Get(), refractView);
            const auto unguarded = scene.RenderAndReadback(probePso.Get(), refractView, 128u | skipTexelDepth);
            const auto original = scene.RenderAndReadback(probePso.Get(), refractView, 128u | disableOffset);
            const auto composed = scene.RenderAndReadback(pso.Get(), 0u);

            uint32_t leaks = 0, unguardedLeaks = 0, displaced = 0;
            for (uint32_t y = 125; y < 225; ++y)
            {
                for (uint32_t x = 45; x < 210; ++x)
                {
                    const auto index = y * kWidth + x;
                    const auto offset = index * 4;
                    const bool outsideWater = original[offset] == 128 && original[offset + 1] == 0 &&
                        original[offset + 2] == 128;
                    if (colors[index] == foreground || outsideWater)
                        continue;
                    leaks += actual[offset] > 4;
                    unguardedLeaks += unguarded[offset] > 4;
                    displaced += std::abs(int(actual[offset + 1]) - int(original[offset + 1])) > 8;
                }
            }
            std::printf("Water foreground rejection %s: leaked=%u unguarded=%u displaced=%u\n",
                        moved ? "moved" : "base", leaks, unguardedLeaks, displaced);
            Check(leaks == 0, "Water refraction must not pull foreground color into water");
            Check(unguardedLeaks >= 80, "Water refraction negative control must pull foreground color");
            Check(displaced >= 500, "Water refraction must displace valid underwater color");

            if (readbacks)
            {
                const auto depthReadback = scene.RenderAndReadback(probePso.Get(), refractView, 128u | reportDepth);
                const auto uvReadback = scene.RenderAndReadback(probePso.Get(), refractView, 128u | reportUvWeight);
                WriteEnvironmentCrop(moved ? "refraction-moved-depth.rgba" : "refraction-fixed-depth.rgba", depthReadback);
                WriteEnvironmentCrop(moved ? "refraction-moved-uv-weight.rgba" : "refraction-fixed-uv-weight.rgba", uvReadback);
                WriteEnvironmentCrop(moved ? "refraction-moved.rgba" : "refraction-fixed.rgba", actual);
                WriteEnvironmentCrop(moved ? "refraction-moved-unsafe.rgba" : "refraction-fixed-unsafe.rgba", unguarded);
                WriteEnvironmentCrop(moved ? "refraction-moved-original.rgba" : "refraction-fixed-original.rgba", original);
                WriteEnvironmentCrop(moved ? "refraction-moved-composite.rgba" : "refraction-fixed-composite.rgba", composed);
            }
        }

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
