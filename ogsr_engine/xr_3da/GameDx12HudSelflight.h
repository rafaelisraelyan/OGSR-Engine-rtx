#pragma once

#include "GameDx12HudEmissive.h"

#include <d3d12.h>
#include <wrl/client.h>
#include <algorithm>
#include <utility>
#include <vector>
#ifdef TRACY_ENABLE
#include <tracy/Tracy.hpp>
#endif

namespace gamehud12
{
constexpr uint32_t kSelflightMaterial = 262144u;

inline constexpr const char* kHudSelflightMathHlsl = R"(
float3 DecodeHudSelflight(float3 encoded)
{
    // R4 accum_emissivel: преобразование после фильтрации UNORM.
    return pow(max(encoded, 0.0f), 2.2f);
}

float3 ComposeHudSelflight(float3 nativeLit, float3 sourceLinear, float accumulatorAlpha)
{
    // У выбранного материала оба прохода используют тот же s_base и sampler.
    return nativeLit + sourceLinear + accumulatorAlpha * sourceLinear;
}
)";

struct SelflightPipelineKey
{
    gamepass12::Sampler sampler;
    D3D12_CULL_MODE cull = D3D12_CULL_MODE_BACK;
    D3D12_COMPARISON_FUNC depth = D3D12_COMPARISON_FUNC_LESS_EQUAL;
    bool counterClockwise = false;
    bool depthClip = true;
    bool contact = false;
    bool coverage = false;
    bool operator==(const SelflightPipelineKey&) const = default;
};

inline bool ResolveEmissivePipelineKey(const gamepass12::State& normal, const gamepass12::State& special,
    bool contact, SelflightPipelineKey& key, const char** rejection = nullptr) noexcept
{
    const auto reject = [rejection](const char* reason)
    {
        if (rejection)
            *rejection = reason;
        return false;
    };
    if (rejection)
        *rejection = nullptr;
    // Native D32 воспроизводит одно покрытие для строго выбранной пары.
    // Несовпадающие draw states требуют отдельного двухпроходного consumer.
    const auto normalColor = [](const gamepass12::State& pass)
    {
        return !pass.blend.AlphaToCoverageEnable && !pass.blend.IndependentBlendEnable &&
            !pass.blend.RenderTarget[0].BlendEnable &&
            pass.blend.RenderTarget[0].RenderTargetWriteMask == D3D11_COLOR_WRITE_ENABLE_ALL &&
            pass.alphaReference == 0;
    };
    const auto compatibleRaster = [](const D3D11_RASTERIZER_DESC& desc)
    {
        return desc.FillMode == D3D11_FILL_SOLID &&
            desc.CullMode >= D3D11_CULL_NONE && desc.CullMode <= D3D11_CULL_BACK &&
            !desc.DepthBias && desc.DepthBiasClamp == 0 && desc.SlopeScaledDepthBias == 0 &&
            !desc.ScissorEnable && !desc.MultisampleEnable && !desc.AntialiasedLineEnable;
    };
    if (!normalColor(normal) || !normalColor(special))
        return reject("pass_blend");
    if (!compatibleRaster(normal.raster) || !compatibleRaster(special.raster) ||
        normal.raster.CullMode != special.raster.CullMode ||
        normal.raster.FrontCounterClockwise != special.raster.FrontCounterClockwise ||
        normal.raster.DepthClipEnable != special.raster.DepthClipEnable)
        return reject("pass_raster");
    if (!normal.depth.DepthEnable || normal.depth.DepthWriteMask != D3D11_DEPTH_WRITE_MASK_ALL ||
        (normal.depth.DepthFunc != D3D11_COMPARISON_LESS && normal.depth.DepthFunc != D3D11_COMPARISON_LESS_EQUAL) ||
        !special.depth.DepthEnable || special.depth.DepthWriteMask != D3D11_DEPTH_WRITE_MASK_ZERO ||
        special.depth.DepthFunc != D3D11_COMPARISON_LESS_EQUAL)
        return reject("pass_depth");

    const auto normalStencil = [](const D3D11_DEPTH_STENCILOP_DESC& face)
    {
        return face.StencilFunc == D3D11_COMPARISON_ALWAYS && face.StencilPassOp == D3D11_STENCIL_OP_REPLACE &&
            face.StencilFailOp == D3D11_STENCIL_OP_KEEP && face.StencilDepthFailOp == D3D11_STENCIL_OP_KEEP;
    };
    if (!normal.depth.StencilEnable || normal.stencilReference != 1 ||
        normal.depth.StencilReadMask != 255 || normal.depth.StencilWriteMask != 127 ||
        !normalStencil(normal.depth.FrontFace) || !normalStencil(normal.depth.BackFace))
        return reject("normal_stencil");

    // models\\selflightl l_special оставляет исходный D3D11 stencil в ALWAYS/KEEP.
    // Это состояние не фильтрует пиксели и ничего не записывает.
    const auto noStencilEffect = [](const D3D11_DEPTH_STENCILOP_DESC& face)
    {
        return face.StencilFunc == D3D11_COMPARISON_ALWAYS && face.StencilPassOp == D3D11_STENCIL_OP_KEEP &&
            face.StencilFailOp == D3D11_STENCIL_OP_KEEP && face.StencilDepthFailOp == D3D11_STENCIL_OP_KEEP;
    };
    if (special.depth.StencilEnable &&
        (!noStencilEffect(special.depth.FrontFace) || !noStencilEffect(special.depth.BackFace)))
        return reject("special_stencil");
    gamepass12::Sampler sampler, specialSampler;
    if (!gamepass12::ConvertSampler(normal.sampler, sampler) ||
        !gamepass12::ConvertSampler(special.sampler, specialSampler) || sampler != specialSampler)
        return reject("pass_sampler");
    key = {sampler, static_cast<D3D12_CULL_MODE>(normal.raster.CullMode),
        static_cast<D3D12_COMPARISON_FUNC>(normal.depth.DepthFunc), normal.raster.FrontCounterClockwise != 0,
        normal.raster.DepthClipEnable != 0, contact};
    return true;
}

inline bool ResolveSelflightPipelineKey(const EmissiveSource& source, bool contact, SelflightPipelineKey& key,
    const char** rejection = nullptr) noexcept
{
    if (source.family != EmissiveFamily::Selflight)
    {
        if (rejection)
            *rejection = "pass_family";
        return false;
    }
    return ResolveEmissivePipelineKey(source.normal.state, source.special.state, contact, key, rejection);
}

class SelflightPipelineCache
{
    using Blob = Microsoft::WRL::ComPtr<ID3DBlob>;
    using Root = Microsoft::WRL::ComPtr<ID3D12RootSignature>;
    using Pso = Microsoft::WRL::ComPtr<ID3D12PipelineState>;

public:
    struct Binding
    {
        ID3D12RootSignature* root = nullptr;
        ID3D12PipelineState* pipeline = nullptr;
    };

    void Configure(const D3D12_GRAPHICS_PIPELINE_STATE_DESC& blueprint, ID3DBlob& serialized,
        ID3DBlob& vertex, ID3DBlob& pixel, ID3DBlob* contact = nullptr, ID3DBlob* coverage = nullptr)
    {
        m_blueprint = blueprint;
        m_serialized = &serialized;
        m_vertex = &vertex;
        m_pixel = &pixel;
        m_contact = contact;
        m_coverage = coverage;
        m_rejected.clear();
    }

    Binding Find(ID3D12Device& device, const SelflightPipelineKey& key)
    {
        return Find(device, key, [](CreateStage, auto&& create) { return create(); });
    }

    bool Prewarm(ID3D12Device& device, const SelflightPipelineKey& key, bool contact)
    {
        const auto ready = [](Binding binding) { return binding.root && binding.pipeline; };
        if (key.contact || key.coverage || !ready(Find(device, key)))
            return false;
        if (!contact)
            return true;

        auto coverage = key;
        coverage.coverage = true;
        auto shaded = key;
        shaded.contact = true;
        const bool coverageReady = ready(Find(device, coverage));
        return ready(Find(device, shaded)) && coverageReady;
    }

    void Reset() noexcept
    {
        m_entries.clear();
        m_rejected.clear();
        m_serialized.Reset();
        m_vertex.Reset();
        m_pixel.Reset();
        m_contact.Reset();
        m_coverage.Reset();
        m_blueprint = {};
    }

    void Quarantine() noexcept
    {
        for (auto& entry : m_entries)
        {
            entry.pipeline.Detach();
            entry.root.Detach();
        }
        Reset();
    }

private:
    friend struct SelflightPipelineCacheTestAccess;

    enum class CreateStage { Deserialize, Serialize, Root, Pipeline };

    struct Entry
    {
        SelflightPipelineKey key;
        Root root;
        Pso pipeline;
    };

    template <class Create>
    Binding Find(ID3D12Device& device, const SelflightPipelineKey& key, const Create& create)
    {
        auto* ps = (key.coverage ? m_coverage : key.contact ? m_contact : m_pixel).Get();
        if (!m_serialized || !m_vertex || !ps || (key.contact && key.coverage))
            return {};
        const auto found = std::find_if(m_entries.begin(), m_entries.end(),
            [&](const Entry& entry) { return entry.key == key; });
        if (found != m_entries.end())
            return {found->root.Get(), found->pipeline.Get()};
        if (std::find(m_rejected.begin(), m_rejected.end(), key) != m_rejected.end())
            return {};

#ifdef TRACY_ENABLE
        ZoneScopedN("DX12 HUD selflight PSO cache miss");
#endif
        const auto check = [&](HRESULT result)
        {
            // Состояние ключа и конфигурация неизменны. Остальные ошибки допускают повтор.
            if (result == E_INVALIDARG || result == DXGI_ERROR_UNSUPPORTED)
                m_rejected.push_back(key);
            return SUCCEEDED(result);
        };
        Entry entry{key, {}, {}};
        // Десериализованный layout тот же. Root отличается только static sampler.
        const auto sameSampler = std::find_if(m_entries.begin(), m_entries.end(),
            [&](const Entry& cached) { return cached.key.sampler == key.sampler; });
        if (sameSampler != m_entries.end())
            entry.root = sameSampler->root;
        else
        {
            Microsoft::WRL::ComPtr<ID3D12RootSignatureDeserializer> deserializer;
            if (!check(create(CreateStage::Deserialize, [&]
            {
                return D3D12CreateRootSignatureDeserializer(m_serialized->GetBufferPointer(),
                    m_serialized->GetBufferSize(), IID_PPV_ARGS(deserializer.GetAddressOf()));
            })))
                return {};
            auto desc = *deserializer->GetRootSignatureDesc();
            if (!desc.NumStaticSamplers)
            {
                m_rejected.push_back(key);
                return {};
            }
            std::vector<D3D12_STATIC_SAMPLER_DESC> samplers(desc.pStaticSamplers,
                desc.pStaticSamplers + desc.NumStaticSamplers);
            const auto base = std::find_if(samplers.begin(), samplers.end(),
                [](const auto& sampler) { return sampler.ShaderRegister == 0 && sampler.RegisterSpace == 0; });
            if (base == samplers.end())
            {
                m_rejected.push_back(key);
                return {};
            }
            *base = key.sampler.Static();
            desc.pStaticSamplers = samplers.data();

            Blob signature;
            if (!check(create(CreateStage::Serialize, [&]
            {
                return D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, signature.GetAddressOf(), nullptr);
            })) || !check(create(CreateStage::Root, [&]
            {
                return device.CreateRootSignature(0, signature->GetBufferPointer(), signature->GetBufferSize(),
                    IID_PPV_ARGS(entry.root.GetAddressOf()));
            })))
                return {};
        }

        auto pso = m_blueprint;
        pso.pRootSignature = entry.root.Get();
        pso.VS = {m_vertex->GetBufferPointer(), m_vertex->GetBufferSize()};
        pso.PS = {ps->GetBufferPointer(), ps->GetBufferSize()};
        pso.RasterizerState.CullMode = key.cull;
        pso.RasterizerState.FrontCounterClockwise = key.counterClockwise;
        pso.RasterizerState.DepthClipEnable = key.depthClip;
        pso.DepthStencilState.DepthFunc = key.depth;
        if (key.coverage)
        {
            pso.NumRenderTargets = 0;
            pso.RTVFormats[0] = DXGI_FORMAT_UNKNOWN;
        }
        if (!check(create(CreateStage::Pipeline, [&]
        {
#ifdef TRACY_ENABLE
            ZoneScopedN("DX12 HUD selflight PSO create");
#endif
            return device.CreateGraphicsPipelineState(&pso, IID_PPV_ARGS(entry.pipeline.GetAddressOf()));
        })))
            return {};
        m_entries.push_back(std::move(entry));
        return {m_entries.back().root.Get(), m_entries.back().pipeline.Get()};
    }

    D3D12_GRAPHICS_PIPELINE_STATE_DESC m_blueprint{};
    Blob m_serialized, m_vertex, m_pixel, m_contact, m_coverage;
    std::vector<Entry> m_entries;
    std::vector<SelflightPipelineKey> m_rejected;
};
}
