#pragma once

#include "GameDx12StockForward.h"

#include <d3dcompiler.h>
#include <wrl/client.h>
#include <vector>

namespace gamestockforward12
{
// Штатные forward equations для LDR-секции: r3/lmape, vert, base_lplanes.
// Форматы входа совпадают с dx10BufferUtils (D3DCOLOR -> RGBA8_UNORM).
inline constexpr char Shader[] = R"(
cbuffer Frame : register(b0)
{
    row_major float4x4 vp;
    float4 camera, fogPlane, fogColor, ambient, hemi, sunColor, sunDirection;
    uint4 options;
};
Texture2D baseImage : register(t0);
Texture2D lightmapImage : register(t1);
Texture2D hemiImage : register(t2);
TextureCube envImage : register(t3);
SamplerState baseSampler : register(s0);
SamplerState lightingSampler : register(s1);

struct SkinTransform
{
    float4 row0, row1, row2, row3;
};
StructuredBuffer<SkinTransform> poses : register(t4);

struct Input
{
    float3 position : POSITION;
    float4 nh : NORMAL;
    float4 tangent : TANGENT;
    float4 binormal : BINORMAL;
    int4 tc : TEXCOORD0;
};
struct Varyings
{
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
    float2 lightUv : TEXCOORD1;
    float3 reflection : TEXCOORD2;
    float3 light : COLOR0;
    float3 sun : COLOR1;
    float visibility : TEXCOORD3;
};

Varyings geometry(Input i)
{
    Varyings o = (Varyings)0;
    const float4 world = float4(i.position, 1);
    o.position = mul(world, vp);
    o.uv = (float2(i.tc.xy) + float2(i.tangent.w, i.binormal.w)) * (32.0 / 32768.0);
    o.visibility = saturate(dot(world, fogPlane));
    return o;
}

Varyings planesVS(Input i)
{
    Varyings o = geometry(i);
    // Переход в view space сохраняет угол для жёсткой матрицы камеры.
    const float3 n = 2 * i.nh.zyx - 1;
    o.visibility = abs(dot(normalize(i.position - camera.xyz), normalize(n)));
    return o;
}

Varyings dynamicPlanesVS(float3 position : POSITION, float3 normal : NORMAL, float2 uv : TEXCOORD0,
    uint4 bones : BLENDINDICES, float4 weights : BLENDWEIGHT)
{
    // Поза Native уже включает placement объекта. UV из OGF хранится в float.
    float3 worldPosition = 0.0;
    float3 worldNormal = 0.0;
    [unroll]
    for (uint index = 0; index < 4; ++index)
    {
        if (weights[index] > 0.0)
        {
            const SkinTransform t = poses[bones[index]];
            const float4x4 world = float4x4(t.row0, t.row1, t.row2, t.row3);
            worldPosition += weights[index] * mul(float4(position, 1.0), world).xyz;
            worldNormal += weights[index] * mul(normal, (float3x3)world);
        }
    }
    Varyings o = (Varyings)0;
    o.position = mul(float4(worldPosition, 1.0), vp);
    o.uv = uv;
    const float3 eyeDirection = worldPosition - camera.xyz;
    // Жёсткая view-матрица сохраняет угол, используемый model_def_lplanes.
    const float extents = dot(eyeDirection, eyeDirection) * dot(worldNormal, worldNormal);
    o.visibility = extents > 0.0 ? saturate(abs(dot(eyeDirection, worldNormal)) * rsqrt(extents)) : 0.0;
    if (options.z != 0)
    {
        const float facing = o.visibility;
        const float fade = options.z == 1 ? 1 - facing : options.z == 2 ? facing :
            options.z == 3 ? 0.9 * facing : 1.3 * (1 - facing);
        o.light = fade;
        o.visibility = saturate(dot(float4(worldPosition, 1), fogPlane));
    }
    return o;
}

Varyings vertVS(Input i, float4 color : COLOR0)
{
    Varyings o = geometry(i);
    const float3 n = 2 * i.nh.xyz - 1;
    if (options.y != 0)
    {
        const float h = 1.0 - smoothstep(-8.0, 8.0, i.position.y);
        const float f = 1.0 - o.visibility;
        o.visibility = 1.0 - saturate(f + h * f * 1.3);
    }
    o.light = color.zyx + hemi.xyz * (0.5 + 0.5 * n.y) * i.nh.w +
        sunColor.xyz * dot(n, -sunDirection.xyz) * color.w + ambient.xyz;
    return o;
}

Varyings lightmapVS(Input i)
{
    Varyings o = geometry(i);
    const float3 n = normalize(2 * i.nh.xyz - 1);
    o.lightUv = float2(i.tc.zw) / 32768.0;
    o.reflection = reflect(normalize(i.position - camera.xyz), n);
    o.light = hemi.xyz * (0.5 + 0.5 * n.y);
    o.sun = sunColor.xyz * dot(n, -sunDirection.xyz);
    return o;
}

float4 planesPS(Varyings i) : SV_Target
{
    const float4 b = baseImage.Sample(baseSampler, i.uv);
    return float4(b.rgb, b.a * i.visibility);
}

float4 distortionColorPS(Varyings i) : SV_Target
{
    float4 result = i.light.x * baseImage.Sample(baseSampler, i.uv);
    clip(result.a - (0.01 / 255.0));
    result.a *= i.visibility * i.visibility;
    return result;
}

float4 distortionAlphaPS(Varyings i) : SV_Target
{
    const float alpha = i.light.x * baseImage.Sample(baseSampler, i.uv).a * i.visibility * i.visibility;
    return alpha;
}

float4 vertPS(Varyings i) : SV_Target
{
    const float4 b = baseImage.Sample(baseSampler, i.uv);
    return float4(lerp(fogColor.rgb, 2 * b.rgb * i.light, i.visibility),
        b.a * i.visibility * i.visibility);
}

float4 lightmapPS(Varyings i) : SV_Target
{
    const float4 b = baseImage.Sample(baseSampler, i.uv);
    const float4 lm = lightmapImage.Sample(lightingSampler, i.lightUv);
    const float4 hm = hemiImage.Sample(lightingSampler, i.lightUv);
    const float h = (options.x & 1u) != 0 ? hm.a : dot(hm.rgb, 1.0 / 3.0);
    const float3 env = envImage.Sample(lightingSampler, i.reflection).rgb;
    const float3 l = ambient.rgb + lm.rgb + i.sun * lm.a + i.light * h;
    return float4(lerp(fogColor.rgb, 2 * lerp(env, b.rgb, b.a) * l, i.visibility),
        b.a * i.visibility * i.visibility);
}
)";

class Pipelines
{
    using Root = Microsoft::WRL::ComPtr<ID3D12RootSignature>;
    using Pso = Microsoft::WRL::ComPtr<ID3D12PipelineState>;
    using Blob = Microsoft::WRL::ComPtr<ID3DBlob>;
public:
    struct Binding
    {
        ID3D12RootSignature* root = nullptr;
        ID3D12PipelineState* pipeline = nullptr;
        bool needsPose = false;
    };

    HRESULT Resolve(ID3D12Device& device, const PipelineKey& key,
        D3D12_INPUT_LAYOUT_DESC layout, Binding& binding)
    {
        const bool dynamic = IsDynamic(key.family);
        for (const auto& entry : entries_)
            if (entry.key == key)
            {
                binding = {entry.root.Get(), entry.pso.Get(), dynamic};
                return S_OK;
            }

        const auto family = static_cast<unsigned>(key.family);
        if (family == 0 || family > shaders_.size())
            return E_INVALIDARG;
        auto& bytecode = shaders_[family - 1];
        constexpr const char* vs[] = {"lightmapVS", "planesVS", "vertVS", "dynamicPlanesVS", "dynamicPlanesVS", "dynamicPlanesVS"};
        constexpr const char* ps[] = {"lightmapPS", "planesPS", "vertPS", "planesPS", "distortionColorPS", "distortionAlphaPS"};
        if (!bytecode[0] || !bytecode[1])
        {
            Blob vertex, pixel;
            auto hr = D3DCompile(Shader, sizeof(Shader) - 1, nullptr, nullptr, nullptr,
                vs[family - 1], "vs_5_0", D3DCOMPILE_ENABLE_STRICTNESS, 0, vertex.GetAddressOf(), nullptr);
            if (FAILED(hr)) return hr;
            hr = D3DCompile(Shader, sizeof(Shader) - 1, nullptr, nullptr, nullptr,
                ps[family - 1], "ps_5_0", D3DCOMPILE_ENABLE_STRICTNESS, 0, pixel.GetAddressOf(), nullptr);
            if (FAILED(hr)) return hr;
            bytecode = {std::move(vertex), std::move(pixel)};
        }

        const bool lightmap = key.family == Family::LightmapEnvironment;
        D3D12_ROOT_PARAMETER parameters[5]{};
        parameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        parameters[0].Constants.Num32BitValues = sizeof(Constants) / sizeof(uint32_t);
        D3D12_DESCRIPTOR_RANGE ranges[4]{};
        for (UINT i = 0; i < (lightmap ? 4u : 1u); ++i)
        {
            ranges[i] = {D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, i, 0, 0};
            parameters[i + 1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
            parameters[i + 1].DescriptorTable = {1, &ranges[i]};
            parameters[i + 1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        }
        if (dynamic)
        {
            parameters[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
            parameters[2].Descriptor.ShaderRegister = 4;
            parameters[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
        }
        auto lightingSampler = key.lightmap.Static();
        lightingSampler.ShaderRegister = 1;
        const D3D12_STATIC_SAMPLER_DESC samplers[]{key.base.Static(), lightingSampler};
        const D3D12_ROOT_SIGNATURE_DESC signature{lightmap ? 5u : dynamic ? 3u : 2u, parameters, lightmap ? 2u : 1u,
            samplers, D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT};
        Blob encoded;
        auto hr = D3D12SerializeRootSignature(&signature, D3D_ROOT_SIGNATURE_VERSION_1,
            encoded.GetAddressOf(), nullptr);
        if (FAILED(hr)) return hr;
        Entry entry{key};
        hr = device.CreateRootSignature(0, encoded->GetBufferPointer(), encoded->GetBufferSize(),
            IID_PPV_ARGS(entry.root.GetAddressOf()));
        if (FAILED(hr)) return hr;

        D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
        desc.pRootSignature = entry.root.Get();
        desc.VS = {bytecode[0]->GetBufferPointer(), bytecode[0]->GetBufferSize()};
        desc.PS = {bytecode[1]->GetBufferPointer(), bytecode[1]->GetBufferSize()};
        desc.InputLayout = layout;
        desc.SampleMask = UINT_MAX;
        desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        desc.RasterizerState.CullMode = key.cull;
        desc.RasterizerState.FrontCounterClockwise = key.frontCounterClockwise;
        desc.RasterizerState.DepthClipEnable = TRUE;
        desc.DepthStencilState.DepthEnable = TRUE;
        desc.DepthStencilState.DepthWriteMask = key.depthWrite ? D3D12_DEPTH_WRITE_MASK_ALL : D3D12_DEPTH_WRITE_MASK_ZERO;
        desc.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
        auto& color = desc.BlendState.RenderTarget[0];
        color.BlendEnable = TRUE;
        color.SrcBlend = key.sourceColor ? D3D12_BLEND_SRC_COLOR : D3D12_BLEND_SRC_ALPHA;
        color.DestBlend = IsLightplanes(key.family) ? D3D12_BLEND_ONE : D3D12_BLEND_INV_SRC_ALPHA;
        color.BlendOp = color.BlendOpAlpha = D3D12_BLEND_OP_ADD;
        color.SrcBlendAlpha = key.srcAlpha;
        color.DestBlendAlpha = key.dstAlpha;
        color.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
        desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        desc.NumRenderTargets = 1;
        desc.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.DSVFormat = DXGI_FORMAT_D32_FLOAT;
        desc.SampleDesc.Count = 1;
        hr = device.CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(entry.pso.GetAddressOf()));
        if (FAILED(hr)) return hr;
        binding = {entry.root.Get(), entry.pso.Get(), dynamic};
        entries_.push_back(std::move(entry));
        return S_OK;
    }

    void Reset() noexcept
    {
        entries_.clear();
        shaders_ = {};
    }

    void Quarantine() noexcept
    {
        for (auto& entry : entries_)
        {
            entry.pso.Detach();
            entry.root.Detach();
        }
        Reset();
    }

private:
    struct Entry { PipelineKey key; Root root; Pso pso; };
    std::array<std::array<Blob, 2>, static_cast<unsigned>(Family::DistortionAlpha)> shaders_;
    std::vector<Entry> entries_;
};

struct Draw
{
    Pipelines::Binding binding;
    D3D12_VERTEX_BUFFER_VIEW vb;
    D3D12_INDEX_BUFFER_VIEW ib;
    std::array<uint32_t, 4> textures;
    uint32_t textureCount;
    uint32_t indexCount;
    uint32_t firstIndex = 0;
    // Начало pose palette объекта в upload текущего слота NativeFrame.
    D3D12_GPU_VIRTUAL_ADDRESS poseBuffer = 0;
    gamedistortion12::Program distortionVertex = gamedistortion12::Program::Particle;
};

// Borrowed registry descriptors and geometry remain live until the recorded frame fence.
inline bool Record(ID3D12GraphicsCommandList& list, const Draw& draw, const Constants& constants,
    D3D12_GPU_DESCRIPTOR_HANDLE heap, uint32_t increment)
{
    if (!draw.binding.root || !draw.binding.pipeline || (draw.poseBuffer != 0) != draw.binding.needsPose ||
        (draw.binding.needsPose && draw.textureCount != 1u) ||
        !draw.textureCount || draw.textureCount > draw.textures.size() || !draw.indexCount)
        return false;
    list.SetGraphicsRootSignature(draw.binding.root);
    list.SetPipelineState(draw.binding.pipeline);
    list.SetGraphicsRoot32BitConstants(0, sizeof(Constants) / sizeof(uint32_t), &constants, 0);
    if (draw.distortionVertex != gamedistortion12::Program::Particle)
    {
        const auto program = static_cast<uint32_t>(draw.distortionVertex);
        list.SetGraphicsRoot32BitConstant(0, program, offsetof(Constants, options) / 4 + 2);
    }
    for (uint32_t slot = 0; slot < draw.textureCount; ++slot)
        list.SetGraphicsRootDescriptorTable(slot + 1, {heap.ptr + uint64_t{draw.textures[slot]} * increment});
    if (draw.binding.needsPose)
        list.SetGraphicsRootShaderResourceView(2, draw.poseBuffer);
    list.IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    list.IASetVertexBuffers(0, 1, &draw.vb);
    list.IASetIndexBuffer(&draw.ib);
    list.DrawIndexedInstanced(draw.indexCount, 1, draw.firstIndex, 0, 0);
    return true;
}
}
