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
constexpr char uiShaderSource[] = R"HLSL(
cbuffer UI : register(b0)
{
    float2 inverseOutput;
    uint pixelMode;
};
cbuffer ItemView : register(b1) { row_major float4x4 worldViewProjection; };
Texture2D image : register(t0);
SamplerState materialSampler : register(s0);
struct V { float4 position : SV_Position; float4 color : COLOR; float2 uv : TEXCOORD; };
V vertex(float3 position : POSITION, uint color : COLOR, float2 uv : TEXCOORD)
{
    V v;
    v.position = float4(((position.xy + 0.5) * inverseOutput * 2 - 1) * float2(1,-1), 0, 1);
    v.color = float4((color >> 16) & 255, (color >> 8) & 255, color & 255, color >> 24) / 255.0;
    // hud_scope.vs сохраняет исходные координаты и BGRA из R4 TL input layout.
    if (pixelMode == 7)
    {
        v.position = float4((position.xy * inverseOutput * 2 - 1) * float2(1,-1), 0.0001, 0.9999);
        v.color = v.color.bgra;
    }
    if (pixelMode == 3) v.color = float4(v.color.rgb * 2, 1);
    if (pixelMode == 4) v.color = float4(v.color.rgb * 4, 1);
    v.uv = uv;
    return v;
}
V vertex_item(float3 position : POSITION, uint color : COLOR, float2 uv : TEXCOORD)
{
    V v = vertex(position, color, uv);
    v.position = mul(float4(position, 1), worldViewProjection);
    return v;
}
float4 pixel_color(V v) : SV_Target { return v.color; }
float4 pixel(V v) : SV_Target
{
    const float4 texel = image.Sample(materialSampler, v.uv);
    float4 color = texel * v.color;
    if (pixelMode == 1) color.rgb = v.color.rgb;
    if (pixelMode == 2) color = float4(texel.rgb, 1 - texel.a);
    if (pixelMode == 5)
    {
        color.a = texel.a * (1 - v.color.a);
        color.rgb = lerp(v.color.rgb, texel.rgb, color.a);
        clip(color.a - 0.0000001);
    }
    // hud_movie.s -> yuv2rgb.ps: RGBA8 хранит V,U,Y, а итоговую
    // alpha задаёт TL-вершина. Матрица совпадает с R4.
    if (pixelMode == 6)
    {
        const float3 y = float3(1.16406f, 1.16406f, 1.16406f) * texel.z;
        const float3 u = float3(0, -0.390625f, 2.01562f) * texel.y;
        const float3 v6 = float3(1.59765f, -0.8125f, 0) * texel.x;
        return float4(y + u + v6 + float3(-0.86961f, 0.53076f, -1.0786f), v.color.a);
    }
    return color;
}
)HLSL";

class Capture final : public IUIRender
{
    GameDx12StaticScene12& textures;
    const GameDx12NativeFrame12::Recording& recording;
    IUIRender* legacy;
    Pass pass{};
    CTexture* movieBinding = nullptr;
    Image image{};
    State state{};
    std::vector<Vertex> pending;
    ePointType point = pttNone;
    ePrimitiveType primitive = ptNone;
    u32 maxVertices = 0;
    float scaleX, scaleY;
    const float scopeAspect;

public:
    Frame frame;
    std::vector<Pass> passes;
    size_t unsupported = 0;
    uint32_t rejectedPasses = 0;
    HRESULT failure = S_OK;

    Capture(GameDx12StaticScene12& owner, const GameDx12NativeFrame12::Recording& rec, uint64_t epoch,
        uint64_t serial, Domain domain)
        : textures(owner), recording(rec), legacy(UIRender),
          scaleX(static_cast<float>(rec.width) / std::max(1u, Device.dwWidth)),
          scaleY(static_cast<float>(rec.height) / std::max(1u, Device.dwHeight)),
          scopeAspect(Device.fASPECT)
    {
        frame.deviceEpoch = epoch;
        frame.serial = serial;
        frame.width = static_cast<int32_t>(rec.width);
        frame.height = static_cast<int32_t>(rec.height);
        state.domain = domain;
    }
    void CreateUIGeom() override {}
    void DestroyUIGeom() override {}
    void SetShader(IUIShader& input) override
    {
        pass = {};
        image = {};
        const auto status = ReadPass(input, pass, state.domain);
        movieBinding = std::exchange(pass.movieTexture, nullptr);
        if (status != PassStatus::Ready)
            rejectedPasses |= 1u << static_cast<unsigned>(status);
        else if (pass.pixel == Pixel::Movie)
        {
            if (movieBinding)
                if (const auto snapshot = ReadMovieFrame(*movieBinding))
                    image = textures.ScreenMovieTexture(recording, pass.texture, *snapshot);
        }
        else if (pass.pixel != Pixel::VertexColor)
            image = textures.ScreenTexture(recording, pass.texture);
        state.textured = pass.pixel != Pixel::VertexColor;
        state.material = image.handle;
        state.alphaRef = pass.alphaRef;
        state.cull = pass.cull;
    }
    CTexture* CurrentMovie() const noexcept { return movieBinding; }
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
        if (point != (state.domain == Domain::Screen ? pttTL : pttLIT) || FAILED(failure))
            return;
        if (pending.size() >= maxVertices)
        {
            failure = E_INVALIDARG;
            return;
        }
        pending.push_back({x, y, z, color, u, v});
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
        if (command.textured && !command.material.id)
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
        else if (point != (state.domain == Domain::Screen ? pttTL : pttLIT))
            ++unsupported;
        else if (pass.pixel == Pixel::Scope && !TransformScopeUv(pending, scopeAspect))
            ++unsupported;
        else
        {
            // В R4 SetShader может идти после PushPoint. Используем проход на момент draw.
            if (point == pttTL)
                for (auto& vertex : pending)
                {
                    vertex.x = ScaleScreenCoordinate(vertex.x, scaleX, pass.pixel);
                    vertex.y = ScaleScreenCoordinate(vertex.y, scaleY, pass.pixel);
                }
            Add(state, pass, static_cast<Primitive>(primitive), pending);
        }
        pending.clear();
        primitive = ptNone;
        point = pttNone;
    }
    bool Sealed() const noexcept { return primitive == ptNone; }
    LPCSTR UpdateShaderName(LPCSTR texture, LPCSTR name) override
    {
        return legacy ? legacy->UpdateShaderName(texture, name) : name;
    }
    void CacheSetXformWorld(const Fmatrix& world) override
    {
        static_assert(sizeof(world) == sizeof(state.transform));
        if (state.domain == Domain::World)
            std::memcpy(state.transform.data(), &world, sizeof(world));
    }
    void CacheSetCullMode(CullMode value) override { state.cull = static_cast<Cull>(value); }

    void Font(CGameFont& font, const Shader* shader, float sx, float sy, bool shadows)
    {
        if (state.domain == Domain::World)
        {
            ++unsupported;
            return;
        }
        Pass material{};
        const auto status = ReadPass(shader, material);
        if (status != PassStatus::Ready)
        {
            rejectedPasses |= 1u << static_cast<unsigned>(status);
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
        batch.state.textured = true;
        batch.state.alphaRef = material.alphaRef;
        batch.state.cull = material.cull;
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
                            // CGameFont вычитает полпикселя в координатах Device.
                            // Шейдер прибавляет полпикселя уже в координатах выхода.
                            const float x = (v.x + 0.5f) * target.capture.scaleX - 0.5f;
                            const float y = (v.y + 0.5f) * target.capture.scaleY - 0.5f;
                            target.vertices.push_back({x, y, 0, v.color, v.u, v.v});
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

bool CapturedMovieTexture(CTexture*& movie) noexcept
{
    if (!captureScope)
        return false;
    movie = captureScope->CurrentMovie();
    return true;
}

HRESULT Renderer::Initialize(bool item)
{
    auto& vertex = item ? m_itemVs : m_vs;
    if (vertex && m_ps && (item || m_vertexColorPs))
        return S_OK;
    Microsoft::WRL::ComPtr<ID3DBlob> errors;
    HRESULT hr = vertex ? S_OK : D3DCompile(uiShaderSource, sizeof(uiShaderSource) - 1, "OGSR UI", nullptr, nullptr,
        item ? "vertex_item" : "vertex", "vs_5_0", 0, 0, vertex.ReleaseAndGetAddressOf(), &errors);
    if (SUCCEEDED(hr) && !m_ps)
        hr = D3DCompile(uiShaderSource, sizeof(uiShaderSource) - 1, "OGSR UI", nullptr, nullptr,
            "pixel", "ps_5_0", 0, 0, m_ps.ReleaseAndGetAddressOf(), &errors);
    if (SUCCEEDED(hr) && !item && !m_vertexColorPs)
        hr = D3DCompile(uiShaderSource, sizeof(uiShaderSource) - 1, "OGSR UI", nullptr, nullptr,
            "pixel_color", "ps_5_0", 0, 0, m_vertexColorPs.ReleaseAndGetAddressOf(), &errors);
    if (FAILED(hr) && errors)
        Msg("ph_dx12_ui: shader error %s", static_cast<const char*>(errors->GetBufferPointer()));
    return hr;
}

Renderer::Root* Renderer::RootFor(ID3D12Device& device, const gamepass12::Sampler& sampler, bool item, bool textured)
{
    for (auto& root : m_roots)
        if (root.item == item && root.textured == textured && (!textured || root.sampler == sampler))
            return &root;
    D3D12_DESCRIPTOR_RANGE range{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 0, 0, 0};
    D3D12_ROOT_PARAMETER params[3]{};
    params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    params[0].Constants = {0, 0, 3};
    params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    params[1].DescriptorTable = {1, &range};
    params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    params[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    params[2].Constants = {1, 0, 16};
    params[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
    const auto desc = sampler.Static();
    const D3D12_ROOT_SIGNATURE_DESC root{item ? 3u : (textured ? 2u : 1u), params, textured ? 1u : 0u,
        textured ? &desc : nullptr,
        D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT};
    Microsoft::WRL::ComPtr<ID3DBlob> serialized, errors;
    HRESULT hr = D3D12SerializeRootSignature(&root, D3D_ROOT_SIGNATURE_VERSION_1, &serialized, &errors);
    Root entry{sampler, item, textured, {}, {}};
    if (SUCCEEDED(hr))
        hr = device.CreateRootSignature(0, serialized->GetBufferPointer(), serialized->GetBufferSize(), IID_PPV_ARGS(&entry.signature));
    if (FAILED(hr))
    {
        Msg("ph_dx12_ui: root sampler failure hr=0x%08x %s", static_cast<unsigned>(hr),
            errors ? static_cast<const char*>(errors->GetBufferPointer()) : "");
        return nullptr;
    }
    m_roots.push_back(std::move(entry));
    return &m_roots.back();
}

ID3D12PipelineState* Renderer::PipelineFor(ID3D12Device& device, Root& root, Primitive p, Cull cull, const Pass& pass)
{
    const bool line = p == Primitive::LineList || p == Primitive::LineStrip;
    const uint64_t key = uint64_t(line) | (uint64_t(cull) << 1) | (uint64_t(pass.blend) << 3) |
        (uint64_t(pass.src) << 4) | (uint64_t(pass.dst) << 9) | (uint64_t(pass.srcAlpha) << 14) |
        (uint64_t(pass.dstAlpha) << 19) | (uint64_t(pass.colorMask) << 24) |
        (uint64_t(pass.depthTest) << 28) | (uint64_t(pass.depthWrite) << 29) | (uint64_t(pass.depth) << 30);
    for (const auto& entry : root.pipelines)
        if (entry.key == key)
            return entry.state.Get();
    constexpr D3D12_INPUT_ELEMENT_DESC input[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(Vertex, x), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"COLOR", 0, DXGI_FORMAT_R32_UINT, 0, offsetof(Vertex, argb), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(Vertex, u), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0}};
    D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
    desc.pRootSignature = root.signature.Get();
    const auto& vertex = root.item ? m_itemVs : m_vs;
    desc.VS = {vertex->GetBufferPointer(), vertex->GetBufferSize()};
    const auto& pixel = root.textured ? m_ps : m_vertexColorPs;
    desc.PS = {pixel->GetBufferPointer(), pixel->GetBufferSize()};
    desc.InputLayout = {input, static_cast<UINT>(std::size(input))};
    desc.SampleMask = UINT_MAX;
    desc.SampleDesc.Count = 1;
    desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    desc.RasterizerState.CullMode = cull == Cull::None ? D3D12_CULL_MODE_NONE : D3D12_CULL_MODE_BACK;
    desc.RasterizerState.FrontCounterClockwise = cull == Cull::CW;
    desc.RasterizerState.DepthClipEnable = TRUE;
    desc.DSVFormat = root.item ? DXGI_FORMAT_D32_FLOAT : DXGI_FORMAT_UNKNOWN;
    desc.DepthStencilState.DepthEnable = pass.depthTest;
    desc.DepthStencilState.DepthWriteMask = pass.depthWrite ? D3D12_DEPTH_WRITE_MASK_ALL : D3D12_DEPTH_WRITE_MASK_ZERO;
    desc.DepthStencilState.DepthFunc = pass.depth;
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
    root.pipelines.push_back(std::move(entry));
    return root.pipelines.back().state.Get();
}

HRESULT Renderer::Render(GameDx12StaticScene12& textures, const GameDx12NativeFrame12::Recording& rec,
    uint64_t epoch, uint64_t serial, void* owner, void (*draw)(void*),
    const DirectX::XMFLOAT4X4* itemViewProjection)
{
    if (!rec.list || !rec.device || !epoch || !serial || !draw || captureScope || rec.slot >= m_slots.size() ||
        rec.width > INT32_MAX || rec.height > INT32_MAX || !rec.width || !rec.height)
        return E_INVALIDARG;
    try
    {
        const bool itemPass = itemViewProjection != nullptr;
        auto hr = Initialize(itemPass);
        if (FAILED(hr))
            return hr;
        hr = textures.BeginScreenTextures(rec);
        if (FAILED(hr))
            return hr;
        Capture commands(textures, rec, epoch, serial, itemPass ? Domain::World : Domain::Screen);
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
            static uint32_t lastRejectedPasses = 0;
            if (commands.unsupported != lastUnsupported || commands.rejectedPasses != lastRejectedPasses)
                Msg("ph_dx12_ui: unsupported draw count=%zu pass_reason_mask=0x%x", commands.unsupported, commands.rejectedPasses);
            lastUnsupported = commands.unsupported;
            lastRejectedPasses = commands.rejectedPasses;
        }
        const auto& frame = commands.frame;
        if (FAILED(commands.failure))
            return commands.failure;
        if (!commands.Sealed() || !Validate(frame, epoch, serial) || frame.draws.size() != commands.passes.size())
            return E_UNEXPECTED;
        if (frame.draws.empty())
            return S_FALSE;
        auto& upload = (itemPass ? m_itemSlots : m_slots)[rec.slot];
        hr = upload.Write(*rec.device, std::span<const Vertex>(frame.vertices), UINT_MAX);
        if (FAILED(hr))
            return hr;
        ID3D12DescriptorHeap* heap = textures.SharedTextureHeap();
        const D3D12_VERTEX_BUFFER_VIEW view{upload.Address(), static_cast<UINT>(frame.vertices.size() * sizeof(Vertex)), sizeof(Vertex)};
        auto& list = *rec.list;
        list.SetDescriptorHeaps(1, &heap);
        list.IASetVertexBuffers(0, 1, &view);
        ID3D12RootSignature* boundRoot = nullptr;
        constexpr D3D_PRIMITIVE_TOPOLOGY topologies[] = {D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST,
            D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP, D3D_PRIMITIVE_TOPOLOGY_LINESTRIP, D3D_PRIMITIVE_TOPOLOGY_LINELIST};
        for (size_t i = 0; i < frame.draws.size(); ++i)
        {
            const auto& item = frame.draws[i];
            const auto& pass = commands.passes[i];
            const bool textured = item.state.textured;
            if (textured != (pass.pixel != Pixel::VertexColor) ||
                (textured && !textures.LiveScreenTexture(item.state.material)))
                return E_UNEXPECTED;
            auto* root = RootFor(*rec.device, pass.sampler, itemPass, textured);
            if (!root)
                return E_FAIL;
            auto* pso = PipelineFor(*rec.device, *root, item.primitive, item.state.cull, pass);
            if (!pso)
                return E_FAIL;
            if (boundRoot != root->signature.Get())
            {
                boundRoot = root->signature.Get();
                list.SetGraphicsRootSignature(boundRoot);
            }
            list.SetPipelineState(pso);
            list.IASetPrimitiveTopology(topologies[static_cast<unsigned>(item.primitive)]);
            const auto r = ClipRect(item.state, frame.width, frame.height);
            const D3D12_RECT scissor{r.left, r.top, r.right, r.bottom};
            list.RSSetScissorRects(1, &scissor);
            if (textured)
            {
                auto srv = heap->GetGPUDescriptorHandleForHeapStart();
                srv.ptr += item.state.material.id * textures.TextureDescriptorSize();
                list.SetGraphicsRootDescriptorTable(1, srv);
            }
            const struct
            {
                float inverseWidth, inverseHeight;
                UINT pixelMode;
            } constants{1.0f / rec.width, 1.0f / rec.height, static_cast<UINT>(pass.pixel)};
            list.SetGraphicsRoot32BitConstants(0, 3, &constants, 0);
            if (itemPass)
            {
                DirectX::XMFLOAT4X4 local, wvp;
                std::memcpy(&local, item.state.transform.data(), sizeof(local));
                DirectX::XMStoreFloat4x4(&wvp, DirectX::XMMatrixMultiply(
                    DirectX::XMLoadFloat4x4(&local), DirectX::XMLoadFloat4x4(itemViewProjection)));
                list.SetGraphicsRoot32BitConstants(2, 16, &wvp, 0);
            }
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
    for (auto& slot : m_itemSlots) slot.Reset();
    m_roots.clear();
    m_vs.Reset();
    m_itemVs.Reset();
    m_ps.Reset();
    m_vertexColorPs.Reset();
}

void Renderer::Quarantine() noexcept
{
    for (auto& slot : m_slots) slot.Quarantine();
    for (auto& slot : m_itemSlots) slot.Quarantine();
    for (auto& root : m_roots)
    {
        for (auto& pso : root.pipelines) pso.state.Detach();
        root.signature.Detach();
    }
    m_roots.clear();
    m_vs.Reset();
    m_itemVs.Reset();
    m_ps.Reset();
    m_vertexColorPs.Reset();
}
}
#endif
