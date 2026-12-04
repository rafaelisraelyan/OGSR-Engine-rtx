#pragma once

#include "GameDx12HudSelflight.h"
#include "GameDx12SubmissionOrder.h"
#include "GameDx12Surface.h"

namespace gameworldemissive12
{
enum class Program : uint8_t
{
    None,
    Lamp,
    Selflight
};

inline constexpr uint32_t kLampMaterial = 524288u;
inline constexpr uint32_t kSelflightMaterial = 1048576u;

// CResourceManager::_CreateGS/HS/DS/CS("null") возвращает живую ссылку
// на запись без D3D shader. Состояние ресурса и имя проверяются вместе.
template <class ShaderRef>
bool IsEmptyAuxiliaryStage(const ShaderRef& shader) noexcept
{
    return !shader || (!shader->sh && std::string_view(shader->cName.c_str()) == "null");
}

inline constexpr Program SelectedProgram(std::string_view normalVs, std::string_view normalPs,
    std::string_view emissiveVs, std::string_view emissivePs) noexcept
{
    if (normalVs != emissiveVs || !gamehud12::IsFlatModelVertexShader(normalVs) ||
        normalPs != "deffer_base_flat")
        return Program::None;
    if (emissivePs == "accum_lamp")
        return Program::Lamp;
    if (emissivePs == "accum_emissivel")
        return Program::Selflight;
    return Program::None;
}

// RGB от E[4] и вклад alpha из R4 combine_1 считаются в линейном пространстве.
inline constexpr const char* kCompositionHlsl = R"(
float3 DecodeWorldEmissive(float3 filtered)
{
    return pow(max(filtered, 0.0f), 2.2f);
}

float4 WorldEmissiveAccumulator(float3 sourceLinear, bool lamp, float pdaEffect)
{
    const float rgbScale = lamp ? 2.0f : 1.0f;
    // accum_lamp пишет alpha 2, accum_emissivel использует m_affects.x.
    const float alpha = lamp ? 2.0f : (1.0f - pdaEffect - pdaEffect);
    return float4(rgbScale * sourceLinear, alpha);
}

float3 ComposeWorldEmissive(float3 lit, float3 baseLinear, float4 accumulator)
{
    return lit + accumulator.rgb + accumulator.a * baseLinear;
}
)";

struct Draw
{
    gameorder12::SurfaceKey identity;
    gameorder12::SelectedWindow window;
    std::array<float, 16> placement{};
    gamehud12::SelflightPipelineKey key;
    std::string texture;
    Program program = Program::None;
};

struct Frame
{
    gameorder12::Frame identity;
    float pdaEffect = 0.0f;
    size_t selected = 0;
    std::vector<Draw> compatible;
};

// R4 заполняет снимок внутри уже существующего обхода на owner thread.
class Capture
{
public:
    explicit Capture(Frame& output, bool enabled) noexcept : previous_(current_)
    {
        current_ = enabled ? &output : nullptr;
    }
    ~Capture() { current_ = previous_; }
    Capture(const Capture&) = delete;
    Capture& operator=(const Capture&) = delete;

    static Frame* Current() noexcept { return current_; }

private:
    Frame* previous_;
    static inline thread_local Frame* current_ = nullptr;
};
}
