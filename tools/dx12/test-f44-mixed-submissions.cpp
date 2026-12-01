#include "GameDx12SubmissionOrder.h"

#include <cstdio>

int main()
{
    using namespace gameorder12;
    const auto draw = [](Phase phase, uint64_t ordinal, uint32_t visual, uint32_t instance, float distance = 0)
    {
        Draw result;
        result.phase = phase;
        result.priorityGroup = 1;
        result.ordinal = ordinal;
        result.pass = 3;
        result.levelVisualId = visual;
        result.instance = instance;
        result.part = 7;
        result.squaredDistance = distance;
        result.placement[12] = static_cast<float>(instance);
        return result;
    };
    const std::array selected{
        SelectedSurface{draw(Phase::ForwardStatic, 24, 109, 0), Surface::Water, "water"},
        SelectedSurface{draw(Phase::ForwardStrict, 91, 401, 0, 150), Surface::Glass, "glass"}};
    const std::array native{
        NativeSurface{401, Surface::Glass, "glass", 5},
        NativeSurface{109, Surface::Water, "water", 8}};
    const std::array particles{
        ParticleRange{draw(Phase::ForwardDynamic, 43, UINT32_MAX, 1), 0, 2},
        ParticleRange{draw(Phase::ForwardStrict, 88, UINT32_MAX, 1, 150), 2, 1},
        ParticleRange{draw(Phase::ForwardStrict, 92, UINT32_MAX, 2, 150), 3, 3}};
    std::vector<Step> result;
    if (!Build(selected, native, particles, result) || result.size() != 5)
        return 1;
    const std::array<std::pair<bool, size_t>, 5> expected{{{false, 8}, {true, 0},
        {true, 2}, {false, 5}, {true, 3}}};
    for (size_t i = 0; i < result.size(); ++i)
        if (std::pair{result[i].particles, result[i].first} != expected[i])
            return 2;
    if (result.back().draw.instance != 2 || result.back().draw.placement[12] != 2 || result.back().count != 3)
        return 3;

    auto wrong = native;
    wrong[0].image = "unselected";
    if (Build(selected, wrong, particles, result) || !result.empty())
        return 4;
    wrong = native;
    wrong[0].visualId = wrong[1].visualId;
    if (Build(selected, wrong, particles, result) || Build(selected, {}, particles, result))
        return 5;
    auto invalidOrder = particles;
    invalidOrder[2].draw.squaredDistance = 151;
    if (Build(selected, native, invalidOrder, result))
        return 6;
    invalidOrder = particles;
    invalidOrder[2].draw.ordinal = selected[1].draw.ordinal;
    if (Build(selected, native, invalidOrder, result))
        return 7;
    if (!Build({}, {}, {}, result) || !result.empty())
        return 8;
    std::puts("PASS selected static/material identity, forward phases, squared-distance/ties, repeated placements, empty/invalid");
}
