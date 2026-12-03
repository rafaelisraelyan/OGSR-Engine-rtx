#pragma once
#include "GameDx12ParticlePackets.h"

class IRenderVisual;

// XR_3DA links the R4 static library. No change to render interfaces or
// vtables. Call only on the game owner before seqFrameMT, with the original
// camera basis; no live particle pointer may escape this call.
namespace PS
{
void CaptureNativeParticleRoots(std::span<IRenderVisual* const> roots, gameparticle12::Snapshot& snapshot);
}

// Read-only owner-thread adapter to the R4 blender library. Returns false for
// unknown, Lua-overridden or non-classic particle shaders.
#ifdef OGSR_ENABLE_EXPERIMENTAL_DX12_GAME_BRIDGE
namespace gameparticle12 { struct WorldSubmissions; struct SelectedDraw; struct HudCapture; }
bool GameDx12UseR4ParticleSubmissions() noexcept;
bool GameDx12CaptureR4ParticleSubmissions(gameparticle12::Snapshot& snapshot, gameparticle12::WorldSubmissions& source,
    gameparticle12::HudCapture* hud, uint32_t width, uint32_t height);

namespace PS
{
// Заимствования существуют только во время owner capture до graph.reset().
struct OwnerParticleDraw
{
    IRenderVisual* visual;
    const char* texture;
    const gameparticle12::SelectedDraw* selected;
};
void CaptureNativeParticleDraws(std::span<const OwnerParticleDraw> draws, gameparticle12::Snapshot& snapshot,
    gameparticle12::WorldSubmissions& source, gameparticle12::HudCapture* hud);
// Активный путь защищает от цикла группы. Повторные дочерние submission
// передаются в граф, где применяется исходная политика конкретного pass.
bool VisitNativeParticleGroup(IRenderVisual* group, void* context, void (*leaf)(void*, IRenderVisual*));
}

bool GameDx12ReadR4ClassicParticleSource(const char* name, uint32_t& blendId,
    uint32_t& priority, bool& clampTexture, bool& strictSorting);
#endif
