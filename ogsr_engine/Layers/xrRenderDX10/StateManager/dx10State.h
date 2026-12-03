#pragma once

class SimulatorStates;
#ifdef OGSR_ENABLE_EXPERIMENTAL_DX12_GAME_BRIDGE
namespace gamepass12 { struct State; }
#endif

#include "dx10SamplerStateCache.h"

class dx10State
{
    //	Public interface
public:
    dx10State(); //	These have to be private bu xr_new/xr_delete don't support this
    ~dx10State();

    static dx10State* Create(SimulatorStates& state_code);

    //	DX9 unified interface
    HRESULT Apply(CBackend& cmd_list) const;
    void Release();

    //	DX10 specific
    void UpdateStencilRef(UINT Ref) { m_uiStencilRef = Ref; }
    void UpdateAlphaRef(UINT Ref) { m_uiAlphaRef = Ref; }
#ifdef OGSR_ENABLE_EXPERIMENTAL_DX12_GAME_BRIDGE
    bool ReadNativePassState(gamepass12::State& result) const noexcept;
    bool ReadNativePassState(u32 pixelSampler, bool ui, gamepass12::State& result) const noexcept;
    bool HasNativeColorBlend() const noexcept;
#endif

    //	User restricted interface
private:
    typedef dx10SamplerStateCache::HArray tSamplerHArray;

private:
    static void InitSamplers(tSamplerHArray& SamplerArray, SimulatorStates& state_code, int iBaseSamplerIndex);

private:
    //	All states are supposed to live along all application lifetime
    ID3DRasterizerState* m_pRasterizerState; //	Weak link
    ID3DDepthStencilState* m_pDepthStencilState; //	Weak link
    ID3DBlendState* m_pBlendState; //	Weak link

    tSamplerHArray m_VSSamplers;
    tSamplerHArray m_PSSamplers;
    tSamplerHArray m_GSSamplers;
    tSamplerHArray m_CSSamplers;
    tSamplerHArray m_HSSamplers;
    tSamplerHArray m_DSSamplers;

    UINT m_uiStencilRef;
    UINT m_uiAlphaRef;

    //	Private data
private:
};
