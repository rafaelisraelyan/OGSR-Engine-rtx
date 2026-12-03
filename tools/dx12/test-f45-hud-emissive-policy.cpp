#include "GameDx12HudEmissive.h"

#include <cstdio>
#include <cstdlib>

namespace
{
void Check(bool condition, const char* message)
{
    if (!condition)
    {
        std::fprintf(stderr, "FAIL %s\n", message);
        std::exit(1);
    }
}
}

int main()
{
    using namespace gamehud12;
    Check(SelectedEmissiveFamily("deffer_model_flat_2", "deffer_base_flat",
        "deffer_model_flat_2", "accum_emissivel") == EmissiveFamily::Selflight, "stock pair");
    Check(SelectedEmissiveFamily("deffer_model_flat_4", "models_detector_3_base",
        "deffer_model_flat_4", "models_detector_3") == EmissiveFamily::Detector3, "dynamic detector pair");
    Check(SelectedEmissiveFamily("deffer_model_flat", "deffer_base_flat",
        "deffer_model_flat", "accum_emissivel") == EmissiveFamily::Selflight, "unskinned shader name");
    Check(SelectedEmissiveFamily("deffer_model_flat_2", "deffer_base_flat",
        "deffer_model_flat_2", "models_detector_3") == EmissiveFamily::None, "mixed pair");
    Check(SelectedEmissiveFamily("deffer_model_flat_2", "deffer_base_flat",
        "deffer_model_flat_4", "accum_emissivel") == EmissiveFamily::None, "mixed skin variants");
    Check(SelectedEmissiveFamily("deffer_model_flat_override", "deffer_base_flat",
        "deffer_model_flat_override", "accum_emissivel") == EmissiveFamily::None, "unverified override");
    Check(SelflightAccumulatorAlpha(0.0f) == 1.0f && SelflightAccumulatorAlpha(0.25f) == 0.5f &&
        SelflightAccumulatorAlpha(0.5f) == 0.0f && SelflightAccumulatorAlpha(1.0f) == -1.0f,
        "source linear accumulator alpha, without clamp");

    EmissiveFrame frame;
    frame.parts.resize(2);
    frame.parts[0].mesh = 42;
    frame.parts[0].source.childOrdinal = 3;
    frame.parts[1].source.childOrdinal = 0;
    const auto second = frame.Parts(1, 1);
    Check(second.size() == 1 && second.front().mesh == UINT32_MAX &&
        second.front().source.childOrdinal == 0, "child ordinal survives missing native mesh");
    Check(frame.Parts(0, 2).front().mesh == 42 && frame.Parts(UINT32_MAX, 2).empty() &&
        frame.Parts(1, UINT32_MAX).empty(), "checked object range");
    frame.session = 8;
    frame.epoch = 12;
    frame.registryGeneration = 20;
    frame.inputs.emplace().deviceFrame = 33;
    Check(frame.Matches(8, 12, 20, 33), "current frame identity");
    Check(!frame.Matches(9, 12, 20, 33) && !frame.Matches(8, 13, 20, 33) &&
        !frame.Matches(8, 12, 21, 33) && !frame.Matches(8, 12, 20, 32), "stale owner identity");
    frame.Invalidate(13);
    Check(frame.epoch == 13 && frame.registryGeneration == 0 && !frame.inputs && frame.parts.empty() &&
        !frame.Matches(8, 13, 0, 33), "level invalidation");
    std::puts("PASS selected stock/dynamic HUD emissive pairs, accumulator alpha, object ranges and frame identity");
}
