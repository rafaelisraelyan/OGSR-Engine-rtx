#ifdef OGSR_ENABLE_EXPERIMENTAL_DX12_GAME_BRIDGE

#include "GameDx12FrameComposition.h"

#include <d3dcompiler.h>
#include <dxgi.h>
#include <algorithm>
#include <cmath>
#include <string>

namespace gamecompose12
{
namespace
{
constexpr UINT ViewsPerPass = 4;
constexpr UINT ViewsPerSlot = 2 * ViewsPerPass;
constexpr UINT ConstantCount = sizeof(PostprocessConstants) / sizeof(uint32_t);

std::array<float, 4> Unpack(uint32_t rgb, float weight) noexcept
{
    return {float((rgb >> 16) & 255) / 255, float((rgb >> 8) & 255) / 255,
        float(rgb & 255) / 255, weight};
}

float InverseWeight(float strength) noexcept
{
    return std::floor(std::clamp(1.0f - strength, 0.0f, 1.0f) * 255) / 255;
}

uint32_t Shuffle(uint32_t value) noexcept
{
    value ^= value >> 16;
    value *= 0x7feb352du;
    value ^= value >> 15;
    value *= 0x846ca68bu;
    return value ^ (value >> 16);
}

constexpr char shader[] = R"(
Texture2D<float4> SceneColor : register(t0);

Texture2D<float4> Noise : register(t1);
Texture2D<float4> Gradient0 : register(t2);
Texture2D<float4> Gradient1 : register(t3);
SamplerState ClampLinear : register(s0);
SamplerState WrapLinear : register(s1);
cbuffer Postprocess : register(b0)
{
    float4 BaseNoise;
    float4 Gray;
    float4 AddInfluence;
    float4 Coordinates;
    float4 NoiseCoordinates;
    float ColormapInterpolate;
};

float4 FullscreenVS(uint id : SV_VertexID) : SV_Position
{
    const float2 corner = float2((id << 1) & 2, id & 2);
    return float4(corner * float2(2, -2) + float2(-1, 1), 0, 1);
}

float4 DisplayPS(float4 position : SV_Position) : SV_Target
{
    const float4 scene = SceneColor.Load(int3(int2(position.xy), 0));
    // Технический оператор для сравнения профилей, экспозиция 1.0.
    // Мягкое плечо сохраняет различимый сигнал выше единицы.
    const float3 radiance = max(scene.rgb, 0.0f);
    const float3 shoulder = max(radiance - 0.5f, 0.0f);
    const float3 mapped = min(radiance, 0.5f) + 0.5f * shoulder / (0.5f + shoulder);
    return float4(LinearToDisplay(mapped), scene.a);
}

float4 PostprocessPS(float4 position : SV_Position) : SV_Target
{
    uint width, height;
    SceneColor.GetDimensions(width, height);
    const float2 uv = position.xy / float2(width, height);
    const float2 offset = Coordinates.xy;
    const float2 duality = Coordinates.zw;
    const float2 right = uv * (1.0f - duality) + offset;
    const float2 left = right + duality;
    float3 image = 0.5f * (SceneColor.SampleLevel(ClampLinear, right, 0).rgb +
        SceneColor.SampleLevel(ClampLinear, left, 0).rgb);

    if (AddInfluence.w > 0.001f)
    {
        const float2 uvGradient = float2(dot(image, (0.3333f).xxx), 0.5f);
        const float3 a = Gradient0.SampleLevel(ClampLinear, uvGradient, 0).rgb;
        const float3 b = Gradient1.SampleLevel(ClampLinear, uvGradient, 0).rgb;
        image = lerp(image, lerp(a, b, ColormapInterpolate), AddInfluence.w);
    }
    const float intensity = dot(image, Gray.rgb);
    image = lerp(intensity.xxx, image, Gray.a);
    if (BaseNoise.a < 1.0f)
    {
        const float3 noise = Noise.SampleLevel(WrapLinear, NoiseCoordinates.xy + uv * NoiseCoordinates.zw, 0).rgb;
        image = lerp(2.0f * image * noise, image, BaseNoise.a);
    }
    return float4(2.0f * (image * BaseNoise.rgb + AddInfluence.rgb), 1.0f);
}
)";
}

bool CameraPostprocess::Active() const noexcept
{
    return base != 0x00808080 || add[0] != 0.0f || add[1] != 0.0f || add[2] != 0.0f ||
        grayAmount > 0.0f || noiseAmount > 0.0f || blur != 0.0f ||
        dualityH != 0.0f || dualityV != 0.0f || colormapInfluence > 0.001f;
}

PostprocessConstants PostprocessNoise::Prepare(const CameraPostprocess& ppe, UINT width, UINT height,
    const std::array<PostprocessTexture, 3>& textures, float gameDelta) noexcept
{
    PostprocessConstants constants{};
    auto* noise = textures[0].resource;
    const bool colorMap = textures[1].resource || textures[2].resource;
    constants.baseNoise = Unpack(ppe.base, noise ? InverseWeight(ppe.noiseAmount) : 1.0f);
    constants.gray = Unpack(ppe.gray, InverseWeight(ppe.grayAmount));
    constants.addInfluence = {ppe.add[0], ppe.add[1], ppe.add[2], colorMap ? ppe.colormapInfluence : 0.0f};
    // D3D10/11 screen quad R4 добавляет половину texel и сдвиг blur.
    constants.coordinates = {0.5f * (1.0f + ppe.blur) / width, 0.5f * (1.0f + ppe.blur) / height,
        0.5f * std::abs(ppe.dualityH), 0.5f * std::abs(ppe.dualityV)};
    constants.colormapInterpolate = ppe.colormapInterpolate;

    if (noise)
    {
        const double fps = std::abs(ppe.noiseFps) + 1.0e-6;
        remaining_ -= (std::max)(0.0f, gameDelta);
        if (remaining_ <= 0.0)
        {
            // Отдельная фаза не меняет последовательность ::Random игровой симуляции.
            ++step_;
            remaining_ = (1.0 - std::fmod(-remaining_ * fps, 1.0)) / fps;
        }
        const auto size = noise->GetDesc();
        const auto tileW = static_cast<UINT>(std::ceil(static_cast<float>(size.Width) * ppe.noiseGrain + 1.0e-6f));
        const auto tileH = static_cast<UINT>(std::ceil(static_cast<float>(size.Height) * ppe.noiseGrain + 1.0e-6f));
        if (tileW && tileH)
        {
            const auto x = Shuffle(step_) % tileW;
            const auto y = Shuffle(step_ ^ 0x9e3779b9u) % tileH;
            constants.noiseCoordinates = {(x + 0.5f) / tileW, (y + 0.5f) / tileH,
                static_cast<float>(width / tileW + 1), static_cast<float>(height / tileH + 1)};
        }
    }
    return constants;
}

HRESULT DisplayPass::Initialize(ID3D12Device& device, UINT slotCount)
{
    D3D12_FEATURE_DATA_FORMAT_SUPPORT format{HdrFormat};
    HRESULT hr = device.CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT, &format, sizeof(format));
    constexpr UINT required = D3D12_FORMAT_SUPPORT1_TEXTURE2D | D3D12_FORMAT_SUPPORT1_SHADER_LOAD |
        D3D12_FORMAT_SUPPORT1_SHADER_SAMPLE | D3D12_FORMAT_SUPPORT1_RENDER_TARGET | D3D12_FORMAT_SUPPORT1_BLENDABLE;
    if (FAILED(hr) || (format.Support1 & required) != required)
        return FAILED(hr) ? hr : DXGI_ERROR_UNSUPPORTED;

    using Microsoft::WRL::ComPtr;
    const D3D12_DESCRIPTOR_RANGE range{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, ViewsPerPass, 0, 0, 0};
    D3D12_ROOT_PARAMETER parameters[2]{};
    parameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    parameters[0].DescriptorTable = {1, &range};
    parameters[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    parameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    parameters[1].Constants = {0, 0, ConstantCount};
    parameters[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    D3D12_STATIC_SAMPLER_DESC samplers[2]{};
    samplers[0].Filter = D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT;
    samplers[0].AddressU = samplers[0].AddressV = samplers[0].AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    samplers[0].MaxAnisotropy = 1;
    samplers[0].ComparisonFunc = D3D12_COMPARISON_FUNC_ALWAYS;
    samplers[0].MaxLOD = D3D12_FLOAT32_MAX;
    samplers[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    samplers[1] = samplers[0];
    samplers[1].ShaderRegister = 1;
    samplers[1].AddressU = samplers[1].AddressV = samplers[1].AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    const D3D12_ROOT_SIGNATURE_DESC signature{2, parameters, 2, samplers, D3D12_ROOT_SIGNATURE_FLAG_NONE};
    ComPtr<ID3DBlob> serialized, vertex, pixel, postprocess;
    hr = D3D12SerializeRootSignature(&signature, D3D_ROOT_SIGNATURE_VERSION_1, &serialized, nullptr);
    if (FAILED(hr)) return hr;
    hr = device.CreateRootSignature(0, serialized->GetBufferPointer(), serialized->GetBufferSize(),
        IID_PPV_ARGS(root_.ReleaseAndGetAddressOf()));
    if (FAILED(hr)) return hr;

    const std::string source = std::string(ColorTransferHlsl) + shader;
    const auto compile = [&](const char* entry, const char* profile, ID3DBlob** binary)
    {
        ComPtr<ID3DBlob> error;
        const HRESULT result = D3DCompile(source.data(), source.size(), "GameDx12FrameComposition",
            nullptr, nullptr, entry, profile, D3DCOMPILE_ENABLE_STRICTNESS, 0, binary, &error);
        if (error)
            OutputDebugStringA(static_cast<const char*>(error->GetBufferPointer()));
        return result;
    };
    hr = compile("FullscreenVS", "vs_5_0", vertex.GetAddressOf());
    if (SUCCEEDED(hr))
        hr = compile("DisplayPS", "ps_5_0", pixel.GetAddressOf());
    if (SUCCEEDED(hr))
        hr = compile("PostprocessPS", "ps_5_0", postprocess.GetAddressOf());
    if (FAILED(hr)) return hr;

    D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
    desc.pRootSignature = root_.Get();
    desc.VS = {vertex->GetBufferPointer(), vertex->GetBufferSize()};
    desc.PS = {pixel->GetBufferPointer(), pixel->GetBufferSize()};
    auto& blend = desc.BlendState.RenderTarget[0];
    blend.SrcBlend = blend.SrcBlendAlpha = D3D12_BLEND_ONE;
    blend.DestBlend = blend.DestBlendAlpha = D3D12_BLEND_ZERO;
    blend.BlendOp = blend.BlendOpAlpha = D3D12_BLEND_OP_ADD;
    blend.LogicOp = D3D12_LOGIC_OP_NOOP;
    blend.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    desc.SampleMask = UINT_MAX;
    desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    desc.RasterizerState.DepthClipEnable = TRUE;
    desc.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_ALWAYS;
    desc.DepthStencilState.FrontFace = desc.DepthStencilState.BackFace = {
        D3D12_STENCIL_OP_KEEP, D3D12_STENCIL_OP_KEEP, D3D12_STENCIL_OP_KEEP, D3D12_COMPARISON_FUNC_ALWAYS};
    desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    desc.NumRenderTargets = 1;
    desc.RTVFormats[0] = DisplayFormat;
    desc.SampleDesc.Count = 1;
    hr = device.CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(pipeline_.ReleaseAndGetAddressOf()));
    if (FAILED(hr)) return hr;

    desc.RTVFormats[0] = HdrFormat;
    hr = device.CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(intermediate_.ReleaseAndGetAddressOf()));
    if (FAILED(hr)) return hr;
    desc.RTVFormats[0] = DisplayFormat;
    desc.PS = {postprocess->GetBufferPointer(), postprocess->GetBufferSize()};
    hr = device.CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(postprocess_.ReleaseAndGetAddressOf()));
    if (FAILED(hr)) return hr;

    const D3D12_DESCRIPTOR_HEAP_DESC heap{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, slotCount * ViewsPerSlot,
        D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, 0};
    viewStride_ = device.GetDescriptorHandleIncrementSize(heap.Type);
    return device.CreateDescriptorHeap(&heap, IID_PPV_ARGS(views_.ReleaseAndGetAddressOf()));
}

D3D12_CPU_DESCRIPTOR_HANDLE DisplayPass::View(UINT index) const noexcept
{
    return {views_->GetCPUDescriptorHandleForHeapStart().ptr + SIZE_T(index) * viewStride_};
}

void DisplayPass::PublishSceneView(ID3D12Device& device, UINT slot, ID3D12Resource& scene) const noexcept
{
    D3D12_SHADER_RESOURCE_VIEW_DESC view{};
    view.Format = HdrFormat;
    view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    view.Texture2D.MipLevels = 1;
    const UINT base = slot * ViewsPerSlot;
    device.CreateShaderResourceView(&scene, &view, View(base));
    for (UINT i = 1; i < ViewsPerPass; ++i)
        device.CreateShaderResourceView(nullptr, &view, View(base + i));
}

void DisplayPass::PublishPostprocessViews(ID3D12Device& device, UINT slot, ID3D12Resource& source,
    const std::array<PostprocessTexture, 3>& textures) const noexcept
{
    D3D12_SHADER_RESOURCE_VIEW_DESC view{};
    view.Format = HdrFormat;
    view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    view.Texture2D.MipLevels = 1;
    const UINT base = slot * ViewsPerSlot + ViewsPerPass;
    device.CreateShaderResourceView(&source, &view, View(base));
    for (UINT i = 0; i < textures.size(); ++i)
    {
        view.Format = textures[i].format;
        device.CreateShaderResourceView(textures[i].resource, &view, View(base + i + 1));
    }
}

void DisplayPass::Bind(ID3D12GraphicsCommandList& list, UINT table, D3D12_CPU_DESCRIPTOR_HANDLE target,
    UINT width, UINT height) const noexcept
{
    const D3D12_VIEWPORT viewport{0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height), 0.0f, 1.0f};
    const D3D12_RECT scissor{0, 0, static_cast<LONG>(width), static_cast<LONG>(height)};
    list.RSSetViewports(1, &viewport);
    list.RSSetScissorRects(1, &scissor);
    list.OMSetRenderTargets(1, &target, FALSE, nullptr);
    auto* heap = views_.Get();
    list.SetDescriptorHeaps(1, &heap);
    list.SetGraphicsRootSignature(root_.Get());
    const auto base = views_->GetGPUDescriptorHandleForHeapStart().ptr;
    list.SetGraphicsRootDescriptorTable(0, {base + UINT64(table) * viewStride_});
    list.IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
}

void DisplayPass::Record(ID3D12GraphicsCommandList& list, UINT slot, D3D12_CPU_DESCRIPTOR_HANDLE target,
    UINT width, UINT height, bool intermediate) const noexcept
{
    Bind(list, slot * ViewsPerSlot, target, width, height);
    list.SetPipelineState(intermediate ? intermediate_.Get() : pipeline_.Get());
    list.DrawInstanced(3, 1, 0, 0);
}

void DisplayPass::RecordPostprocess(ID3D12GraphicsCommandList& list, UINT slot, D3D12_CPU_DESCRIPTOR_HANDLE target,
    UINT width, UINT height, const PostprocessConstants& constants) const noexcept
{
    Bind(list, slot * ViewsPerSlot + ViewsPerPass, target, width, height);
    list.SetPipelineState(postprocess_.Get());
    list.SetGraphicsRoot32BitConstants(1, ConstantCount, &constants, 0);
    list.DrawInstanced(3, 1, 0, 0);
}

void DisplayPass::Reset() noexcept
{
    views_.Reset();
    postprocess_.Reset();
    intermediate_.Reset();
    pipeline_.Reset();
    root_.Reset();
}

void DisplayPass::Quarantine() noexcept
{
    views_.Detach();
    postprocess_.Detach();
    intermediate_.Detach();
    pipeline_.Detach();
    root_.Detach();
}
}

#endif
