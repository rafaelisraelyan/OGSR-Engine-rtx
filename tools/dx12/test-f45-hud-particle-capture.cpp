#include "GameDx12HudParticleCapture.h"
#include "GameDx12ParticleMaterials.h"

#include <cassert>
#include <iostream>
#include <limits>

using namespace gameparticle12;

int main()
{
    gameorder12::Frame world{11, 22, 33, 44};
    HudParticleView view{world, {1.001f, -0.01f, 1.0f, 0}};
    view.identity.domain = gameorder12::Domain::Hud;
    view.identity.viewProjection = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1.001f, 1, 0, 0, -0.01f, 0};

    Snapshot hud;
    hud.session = world.session;
    hud.epoch = world.epoch;
    hud.frame = world.frame;
    hud.mode = CaptureMode::Submitted;
    hud.emitters = {{"first_muzzle", "particle/particle", "fx\\muzzle", 0, Cull::None, 0, 1},
        {"second_muzzle", "particle/particle", "fx\\muzzle", 0, Cull::CCW, 1, 1}};
    hud.quads.resize(2);
    hud.quads[0][0] = {3, 4, 5, 0x12345678u, 0.5f, 0.25f};
    hud.quads[1][0] = {6, 7, 8, 0x87654321u, 0.25f, 0.5f};

    assert(MatchesHudParticleView(view, hud, world));
    auto bad = view;
    bad.identity.domain = gameorder12::Domain::World;
    assert(!MatchesHudParticleView(bad, hud, world));
    for (const auto field : {&gameorder12::Frame::session, &gameorder12::Frame::epoch,
        &gameorder12::Frame::frame, &gameorder12::Frame::scene})
    {
        bad = view;
        ++(bad.identity.*field);
        assert(!MatchesHudParticleView(bad, hud, world));
    }
    auto wrongWorld = world;
    wrongWorld.domain = gameorder12::Domain::Hud;
    assert(!MatchesHudParticleView(view, hud, wrongWorld));
    bad = view;
    bad.identity.viewProjection = {};
    assert(!MatchesHudParticleView(bad, hud, world));
    bad = view;
    bad.projectionDepth[0] = (std::numeric_limits<float>::infinity)();
    assert(!MatchesHudParticleView(bad, hud, world));
    bad = view;
    bad.projectionDepth[2] = 0;
    assert(!MatchesHudParticleView(bad, hud, world));
    hud.mode = CaptureMode::Native;
    assert(!MatchesHudParticleView(view, hud, world));
    hud.mode = CaptureMode::Submitted;

    Prepared geometry;
    std::array<uint8_t, 2> valid{};
    ClassifyRange(hud.quads, valid, 0, 2);
    assert(BuildPackets(hud, hud.session, hud.epoch, valid, geometry));
    assert(geometry.vertices[0] == hud.quads[0][0] && geometry.vertices[4] == hud.quads[1][0]);
    MaterialInventory selected;
    assert(BuildIndexedMaterialInventory(hud, [](size_t index, const std::string&, ClassicMaterialSource& source)
    {
        source = {index == 0 ? 2u : 5u, 1, true, index != 0};
        return true;
    }, selected));
    DrawPlan draws;
    assert(BuildDecodedDrawPlan(geometry, selected, std::array<uint8_t, 1>{1}, draws));
    assert(draws.batches.size() == 2);
    assert(draws.batches[0].emitter == 0 && draws.batches[0].firstIndex == 0 && draws.batches[0].blendId == 2);
    assert(draws.batches[1].emitter == 1 && draws.batches[1].firstIndex == 6 && draws.batches[1].blendId == 5);
    ++geometry.frame;
    assert(!BuildDecodedDrawPlan(geometry, selected, std::array<uint8_t, 1>{1}, draws));

    std::cout << "PASS HUD2 projection and frame identity, two emitter packets, selected blend and stale generation rejection\n";
}
