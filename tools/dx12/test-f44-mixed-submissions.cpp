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
    const char* coverageFailure = nullptr;
    if (Build(selected, native, std::span(particles).first(2), result,
            &coverageFailure, StaticMembership::Exact, nullptr, 6) ||
        !coverageFailure || std::string_view(coverageFailure) != "particle_batch_coverage" || !result.empty())
        return 21;
    if (!Build(selected, native, particles, result, &coverageFailure, StaticMembership::Exact, nullptr, 6) ||
        coverageFailure || result.size() != 5)
        return 22;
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
    wrong = native;
    wrong[0].placement[12] = 1.0f;
    if (Build(selected, wrong, particles, result) || !result.empty())
        return 9;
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

    Draw progressive = draw(Phase::ForwardDynamic, 62, UINT32_MAX, 2);
    progressive.objectId = 421;
    const std::array windows{gameaux12::IndexWindow{0, 60, 33}, gameaux12::IndexWindow{45, 18, 19},
        gameaux12::IndexWindow{63, 9, 8}};
    std::array progressiveSelected{
        SelectedSurface{progressive, Surface::Glass, "glass", SelectedDynamicSurface{51, 2, {1, windows[1]}}},
        selected[0]};
    std::array progressiveNative{
        NativeSurface{UINT32_MAX, Surface::Glass, "glass", 11, progressive.placement,
            NativeDynamicSurface{{421, 51, 2}, windows, 72, 33}},
        native[1]};
    if (!Build(progressiveSelected, progressiveNative, particles, result) || result.size() != 5 ||
        result[2].first != 11 || result[2].particles || !result[2].indexWindow || *result[2].indexWindow != windows[1])
        return 10;

    const auto rejects = [&](auto change)
    {
        auto wrongSelected = progressiveSelected;
        auto wrongNative = progressiveNative;
        change(wrongSelected[0], wrongNative[0]);
        return !Build(wrongSelected, wrongNative, particles, result) && result.empty();
    };
    if (!rejects([](auto& source, auto&) { ++source.dynamic->objectGeneration; }) ||
        !rejects([](auto& source, auto&) { ++source.dynamic->childOrdinal; }) ||
        !rejects([](auto& source, auto&) { ++source.draw.objectId; }) ||
        !rejects([](auto& source, auto&) { source.draw.placement[12] += 1.0f; }) ||
        !rejects([](auto& source, auto&) { source.draw.passIndex = 1; }) ||
        !rejects([](auto& source, auto&) { source.draw.pass = 0; }) ||
        !rejects([](auto& source, auto&) { source.draw.phase = Phase::ForwardStatic; }))
        return 11;
    if (!rejects([&](auto& source, auto&) { source.dynamic->window.geometry = windows[0]; }) ||
        !rejects([](auto& source, auto&) { ++source.dynamic->window.ordinal; }) ||
        !rejects([](auto&, auto& target) { target.dynamic->indexCapacity = 61; }) ||
        !rejects([](auto&, auto& target) { target.dynamic->vertexCapacity = 18; }) ||
        !rejects([](auto&, auto& target) { target.image = "unselected"; }))
        return 12;

    // У ST нет массива slide windows, но точный полный диапазон проверяется так же.
    progressiveSelected[0].dynamic->window = {0, {0, 72, 33}};
    progressiveNative[0].dynamic->windows = {};
    if (!Build(progressiveSelected, progressiveNative, {}, result) || result.size() != 2 ||
        !result[1].indexWindow || result[1].indexWindow->indexCount != 72)
        return 13;
    progressiveSelected[0].dynamic->window.geometry.indexCount -= 3;
    if (Build(progressiveSelected, progressiveNative, {}, result) || !result.empty())
        return 14;
    const auto r4Visibility = StaticMembership::SelectedVisibility;
    const std::array nativeCandidates{native[0], native[1],
        NativeSurface{7068, Surface::Water, "outside-r4-visibility", 10}};
    if (!Build(selected, nativeCandidates, particles, result, nullptr, r4Visibility) || result.size() != 5 ||
        std::ranges::any_of(result, [](const auto& step) { return !step.particles && step.first == 10; }))
        return 15;
    if (Build(selected, nativeCandidates, particles, result) ||
        Build(selected, std::span(nativeCandidates).subspan(1), particles, result, nullptr, r4Visibility))
        return 16;
    const std::array nativeWithExtraDynamic{native[0], native[1], progressiveNative[0]};
    if (Build(selected, nativeWithExtraDynamic, particles, result, nullptr, r4Visibility) || !result.empty())
        return 17;

    const char* why = nullptr;
    RejectedSurface missing;
    if (Build(selected, std::span(nativeCandidates).subspan(1), particles, result, &why, r4Visibility, &missing) ||
        std::string_view(why) != "selected_to_native_identity" || missing.selected != 1 ||
        missing.native != SIZE_MAX || missing.key != SurfaceKey{UINT32_MAX, 0, 401} || !result.empty())
        return 18;
    if (Build(progressiveSelected, std::span(progressiveNative).subspan(1), particles,
            result, &why, r4Visibility, &missing) ||
        std::string_view(why) != "selected_to_native_identity" || missing.selected != 0 ||
        missing.key != SurfaceKey{421, 51, 2} || !result.empty())
        return 19;
    if (Build(selected, nativeWithExtraDynamic, particles, result, &why, r4Visibility, &missing) ||
        std::string_view(why) != "native_to_selected_identity" || missing.native != 11 ||
        missing.key != SurfaceKey{421, 51, 2})
        return 20;
    std::puts("PASS selected static/dynamic identity, forward phases, squared-distance/ties, exact ST and nonzero PM index windows, R4 static visibility, exact missing keys and atomic failure");
}
