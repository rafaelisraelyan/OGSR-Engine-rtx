#pragma once

#ifdef OGSR_ENABLE_EXPERIMENTAL_DX12_GAME_BRIDGE

#include "GameDx12FrameComposition.h"
#include "GameDx12ShadowDescriptors.h"
#include "GameDx12ShadowContentCache.h"
#include "GameDx12ShadowViews.h"

#include <array>
#include <charconv>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <vector>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

// Единственный swapchain выбранного игрового HWND в режиме DX12.
// Device, очередь и общий монотонный fence принадлежат владельцу рендера.
class GameDx12NativeFrame12
{
public:
    static constexpr uint32_t kFrameCount = 2;
    static_assert(kFrameCount == game_shadow12::ShadowDescriptors::kSlotCount);
    static constexpr uint32_t kShadowListCount = game_shadow12::MaxViews;

    enum class ShadowPhase : uint32_t { Static, Copy, Dynamic, Count };
    enum class ParticleUploadOutcome : uint8_t { Cancelled, Submitted, Unknown };
    struct ParticleUploadBatch
    {
        void* owner = nullptr;
        void (*finish)(void*, ParticleUploadOutcome) noexcept = nullptr;
    };

    struct SolarProbeSettings
    {
        uint32_t frames = 0;
        uint32_t x = UINT32_MAX, y = UINT32_MAX;
        uint32_t visual = UINT32_MAX, object = UINT32_MAX;
        bool fixed = false;
    };

    struct SolarProbeFrame
    {
        uint64_t session = 0, epoch = 0, generation = 0, frame = 0;
    };

    static const SolarProbeSettings& SolarProbeOptions() noexcept
    {
        static const auto settings = []
        {
            const auto read = [](const char* name, uint32_t fallback, uint32_t maximum = UINT32_MAX)
            {
                const char* value = std::getenv(name);
                if (!value)
                    return fallback;
                const char* end = value + std::strlen(value);
                uint32_t parsed = 0;
                const auto result = std::from_chars(value, end, parsed);
                return result.ec == std::errc{} && result.ptr == end && parsed <= maximum ? parsed : fallback;
            };
            return SolarProbeSettings{
                read("OGSR_DX12_GAME_SOLAR_PROBE_FRAMES", 0, 1200),
                read("OGSR_DX12_GAME_SOLAR_PROBE_X", UINT32_MAX),
                read("OGSR_DX12_GAME_SOLAR_PROBE_Y", UINT32_MAX),
                read("OGSR_DX12_GAME_SOLAR_CASTER_VISUAL", UINT32_MAX),
                read("OGSR_DX12_GAME_SOLAR_CASTER_OBJECT", UINT32_MAX, UINT16_MAX),
                read("OGSR_DX12_GAME_SOLAR_FIXED", 0, 1) == 1
            };
        }();
        return settings;
    }

    struct Recording
    {
        ID3D12GraphicsCommandList* list = nullptr;
        uint32_t slot = 0;
        uint32_t width = 0;
        uint32_t height = 0;
        D3D12_CPU_DESCRIPTOR_HANDLE rtv{};
        D3D12_CPU_DESCRIPTOR_HANDLE dsv{};
        D3D12_CPU_DESCRIPTOR_HANDLE readOnlyDsv{};
        ID3D12Resource* color = nullptr;
        ID3D12Resource* depth = nullptr;
        ID3D12Resource* opaqueColor = nullptr;
        ID3D12Device* device = nullptr;
        double slotFenceWaitMs = 0.0;
        GameDx12NativeFrame12* frame = nullptr;

        DXGI_FORMAT ColorFormat() const noexcept
        {
            return color ? color->GetDesc().Format : gamecompose12::DisplayFormat;
        }

        HRESULT StagePostprocess(const gamecompose12::CameraPostprocess& ppe,
            std::array<gamecompose12::PostprocessTexture, 3> textures, float gameDelta, uint64_t session) const noexcept;
        HRESULT StageShadowPages(game_shadow12::ShadowDescriptors& descriptors,
            game_shadow12::ShadowPageResources& pages, game_shadow12::ShadowAddressPlan& addresses,
            game_shadow12::ShadowDescriptors::Binding& binding) const;
        HRESULT StageShadowContentCache(game_shadow12::ShadowContentCache& cache, uint64_t submitFence) const noexcept;
        bool StageParticleUploads(ParticleUploadBatch uploads) const noexcept;
        HRESULT StageScreenUploads(ParticleUploadBatch uploads) const noexcept;
        bool UsesShadowLists() const noexcept;
        bool UsesParallelShadowLists() const noexcept;
        HRESULT OpenShadowList(uint32_t index, ID3D12GraphicsCommandList*& result) const noexcept;
        HRESULT CloseShadowList(uint32_t index) const noexcept;
        HRESULT BeginColorList() noexcept;
        HRESULT ReserveShadowStorage(uint32_t views, uint32_t listLimit = UINT32_MAX) const noexcept;
        HRESULT SetShadowTimingViews(std::span<const uint32_t> projections) const noexcept;
        void StampShadow(ID3D12GraphicsCommandList& target, uint32_t projection, bool end) const noexcept;
        void StampShadowPhase(ID3D12GraphicsCommandList& target, uint32_t projection,
            ShadowPhase phase, bool end) const noexcept;
        void StampSceneStart() const noexcept;
        void StampOpaqueEnd() const noexcept;
        void StampParticles(bool cutout, bool end) const noexcept;
        HRESULT BeginSolarProbe(bool capture, D3D12_GPU_VIRTUAL_ADDRESS& address) const noexcept;
        void EndSolarProbe(const SolarProbeFrame& identity) const noexcept;

        void BeginWater() const noexcept;
        void EndWater() const noexcept;
        bool BeginHudDepth() const noexcept;
        void EndHudDepth() const noexcept;
        ID3D12Resource* BeginHudParticleDepth() const noexcept;
        void EndHudParticleDepth() const noexcept;
        ID3D12Resource* BeginHudContactDepth() const noexcept;
        void SampleHudContactDepth(bool sample) const noexcept;
        void SetParticleDepthSampling(bool enabled) const noexcept;
        void TraceWaterGraph(uint64_t frameId) const noexcept;
    };

    struct Owner
    {
        ID3D12Device& device;
        ID3D12CommandQueue& queue;
        ID3D12Fence& fence;
        HANDLE event;
        uint64_t& fenceValue;
    };

    struct CpuTiming
    {
        double resetMs = 0, closeMs = 0, executeMs = 0, signalMs = 0, presentMs = 0;
        // AUD-R4-07/08: dedicated limiter wait measurement (sleep+spin), separate
        // from swapchain Present CPU time.
        double limiterWaitMs = 0;
    };

    struct PresentationConfig
    {
        bool vsync = true;
        bool uncapped = false;
        bool allowTearing = true;
        uint32_t fpsLimit = 0;
    };

    struct PresentationTiming
    {
        uint64_t attempt = 0;
        HRESULT result = S_FALSE;
        HRESULT fullscreenResult = E_UNEXPECTED;
        uint32_t syncInterval = 0, flags = 0, fpsLimit = 0, refreshHz = 0;
        bool uncapped = false, fullscreen = false;
        uint64_t qpc = 0;
    };

    struct GpuTiming
    {
        uint64_t present = 0;
        double milliseconds = 0;
        double sceneMilliseconds = 0;
        double shadowMilliseconds = 0;
        double csmMilliseconds = 0, localMilliseconds = 0, opaqueMilliseconds = 0, waterMilliseconds = 0;
        std::array<double, static_cast<size_t>(ShadowPhase::Count)> localPhaseMilliseconds{};
        bool waterMeasured = false;
        uint32_t particleMask = 0;
        std::array<double, 2> particleMilliseconds{};
        bool localPhasesMeasured = false;
        struct View { uint32_t projection; double milliseconds; };
        std::vector<View> views;
    };

    GameDx12NativeFrame12() = default;
    GameDx12NativeFrame12(const GameDx12NativeFrame12&) = delete;
    GameDx12NativeFrame12& operator=(const GameDx12NativeFrame12&) = delete;
    ~GameDx12NativeFrame12();

    HRESULT Initialize(HWND window, IDXGIFactory2& factory, const Owner& owner, bool requestHdr = false);
    enum class ClearMode { Scene, ScreenOnly, DiagnosticScene };
    HRESULT Begin(HWND window, const Owner& owner, Recording& recording,
        uint32_t timingViews = 0, ClearMode clearMode = ClearMode::Scene);
    // Owner only, after all scene/color work, before Present. Borrowed list
    // is valid only until Cancel/Present. Never use the initial Recording
    // after BeginColorList has switched the active command list.
    HRESULT BeginScreenOverlay(ID3D12GraphicsCommandList*& list) noexcept;
    HRESULT Present(const Owner& owner, uint64_t sceneFrame, bool correlate = false);
    HRESULT Cancel() noexcept;
    HRESULT Drain(const Owner& owner) noexcept;
    bool CompletionUnknown() const noexcept { return m_unknown; }
    bool IsInitialized() const noexcept { return m_swapchain != nullptr; }
    uint64_t PresentCount() const noexcept { return m_presentCount; }
    DXGI_FORMAT SceneColorFormat() const noexcept
    {
        return m_hdr ? gamecompose12::HdrFormat : gamecompose12::DisplayFormat;
    }
    const GpuTiming& LastGpuTiming() const noexcept { return m_lastGpuTiming; }
    const CpuTiming& LastCpuTiming() const noexcept { return m_cpuTiming; }
    const PresentationTiming& LastPresentation() const noexcept { return m_lastPresentation; }
    void SetPresentationConfig(const PresentationConfig& config) noexcept { m_presentationConfig = config; }
    bool TearingSupported() const noexcept { return m_tearingSupported; }
    uint32_t RefreshHz() const noexcept { return m_refreshHz; }
    bool Measuring() const noexcept { return m_measureFrame; }
    void Release() noexcept;
    void Quarantine() noexcept;

private:
    void UpdateRefreshRate(HWND window) noexcept;
    PresentationTiming m_lastPresentation{};
    uint64_t m_presentAttempts = 0;
    HMONITOR m_monitor = nullptr;
    void ComposeDisplay() noexcept;
    HRESULT CloseRecording() noexcept;
    game_shadow12::ShadowDescriptors* m_pendingShadowDescriptors = nullptr;
    std::array<game_shadow12::ShadowContentCache*, 2> m_pendingShadowContent{};
    ParticleUploadBatch m_pendingParticleUploads{};
    ParticleUploadBatch m_pendingScreenUploads{};
    void CompleteTextureUploads(ParticleUploadOutcome outcome) noexcept;
    ID3D12Fence* m_recordingFence = nullptr;

    template <typename T> using Ptr = Microsoft::WRL::ComPtr<T>;
    // Пары для кадра, основного прохода и каждого projection ID.
    static HRESULT CreateList(ID3D12Device& device, Ptr<ID3D12CommandAllocator>& allocator,
        Ptr<ID3D12GraphicsCommandList>& list) noexcept;

    struct AuxiliaryList
    {
        Ptr<ID3D12CommandAllocator> allocator;
        Ptr<ID3D12GraphicsCommandList> list;
        bool open = false;
        bool recorded = false;
        double resetMs = 0, closeMs = 0;
    };

    struct Slot
    {
        Ptr<ID3D12Resource> backbuffer;
        Ptr<ID3D12Resource> sceneColor;
        Ptr<ID3D12Resource> postprocessColor;
        Ptr<ID3D12Resource> opaqueColor;
        Ptr<ID3D12CommandAllocator> allocator;
        Ptr<ID3D12GraphicsCommandList> list;
        std::vector<AuxiliaryList> shadows;
        Ptr<ID3D12QueryHeap> timingQueries, shadowQueries;
        Ptr<ID3D12Resource> timingReadback;
        Ptr<ID3D12Resource> solarGpu, solarClear, solarReadback;
        SolarProbeFrame solarIdentity;
        uint64_t solarPresent = 0;
        std::vector<uint32_t> timingViews;
        std::vector<uint8_t> shadowPhaseMask;
        uint32_t timingCapacity = 0;
        AuxiliaryList colorPass;
        uint64_t fence = 0;
        uint64_t timingPresent = 0;
        bool timingScene = false, timingOpaque = false, timingWater = false;
        uint32_t timingParticleMask = 0;
    };

    HRESULT PrepareShadowTiming(ID3D12Device& device, Slot& slot, uint32_t views) const noexcept;
    HRESULT Wait(const Owner& owner, uint64_t value) noexcept;
    HRESULT Resize(const Owner& owner, uint32_t width, uint32_t height);
    HRESULT CreateTargets(ID3D12Device& device, uint32_t width, uint32_t height);
    D3D12_CPU_DESCRIPTOR_HANDLE Rtv(uint32_t index) const noexcept;
    static HRESULT OpenList(AuxiliaryList& pair) noexcept;
    static HRESULT CloseList(AuxiliaryList& pair) noexcept;
    bool RecordCapture(ID3D12Device& device, Slot& slot, ID3D12GraphicsCommandList& list);
    HRESULT FinishCapture(const Owner& owner, uint64_t fence);
    static void ReadSolarProbe(Slot& slot, uint32_t index) noexcept;

    std::array<Slot, kFrameCount> m_slots;
    Ptr<IDXGISwapChain3> m_swapchain;
    Ptr<ID3D12DescriptorHeap> m_rtv;
    gamecompose12::DisplayPass m_displayPass;
    Ptr<ID3D12DescriptorHeap> m_dsv;
    Ptr<ID3D12Resource> m_depth;
    Ptr<ID3D12Resource> m_hudDepth;
    Ptr<ID3D12Resource> m_hudContactDepth;
    Ptr<ID3D12Resource> m_captureReadback;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT m_captureLayout{};
    wchar_t m_capturePath[MAX_PATH]{};
    uint64_t m_captureStride = 0;
    uint32_t m_captureCount = 0;
    uint64_t m_timestampFrequency = 0;
    GpuTiming m_lastGpuTiming;
    CpuTiming m_cpuTiming;
    uint32_t m_rtvStride = 0;
    uint32_t m_dsvStride = 0;
    uint32_t m_width = 0;
    uint32_t m_height = 0;
    uint32_t m_slot = 0;
    uint64_t m_presentCount = 0;
    ID3D12GraphicsCommandList* m_activeList = nullptr;
    uint32_t m_shadowCount = 0;
    std::vector<ID3D12CommandList*> m_submitLists;
    bool m_timingScene = false, m_timingOpaque = false;
    uint32_t m_waterSections = 0;
    uint32_t m_particleTiming = 0;
    bool m_separateShadowLists = false;
    bool m_parallelShadowLists = false;
    bool m_hdr = false;
    gamecompose12::PostprocessNoise m_postprocessNoise;
    gamecompose12::PostprocessConstants m_postprocessConstants{};
    uint64_t m_postprocessSession = 0;
    bool m_postprocessPending = false;
    bool m_displayPending = false;
    bool m_recording = false;
    bool m_solarProbeRecorded = false;
    bool m_submitted = false;
    bool m_unknown = false;
    bool m_measureFrame = false;
    bool m_measureShadowPhases = false;
    bool m_tearingSupported = false;
    UINT m_swapchainFlags = 0;
    uint32_t m_refreshHz = 0;
    PresentationConfig m_presentationConfig{};
    std::chrono::steady_clock::time_point m_lastPresentTimestamp{};
};

#endif
