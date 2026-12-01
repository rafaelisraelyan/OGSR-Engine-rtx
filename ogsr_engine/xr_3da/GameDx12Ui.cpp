#include "stdafx.h"

#ifdef OGSR_ENABLE_EXPERIMENTAL_DX12_GAME_BRIDGE
#include "GameDx12Ui.h"
#include "GameDx12StaticScene.h"
#include "GameFont.h"
#include "../Include/xrAPI/xrAPI.h"
#include "../Include/xrRender/UIRender.h"
#include <d3dcompiler.h>

namespace gameui12
{
namespace
{
constexpr D3D12_FILTER filters[] = {D3D12_FILTER_MIN_MAG_MIP_POINT,
    D3D12_FILTER_MIN_MAG_MIP_LINEAR, D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT, D3D12_FILTER_ANISOTROPIC};

constexpr char uiShaderSource[] = R"HLSL(
cbuffer UI : register(b0)
{
    float2 inverseOutput;
    uint pixelMode;
    uint alphaReference;
    uint samplerIndex;
};
Texture2D image : register(t0);
SamplerState sampler0 : register(s0);
SamplerState sampler1 : register(s1);
SamplerState sampler2 : register(s2);
SamplerState sampler3 : register(s3);
SamplerState sampler4 : register(s4);
SamplerState sampler5 : register(s5);
SamplerState sampler6 : register(s6);
SamplerState sampler7 : register(s7);
struct V { float4 position : SV_Position; float4 color : COLOR; float2 uv : TEXCOORD; };
V vertex(float3 position : POSITION, uint color : COLOR, float2 uv : TEXCOORD)
{
    V v;
    v.position = float4(((position.xy + 0.5) * inverseOutput * 2 - 1) * float2(1,-1), 0, 1);
    v.color = float4((color >> 16) & 255, (color >> 8) & 255, color & 255, color >> 24) / 255.0;
    if (pixelMode == 3) v.color = float4(v.color.rgb * 2, 1);
    if (pixelMode == 4) v.color = float4(v.color.rgb * 4, 1);
    v.uv = uv;
    return v;
}
float4 pixel(V v) : SV_Target
{
    float4 texel;
    switch (samplerIndex)
    {
    case 0: texel = image.Sample(sampler0, v.uv); break;
    case 1: texel = image.Sample(sampler1, v.uv); break;
    case 2: texel = image.Sample(sampler2, v.uv); break;
    case 3: texel = image.Sample(sampler3, v.uv); break;
    case 4: texel = image.Sample(sampler4, v.uv); break;
    case 5: texel = image.Sample(sampler5, v.uv); break;
    case 6: texel = image.Sample(sampler6, v.uv); break;
    default: texel = image.Sample(sampler7, v.uv); break;
    }
    float4 color = texel * v.color;
    if (pixelMode == 1) color.rgb = v.color.rgb;
    if (pixelMode == 2) color = float4(texel.rgb, 1 - texel.a);
    if (pixelMode == 5)
    {
        color.a = texel.a * (1 - v.color.a);
        color.rgb = lerp(v.color.rgb, texel.rgb, color.a);
        clip(color.a - 0.0000001);
    }
    if (alphaReference) clip(color.a - alphaReference / 255.0);
    return color;
}
)HLSL";

class Capture final : public IUIRender
{
    GameDx12StaticScene12& textures;
    const GameDx12NativeFrame12::Recording& recording;
    IUIRender* legacy;
    Pass pass{};
    Image image{};
    State state{};
    std::vector<Vertex> pending;
    ePointType point = pttNone;
    ePrimitiveType primitive = ptNone;
    u32 maxVertices = 0;
    float scaleX, scaleY;

public:
    Frame frame;
    std::vector<Pass> passes;
    size_t unsupported = 0;
    HRESULT failure = S_OK;

    Capture(GameDx12StaticScene12& owner, const GameDx12NativeFrame12::Recording& rec, uint64_t epoch, uint64_t serial)
        : textures(owner), recording(rec), legacy(UIRender),
          scaleX(static_cast<float>(rec.width) / std::max(1u, Device.dwWidth)),
          scaleY(static_cast<float>(rec.height) / std::max(1u, Device.dwHeight))
    {
        frame.deviceEpoch = epoch;
        frame.serial = serial;
        frame.width = static_cast<int32_t>(rec.width);
        frame.height = static_cast<int32_t>(rec.height);
    }
    void CreateUIGeom() override {}
    void DestroyUIGeom() override {}
    void SetShader(IUIShader& input) override
    {
        pass = {};
        image = ReadPass(input, pass) ? textures.ScreenTexture(recording, pass.texture) : Image{};
        state.material = image.handle;
        state.alphaRef = pass.alphaRef;
    }
    void SetAlphaRef(int value) override { state.alphaRef = static_cast<uint8_t>(std::clamp(value, 0, 255)); }
    void SetScissor(Irect* rect) override
    {
        state.scissorEnabled = rect != nullptr;
        if (rect)
        {
            const auto scale = [](int value, float ratio, int32_t max)
            {
                return static_cast<int32_t>(std::clamp(double(value) * ratio, 0.0, double(max)));
            };
            state.scissor = {scale(rect->x1, scaleX, frame.width), scale(rect->y1, scaleY, frame.height),
                scale(rect->x2, scaleX, frame.width), scale(rect->y2, scaleY, frame.height)};
        }
    }
    void GetActiveTextureResolution(Fvector2& resolution) override
    {
        resolution.set(static_cast<float>(std::max(1, image.width)), static_cast<float>(std::max(1, image.height)));
    }
    void PushPoint(float x, float y, float z, u32 color, float u, float v) override
    {
        if (point != pttTL || FAILED(failure))
            return;
        if (pending.size() >= maxVertices)
        {
            failure = E_INVALIDARG;
            return;
        }
        pending.push_back({x * scaleX, y * scaleY, z, color, u, v});
    }
    void StartPrimitive(u32 max, ePrimitiveType p, ePointType domain) override
    {
        if (primitive != ptNone || p < ptTriList || p > ptLineList || (domain != pttTL && domain != pttLIT))
        {
            failure = E_INVALIDARG;
            return;
        }
        pending.clear();
        maxVertices = max;
        primitive = p;
        point = domain;
    }
    void Add(const State& command, const Pass& material, Primitive topology, std::span<const Vertex> vertices)
    {
        if (FAILED(failure))
            return;
        if (!command.material.id)
        {
            ++unsupported;
            return;
        }
        switch (Append(frame, command, topology, vertices))
        {
        case AppendResult::Added: passes.push_back(material); break;
        case AppendResult::Empty: break;
        case AppendResult::Invalid: failure = E_INVALIDARG; break;
        case AppendResult::AddressOverflow: failure = HRESULT_FROM_WIN32(ERROR_ARITHMETIC_OVERFLOW); break;
        }
    }
    void FlushPrimitive() override
    {
        if (primitive == ptNone)
            failure = E_INVALIDARG;
        else if (point == pttLIT)
            ++unsupported;
        else
            Add(state, pass, static_cast<Primitive>(primitive), pending);
        pending.clear();
        primitive = ptNone;
        point = pttNone;
    }
    bool Sealed() const noexcept { return primitive == ptNone; }
    LPCSTR UpdateShaderName(LPCSTR texture, LPCSTR name) override
    {
        return legacy ? legacy->UpdateShaderName(texture, name) : name;
    }
    void CacheSetXformWorld(const Fmatrix&) override {}
    void CacheSetCullMode(CullMode value) override { state.cull = static_cast<Cull>(value); }

    void Font(CGameFont& font, const Shader* shader, float sx, float sy, bool shadows)
    {
        Pass material{};
        if (!ReadPass(shader, material))
        {
            ++unsupported;
            return;
        }
        const auto atlas = textures.ScreenTexture(recording, material.texture);
        if (!atlas.handle.id)
        {
            ++unsupported;
            return;
        }
        font.SetGlyphAtlasSize(atlas.width, atlas.height);
        struct FontBatch
        {
            Capture& capture;
            State state;
            Pass pass;
            Fvector2 scale;
            std::vector<Vertex> vertices;
        } batch{*this, state, material, {sx, sy}, {}};
        batch.state.material = atlas.handle;
        batch.state.alphaRef = material.alphaRef;
        font.VisitGlyphFragments(shadows, &batch,
            [](void* context, CGameFont& owner, const CGameFont::GlyphFragment& fragment)
            {
                auto& data = *static_cast<FontBatch*>(context);
                data.vertices.clear();
                owner.EmitGlyphQuads(fragment, data.scale, &data,
                    [](void* output, const CGameFont::GlyphQuad& quad)
                    {
                        auto& target = *static_cast<FontBatch*>(output);
                        for (unsigned index : {0u, 1u, 2u, 3u, 2u, 1u})
                        {
                            const auto& v = quad[index];
                            target.vertices.push_back({v.x * target.capture.scaleX, v.y * target.capture.scaleY,
                                0, v.color, v.u, v.v});
                        }
                    });
                data.capture.Add(data.state, data.pass, Primitive::TriList, data.vertices);
            });
    }
};

thread_local Capture* captureScope = nullptr;
}

bool Enabled() noexcept
{
    static const bool enabled = []
    {
        char value[2]{};
        return GetEnvironmentVariableA("OGSR_DX12_GAME_NATIVE_SCREEN_UI", value, sizeof(value)) == 1 && value[0] == '1';
    }();
    return enabled;
}

bool DrawFont(CGameFont& font, const Shader* shader, float sx, float sy, bool shadows)
{
    if (!captureScope)
        return false;
    captureScope->Font(font, shader, sx, sy, shadows);
    return true;
}

HRESULT Renderer::Initialize(ID3D12Device& device)
{
    if (m_root)
        return S_OK;
    D3D12_DESCRIPTOR_RANGE range{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 0, 0, 0};
    D3D12_ROOT_PARAMETER params[2]{};
    params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    params[0].Constants = {0, 0, 5};
    params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    params[1].DescriptorTable = {1, &range};
    params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    D3D12_STATIC_SAMPLER_DESC samplers[std::size(filters) * 2]{};
    for (UINT index = 0; index < std::size(samplers); ++index)
    {
        auto& s = samplers[index];
        s.ShaderRegister = index;
        s.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        s.Filter = filters[index / 2];
        s.AddressU = s.AddressV = s.AddressW = index % 2 ? D3D12_TEXTURE_ADDRESS_MODE_CLAMP : D3D12_TEXTURE_ADDRESS_MODE_WRAP;
        s.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
        s.MaxAnisotropy = 1;
        s.MaxLOD = D3D12_FLOAT32_MAX;
    }
    const D3D12_ROOT_SIGNATURE_DESC root{2, params, static_cast<UINT>(std::size(samplers)), samplers,
        D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT};
    Microsoft::WRL::ComPtr<ID3DBlob> serialized, errors;
    HRESULT hr = D3D12SerializeRootSignature(&root, D3D_ROOT_SIGNATURE_VERSION_1, &serialized, &errors);
    if (SUCCEEDED(hr))
        hr = D3DCompile(uiShaderSource, sizeof(uiShaderSource) - 1, "OGSR UI", nullptr, nullptr, "vertex", "vs_5_0", 0, 0, &m_vs, &errors);
    if (SUCCEEDED(hr))
        hr = D3DCompile(uiShaderSource, sizeof(uiShaderSource) - 1, "OGSR UI", nullptr, nullptr, "pixel", "ps_5_0", 0, 0, &m_ps, &errors);
    if (SUCCEEDED(hr))
        hr = device.CreateRootSignature(0, serialized->GetBufferPointer(), serialized->GetBufferSize(), IID_PPV_ARGS(&m_root));
    if (FAILED(hr) && errors)
        Msg("ph_dx12_ui: shader/root error %s", static_cast<const char*>(errors->GetBufferPointer()));
    return hr;
}

ID3D12PipelineState* Renderer::PipelineFor(ID3D12Device& device, Primitive p, Cull cull, const Pass& pass)
{
    const bool line = p == Primitive::LineList || p == Primitive::LineStrip;
    const uint64_t key = uint64_t(line) | (uint64_t(cull) << 1) | (uint64_t(pass.blend) << 3) |
        (uint64_t(pass.src) << 4) | (uint64_t(pass.dst) << 9) | (uint64_t(pass.srcAlpha) << 14) |
        (uint64_t(pass.dstAlpha) << 19) | (uint64_t(pass.colorMask) << 24);
    for (const auto& entry : m_pipeline)
        if (entry.key == key)
            return entry.state.Get();
    constexpr D3D12_INPUT_ELEMENT_DESC input[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(Vertex, x), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"COLOR", 0, DXGI_FORMAT_R32_UINT, 0, offsetof(Vertex, argb), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(Vertex, u), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0}};
    D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
    desc.pRootSignature = m_root.Get();
    desc.VS = {m_vs->GetBufferPointer(), m_vs->GetBufferSize()};
    desc.PS = {m_ps->GetBufferPointer(), m_ps->GetBufferSize()};
    desc.InputLayout = {input, static_cast<UINT>(std::size(input))};
    desc.SampleMask = UINT_MAX;
    desc.SampleDesc.Count = 1;
    desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    desc.RasterizerState.CullMode = cull == Cull::None ? D3D12_CULL_MODE_NONE : D3D12_CULL_MODE_BACK;
    desc.RasterizerState.FrontCounterClockwise = cull == Cull::CW;
    desc.RasterizerState.DepthClipEnable = TRUE;
    desc.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_ALWAYS;
    desc.DepthStencilState.FrontFace = desc.DepthStencilState.BackFace =
        {D3D12_STENCIL_OP_KEEP, D3D12_STENCIL_OP_KEEP, D3D12_STENCIL_OP_KEEP, D3D12_COMPARISON_FUNC_ALWAYS};
    auto& blend = desc.BlendState.RenderTarget[0];
    blend.BlendEnable = pass.blend;
    blend.SrcBlend = pass.src;
    blend.DestBlend = pass.dst;
    blend.BlendOp = D3D12_BLEND_OP_ADD;
    blend.SrcBlendAlpha = pass.srcAlpha;
    blend.DestBlendAlpha = pass.dstAlpha;
    blend.BlendOpAlpha = D3D12_BLEND_OP_ADD;
    blend.RenderTargetWriteMask = pass.colorMask;
    desc.PrimitiveTopologyType = line ? D3D12_PRIMITIVE_TOPOLOGY_TYPE_LINE : D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    desc.NumRenderTargets = 1;
    desc.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
    Pipeline entry{key, {}};
    const auto hr = device.CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(&entry.state));
    if (FAILED(hr))
    {
        Msg("ph_dx12_ui: PSO failure hr=0x%08x", static_cast<unsigned>(hr));
        return nullptr;
    }
    m_pipeline.push_back(std::move(entry));
    return m_pipeline.back().state.Get();
}

HRESULT Renderer::Render(GameDx12StaticScene12& textures, const GameDx12NativeFrame12::Recording& rec,
    uint64_t epoch, uint64_t serial, void* owner, void (*draw)(void*))
{
    if (!rec.list || !rec.device || !epoch || !serial || !draw || captureScope || rec.slot >= m_slots.size() ||
        rec.width > INT32_MAX || rec.height > INT32_MAX || !rec.width || !rec.height)
        return E_INVALIDARG;
    try
    {
        auto hr = Initialize(*rec.device);
        if (FAILED(hr))
            return hr;
        hr = textures.BeginScreenTextures(rec);
        if (FAILED(hr))
            return hr;
        Capture commands(textures, rec, epoch, serial);
        {
            struct Restore
            {
                IUIRender* previous;
                ~Restore() { UIRender = previous; captureScope = nullptr; }
            } restore{UIRender};
            UIRender = &commands;
            captureScope = &commands;
            draw(owner);
        }
        if (commands.unsupported)
        {
            static size_t lastUnsupported = 0;
            if (commands.unsupported != lastUnsupported)
                Msg("ph_dx12_ui: unsupported draw count=%zu", commands.unsupported);
            lastUnsupported = commands.unsupported;
        }
        const auto& frame = commands.frame;
        if (FAILED(commands.failure))
            return commands.failure;
        if (!commands.Sealed() || !Validate(frame, epoch, serial) || frame.draws.size() != commands.passes.size())
            return E_UNEXPECTED;
        if (frame.draws.empty())
            return S_FALSE;
        auto& upload = m_slots[rec.slot];
        hr = upload.Write(*rec.device, std::span<const Vertex>(frame.vertices), UINT_MAX);
        if (FAILED(hr))
            return hr;
        ID3D12DescriptorHeap* heap = textures.SharedTextureHeap();
        const D3D12_VERTEX_BUFFER_VIEW view{upload.Address(), static_cast<UINT>(frame.vertices.size() * sizeof(Vertex)), sizeof(Vertex)};
        auto& list = *rec.list;
        list.SetDescriptorHeaps(1, &heap);
        list.SetGraphicsRootSignature(m_root.Get());
        list.IASetVertexBuffers(0, 1, &view);
        constexpr D3D_PRIMITIVE_TOPOLOGY topologies[] = {D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST,
            D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP, D3D_PRIMITIVE_TOPOLOGY_LINESTRIP, D3D_PRIMITIVE_TOPOLOGY_LINELIST};
        for (size_t i = 0; i < frame.draws.size(); ++i)
        {
            const auto& item = frame.draws[i];
            const auto& pass = commands.passes[i];
            if (!textures.LiveScreenTexture(item.state.material))
                return E_UNEXPECTED;
            auto* pso = PipelineFor(*rec.device, item.primitive, item.state.cull, pass);
            if (!pso)
                return E_FAIL;
            list.SetPipelineState(pso);
            list.IASetPrimitiveTopology(topologies[static_cast<unsigned>(item.primitive)]);
            const auto r = ClipRect(item.state, frame.width, frame.height);
            const D3D12_RECT scissor{r.left, r.top, r.right, r.bottom};
            list.RSSetScissorRects(1, &scissor);
            auto srv = heap->GetGPUDescriptorHandleForHeapStart();
            srv.ptr += item.state.material.id * textures.TextureDescriptorSize();
            list.SetGraphicsRootDescriptorTable(1, srv);
            const auto filter = std::find(std::begin(filters), std::end(filters), pass.filter);
            const struct
            {
                float inverseWidth, inverseHeight;
                UINT pixelMode, alphaReference, samplerIndex;
            } constants{1.0f / rec.width, 1.0f / rec.height, static_cast<UINT>(pass.pixel), item.state.alphaRef,
                static_cast<UINT>(filter - std::begin(filters)) * 2 + pass.clamp};
            list.SetGraphicsRoot32BitConstants(0, 5, &constants, 0);
            list.DrawInstanced(item.vertexCount, 1, item.firstVertex, 0);
        }
        return S_OK;
    }
    catch (const std::bad_alloc&)
    {
        return E_OUTOFMEMORY;
    }
    catch (const std::length_error&)
    {
        return E_INVALIDARG;
    }
}

void Renderer::Reset() noexcept
{
    for (auto& slot : m_slots) slot.Reset();
    m_pipeline.clear();
    m_root.Reset();
    m_vs.Reset();
    m_ps.Reset();
}

void Renderer::Quarantine() noexcept
{
    for (auto& slot : m_slots) slot.Quarantine();
    for (auto& pso : m_pipeline) pso.state.Detach();
    m_pipeline.clear();
    m_root.Detach();
    m_vs.Reset();
    m_ps.Reset();
}
}
#endif
