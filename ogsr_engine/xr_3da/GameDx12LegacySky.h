#pragma once

#include <DirectXMath.h>
#include <d3d12.h>
#include "GameDx12FrameComposition.h"
#include <string>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <array>
#include <cmath>

namespace gamesky12
{
struct Frame
{
    std::array<uint32_t, 2> descriptors{};
    float rotation = 0.0f;
    float weight = 0.0f;
    DirectX::XMFLOAT3 tint{};
    float weatherWeight = 0.0f; // Несжатый L_ambient.w для материалов окружения.
};

inline constexpr char Shader[] = R"(
cbuffer Sky : register(b0)
{
    row_major float4x4 ClipToWorld;
    float4 EyeAndWeight;
    float4 Tint;
    float2 Rotation;
};
TextureCube SkyA : register(t0);
TextureCube SkyB : register(t1);
SamplerState SkySampler : register(s0);

struct Pixel
{
    float4 position : SV_Position;
    float2 clip : TEXCOORD0;
};

Pixel SkyVS(uint id : SV_VertexID)
{
    Pixel output;
    output.clip = float2(id == 1 ? 3.0f : -1.0f, id == 2 ? -3.0f : 1.0f);
    output.position = float4(output.clip, 1.0f, 1.0f);
    return output;
}

float4 SkyPS(Pixel input) : SV_Target
{
    const float4 world = mul(float4(input.clip, 0.5f, 1.0f), ClipToWorld);
    const float3 ray = world.xyz - EyeAndWeight.xyz * world.w;
    float3 direction = float3(
        ray.x * Rotation.x - ray.z * Rotation.y,
        ray.y,
        ray.x * Rotation.y + ray.z * Rotation.x);
    direction /= max(max(abs(direction.x), abs(direction.y)), abs(direction.z));
    // Координаты hbox_verts в dxEnvironmentRender: горизонт y=-0.01
    // переходит на нижнее ребро боковых граней cubemap.
    direction.y = direction.y >= -0.01f
        ? lerp(-1.0f, 1.0f, (direction.y + 0.01f) / 1.01f)
        : lerp(-1.01f, -1.0f, (direction.y + 1.0f) / 0.99f);
    const float3 sky = lerp(SkyA.Sample(SkySampler, direction).rgb,
        SkyB.Sample(SkySampler, direction).rgb, EyeAndWeight.w);
#if OGSR_DX12_SCENE_HDR
    return float4(DisplayToLinear(sky * Tint.rgb), 1.0f);
#else
    return float4(saturate(sky * Tint.rgb), 1.0f);
#endif
}
)";

class Renderer
{
public:
    HRESULT Record(ID3D12Device& device, ID3D12GraphicsCommandList& list, ID3D12DescriptorHeap& heap,
        uint32_t descriptorSize, const DirectX::XMFLOAT4X4& viewProjection,
        const float* eye, const Frame& frame, uint64_t frameId, DXGI_FORMAT sceneFormat = gamecompose12::DisplayFormat)
    {
        if (!frame.descriptors[0] || !frame.descriptors[1])
            return S_FALSE;
        using namespace DirectX;
        struct Constants
        {
            XMFLOAT4X4 clipToWorld;
            XMFLOAT4 eyeAndWeight;
            XMFLOAT4 tint;
            XMFLOAT2 rotation;
            float padding[2];
        } constants{};
        static_assert(sizeof(Constants) == 112);
        const auto inverse = XMMatrixInverse(nullptr, XMLoadFloat4x4(&viewProjection));
        if (XMMatrixIsNaN(inverse) || XMMatrixIsInfinite(inverse))
            return S_FALSE;
        XMStoreFloat4x4(&constants.clipToWorld, inverse);
        constants.eyeAndWeight = {eye[0], eye[1], eye[2], frame.weight};
        constants.tint = {frame.tint.x, frame.tint.y, frame.tint.z, 0.0f};
        constants.rotation = {std::cos(frame.rotation), std::sin(frame.rotation)};

        if (!m_pipeline)
        {
            if (frameId < m_retryFrame)
                return S_FALSE;
            m_retryFrame = frameId + 120;
            const auto result = Initialize(device, sceneFormat);
            if (FAILED(result))
                return result;
        }
        ID3D12DescriptorHeap* heaps[] = {&heap};
        list.SetDescriptorHeaps(1, heaps);
        list.SetPipelineState(m_pipeline.Get());
        list.SetGraphicsRootSignature(m_root.Get());
        list.SetGraphicsRoot32BitConstants(0, sizeof(Constants) / sizeof(uint32_t), &constants, 0);
        const auto first = heap.GetGPUDescriptorHandleForHeapStart().ptr;
        for (uint32_t slot = 0; slot < frame.descriptors.size(); ++slot)
        {
            const D3D12_GPU_DESCRIPTOR_HANDLE table{first + UINT64(frame.descriptors[slot]) * descriptorSize};
            list.SetGraphicsRootDescriptorTable(slot + 1, table);
        }
        list.IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        list.DrawInstanced(3, 1, 0, 0);
        return S_OK;
    }

    void Reset() noexcept
    {
        m_pipeline.Reset();
        m_root.Reset();
        m_retryFrame = 0;
    }

    void Quarantine() noexcept
    {
        m_pipeline.Detach();
        m_root.Detach();
    }

private:
    HRESULT Initialize(ID3D12Device& device, DXGI_FORMAT sceneFormat)
    {
        using Microsoft::WRL::ComPtr;
        std::array<D3D12_DESCRIPTOR_RANGE, 2> ranges{};
        std::array<D3D12_ROOT_PARAMETER, 3> params{};
        params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        params[0].Constants.Num32BitValues = 28;
        params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        for (uint32_t slot = 0; slot < ranges.size(); ++slot)
        {
            ranges[slot].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
            ranges[slot].NumDescriptors = 1;
            ranges[slot].BaseShaderRegister = slot;
            auto& param = params[slot + 1];
            param.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
            param.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
            param.DescriptorTable = {1, &ranges[slot]};
        }

        D3D12_STATIC_SAMPLER_DESC sampler{};
        sampler.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
        sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        sampler.MaxAnisotropy = 1;
        sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_ALWAYS;
        sampler.MaxLOD = D3D12_FLOAT32_MAX;
        sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        const D3D12_ROOT_SIGNATURE_DESC rootDescription{3, params.data(), 1, &sampler, D3D12_ROOT_SIGNATURE_FLAG_NONE};
        ComPtr<ID3DBlob> rootBlob, vertex, pixel;
        HRESULT hr = D3D12SerializeRootSignature(&rootDescription, D3D_ROOT_SIGNATURE_VERSION_1, &rootBlob, nullptr);
        ComPtr<ID3D12RootSignature> root;
        if (SUCCEEDED(hr))
            hr = device.CreateRootSignature(0, rootBlob->GetBufferPointer(), rootBlob->GetBufferSize(), IID_PPV_ARGS(&root));
        if (SUCCEEDED(hr))
            hr = D3DCompile(Shader, sizeof(Shader) - 1, "OGSR legacy sky", nullptr, nullptr,
                "SkyVS", "vs_5_0", 0, 0, &vertex, nullptr);
        if (SUCCEEDED(hr))
        {
            const std::string source = std::string(gamecompose12::ColorTransferHlsl) + Shader;
            const D3D_SHADER_MACRO flags[] = {
                {"OGSR_DX12_SCENE_HDR", sceneFormat == gamecompose12::HdrFormat ? "1" : "0"}, {nullptr, nullptr}};
            hr = D3DCompile(source.data(), source.size(), "OGSR legacy sky", flags, nullptr,
                "SkyPS", "ps_5_0", 0, 0, &pixel, nullptr);
        }
        if (FAILED(hr))
            return hr;

        D3D12_GRAPHICS_PIPELINE_STATE_DESC pso{};
        pso.pRootSignature = root.Get();
        pso.VS = {vertex->GetBufferPointer(), vertex->GetBufferSize()};
        pso.PS = {pixel->GetBufferPointer(), pixel->GetBufferSize()};
        auto& target = pso.BlendState.RenderTarget[0];
        target.SrcBlend = target.SrcBlendAlpha = D3D12_BLEND_ONE;
        target.DestBlend = target.DestBlendAlpha = D3D12_BLEND_ZERO;
        target.BlendOp = target.BlendOpAlpha = D3D12_BLEND_OP_ADD;
        target.LogicOp = D3D12_LOGIC_OP_NOOP;
        target.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
        pso.SampleMask = UINT_MAX;
        pso.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        pso.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        pso.RasterizerState.DepthClipEnable = TRUE;
        pso.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_ALWAYS;
        pso.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
        pso.DepthStencilState.FrontFace = pso.DepthStencilState.BackFace = {
            D3D12_STENCIL_OP_KEEP, D3D12_STENCIL_OP_KEEP, D3D12_STENCIL_OP_KEEP, D3D12_COMPARISON_FUNC_ALWAYS};
        pso.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        pso.NumRenderTargets = 1;
        pso.RTVFormats[0] = sceneFormat;
        pso.DSVFormat = DXGI_FORMAT_D32_FLOAT;
        pso.SampleDesc.Count = 1;
        ComPtr<ID3D12PipelineState> pipeline;
        hr = device.CreateGraphicsPipelineState(&pso, IID_PPV_ARGS(&pipeline));
        if (SUCCEEDED(hr))
        {
            m_root = std::move(root);
            m_pipeline = std::move(pipeline);
        }
        return hr;
    }

    Microsoft::WRL::ComPtr<ID3D12RootSignature> m_root;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> m_pipeline;
    uint64_t m_retryFrame = 0;
};
}
