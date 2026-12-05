#pragma once

#include <array>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

class CObject;
class IRenderVisual;

namespace gamehud12
{
// Флаг TextureMode обычных HUD-материалов. Значение согласовано с Scene PS.
inline constexpr uint32_t kStockHudLighting = 1u << 21;

inline bool Enabled() noexcept
{
    static const bool enabled = [] {
        const auto* flag = std::getenv("OGSR_DX12_GAME_HUD3D");
        return flag && std::strcmp(flag, "1") == 0;
    }();
    return enabled;
}

// Заимствования только до завершения GameVisuals::Prepare на owner thread.
struct OwnerDraw
{
    CObject* owner;
    IRenderVisual* visual;
    std::string name;
    std::array<float, 16> placement;
};
}

bool GameDx12CaptureHudSubmissions(std::vector<gamehud12::OwnerDraw>& out);
