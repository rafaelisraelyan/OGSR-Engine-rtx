#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>

namespace ogsr_telemetry
{
struct EngineFrameSample
{
    uint64_t frameIndex = 0;
    uint64_t timestampUs = 0;

    // Главный поток: inclusive/exclusive интервалы on_idle + message_loop
    double totalFrameMs = 0.0;
    double win32MsgMs = 0.0;
    double imguiNewFrameMs = 0.0;
    double frameMoveMs = 0.0;
    double cameraUpdateMs = 0.0;
    double dx12CaptureMs = 0.0;
    double dx12BridgeMs = 0.0;
    double ttapiSubmitMs = 0.0;
    double r4BeginMs = 0.0;
    double r4RenderMs = 0.0;
    double r4CaptureRtMs = 0.0;
    double r4EndMs = 0.0;
    double ttapiWaitMs = 0.0;
    double d3d11DebugLogMs = 0.0;
    double unattributedMs = 0.0;

    // Successful native scene Present (not merely bridge activity).
    bool successfulScenePresent = false;

    // Вторичный поток (TTAPI)
    double ttapiExecTotalMs = 0.0;
    double ttapiSoundMs = 0.0;
    double ttapiSeqParallelMs = 0.0;
    double ttapiLuaGcMs = 0.0;
    double ttapiSeqFrameMtMs = 0.0;

    // Разбивка GameVisuals::Prepare
    double gvTotalMs = 0.0;
    double gvLoadPendingMs = 0.0;
    double gvLoadIoMs = 0.0;
    double gvRegisterMeshesMs = 0.0;
    double gvCaptureMs = 0.0;
    double gvPoseBoundsMs = 0.0;
    double gvHemiMs = 0.0;
    double gvDetailsCollectMs = 0.0;
    uint32_t gvObjectsScanned = 0;
    uint32_t gvObjectsPrepared = 0;
    uint32_t gvPosesComputed = 0;
};

class EngineFrameTelemetry
{
public:
    static constexpr size_t kRingCapacity = 512;

    static EngineFrameTelemetry& Instance();

    void InitializeFromEnv();
    bool Enabled() const noexcept { return m_enabled; }

    void BeginFrame(uint64_t frameIndex);
    void EndFrame(bool isPrecache);

    // Методы главного потока для текущего кадра
    void SetWin32MsgMs(double ms) noexcept { m_current.win32MsgMs = ms; }
    void SetImGuiNewFrameMs(double ms) noexcept { m_current.imguiNewFrameMs = ms; }
    void SetFrameMoveMs(double ms) noexcept { m_current.frameMoveMs = ms; }
    void SetCameraUpdateMs(double ms) noexcept { m_current.cameraUpdateMs = ms; }
    void SetDx12CaptureMs(double ms) noexcept { m_current.dx12CaptureMs = ms; }
    void SetDx12BridgeMs(double ms) noexcept { m_current.dx12BridgeMs = ms; }
    void SetTtapiSubmitMs(double ms) noexcept { m_current.ttapiSubmitMs = ms; }
    void SetR4BeginMs(double ms) noexcept { m_current.r4BeginMs = ms; }
    void SetR4RenderMs(double ms) noexcept { m_current.r4RenderMs = ms; }
    void SetR4CaptureRtMs(double ms) noexcept { m_current.r4CaptureRtMs = ms; }
    void SetR4EndMs(double ms) noexcept { m_current.r4EndMs = ms; }
    void SetTtapiWaitMs(double ms) noexcept { m_current.ttapiWaitMs = ms; }
    void SetD3D11DebugLogMs(double ms) noexcept { m_current.d3d11DebugLogMs = ms; }

    void SetSuccessfulScenePresent(bool success) noexcept { m_current.successfulScenePresent = success; }

    // Потокобезопасная запись из TTAPI-воркеров (читается главным потоком после awaiter.wait())
    void SetTtapiWorkerTimings(double totalMs, double soundMs, double seqParallelMs, double seqFrameMtMs) noexcept;
    void SetTtapiLuaGcMs(double ms) noexcept;

    // Разбивка GameVisuals::Prepare (главный поток)
    void SetGameVisualsTimings(double totalMs, double loadPendingMs, double loadIoMs, double registerMeshesMs,
                               double captureMs, double poseBoundsMs, double hemiMs, double detailsCollectMs,
                               uint32_t objectsScanned, uint32_t objectsPrepared, uint32_t posesComputed) noexcept;

    void FlushSummaryAndReset();
    bool ShouldBenchmarkQuit() const noexcept;

    // Percentile computation over the live ring (P50/P95/P99/max).
    double PercentileTotalMs(double p) const noexcept;
    double PercentileGameplayMs(double p) const noexcept;

    // Raw sample export (bounded by ring capacity).
    size_t ExportSamples(EngineFrameSample* out, size_t maxCount) const noexcept;

    const EngineFrameSample& LastCompleted() const noexcept { return m_lastCompleted; }

private:
    EngineFrameTelemetry() = default;

    using Clock = std::chrono::steady_clock;

    bool m_initialized = false;
    bool m_enabled = true;
    bool m_logSpikes = true;
    double m_spikeThresholdMs = 33.3;

    Clock::time_point m_processStart{};
    Clock::time_point m_lastFrameEnd{};
    Clock::time_point m_currentFrameStart{};
    EngineFrameSample m_current{};
    EngineFrameSample m_lastCompleted{};

    std::atomic<double> m_workerTotalMs{0.0};
    std::atomic<double> m_workerSoundMs{0.0};
    std::atomic<double> m_workerSeqParallelMs{0.0};
    std::atomic<double> m_workerSeqFrameMtMs{0.0};
    std::atomic<double> m_workerLuaGcMs{0.0};

    std::array<EngineFrameSample, kRingCapacity> m_ring{};
    size_t m_ringCursor = 0;
    uint64_t m_totalSamples = 0;
    uint64_t m_gameplaySamples = 0;
    uint64_t m_successfulScenePresents = 0;
    uint64_t m_benchmarkExitFrames = 0;
    bool m_benchmarkQuitTriggered = false;
    uint64_t m_spikeCount = 0;
    uint64_t m_over33Ms = 0;
    uint64_t m_over50Ms = 0;
    uint64_t m_over100Ms = 0;

    // Накопительные суммы для итогового отчёта без аллокаций в hot path
    double m_sumTotalMs = 0.0;
    double m_sumWin32MsgMs = 0.0;
    double m_sumFrameMoveMs = 0.0;
    double m_sumCameraMs = 0.0;
    double m_sumDx12CaptureMs = 0.0;
    double m_sumDx12BridgeMs = 0.0;
    double m_sumTtapiSubmitMs = 0.0;
    double m_sumR4BeginMs = 0.0;
    double m_sumR4RenderMs = 0.0;
    double m_sumR4EndMs = 0.0;
    double m_sumTtapiWaitMs = 0.0;
    double m_sumD3D11DebugMs = 0.0;
    double m_sumUnattributedMs = 0.0;
    double m_sumTtapiExecMs = 0.0;
    double m_sumTtapiSoundMs = 0.0;
    double m_sumTtapiSeqParallelMs = 0.0;
    double m_sumTtapiLuaGcMs = 0.0;
    double m_sumTtapiSeqFrameMtMs = 0.0;
    double m_sumGvTotalMs = 0.0;
    double m_sumGvLoadPendingMs = 0.0;
    double m_sumGvCaptureMs = 0.0;
    double m_sumGvHemiMs = 0.0;
    double m_sumGvDetailsMs = 0.0;
    double m_maxFrameMs = 0.0;
    uint64_t m_maxFrameIndex = 0;
};

class ScopedTimerMs
{
public:
    explicit ScopedTimerMs(bool active) noexcept
        : m_active(active), m_start(active ? std::chrono::steady_clock::now() : Clock::time_point{})
    {
    }

    double ElapsedMs() const noexcept
    {
        if (!m_active)
            return 0.0;
        const auto now = Clock::now();
        return std::chrono::duration<double, std::milli>(now - m_start).count();
    }

private:
    using Clock = std::chrono::steady_clock;
    bool m_active = false;
    Clock::time_point m_start{};
};
} // namespace ogsr_telemetry
