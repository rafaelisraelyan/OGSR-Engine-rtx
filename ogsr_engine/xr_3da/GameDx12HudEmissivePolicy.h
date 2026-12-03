#pragma once

#include <cstdint>
#include <string_view>

namespace gamehud12
{
enum class EmissiveFamily : uint8_t
{
    None,
    Selflight,
    Detector3
};

inline constexpr bool IsFlatModelVertexShader(std::string_view name) noexcept
{
    constexpr std::string_view base = "deffer_model_flat";
    return name == base ||
        (name.size() == base.size() + 2 && name.starts_with(base) &&
            name[base.size()] == '_' && name.back() >= '0' && name.back() <= '4');
}

inline EmissiveFamily SelectedEmissiveFamily(std::string_view normalVertex, std::string_view normalPixel,
    std::string_view specialVertex, std::string_view specialPixel) noexcept
{
    if (normalVertex != specialVertex || !IsFlatModelVertexShader(normalVertex))
        return EmissiveFamily::None;
    if (normalPixel == "deffer_base_flat" && specialPixel == "accum_emissivel")
        return EmissiveFamily::Selflight;
    if (normalPixel == "models_detector_3_base" && specialPixel == "models_detector_3")
        return EmissiveFamily::Detector3;
    return EmissiveFamily::None;
}

// accum_emissivel.ps пишет это значение в alpha линейного rt_Accumulator.
inline constexpr float SelflightAccumulatorAlpha(float pdaAffect) noexcept
{
    return 1.0f - pdaAffect - pdaAffect;
}
}
