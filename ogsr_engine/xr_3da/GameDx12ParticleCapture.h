#pragma once
#include "GameDx12ParticlePackets.h"

class IRenderVisual;

// XR_3DA links the R4 static library. No change to render interfaces or
// vtables. Call only on the game owner before seqFrameMT. Visibility uses
// the same output viewport projection as the Native scene recorder.
namespace PS
{
void CaptureNativeParticleRoots(std::span<IRenderVisual* const> roots, gameparticle12::Snapshot& snapshot);
}

// Read-only owner-thread adapter to the R4 blender library. Returns false for
// unknown, Lua-overridden or non-classic particle shaders.
#ifdef OGSR_ENABLE_EXPERIMENTAL_DX12_GAME_BRIDGE
namespace gameparticle12
{
struct WorldSubmissions;
struct SelectedDraw;
struct HudCapture;

enum class Admission : uint8_t
{
    Ready, Empty, Disabled, FirstFrameAfterReset, Renderer, Spatial, Level, Persistent,
    Frame, Identity, Domain, Viewport, SceneSkipped, Camera, MalformedGroup, SelectedCount, Count
};

struct CaptureViewport
{
    uint32_t width = 0, height = 0;
    float horizontalScale = 1.0f;
    std::array<float, 16> worldViewProjection{};

    static float HorizontalScale(uint32_t sourceWidth, uint32_t sourceHeight,
        uint32_t targetWidth, uint32_t targetHeight) noexcept
    {
        if (!sourceWidth || !sourceHeight || !targetWidth || !targetHeight)
            return 0.0f;
        if (uint64_t(sourceWidth) * targetHeight == uint64_t(sourceHeight) * targetWidth)
            return 1.0f;
        return (static_cast<float>(sourceWidth) / sourceHeight) /
            (static_cast<float>(targetWidth) / targetHeight);
    }

    bool Matches(uint32_t sourceWidth, uint32_t sourceHeight, const float (&original)[4][4]) const noexcept
    {
        if (!width || !height || !sourceWidth || !sourceHeight ||
            horizontalScale != HorizontalScale(sourceWidth, sourceHeight, width, height))
            return false;
        for (size_t i = 0; i < worldViewProjection.size(); ++i)
        {
            const float expected = i % 4 == 0 ? original[i / 4][0] * horizontalScale : original[i / 4][i % 4];
            if (!std::isfinite(expected) || worldViewProjection[i] != expected)
                return false;
        }
        return true;
    }
};
}

bool GameDx12UseR4ParticleSubmissions() noexcept;
gameparticle12::Admission GameDx12CaptureR4ParticleSubmissions(gameparticle12::Snapshot& snapshot,
    gameparticle12::WorldSubmissions& source, gameparticle12::HudCapture* hud,
    const gameparticle12::CaptureViewport& viewport, bool captureParticles);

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

enum class DistortionParticle { Ready, Hud, Empty, Unsupported };
DistortionParticle CaptureNativeDistortionParticle(IRenderVisual& visual, gameparticle12::Snapshot& output,
    const char* selectedTexture, gameparticle12::Cull& cull);
}

bool GameDx12ReadR4ClassicParticleSource(const char* name, uint32_t& blendId,
    uint32_t& priority, bool& clampTexture, bool& strictSorting);
#endif
