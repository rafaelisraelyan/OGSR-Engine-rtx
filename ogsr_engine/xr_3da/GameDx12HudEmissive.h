#pragma once

#include "GameDx12HudEmissivePolicy.h"
#include "GameDx12SelectedPass.h"

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

class IRenderVisual;

namespace gamehud12
{
struct EmissivePass
{
    gamepass12::State state;
    std::string texture;
};

struct EmissiveSource
{
    EmissiveFamily family = EmissiveFamily::None;
    uint32_t childOrdinal = 0;
    EmissivePass normal;
    EmissivePass special;
    std::string numbersTexture;
    gamepass12::Sampler numbersSampler;
};

struct EmissivePart
{
    // Только геометрия. Selected textures берутся из source.
    uint32_t mesh = UINT32_MAX;
    EmissiveSource source;
    uint16_t ownerId = 0;
    uint64_t ownerGeneration = 0;
    uint32_t ownerVisual = 0;
};

struct Detector3Inputs
{
    // Соответствует timers.z из стандартных R4 bindings.
    float timerZ = 0.0f;
    std::array<std::array<float, 2>, 24> artefacts{};
    std::array<std::array<float, 2>, 24> anomalies{};
    std::array<int32_t, 2> detector{};
};

struct EmissiveInputs
{
    uint32_t deviceFrame = 0;
    float pdaAffect = 0.0f;
    float selflightAccumulatorAlpha = 1.0f;
    std::optional<Detector3Inputs> detector3;
};

struct EmissiveFrame
{
    uint64_t session = 0;
    uint64_t epoch = 0;
    uint64_t registryGeneration = 0;
    std::vector<EmissivePart> parts;
    std::optional<EmissiveInputs> inputs;

    void Invalidate(uint64_t newEpoch) noexcept
    {
        epoch = newEpoch;
        registryGeneration = 0;
        parts.clear();
        inputs.reset();
    }

    bool Matches(uint64_t currentSession, uint64_t currentEpoch, uint64_t generation,
        uint32_t deviceFrame) const noexcept
    {
        return registryGeneration != 0 && session == currentSession && epoch == currentEpoch &&
            registryGeneration == generation && inputs && inputs->deviceFrame == deviceFrame;
    }

    std::span<const EmissivePart> Parts(uint32_t first, uint32_t count) const noexcept
    {
        if (first > parts.size() || count > parts.size() - first)
            return {};
        return std::span(parts).subspan(first, count);
    }
};
}

// Функция R4. Заимствованные SPass и текстуры остаются внутри вызова на потоке владельца.
void GameDx12CaptureHudEmissiveSources(IRenderVisual& visual, uint64_t visible,
    std::vector<gamehud12::EmissiveSource>& sources, bool logSource = true);
// Возвращает постоянное имя только для штатной модели Detector 1 из текущего VFS.
const char* GameDx12ConfiguredStockDetectorHudModel();
void GameDx12CollectStockDetectorSelflight(std::vector<gamehud12::EmissiveSource>& sources);
