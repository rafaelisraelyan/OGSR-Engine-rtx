#pragma once

namespace gameui12
{
enum class FrameMode { Inactive, StartupMenu, Loading, Precache, Gameplay, PausedOverlay };

struct FrameRoute
{
    FrameMode mode = FrameMode::Inactive;
    bool recordScene = false;
};

struct FrameConditions
{
    bool active;
    bool loadingScreen;
    bool precache;
    bool readyLevel;
    bool menu;
    bool paused;
    bool sceneAvailable;
};

constexpr FrameRoute SelectFrameRoute(FrameConditions frame) noexcept
{
    if (!frame.active)
        return {};
    if (frame.loadingScreen)
        return {FrameMode::Loading};
    if (frame.precache)
        return {FrameMode::Precache};
    if (!frame.readyLevel)
        return {FrameMode::StartupMenu};
    return {frame.menu || frame.paused ? FrameMode::PausedOverlay : FrameMode::Gameplay, frame.sceneAvailable};
}

constexpr bool DrawLevelUi(FrameMode mode) noexcept
{
    return mode == FrameMode::Gameplay || mode == FrameMode::PausedOverlay;
}
}
