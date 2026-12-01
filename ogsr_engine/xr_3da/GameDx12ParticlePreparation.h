#pragma once

#include "GameDx12ParticleRenderer.h"
#include <optional>

// Поток владельца захватывает оригинальное состояние. GR получает только копию.
std::optional<gameparticle12::RenderInput> CaptureNativeParticles(uint64_t session, uint64_t epoch,
    uint64_t frame, uint64_t sceneGeneration, bool render, bool diagnostics, uint32_t width, uint32_t height);
