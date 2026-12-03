#include "GameDx12UiCommands.h"
#include "GameDx12UiFrameMode.h"
#include <cassert>
#include <iostream>
using namespace gameui12;

static void CheckFrameModes()
{
    FrameConditions state{.active = true, .menu = true};
    const auto check = [&](FrameMode mode, bool scene, bool levelUi)
    {
        const auto route = SelectFrameRoute(state);
        assert(route.mode == mode && route.recordScene == scene && DrawLevelUi(route.mode) == levelUi);
    };

    check(FrameMode::StartupMenu, false, false);
    state.loadingScreen = true;
    state.precache = true;
    check(FrameMode::Loading, false, false);
    state.readyLevel = true;
    state.sceneAvailable = true;
    check(FrameMode::Loading, false, false);
    state.loadingScreen = false;
    check(FrameMode::Precache, false, false);
    state.precache = false;
    state.menu = false;
    check(FrameMode::Gameplay, true, true);
    state.paused = true;
    check(FrameMode::PausedOverlay, true, true);
    state.paused = false;
    state.menu = true;
    check(FrameMode::PausedOverlay, true, true);
    state.sceneAvailable = false;
    check(FrameMode::PausedOverlay, false, true);
    state.menu = false;
    check(FrameMode::Gameplay, false, true);
    state.menu = true;
    state.readyLevel = false;
    check(FrameMode::StartupMenu, false, false);
    state.active = false;
    state.loadingScreen = true;
    check(FrameMode::Inactive, false, false);
}

int main()
{
    CheckFrameModes();
    Frame f; f.deviceEpoch = 1; f.serial = 2; f.width = 2560; f.height = 1080;
    State s; s.material = {4, 9};
    std::array<Vertex, 7> v{};
    assert(Append(f, s, Primitive::TriStrip, std::span(v).first(2)) == AppendResult::Empty);
    assert(Append(f, s, Primitive::LineStrip, std::span(v).first(1)) == AppendResult::Empty);
    assert(Append(f, s, Primitive::TriList, v) == AppendResult::Added);
    assert(f.draws[0].vertexCount == 6);
    s.scissorEnabled = true; s.scissor = {-20, -10, 200, 100};
    assert(ClipRect(s, f.width, f.height).left == 0);
    assert(Append(f, s, Primitive::LineList, v) == AppendResult::Added);
    assert(f.draws[1].firstVertex == 6 && f.draws[1].state.scissor.left == -20);
    s.scissor = {400, 0, 300, 100};
    assert(Append(f, s, Primitive::TriStrip, v) == AppendResult::Empty);
    s.scissorEnabled = false; s.domain = Domain::World; s.depthTest = true;
    s.transform[12] = 5;
    assert(Append(f, s, Primitive::TriStrip, v) == AppendResult::Added);
    assert(f.draws[2].state.transform[12] == 5 && f.draws[2].state.depthTest);
    s.transform[12] = 0; s.domain = Domain::Screen; s.depthTest = false;
    v[0].x = std::numeric_limits<float>::infinity();
    assert(Append(f, s, Primitive::TriList, v) == AppendResult::Invalid);
    v[0].x = 0;
    for (uint32_t i = 0; i < 100000; ++i)
    {
        s.material = {uint64_t(i) + 1, 9};
        assert(Append(f, s, Primitive::TriList, v) == AppendResult::Added);
    }
    assert(f.draws.size() == 100003 && f.vertices.size() == 600019);
    assert(Validate(f, 1, 2) && !Validate(f, 2, 2));
    assert(f.draws.back().state.material.id == 100000);
    ++f.draws.back().firstVertex; assert(!Validate(f, 1, 2)); --f.draws.back().firstVertex;
    f.draws.back().primitive = static_cast<Primitive>(99); assert(!Validate(f, 1, 2));
    Frame untextured{.deviceEpoch = 1, .serial = 3, .width = 2560, .height = 1570};
    State solid;
    assert(Append(untextured, solid, Primitive::LineList, v) == AppendResult::Invalid);
    solid.textured = false;
    solid.domain = Domain::World;
    assert(Append(untextured, solid, Primitive::LineList, v) == AppendResult::Invalid);
    solid.domain = Domain::Screen;
    solid.material = {4, 9};
    assert(Append(untextured, solid, Primitive::LineList, v) == AppendResult::Invalid);
    solid.material = {};
    v[0] = {1280.5f, 784.5f, 0.f, 0x7f19aeED, 0.f, 0.f};
    assert(Append(untextured, solid, Primitive::LineList, v) == AppendResult::Added);
    assert(Append(untextured, solid, Primitive::LineStrip, v) == AppendResult::Added);
    assert(Append(untextured, solid, Primitive::TriList, v) == AppendResult::Added);
    assert(Validate(untextured, 1, 3) && untextured.draws[0].vertexCount == 6);
    assert(untextured.vertices[0].argb == v[0].argb && untextured.vertices[0].x == v[0].x);
    std::cout << "PASS: native frame modes, 100003 ordered draws, 600019 vertices, state, clipping, identity and malformed inputs\n";
}
