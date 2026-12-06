#include "GameDx12ParticleRenderer.h"
#include "GameDx12FrameComposition.h"
#include <string>

#include <algorithm>
#include <cmath>

namespace gameparticle12
{
namespace
{
using Microsoft::WRL::ComPtr;

constexpr char shaderSource[] = R"(
cbuffer Frame : register(b0)
{
    row_major float4x4 viewProjection;
    float threshold;
    uint clampTexture;
    uint colorMode;
    float4 projectionDepth;
    float4 fogPlane;
    float4 hudProjectionDepth;
};
Texture2D atlas : register(t0);
Texture2D<float> worldDepth : register(t1);
Texture2D<float> hudDepth : register(t2);
SamplerState wrapSampler : register(s0);
SamplerState clampSampler : register(s1);

struct Input
{
    float3 position : POSITION;
    uint argb : COLOR;
    float2 uv : TEXCOORD;
};
struct Varyings
{
    float4 position : SV_Position;
    float4 color : COLOR;
    float2 uv : TEXCOORD;
    float fog : TEXCOORD1;
    float clipZ : TEXCOORD2;
};
Varyings VS(Input v)
{
    Varyings o;
    o.position = mul(float4(v.position, 1), viewProjection);
    o.color = float4((v.argb >> 16) & 255, (v.argb >> 8) & 255, v.argb & 255, v.argb >> 24) / 255.0f;
    o.uv = v.uv;
    o.fog = 1;
    o.clipZ = o.position.z;
    return o;
}
Varyings SoftVS(Input v)
{
    Varyings o = VS(v);
    o.fog = saturate(dot(float4(v.position, 1), fogPlane));
    return o;
}
float4 SampleParticle(Varyings i)
{
    float4 texel = clampTexture ? atlas.Sample(clampSampler, i.uv) : atlas.Sample(wrapSampler, i.uv);
    // Packed vertex RGB модулирует атлас в авторском цветовом домене.
    if ((colorMode & 1u) != 0)
        texel.rgb = LinearToDisplay(texel.rgb);
    float4 color = i.color * texel;
    if ((colorMode & 2u) != 0)
    {
        // Для DST_COLOR + SRC_COLOR источником служит половина коэффициента.
        // RGB 0.5 сохраняет нейтральность Mul2X после декодирования.
        const float factor = (colorMode & 4u) != 0 ? 2.0f : 1.0f;
        color.rgb = DisplayToLinear(color.rgb * factor) / factor;
    }
    return color;
}
float4 Cutout(Varyings i) : SV_Target
{
    float4 color = SampleParticle(i);
    clip(color.a - threshold);
    return color;
}
float4 Transparent(Varyings i) : SV_Target
{
    float4 color = SampleParticle(i);
    clip(color.a - (0.01f / 255.0f));
    return color;
}
float4 TransparentSoft(Varyings i) : SV_Target
{
    const float sceneDepth = worldDepth.Load(int3(int2(i.position.xy), 0));
    float fade = 1;
    if (sceneDepth != 1)
    {
        // $user$position.z исходного прохода хранит view z. Собственный
        // tctexgen.z частицы в R4 сохраняет clip z до деления на w.
        const float sceneViewZ = (projectionDepth.y - sceneDepth * projectionDepth.w) /
            (sceneDepth * projectionDepth.z - projectionDepth.x);
        const float x = saturate((sceneViewZ - i.clipZ - 0.1f) * 1.3f);
        const float halfInput = x > 0.5f ? 1 - x : x;
        const float contrast = 2 * halfInput * halfInput;
        fade = x > 0.5f ? 1 - contrast : contrast;
    }
    float4 color = SampleParticle(i) * fade;
    clip(color.a - (0.01f / 255.0f));
    color.a *= i.fog * i.fog;
    return color;
}
float ViewZ(float depth, float4 projection)
{
    return (projection.y - depth * projection.w) / (depth * projection.z - projection.x);
}
float4 TransparentHud(Varyings i) : SV_Target
{
    const int3 pixel = int3(int2(i.position.xy), 0);
    const float worldZ = worldDepth.Load(pixel);
    const float hudZ = hudDepth.Load(pixel);
    // Руки и частицы сравниваются аппаратно в Native HUD D32 (0..1).
    // Для сравнения с миром воспроизводим только remap R4 rmNear.
    const float nearMax = 0.02f;
    clip(worldZ - i.position.z * nearMax);
    const bool useHudZ = hudZ != 1 && hudZ * nearMax <= worldZ;
    float fade = 1;
    if (useHudZ || worldZ != 1)
    {
        const float sceneViewZ = useHudZ ? ViewZ(hudZ, hudProjectionDepth) : ViewZ(worldZ, projectionDepth);
        const float separation = sceneViewZ - i.clipZ - 0.1f;
        if (separation >= -0.2f)
        {
            const float x = saturate(separation * 1.3f);
            const float halfInput = x > 0.5f ? 1 - x : x;
            const float contrast = 2 * halfInput * halfInput;
            fade = x > 0.5f ? 1 - contrast : contrast;
        }
    }
    float4 color = SampleParticle(i) * fade;
    clip(color.a - (0.01f / 255.0f));
    color.a *= i.fog * i.fog;
    return color;
}
)";

D3D12_BLEND Factor(BlendFactor factor) noexcept
{
    switch (factor)
    {
    case BlendFactor::Zero: return D3D12_BLEND_ZERO;
    case BlendFactor::One: return D3D12_BLEND_ONE;
    case BlendFactor::SrcAlpha: return D3D12_BLEND_SRC_ALPHA;
    case BlendFactor::InvSrcAlpha: return D3D12_BLEND_INV_SRC_ALPHA;
    case BlendFactor::DestColor: return D3D12_BLEND_DEST_COLOR;
    case BlendFactor::SrcColor: return D3D12_BLEND_SRC_COLOR;
    case BlendFactor::DestAlpha: return D3D12_BLEND_DEST_ALPHA;
    }
    return D3D12_BLEND_ZERO;
}

bool Srgb(DXGI_FORMAT format) noexcept
{
    return format == DXGI_FORMAT_BC1_UNORM_SRGB || format == DXGI_FORMAT_BC2_UNORM_SRGB ||
        format == DXGI_FORMAT_BC3_UNORM_SRGB || format == DXGI_FORMAT_BC7_UNORM_SRGB ||
        format == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB || format == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
}
}

D3D12_RENDER_TARGET_BLEND_DESC Renderer::BlendDescription(uint32_t mode) noexcept
{
    const auto* state = FindClassicState(mode);
    if (!state)
        return {};
    D3D12_RENDER_TARGET_BLEND_DESC desc{};
    desc.BlendEnable = state->blend;
    desc.SrcBlend = Factor(state->src);
    desc.DestBlend = Factor(state->dst);
    desc.SrcBlendAlpha = Factor(AlphaFactor(state->src));
    desc.DestBlendAlpha = Factor(AlphaFactor(state->dst));
    desc.BlendOp = desc.BlendOpAlpha = D3D12_BLEND_OP_ADD;
    desc.LogicOp = D3D12_LOGIC_OP_NOOP;
    desc.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    return desc;
}

bool ReadSelectedSoftBlend(const gamepass12::State& state, uint32_t& blend) noexcept
{
    const auto& depth = state.depth;
    const auto& rt = state.blend.RenderTarget[0];
    const auto harmlessStencil = [](const D3D11_DEPTH_STENCILOP_DESC& face)
    {
        return face.StencilFunc == D3D11_COMPARISON_ALWAYS && face.StencilFailOp == D3D11_STENCIL_OP_KEEP &&
            face.StencilPassOp == D3D11_STENCIL_OP_KEEP && face.StencilDepthFailOp == D3D11_STENCIL_OP_KEEP;
    };
    if (!depth.DepthEnable || depth.DepthWriteMask != D3D11_DEPTH_WRITE_MASK_ZERO ||
        depth.DepthFunc != D3D11_COMPARISON_LESS_EQUAL ||
        (depth.StencilEnable && (!harmlessStencil(depth.FrontFace) || !harmlessStencil(depth.BackFace))) ||
        state.blend.AlphaToCoverageEnable || !rt.BlendEnable || rt.RenderTargetWriteMask != D3D11_COLOR_WRITE_ENABLE_ALL ||
        rt.BlendOp != D3D11_BLEND_OP_ADD || rt.BlendOpAlpha != D3D11_BLEND_OP_ADD)
        return false;
    for (uint32_t i = 1; i < ClassicStates.size(); ++i)
    {
        const auto desc = Renderer::BlendDescription(i);
        if (static_cast<unsigned>(rt.SrcBlend) == static_cast<unsigned>(desc.SrcBlend) &&
            static_cast<unsigned>(rt.DestBlend) == static_cast<unsigned>(desc.DestBlend) &&
            static_cast<unsigned>(rt.SrcBlendAlpha) == static_cast<unsigned>(desc.SrcBlendAlpha) &&
            static_cast<unsigned>(rt.DestBlendAlpha) == static_cast<unsigned>(desc.DestBlendAlpha))
        {
            blend = i;
            return true;
        }
    }
    return false;
}

HRESULT Renderer::Initialize(ID3D12Device& device, DXGI_FORMAT color, DXGI_FORMAT depth, bool worldSoft)
{
    if (!pipelines_.empty())
        return color_ == color && depth_ == depth && worldSoft_ == worldSoft ? S_OK : E_INVALIDARG;
    PipelineSet initial{};
    const auto hr = BuildPipelines(device, color, depth, worldSoft, initial);
    if (FAILED(hr))
        return hr;
    pipelines_.push_back(std::move(initial));
    color_ = color;
    depth_ = depth;
    worldSoft_ = worldSoft;
    return S_OK;
}

HRESULT Renderer::BuildPipelines(ID3D12Device& device, DXGI_FORMAT color, DXGI_FORMAT depth, bool worldSoft, PipelineSet& out)
{
    const bool hud = out.domain == gameorder12::Domain::Hud;
    D3D12_DESCRIPTOR_RANGE atlasRange{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 0, 0, 0};
    D3D12_DESCRIPTOR_RANGE depthRange{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, hud ? 2u : 1u, 1, 0, 0};
    D3D12_ROOT_PARAMETER parameters[3]{};
    parameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    parameters[0].Constants.Num32BitValues = hud ? 32u : worldSoft ? 28u : 19u;
    parameters[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    parameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    parameters[1].DescriptorTable = {1, &atlasRange};
    parameters[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    parameters[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    parameters[2].DescriptorTable = {1, &depthRange};
    parameters[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    D3D12_STATIC_SAMPLER_DESC samplers[2]{};
    for (uint32_t i = 0; i < 2; ++i)
    {
        auto& sampler = samplers[i];
        sampler.Filter = D3D12_FILTER_ANISOTROPIC;
        sampler.AddressU = sampler.AddressV = sampler.AddressW =
            i ? D3D12_TEXTURE_ADDRESS_MODE_CLAMP : D3D12_TEXTURE_ADDRESS_MODE_WRAP;
        sampler.MaxAnisotropy = 8;
        sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_ALWAYS;
        sampler.MaxLOD = D3D12_FLOAT32_MAX;
        if (out.sampler)
            sampler = out.sampler->Static();
        sampler.ShaderRegister = i;
        sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    }
    const D3D12_ROOT_SIGNATURE_DESC signature{worldSoft ? 3u : 2u, parameters, 2, samplers,
        D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT};
    ComPtr<ID3DBlob> signatureBytes, vertex, cutout, transparent;
    auto hr = D3D12SerializeRootSignature(&signature, D3D_ROOT_SIGNATURE_VERSION_1,
        signatureBytes.GetAddressOf(), nullptr);
    if (FAILED(hr)) return hr;
    ComPtr<ID3D12RootSignature> root;
    hr = device.CreateRootSignature(0, signatureBytes->GetBufferPointer(),
        signatureBytes->GetBufferSize(), IID_PPV_ARGS(root.GetAddressOf()));
    if (FAILED(hr)) return hr;
    const std::string source = std::string(gamecompose12::ColorTransferHlsl) + shaderSource;
    const auto compile = [&](const char* entry, const char* target, ID3DBlob** output)
    {
        return D3DCompile(source.data(), source.size(), "native-particle", nullptr,
            nullptr, entry, target, D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3,
            0, output, nullptr);
    };
    if (FAILED(hr = compile(worldSoft ? "SoftVS" : "VS", "vs_5_0", vertex.GetAddressOf())) ||
        FAILED(hr = compile("Cutout", "ps_5_0", cutout.GetAddressOf())) ||
        FAILED(hr = compile(hud ? "TransparentHud" : worldSoft ? "TransparentSoft" : "Transparent",
            "ps_5_0", transparent.GetAddressOf())))
        return hr;

    const D3D12_INPUT_ELEMENT_DESC input[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(Vertex, x), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"COLOR", 0, DXGI_FORMAT_R32_UINT, 0, offsetof(Vertex, color), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(Vertex, u), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0}};
    D3D12_GRAPHICS_PIPELINE_STATE_DESC pso{};
    pso.pRootSignature = root.Get();
    pso.VS = {vertex->GetBufferPointer(), vertex->GetBufferSize()};
    pso.InputLayout = {input, static_cast<UINT>(std::size(input))};
    pso.SampleMask = UINT_MAX;
    pso.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    pso.RasterizerState.DepthClipEnable = TRUE;
    pso.DepthStencilState.DepthEnable = TRUE;
    pso.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
    pso.DepthStencilState.FrontFace = pso.DepthStencilState.BackFace =
        {D3D12_STENCIL_OP_KEEP, D3D12_STENCIL_OP_KEEP, D3D12_STENCIL_OP_KEEP, D3D12_COMPARISON_FUNC_ALWAYS};
    pso.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    pso.NumRenderTargets = 1;
    pso.RTVFormats[0] = color;
    pso.DSVFormat = depth;
    pso.SampleDesc.Count = 1;
    constexpr D3D12_CULL_MODE culls[]{D3D12_CULL_MODE_NONE, D3D12_CULL_MODE_FRONT, D3D12_CULL_MODE_BACK};
    decltype(PipelineSet::states) states;
    for (uint32_t mode = 0; mode < ClassicStates.size(); ++mode)
    {
        const auto& pass = ClassicStates[mode];
        if (worldSoft && pass.depthWrite)
            continue;
        auto* pixel = pass.depthWrite ? cutout.Get() : transparent.Get();
        pso.PS = {pixel->GetBufferPointer(), pixel->GetBufferSize()};
        pso.BlendState.RenderTarget[0] = BlendDescription(mode);
        pso.DepthStencilState.DepthWriteMask = pass.depthWrite ? D3D12_DEPTH_WRITE_MASK_ALL : D3D12_DEPTH_WRITE_MASK_ZERO;
        for (uint32_t cull = 0; cull < std::size(culls); ++cull)
        {
            pso.RasterizerState.CullMode = culls[cull];
            hr = device.CreateGraphicsPipelineState(&pso, IID_PPV_ARGS(states[mode * 3 + cull].GetAddressOf()));
            if (FAILED(hr)) return hr;
        }
    }
    out.states = std::move(states);
    out.root = std::move(root);
    return S_OK;
}

HRESULT Renderer::Prepare(ID3D12Device& device, uint32_t slot, uint64_t registry,
    const RenderInput& source, std::span<const TextureBinding> textures, RenderFrame& frame)
{
    const auto* selectedParticles = source.worldSoft && source.submitted ? &*source.submitted : nullptr;
    return PrepareDomain(device, slot, registry, gameorder12::Domain::World, source.geometry, source.inventory,
        source.keys, selectedParticles ? &selectedParticles->frame : nullptr,
        selectedParticles ? std::span<const SelectedDraw>(selectedParticles->particles) : std::span<const SelectedDraw>{},
        textures, frame);
}

HRESULT Renderer::PrepareHud(ID3D12Device& device, uint32_t slot, uint64_t registry,
    const HudRenderInput& source, std::span<const TextureBinding> textures, RenderFrame& frame)
{
    return PrepareDomain(device, slot, registry, gameorder12::Domain::Hud, source.geometry, source.inventory,
        source.keys, &source.submitted.view.identity, source.submitted.particles, textures, frame);
}

HRESULT Renderer::PrepareDomain(ID3D12Device& device, uint32_t slot, uint64_t registry, gameorder12::Domain domain,
    const Prepared& geometry, const MaterialInventory& inventory, std::span<const MaterialKey> keys,
    const gameorder12::Frame* selectedFrame, std::span<const SelectedDraw> selected,
    std::span<const TextureBinding> textures, RenderFrame& frame)
{
    frame = {};
    if (slot >= slots_.size() || !registry || (registry_ && registry_ != registry) ||
        !inventory.session || !inventory.epoch || keys.size() != inventory.bindings.size() ||
        textures.size() != inventory.names.size() || geometry.vertices.size() > UINT_MAX / sizeof(Vertex) ||
        geometry.indices.size() > UINT_MAX / sizeof(uint32_t))
        return E_INVALIDARG;
    if (selectedFrame)
    {
        if (selectedFrame->scene != registry || selectedFrame->session != inventory.session ||
            selectedFrame->epoch != inventory.epoch || selectedFrame->frame != inventory.frame ||
            selectedFrame->domain != domain || selected.size() != keys.size())
            return E_INVALIDARG;
        for (size_t i = 0; i < selected.size(); ++i)
        {
            const auto& current = selected[i];
            if (!gameorder12::Valid(current.order) || (i && !gameorder12::Precedes(selected[i - 1].order, current.order)) ||
                (inventory.bindings[i].texture != UINT32_MAX && keys[i].selectedSampler != current.sampler))
                return E_INVALIDARG;
        }
    }
    registry_ = registry;
    readyScratch_.assign(textures.size(), 0);
    for (size_t i = 0; i < textures.size(); ++i)
        readyScratch_[i] = textures[i].state == Residency::Ready && textures[i].descriptor && textures[i].version &&
            textures[i].format != DXGI_FORMAT_UNKNOWN;
    RenderFrame result;
    result.domain = domain;
    if (!BuildDecodedDrawPlan(geometry, inventory, readyScratch_, result.plan))
        return E_INVALIDARG;
    if (result.plan.batches.empty())
    {
        frame = std::move(result);
        return S_OK;
    }
    result.materials.resize(keys.size());
    for (size_t i = 0; i < keys.size(); ++i)
    {
        const auto& sourceBinding = inventory.bindings[i];
        if (sourceBinding.texture == UINT32_MAX || !readyScratch_[sourceBinding.texture])
            continue;
        const auto& key = keys[i];
        if (key.image != inventory.names[sourceBinding.texture] || key.blend != sourceBinding.source.blendId ||
            key.priority != sourceBinding.source.priority || key.clamp != sourceBinding.source.clamp ||
            key.strict != sourceBinding.source.strictSorting || static_cast<uint32_t>(key.cull) > 2)
            return E_INVALIDARG;
        const auto texture = textures[sourceBinding.texture];
        auto match = std::find_if(materials_.begin(), materials_.end(),
            [&](const auto& record) { return record.key == key && record.texture == texture; });
        const uint64_t material = 1 + static_cast<uint64_t>(match - materials_.begin());
        if (match == materials_.end())
            materials_.push_back({key, texture});
        const auto pipeline = std::find_if(pipelines_.begin(), pipelines_.end(),
            [&](const auto& candidate) { return candidate.sampler == key.selectedSampler && candidate.domain == domain; });
        const auto pipelineIndex = static_cast<uint32_t>(pipeline - pipelines_.begin());
        if (pipeline == pipelines_.end())
        {
            if (!key.selectedSampler || !worldSoft_ || pipelines_.size() >= UINT32_MAX)
                return E_INVALIDARG;
            PipelineSet pipelineSet{key.selectedSampler, {}, {}, domain};
            const auto hr = BuildPipelines(device, color_, depth_, worldSoft_, pipelineSet);
            if (FAILED(hr))
                return hr;
            pipelines_.push_back(std::move(pipelineSet));
        }
        result.materials[i] = {{inventory.session, inventory.epoch, registry, material, texture.version},
            texture, key.cull, key.clamp, pipelineIndex};
    }
    auto& storage = slots_[slot][static_cast<size_t>(domain)];
    auto hr = storage.vertices.Write(device, std::span(geometry.vertices));
    if (FAILED(hr)) return hr;
    hr = storage.indices.Write(device, std::span(geometry.indices));
    if (FAILED(hr)) return hr;
    result.vertices = {storage.vertices.Address(),
        static_cast<UINT>(geometry.vertices.size() * sizeof(Vertex)), sizeof(Vertex)};
    result.indices = {storage.indices.Address(),
        static_cast<UINT>(geometry.indices.size() * sizeof(uint32_t)), DXGI_FORMAT_R32_UINT};
    result.slot = slot;
    storage.frame = result.plan.frame;
    frame = std::move(result);
    return S_OK;
}

RecordedParticles Renderer::Record(ID3D12GraphicsCommandList& list, const RenderFrame& frame, bool cutout,
    ID3D12DescriptorHeap& heap, uint32_t descriptorSize, LiveTextureBindings live, const float* viewProjection,
    float alphaTest, const WorldSoftSurface* worldSoft, uint32_t depthDescriptor, size_t firstBatch, size_t batchCount,
    const HudParticleView* hudView) const noexcept
{
    using gameorder12::Domain;
    const bool hud = frame.domain == Domain::Hud;
    if (pipelines_.empty() || firstBatch >= frame.plan.batches.size() || !batchCount || !std::isfinite(alphaTest) ||
        (worldSoft_ && (cutout || !worldSoft || !depthDescriptor)) || (!worldSoft_ && worldSoft) ||
        frame.slot >= slots_.size() || (frame.domain != Domain::World && !hud) ||
        hud != (hudView != nullptr))
        return {};
    const auto& storage = slots_[frame.slot][static_cast<size_t>(frame.domain)];
    if (storage.frame != frame.plan.frame || storage.vertices.Address() != frame.vertices.BufferLocation ||
        storage.indices.Address() != frame.indices.BufferLocation)
        return {};
    if (hud && (!worldSoft || hudView->identity.domain != Domain::Hud || hudView->identity.scene != registry_ ||
        hudView->identity.session != frame.plan.session || hudView->identity.epoch != frame.plan.epoch ||
        hudView->identity.frame != frame.plan.frame))
        return {};
    const auto start = heap.GetGPUDescriptorHandleForHeapStart();
    const auto capacity = heap.GetDesc().NumDescriptors;
    if (worldSoft && (depthDescriptor >= capacity || (hud && capacity - depthDescriptor < 2)))
        return {};
    RecordedParticles recorded;
    ID3D12RootSignature* boundRoot = nullptr;
    for (const auto& batch : std::span(frame.plan.batches).subspan(firstBatch,
        (std::min)(batchCount, frame.plan.batches.size() - firstBatch)))
    {
        const auto* state = FindClassicState(batch.blendId);
        if (!state || state->depthWrite != cutout || batch.emitter >= frame.materials.size())
            continue;
        const auto& material = frame.materials[batch.emitter];
        if (!material.stamp.material || material.stamp.material > materials_.size() ||
            material.stamp.registry != registry_ ||
            material.stamp.session != frame.plan.session || material.stamp.epoch != frame.plan.epoch ||
            material.stamp.texture != material.texture.version || material.texture.descriptor >= capacity ||
            material.pipeline >= pipelines_.size() || !live.Contains(material.texture) ||
            batch.indexCount == 0 || batch.indexCount % 6 != 0 ||
            batch.firstIndex > frame.indices.SizeInBytes / sizeof(uint32_t) ||
            batch.indexCount > frame.indices.SizeInBytes / sizeof(uint32_t) - batch.firstIndex)
            continue;
        const auto& record = materials_[material.stamp.material - 1];
        const auto& selected = pipelines_[material.pipeline];
        if (record.texture != material.texture || record.key.blend != batch.blendId ||
            record.key.cull != material.cull || record.key.clamp != material.clamp ||
            record.key.selectedSampler != selected.sampler || selected.domain != frame.domain)
            continue;
        const auto cull = static_cast<uint32_t>(material.cull);
        if (cull > 2)
            continue;
        if (recorded.draws == 0)
        {
            ID3D12DescriptorHeap* heaps[]{&heap};
            list.SetDescriptorHeaps(1, heaps);
            list.IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            list.IASetVertexBuffers(0, 1, &frame.vertices);
            list.IASetIndexBuffer(&frame.indices);
        }
        if (boundRoot != selected.root.Get())
        {
            boundRoot = selected.root.Get();
            list.SetGraphicsRootSignature(boundRoot);
            list.SetGraphicsRoot32BitConstants(0, 16, hud ? hudView->identity.viewProjection.data() : viewProjection, 0);
            list.SetGraphicsRoot32BitConstants(0, 1, &alphaTest, 16);
            if (worldSoft)
            {
                list.SetGraphicsRoot32BitConstant(0, 0, 19);
                list.SetGraphicsRoot32BitConstants(0, 4, worldSoft->projectionDepth.data(), 20);
                list.SetGraphicsRoot32BitConstants(0, 4, worldSoft->fogPlane.data(), 24);
                if (hud)
                    list.SetGraphicsRoot32BitConstants(0, 4, hudView->projectionDepth.data(), 28);
                list.SetGraphicsRootDescriptorTable(2, {start.ptr + uint64_t(depthDescriptor) * descriptorSize});
            }
        }
        list.SetPipelineState(selected.states[batch.blendId * 3 + cull].Get());
        const uint32_t clamp = material.clamp;
        list.SetGraphicsRoot32BitConstant(0, clamp, 17);
        const bool hdr = color_ == gamecompose12::HdrFormat;
        const uint32_t colorMode = (Srgb(material.texture.format) &&
            (color_ == gamecompose12::DisplayFormat || hdr) ? 1u : 0u) |
            (hdr ? 2u : 0u) | (batch.blendId == static_cast<uint32_t>(ClassicBlend::Mul2X) ? 4u : 0u);
        list.SetGraphicsRoot32BitConstant(0, colorMode, 18);
        list.SetGraphicsRootDescriptorTable(1,
            {start.ptr + static_cast<uint64_t>(material.texture.descriptor) * descriptorSize});
        list.DrawIndexedInstanced(batch.indexCount, 1, batch.firstIndex, 0, 0);
        ++recorded.draws;
        recorded.quads += batch.indexCount / 6;
    }
    return recorded;
}

uint64_t Renderer::GeometryCapacity(uint32_t slot) const noexcept
{
    if (slot >= slots_.size())
        return 0;
    uint64_t bytes = 0;
    for (const auto& domain : slots_[slot])
        bytes += domain.vertices.Capacity() + domain.indices.Capacity();
    return bytes;
}

void Renderer::Reset() noexcept
{
    for (auto& slot : slots_)
        for (auto& domain : slot)
        {
            domain.vertices.Reset();
            domain.indices.Reset();
            domain.frame = UINT64_MAX;
        }
    pipelines_.clear();
    materials_.clear();
    readyScratch_.clear();
    registry_ = 0;
    worldSoft_ = false;
}

void Renderer::Quarantine() noexcept
{
    for (auto& slot : slots_)
        for (auto& domain : slot)
        {
            domain.vertices.Quarantine();
            domain.indices.Quarantine();
            domain.frame = UINT64_MAX;
        }
    for (auto& set : pipelines_)
    {
        set.root.Detach();
        for (auto& state : set.states) state.Detach();
    }
    pipelines_.clear();
    materials_.clear();
    readyScratch_.clear();
    registry_ = 0;
    worldSoft_ = false;
}
}
