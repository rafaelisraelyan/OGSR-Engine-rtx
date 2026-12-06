#pragma once

#ifdef OGSR_ENABLE_EXPERIMENTAL_DX12_GAME_BRIDGE

#include "GameDx12AnimatedBounds.h"
#include "GameDx12Hud.h"
#include "GameDx12HudEmissive.h"
#include "GameDx12LevelDetails.h"
#include "GameDx12StaticScene.h"
#include "GameDx12WorldSubmissions.h"

#include <memory>
#include <string_view>

class CObject;
class IGame_Level;

namespace gameaux12
{
struct SkeletalModelSource;

// Игровые указатели доступны только в Prepare на потоке игры до seqFrameMT.
class GameVisuals
{
public:
    GameVisuals();
    ~GameVisuals();
    GameVisuals(GameVisuals&&) noexcept;
    GameVisuals& operator=(GameVisuals&&) noexcept;

    bool Prepare(IGame_Level& level, const float eye[3], GameDx12StaticScene12& scene,
                 const GameDx12StaticSceneOwner12& owner, std::string& reason,
                 float hudHorizontalScale, std::span<const gamehud12::OwnerDraw> hud,
                 std::span<const WorldDraw> world);
    void PrewarmStockDetector(GameDx12StaticScene12& scene, const GameDx12StaticSceneOwner12& owner);
    void PrewarmStockJupiterArtifact(GameDx12StaticScene12& scene, const GameDx12StaticSceneOwner12& owner);
    void Reset();
    void InvalidateFrame(uint64_t epoch);
    const Frame& Snapshot() const { return m_frame; }
    const gamehud12::EmissiveFrame& HudEmissiveSnapshot() const { return m_hudEmissive; }
    LevelDetails* ShadowDetailSource() { return m_detailsRegistered ? &m_details : nullptr; }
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
    void PrepareMeshBounds(size_t capacity);
    bool RegisterPrewarmModel(GameDx12StaticScene12& scene, const GameDx12StaticSceneOwner12& owner,
                              const char* name, SkeletalModelSource& source, std::string& reason);
    void PublishModelParts(GameDx12StaticScene12& scene, Model& model, SkeletalModelSource& source,
                           std::span<const uint32_t>& handles);
    struct Counts
    {
        uint32_t supported = 0;
        uint32_t destroyed = 0, hidden = 0, validPose = 0, childHidden = 0;
        uint32_t invalidPose = 0, waitingModel = 0, missingModel = 0;
        uint32_t missingParts = 0, poseBudget = 0, newModels = 0, reused = 0;
        std::unordered_map<std::string, uint32_t> rejections;
    };

    struct HemiScratch;
    struct CaptureRequest;
    struct CaptureItem
    {
        Fmatrix world;
        uint32_t poseOffset = 0;
        uint32_t boneCount = 0;
        uint32_t rawBoneOffset = 0;
        uint32_t firstMesh = 0;
        uint32_t meshCount = 0;
        uint32_t levelIndex = UINT32_MAX;
    };
    struct PoseResult
    {
        float center[3]{};
        float radius = 0.0f;
        bool valid = false;
        bool animated = false;
    };
    PoseResult ResolvePose(const CaptureItem& item, std::span<DirectX::XMFLOAT4X4> poses) const;
    void FinalizePoses(uint32_t& finalized, bool sample);

    struct ModelNameHash
    {
        using is_transparent = void;
        size_t operator()(std::string_view name) const noexcept { return std::hash<std::string_view>{}(name); }
    };
    using ModelMap = std::unordered_map<std::string, Model, ModelNameHash, std::equal_to<>>;

    Frame m_frame;
    gamehud12::EmissiveFrame m_hudEmissive;
    Counts m_rigidCounts;
    Counts m_skinnedCounts;
    uint32_t m_nextHemiObject = 0;
    uint32_t m_objects = 0;
    uint32_t m_visuals = 0;
    uint32_t m_unsupported = 0;
    LevelDetails m_details;
    DetailStats m_detailStats;
    std::vector<std::vector<DetailInstance>> m_detailInstances;
    std::array<ModelMap, 2> m_models;
    uint32_t m_modelIdentity = 0;
    std::vector<std::vector<BoneLocalBounds>> m_meshBoneBounds;
    std::vector<std::span<const BoneLocalBounds>> m_meshBoneBoundSpans;
    std::unique_ptr<HemiScratch> m_hemiScratch;
    std::vector<CaptureRequest> m_captureRequests;
    std::vector<gamehud12::EmissiveSource> m_emissiveSources;
    std::vector<gamehud12::MaterialSource> m_hudMaterialSources;
    std::vector<CaptureItem> m_captureItems;
    std::vector<CObject*> m_capturedObjects;
    std::vector<Fmatrix> m_rawBones;
    std::vector<PoseResult> m_poseResults;
    bool m_detailsAttempted = false;
    bool m_detailsLoaded = false;
    bool m_detailsRegistered = false;
    uint32_t m_prepareFrames = 0;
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
