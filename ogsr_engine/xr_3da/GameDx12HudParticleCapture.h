#pragma once

#include "GameDx12ParticlePackets.h"
#include "GameDx12SubmissionOrder.h"

namespace gameparticle12
{
struct HudParticleView
{
    gameorder12::Frame identity;
    // Коэффициенты clip Z и W исходной HUD2-проекции до remap rmNear.
    std::array<float, 4> projectionDepth{};
};

inline bool MatchesHudParticleView(const HudParticleView& view, const Snapshot& snapshot,
    const gameorder12::Frame& world) noexcept
{
    const auto& hud = view.identity;
    if (hud.domain != gameorder12::Domain::Hud || world.domain != gameorder12::Domain::World ||
        snapshot.mode != CaptureMode::Submitted || !hud.session || !hud.epoch || !hud.scene ||
        hud.session != world.session || hud.epoch != world.epoch || hud.scene != world.scene ||
        hud.frame != world.frame || hud.session != snapshot.session || hud.epoch != snapshot.epoch ||
        hud.frame != snapshot.frame)
        return false;
    const auto finite = [](float value) { return std::isfinite(value); };
    const auto& matrix = hud.viewProjection;
    return view.projectionDepth[2] != 0 &&
        std::ranges::all_of(view.projectionDepth, finite) &&
        std::ranges::all_of(matrix, finite) && (matrix[3] != 0 || matrix[7] != 0 || matrix[11] != 0);
}
}
