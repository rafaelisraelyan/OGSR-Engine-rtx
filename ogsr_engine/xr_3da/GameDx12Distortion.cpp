#include "GameDx12Distortion.h"

#ifdef OGSR_ENABLE_EXPERIMENTAL_DX12_GAME_BRIDGE
#include "GameDx12PassGraph.h"
#include <d3dcompiler.h>

namespace gamedistortion12
{
namespace
{
using Microsoft::WRL::ComPtr;

constexpr DXGI_FORMAT maskFormat = DXGI_FORMAT_R8G8B8A8_UNORM;
constexpr float neutral = 127.0f / 255.0f;
constexpr float clearMask[]{neutral, neutral, 0, neutral};

constexpr char shader[] = R"(
cbuffer Writer : register(b0)
{
    row_major float4x4 vp;
    float4 fogPlane;
    float4 camera;
    uint program;
    float mipBias;
};
Texture2D<float4> writerTexture : register(t0);
SamplerState wrapLinear : register(s0);

struct Pose { float4 row0, row1, row2, row3; };
StructuredBuffer<Pose> poses : register(t4);
struct WriterVaryings
{
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
    float4 color : COLOR0;
    float fog : TEXCOORD1;
};

WriterVaryings particleVS(float3 position : POSITION, float2 uv : TEXCOORD0, float4 color : COLOR0)
{
    WriterVaryings o;
    const float4 world = float4(position, 1);
    o.position = mul(world, vp);
    o.uv = uv;
    o.color = color.bgra;
    o.fog = saturate(dot(world, fogPlane));
    return o;
}

WriterVaryings meshVS(float3 position : POSITION, float3 normal : NORMAL, float2 uv : TEXCOORD0,
    uint4 bones : BLENDINDICES, float4 weights : BLENDWEIGHT)
{
    float3 world = 0;
    float3 n = 0;
    [unroll]
    for (uint index = 0; index < 4; ++index)
    {
        if (weights[index] > 0)
        {
            Pose p = poses[bones[index]];
            const float4x4 transform = float4x4(p.row0, p.row1, p.row2, p.row3);
            world += weights[index] * mul(float4(position, 1), transform).xyz;
            n += weights[index] * mul(normal, (float3x3)transform);
        }
    }
    const float3 eye = world - camera.xyz;
    const float lengths = dot(eye, eye) * dot(n, n);
    const float facing = lengths > 0 ? saturate(abs(dot(eye, n)) * rsqrt(lengths)) : 0;
    const float fade = program == 1 ? 1 - facing : program == 2 ? facing :
        program == 3 ? 0.9 * facing : 1.3 * (1 - facing);
    return particleVS(world, uv, fade);
}

float4 writerPS(WriterVaryings i) : SV_Target
{
    const float4 t = writerTexture.SampleBias(wrapLinear, i.uv, mipBias);
    return float4(t.rgb, t.a * dot(i.color.rgb, 0.33) * i.fog * i.fog);
}

cbuffer Projection : register(b1) { float4 projectionDepth; };
Texture2D<float4> sceneCopy : register(t1);
Texture2D<float2> mask : register(t2);
Texture2D<float> opaqueDepth : register(t3);
SamplerState clampPoint : register(s1);

float4 fullscreenVS(uint id : SV_VertexID, out float2 uv : TEXCOORD0) : SV_Position
{
    uv = float2((id << 1) & 2, id & 2);
    return float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);
}

float opaqueViewZ(float2 uv)
{
    const float z = opaqueDepth.SampleLevel(clampPoint, uv, 0);
    // Native D32 очищается до 1, R4 G-buffer position.z для неба до 0.
    if (z == 1) return 0;
    const float viewZ = (projectionDepth.y - z * projectionDepth.w) /
        (z * projectionDepth.z - projectionDepth.x);
    // R4 сравнивает выборки из RGBA16_FLOAT Position, включая равную глубину.
    return f16tof32(f32tof16(viewZ));
}

float4 compositePS(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target
{
    const float2 maskValue = mask.Load(int3(int2(position.xy), 0));
    const float2 shifted = uv + (maskValue - 127.0 / 255.0) * 0.05;
    const float2 center = opaqueViewZ(shifted) < opaqueViewZ(uv) ? uv : shifted;
    return sceneCopy.SampleLevel(clampPoint, center, 0);
}
)";

HRESULT Compile(const char* entry, const char* profile, ComPtr<ID3DBlob>& output)
{
    ComPtr<ID3DBlob> errors;
    const HRESULT hr = D3DCompile(shader, sizeof(shader) - 1, "GameDx12Distortion", nullptr, nullptr,
        entry, profile, D3DCOMPILE_ENABLE_STRICTNESS, 0, output.GetAddressOf(), errors.GetAddressOf());
    if (errors)
        OutputDebugStringA(static_cast<const char*>(errors->GetBufferPointer()));
    return hr;
}

HRESULT CreateRoot(ID3D12Device& device, const D3D12_ROOT_SIGNATURE_DESC& desc,
    ComPtr<ID3D12RootSignature>& output)
{
    ComPtr<ID3DBlob> encoded;
    const auto hr = D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, encoded.GetAddressOf(), nullptr);
    return FAILED(hr) ? hr : device.CreateRootSignature(0, encoded->GetBufferPointer(), encoded->GetBufferSize(),
        IID_PPV_ARGS(output.GetAddressOf()));
}

constexpr size_t Variant(D3D12_CULL_MODE cull, bool sourceColor, bool writesDepth) noexcept
{
    return static_cast<size_t>(cull - D3D12_CULL_MODE_NONE) * 4 + (sourceColor ? 2u : 0u) + (writesDepth ? 1u : 0u);
}

constexpr auto targetState = D3D12_RESOURCE_STATE_RENDER_TARGET;
constexpr auto sampleState = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
constexpr uint32_t copyScenePass = 0;
constexpr uint32_t maskPass = 1;
constexpr uint32_t distortionPass = 2;
constexpr auto distortionGraph = []
{
    using namespace gamegraph12;
    const std::array resources{
        Resource{1, targetState, targetState, true},  // SceneColor
        Resource{1, sampleState, sampleState, false}, // Снимок перед distortion
        Resource{1, sampleState, sampleState, false}, // Маска RGBA8
        Resource{1, sampleState, sampleState, true},  // Сохранённая непрозрачная глубина
        Resource{1, D3D12_RESOURCE_STATE_DEPTH_WRITE, D3D12_RESOURCE_STATE_DEPTH_WRITE, true, StateOwner::External}
    };
    const std::array copyColor{
        Access{0, 0, 1, D3D12_RESOURCE_STATE_COPY_SOURCE, Mode::Read},
        Access{1, 0, 1, D3D12_RESOURCE_STATE_COPY_DEST, Mode::FullWrite}
    };
    const std::array mask{
        Access{2, 0, 1, targetState, Mode::FullWrite},
        Access{4, 0, 1, D3D12_RESOURCE_STATE_DEPTH_WRITE, Mode::ReadModifyWrite}
    };
    const std::array composite{
        Access{0, 0, 1, targetState, Mode::FullWrite},
        Access{1, 0, 1, sampleState, Mode::Read},
        Access{2, 0, 1, sampleState, Mode::Read},
        Access{3, 0, 1, sampleState, Mode::Read}
    };
    const std::array copyDependency{copyScenePass};
    const std::array compositeDependencies{copyScenePass, maskPass};
    const std::array passes{Pass{copyColor, {}}, Pass{mask, copyDependency}, Pass{composite, compositeDependencies}};
    return Compile<5, 3, 1, 6>(resources, passes);
}();
static_assert(distortionGraph.error == gamegraph12::Error::None && distortionGraph.transitionCount == 6 &&
    distortionGraph.order == std::array{copyScenePass, maskPass, distortionPass});

constexpr auto depthCopyGraph = []
{
    using namespace gamegraph12;
    constexpr auto initialDepth = D3D12_RESOURCE_STATE_DEPTH_WRITE;
    const std::array resources{
        Resource{1, initialDepth, initialDepth, true},
        Resource{1, sampleState, sampleState, false}
    };
    const std::array copyDepth{
        Access{0, 0, 1, D3D12_RESOURCE_STATE_COPY_SOURCE, Mode::Read},
        Access{1, 0, 1, D3D12_RESOURCE_STATE_COPY_DEST, Mode::FullWrite}
    };
    const std::array passes{Pass{copyDepth, {}}};
    return Compile<2, 1, 1, 4>(resources, passes);
}();
static_assert(depthCopyGraph.error == gamegraph12::Error::None && depthCopyGraph.transitionCount == 4);
}

HRESULT Renderer::Initialize(ID3D12Device& device, D3D12_INPUT_LAYOUT_DESC meshLayout, DXGI_FORMAT sceneFormat)
{
    if (composite_) return S_OK;

    ComPtr<ID3DBlob> particle, mesh, writer, fullscreen, composite;
    auto hr = Compile("particleVS", "vs_5_0", particle);
    if (SUCCEEDED(hr)) hr = Compile("meshVS", "vs_5_0", mesh);
    if (SUCCEEDED(hr)) hr = Compile("writerPS", "ps_5_0", writer);
    if (SUCCEEDED(hr)) hr = Compile("fullscreenVS", "vs_5_0", fullscreen);
    if (SUCCEEDED(hr)) hr = Compile("compositePS", "ps_5_0", composite);
    if (FAILED(hr)) return hr;

    D3D12_DESCRIPTOR_RANGE range{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 0, 0, 0};
    D3D12_ROOT_PARAMETER parameters[3]{};
    parameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    parameters[0].Constants = {0, 0, 26};
    parameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    parameters[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    parameters[1].DescriptorTable = {1, &range};
    parameters[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
    parameters[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
    parameters[2].Descriptor = {4, 0};
    gamepass12::Sampler linearWrap;
    linearWrap.address.fill(D3D12_TEXTURE_ADDRESS_MODE_WRAP);
    auto sampler = linearWrap.Static();
    const auto layoutFlag = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
    const D3D12_ROOT_SIGNATURE_DESC writerDesc{3, parameters, 1, &sampler, layoutFlag};
    hr = CreateRoot(device, writerDesc, writerRoot_);
    if (FAILED(hr)) return hr;

    parameters[0].Constants = {1, 0, 4};
    range.NumDescriptors = 3;
    range.BaseShaderRegister = 1;
    sampler = gamepass12::Sampler{}.Static();
    sampler.Filter = D3D12_FILTER_MIN_MAG_MIP_POINT;
    sampler.ShaderRegister = 1;
    const D3D12_ROOT_SIGNATURE_DESC compositionDesc{2, parameters, 1, &sampler, layoutFlag};
    hr = CreateRoot(device, compositionDesc, compositeRoot_);
    if (FAILED(hr)) return hr;

    constexpr D3D12_INPUT_ELEMENT_DESC particleLayout[]{
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"COLOR", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 12, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 16, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0}};
    D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
    desc.SampleMask = UINT_MAX;
    desc.SampleDesc.Count = 1;
    desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    desc.RasterizerState.DepthClipEnable = TRUE;
    desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    desc.NumRenderTargets = 1;
    desc.RTVFormats[0] = maskFormat;
    const auto code = [](const ComPtr<ID3DBlob>& blob)
    {
        return D3D12_SHADER_BYTECODE{blob->GetBufferPointer(), blob->GetBufferSize()};
    };
    desc.pRootSignature = writerRoot_.Get();
    desc.PS = code(writer);
    desc.DSVFormat = DXGI_FORMAT_D32_FLOAT;
    desc.DepthStencilState.DepthEnable = TRUE;
    desc.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
    auto& blend = desc.BlendState.RenderTarget[0];
    blend.BlendEnable = TRUE;
    blend.DestBlend = blend.DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA;
    blend.SrcBlendAlpha = D3D12_BLEND_SRC_ALPHA;
    blend.BlendOp = blend.BlendOpAlpha = D3D12_BLEND_OP_ADD;
    blend.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;

    for (size_t kind = 0; kind < writers_.size(); ++kind)
    {
        desc.VS = code(kind ? mesh : particle);
        desc.InputLayout = kind ? meshLayout : D3D12_INPUT_LAYOUT_DESC{particleLayout, 3};
        for (auto cull : {D3D12_CULL_MODE_NONE, D3D12_CULL_MODE_FRONT, D3D12_CULL_MODE_BACK})
            for (bool srcColor : {false, true})
                for (bool write : {false, true})
                {
                    desc.RasterizerState.CullMode = cull;
                    blend.SrcBlend = srcColor ? D3D12_BLEND_SRC_COLOR : D3D12_BLEND_SRC_ALPHA;
                    desc.DepthStencilState.DepthWriteMask = write ? D3D12_DEPTH_WRITE_MASK_ALL : D3D12_DEPTH_WRITE_MASK_ZERO;
                    hr = device.CreateGraphicsPipelineState(&desc,
                        IID_PPV_ARGS(writers_[kind][Variant(cull, srcColor, write)].GetAddressOf()));
                    if (FAILED(hr)) return hr;
                }
    }
    desc.RTVFormats[0] = sceneFormat;
    desc.pRootSignature = compositeRoot_.Get();
    desc.VS = code(fullscreen);
    desc.PS = code(composite);
    desc.InputLayout = {};
    desc.DSVFormat = DXGI_FORMAT_UNKNOWN;
    desc.DepthStencilState.DepthEnable = FALSE;
    desc.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
    blend.BlendEnable = FALSE;
    desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    hr = device.CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(composite_.GetAddressOf()));
    if (SUCCEEDED(hr))
        sceneFormat_ = sceneFormat;
    return hr;
}

HRESULT Renderer::Prepare(ID3D12Device& device, uint32_t index, ID3D12Resource& color, ID3D12Resource& depth,
    const Frame& frame)
{
    if (!composite_ || index >= slots_.size())
        return E_INVALIDARG;
    auto& slot = slots_[index];
    const auto colorDesc = color.GetDesc();
    const auto depthDesc = depth.GetDesc();
    if (colorDesc.Width != depthDesc.Width || colorDesc.Height != depthDesc.Height ||
        colorDesc.Format != sceneFormat_ || depthDesc.Format != DXGI_FORMAT_R32_TYPELESS)
        return E_INVALIDARG;
    if (slot.width != colorDesc.Width || slot.height != colorDesc.Height)
    {
        ComPtr<ID3D12Resource> sceneCopy, depthCopy, mask;
        ComPtr<ID3D12DescriptorHeap> rtv, views;
        D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
        heap.CreationNodeMask = heap.VisibleNodeMask = 1;
        auto scratchDesc = colorDesc;
        scratchDesc.Flags = D3D12_RESOURCE_FLAG_NONE;
        auto hr = device.CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &scratchDesc,
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, nullptr, IID_PPV_ARGS(sceneCopy.GetAddressOf()));
        if (SUCCEEDED(hr))
            hr = device.CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &depthDesc,
                D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, nullptr, IID_PPV_ARGS(depthCopy.GetAddressOf()));
        if (FAILED(hr)) return hr;
        auto maskDesc = colorDesc;
        maskDesc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
        maskDesc.Format = maskFormat;
        D3D12_CLEAR_VALUE clear{};
        clear.Format = maskFormat;
        std::copy(std::begin(clearMask), std::end(clearMask), clear.Color);
        hr = device.CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &maskDesc,
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, &clear, IID_PPV_ARGS(mask.GetAddressOf()));
        if (FAILED(hr)) return hr;

        D3D12_DESCRIPTOR_HEAP_DESC desc{D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 1, D3D12_DESCRIPTOR_HEAP_FLAG_NONE, 0};
        hr = device.CreateDescriptorHeap(&desc, IID_PPV_ARGS(rtv.GetAddressOf()));
        if (FAILED(hr)) return hr;
        desc = {D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 3, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, 0};
        hr = device.CreateDescriptorHeap(&desc, IID_PPV_ARGS(views.GetAddressOf()));
        if (FAILED(hr)) return hr;
        device.CreateRenderTargetView(mask.Get(), nullptr, rtv->GetCPUDescriptorHandleForHeapStart());
        auto destination = views->GetCPUDescriptorHandleForHeapStart();
        const auto stride = device.GetDescriptorHandleIncrementSize(desc.Type);
        D3D12_SHADER_RESOURCE_VIEW_DESC view{};
        view.Format = sceneFormat_;
        view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        view.Texture2D.MipLevels = 1;
        device.CreateShaderResourceView(sceneCopy.Get(), &view, destination);
        destination.ptr += stride;
        view.Format = maskFormat;
        device.CreateShaderResourceView(mask.Get(), &view, destination);
        destination.ptr += stride;
        view.Format = DXGI_FORMAT_R32_FLOAT;
        device.CreateShaderResourceView(depthCopy.Get(), &view, destination);
        slot.sceneCopy = std::move(sceneCopy);
        slot.depthCopy = std::move(depthCopy);
        slot.mask = std::move(mask);
        slot.rtv = std::move(rtv);
        slot.views = std::move(views);
        slot.width = colorDesc.Width;
        slot.height = colorDesc.Height;
    }

    if (frame.particles.quads.empty())
    {
        slot.vb = {};
        slot.ib = {};
        return S_OK;
    }
    const auto& quads = frame.particles.quads;
    if (quads.size() > gameparticle12::FrameMaxQuads)
        return E_INVALIDARG;
    auto hr = slot.vertices.Write(device, std::span(quads));
    if (SUCCEEDED(hr) && quads.size() > slot.quadCapacity)
    {
        const uint32_t neededQuads = static_cast<uint32_t>(quads.size());
        const size_t currentQuads = quadIndices_.size() / 6;
        if (currentQuads < neededQuads)
        {
            quadIndices_.reserve(static_cast<size_t>(neededQuads) * 6);
            for (uint32_t q = static_cast<uint32_t>(currentQuads); q < neededQuads; ++q)
                for (const uint32_t vertex : gameparticle12::QuadIndices)
                    quadIndices_.push_back(4 * q + vertex);
        }
        hr = slot.indices.Write(device, std::span<const uint32_t>(quadIndices_.data(), static_cast<size_t>(neededQuads) * 6));
        if (SUCCEEDED(hr))
            slot.quadCapacity = neededQuads;
    }
    if (FAILED(hr)) return hr;
    slot.vb = {slot.vertices.Address(), static_cast<UINT>(quads.size() * sizeof(gameparticle12::Quad)),
        sizeof(gameparticle12::Vertex)};
    slot.ib = {slot.indices.Address(), static_cast<UINT>(quads.size() * 6 * sizeof(uint32_t)), DXGI_FORMAT_R32_UINT};
    return S_OK;
}

void Renderer::SaveOpaqueDepth(ID3D12GraphicsCommandList& list, uint32_t index, ID3D12Resource& depth) noexcept
{
    const std::array resources{&depth, slots_[index].depthCopy.Get()};
    gamegraph12::RecordTransitions(list, depthCopyGraph, 0, resources);
    list.CopyResource(resources[1], resources[0]);
    gamegraph12::RecordTransitions(list, depthCopyGraph, gamegraph12::NoPass, resources);
}

size_t Renderer::Record(ID3D12GraphicsCommandList& list, uint32_t index, ID3D12Resource& color,
    D3D12_CPU_DESCRIPTOR_HANDLE target, D3D12_CPU_DESCRIPTOR_HANDLE depth, ID3D12DescriptorHeap& textures,
    const Frame& frame, std::span<const Binding> bindings) noexcept
{
    auto& slot = slots_[index];
    // D32 пишет NativeFrame, поэтому в графе mask описан его действующий
    // DEPTH_WRITE. Барьеры здесь меняют только SceneColor и scratch-цели.
    const std::array<ID3D12Resource*, 5> resources{&color, slot.sceneCopy.Get(), slot.mask.Get(),
        slot.depthCopy.Get(), nullptr};
    list.OMSetRenderTargets(0, nullptr, FALSE, nullptr);
    gamegraph12::RecordTransitions(list, distortionGraph, copyScenePass, resources);
    list.CopyResource(slot.sceneCopy.Get(), &color);
    gamegraph12::RecordTransitions(list, distortionGraph, maskPass, resources);
    const auto rtv = slot.rtv->GetCPUDescriptorHandleForHeapStart();
    list.ClearRenderTargetView(rtv, clearMask, 0, nullptr);
    list.OMSetRenderTargets(1, &rtv, FALSE, &depth);
    ID3D12DescriptorHeap* heap = &textures;
    list.SetDescriptorHeaps(1, &heap);
    list.SetGraphicsRootSignature(writerRoot_.Get());
    list.SetGraphicsRoot32BitConstants(0, 16, frame.identity.viewProjection.data(), 0);
    list.SetGraphicsRoot32BitConstants(0, 4, frame.fogPlane.data(), 16);
    list.SetGraphicsRoot32BitConstants(0, 4, frame.camera.data(), 20);
    list.IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    size_t recorded = 0;
    for (const auto& binding : bindings)
    {
        const auto& draw = *binding.draw;
        const bool mesh = draw.program != Program::Particle;
        const auto& state = draw.state;
        list.SetPipelineState(writers_[mesh][Variant(state.cull, state.sourceColor, state.depthWrite)].Get());
        list.SetGraphicsRootDescriptorTable(1, binding.texture);
        list.SetGraphicsRoot32BitConstants(0, 1, &draw.program, 24);
        list.SetGraphicsRoot32BitConstants(0, 1, &state.mipBias, 25);
        if (mesh)
        {
            list.SetGraphicsRootShaderResourceView(2, binding.mesh.pose);
            list.IASetVertexBuffers(0, 1, &binding.mesh.vertices);
            list.IASetIndexBuffer(&binding.mesh.indices);
            list.DrawIndexedInstanced(binding.mesh.count, 1, binding.mesh.start, 0, 0);
        }
        else
        {
            list.IASetVertexBuffers(0, 1, &slot.vb);
            list.IASetIndexBuffer(&slot.ib);
            list.DrawIndexedInstanced(draw.quadCount * 6, 1, draw.firstQuad * 6, 0, 0);
        }
        ++recorded;
    }
    list.OMSetRenderTargets(0, nullptr, FALSE, nullptr);
    gamegraph12::RecordTransitions(list, distortionGraph, distortionPass, resources);
    heap = slot.views.Get();
    list.SetDescriptorHeaps(1, &heap);
    list.OMSetRenderTargets(1, &target, FALSE, nullptr);
    list.SetGraphicsRootSignature(compositeRoot_.Get());
    list.SetPipelineState(composite_.Get());
    list.SetGraphicsRoot32BitConstants(0, 4, frame.projectionDepth.data(), 0);
    list.SetGraphicsRootDescriptorTable(1, heap->GetGPUDescriptorHandleForHeapStart());
    list.DrawInstanced(3, 1, 0, 0);
    return recorded;
}

void Renderer::Reset() noexcept
{
    for (auto& slot : slots_)
    {
        slot.sceneCopy.Reset();
        slot.depthCopy.Reset();
        slot.mask.Reset();
        slot.rtv.Reset();
        slot.views.Reset();
        slot.vertices.Reset();
        slot.indices.Reset();
        slot.width = slot.height = 0;
        slot.quadCapacity = 0;
    }
    quadIndices_.clear();
    writers_ = {};
    writerRoot_.Reset();
    compositeRoot_.Reset();
    composite_.Reset();
    sceneFormat_ = DXGI_FORMAT_UNKNOWN;
}

void Renderer::Quarantine() noexcept
{
    for (auto& slot : slots_)
    {
        slot.sceneCopy.Detach();
        slot.depthCopy.Detach();
        slot.mask.Detach();
        slot.rtv.Detach();
        slot.views.Detach();
        slot.vertices.Quarantine();
        slot.indices.Quarantine();
        slot.width = slot.height = 0;
        slot.quadCapacity = 0;
    }
    quadIndices_.clear();
    for (auto& group : writers_)
        for (auto& writer : group)
            writer.Detach();
    writerRoot_.Detach();
    compositeRoot_.Detach();
    composite_.Detach();
}
}
#endif
