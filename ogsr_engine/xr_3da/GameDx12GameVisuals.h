#pragma once

#ifdef OGSR_ENABLE_EXPERIMENTAL_DX12_GAME_BRIDGE

#include "GameDx12AnimatedBounds.h"
#include "GameDx12LevelDetails.h"
#include "GameDx12StaticScene.h"

#include <memory>

class CObject;
class IGame_Level;

namespace gameaux12
{
// Игровые указатели доступны только в Prepare на потоке игры до seqFrameMT.
class GameVisuals
{
public:
    GameVisuals();
    ~GameVisuals();
    GameVisuals(GameVisuals&&) noexcept;
    GameVisuals& operator=(GameVisuals&&) noexcept;

    bool Prepare(IGame_Level& level, const float eye[3], GameDx12StaticScene12& scene,
                 const GameDx12StaticSceneOwner12& owner, std::string& reason);
    void Reset();
    void InvalidateFrame(uint64_t epoch);
    const Frame& Snapshot() const { return m_frame; }
    LevelDetails* ShadowDetailSource() { return m_detailsLoaded ? &m_details : nullptr; }
    void LogPresent(uint64_t present, uint64_t fence, const GameDx12StaticScene12::AuxStats& draws,
                    const GameDx12StaticScene12::AuxStats& resources) const;

private:
    struct Model
    {
        std::vector<Part> parts;
        std::string reason;
        uint32_t identity = 0;
        uint32_t boneCount = 0;
    };
    struct Counts
    {
        uint32_t supported = 0;
        uint32_t destroyed = 0, hidden = 0, validPose = 0, childHidden = 0;
        uint32_t invalidPose = 0, waitingModel = 0, missingModel = 0;
        uint32_t missingParts = 0, poseBudget = 0, newModels = 0, reused = 0;
        std::unordered_map<std::string, uint32_t> rejections;
    };

    struct HemiScratch;
    struct CaptureItem
    {
        Fmatrix world;
        uint32_t poseOffset = 0;
        uint32_t boneCount = 0;
        uint32_t rawBoneOffset = 0;
        uint32_t firstMesh = 0;
        uint32_t meshCount = 0;
        uint32_t objectIndex = 0;
        // AUD-R4-06: original level iteration index for hemi fairness and
        // stable ordering (not the compact captured index).
        uint32_t levelIndex = UINT32_MAX;
    };
    // AUD-R4-03: object deferred because its visual model was pending mesh
    // registration; re-enqueued after registration in the same frame.
    struct DeferredCapture
    {
        CObject* object = nullptr;
        IRenderVisual* visual = nullptr;
        std::string visualKey;
        bool skinned = false;
        uint32_t levelIndex = UINT32_MAX;
    };

    bool LoadPending(IGame_Level& level, GameDx12StaticScene12& scene,
                     const GameDx12StaticSceneOwner12& owner, std::string& reason);
    void Capture(IGame_Level& level, const float eye[3]);

    Frame m_frame;
    Counts m_rigidCounts;
    Counts m_skinnedCounts;
    uint32_t m_nextHemiObject = 0;
    uint32_t m_objects = 0;
    uint32_t m_visuals = 0;
    uint32_t m_unsupported = 0;
    LevelDetails m_details;
    DetailStats m_detailStats;
    std::vector<std::vector<DetailInstance>> m_detailInstances;
    std::unordered_map<std::string, Model> m_models;
    // AUD-R4-03: models loaded this frame but not yet mesh-registered.
    // Objects encountering a pending model are deferred and re-enqueued after
    // registration to avoid same-visual instances seeing empty parts.
    std::unordered_map<std::string, Model*> m_pendingModels;
    std::unordered_map<std::string, Model*> m_modelsByStr;
    std::vector<std::vector<BoneLocalBounds>> m_meshBoneBounds;
    std::vector<std::span<const BoneLocalBounds>> m_meshBoneBoundSpans;
    std::unique_ptr<HemiScratch> m_hemiScratch;
    std::vector<CaptureItem> m_captureItems;
    std::vector<CObject*> m_capturedObjects;
    std::vector<const void*> m_capturedVisualPtrs;
    // AUD-R4-03: objects deferred because their visual model was pending
    // mesh registration in the current frame.
    std::vector<DeferredCapture> m_deferredCaptures;
    std::vector<Fmatrix> m_rawBones;
    std::vector<uint8_t> m_captureValid;
    bool m_detailsAttempted = false;
    bool m_detailsLoaded = false;
    uint32_t m_discoveryFrames = 0;
    uint32_t m_skinnedDiscoveryFrames = 0;
    uint32_t m_rigidWarnings = 0;
    uint32_t m_skinnedWarnings = 0;
    uint32_t m_skinnedAssetLogs = 0;
    uint32_t m_materialLogs = 0;
    uint64_t m_detailTextureBytes = 0;
};
}

#endif
