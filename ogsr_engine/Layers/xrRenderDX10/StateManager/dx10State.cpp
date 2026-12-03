#include "stdafx.h"
#include "dx10State.h"

//#include "dx10RSManager.h"
#include "dx10StateCache.h"

#ifdef OGSR_ENABLE_EXPERIMENTAL_DX12_GAME_BRIDGE
#include "../../../xr_3da/GameDx12SelectedPass.h"

bool dx10State::HasNativeColorBlend() const noexcept
{
    D3D11_BLEND_DESC blend{};
    if (m_pBlendState)
        m_pBlendState->GetDesc(&blend);
    return blend.RenderTarget[0].BlendEnable != FALSE;
}

bool dx10State::ReadNativePassState(gamepass12::State& result) const noexcept
{
    if (!m_pRasterizerState || !m_pDepthStencilState || !m_pBlendState)
        return false;
    m_pRasterizerState->GetDesc(&result.raster);
    m_pDepthStencilState->GetDesc(&result.depth);
    m_pBlendState->GetDesc(&result.blend);
    result.alphaReference = m_uiAlphaRef;
    result.stencilReference = m_uiStencilRef;
    return true;
}

bool dx10State::ReadNativePassState(u32 pixelSampler, bool ui, gamepass12::State& result) const noexcept
{
    return pixelSampler < m_PSSamplers.size() &&
        SSManager.ReadNormalSampler(m_PSSamplers[pixelSampler], ui, result.sampler) &&
        ReadNativePassState(result);
}

bool gamepass12::ReadUntextured(const SPass& selected, State& result)
{
    if (!selected.state || !selected.state->state || (selected.T && !selected.T->empty()))
        return false;
    if (selected.constants)
        for (const auto& binding : selected.constants->table)
            if (binding->type == RC_sampler || binding->type == RC_dx10texture || binding->type == RC_dx11UAV)
                return false;
    return selected.state->state->ReadNativePassState(result);
}

bool gamepass12::Read(const SPass& selected, const char* samplerName, bool ui, State& result, const char*& texture,
    CTexture** textureOwner, const char* textureBinding)
{
    texture = nullptr;
    if (textureOwner)
        *textureOwner = nullptr;
    if (!selected.constants || !selected.T || !selected.state || !selected.state->state)
        return false;
    const auto resource = selected.constants->get(textureBinding);
    const auto sampler = selected.constants->get(samplerName);
    if (!resource || resource->type != RC_dx10texture || resource->samp.index >= D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT ||
        !sampler || sampler->type != RC_sampler || sampler->samp.index >= D3D11_COMMONSHADER_SAMPLER_SLOT_COUNT ||
        !selected.state->state->ReadNativePassState(sampler->samp.index, ui, result))
        return false;
    for (const auto& [slot, binding] : *selected.T)
        if (slot == resource->samp.index && binding)
        {
            texture = binding->GetName();
            if (textureOwner)
                *textureOwner = binding._get();
            break;
        }
    return texture && *texture;
}
#endif

dx10State::dx10State() : m_pRasterizerState(nullptr), m_pDepthStencilState(nullptr), m_pBlendState(nullptr), m_uiStencilRef(UINT(-1)), m_uiAlphaRef(0) {}

dx10State::~dx10State()
{
    //	m_pRasterizerState is a weak link
    //	m_pDepthStencilState is a weak link
    //	m_pBlendState is a weak link
}

dx10State* dx10State::Create(SimulatorStates& state_code)
{
    dx10State* pState = xr_new<dx10State>();

    state_code.UpdateState(*pState);

    pState->m_pRasterizerState = RSManager.GetState(state_code);
    pState->m_pDepthStencilState = DSSManager.GetState(state_code);
    pState->m_pBlendState = BSManager.GetState(state_code);
    // ID3DxxDevice::CreateSamplerState

    //	Create samplers here
    {
        InitSamplers(pState->m_VSSamplers, state_code, CTexture::rstVertex);
        InitSamplers(pState->m_PSSamplers, state_code, CTexture::rstPixel);
        InitSamplers(pState->m_GSSamplers, state_code, CTexture::rstGeometry);
        InitSamplers(pState->m_HSSamplers, state_code, CTexture::rstHull);
        InitSamplers(pState->m_DSSamplers, state_code, CTexture::rstDomain);
        InitSamplers(pState->m_CSSamplers, state_code, CTexture::rstCompute);
    }

    return pState;
}

HRESULT dx10State::Apply(CBackend& cmd_list) const
{
    const auto context_id = cmd_list.context_id;

    VERIFY(m_pRasterizerState);
    cmd_list.StateManager.SetRasterizerState(m_pRasterizerState);
    VERIFY(m_pDepthStencilState);
    cmd_list.StateManager.SetDepthStencilState(m_pDepthStencilState);
    if (m_uiStencilRef != static_cast<UINT>(-1))
        cmd_list.StateManager.SetStencilRef(m_uiStencilRef);
    VERIFY(m_pBlendState);
    cmd_list.StateManager.SetBlendState(m_pBlendState);
    cmd_list.StateManager.SetAlphaRef(m_uiAlphaRef);

    // HACK to get current phase
    auto& dsgraph = RImplementation.get_context(context_id);
    const bool smap = dsgraph.phase != CRender::PHASE_NORMAL;

    SSManager.VSApplySamplers(context_id, m_VSSamplers, smap);
    SSManager.PSApplySamplers(context_id, m_PSSamplers, smap);
    SSManager.GSApplySamplers(context_id, m_GSSamplers, smap);
    SSManager.HSApplySamplers(context_id, m_HSSamplers, smap);
    SSManager.DSApplySamplers(context_id, m_DSSamplers, smap);
    SSManager.CSApplySamplers(context_id, m_CSSamplers, smap);

    return S_OK;
}

void dx10State::Release()
{
    dx10State* pState = this;
    xr_delete(pState);
}

void dx10State::InitSamplers(tSamplerHArray& SamplerArray, SimulatorStates& state_code, int iBaseSamplerIndex)
{
    D3D_SAMPLER_DESC descArray[D3D_COMMONSHADER_SAMPLER_SLOT_COUNT];
    bool SamplerUsed[D3D_COMMONSHADER_SAMPLER_SLOT_COUNT];

    for (int i = 0; i < D3D_COMMONSHADER_SAMPLER_SLOT_COUNT; ++i)
    {
        SamplerUsed[i] = false;
        dx10StateUtils::ResetDescription(descArray[i]);
    }

    state_code.UpdateDesc(descArray, SamplerUsed, iBaseSamplerIndex);

    int iMaxSampler = D3D_COMMONSHADER_SAMPLER_SLOT_COUNT - 1;
    for (; iMaxSampler > -1; --iMaxSampler)
    {
        if (SamplerUsed[iMaxSampler])
            break;
    }

    if (iMaxSampler > -1)
    {
        SamplerArray.reserve(iMaxSampler + 1);
        for (int i = 0; i <= iMaxSampler; ++i)
        {
            if (SamplerUsed[i])
                SamplerArray.push_back(SSManager.GetStateHandle(descArray[i]));
            else
                SamplerArray.push_back(u32(dx10SamplerStateCache::hInvalidHandle));
        }
    }
}
