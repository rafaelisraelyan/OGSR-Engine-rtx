#include "stdafx.h"
#include "EngineFrameTelemetry.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <share.h>

namespace ogsr_telemetry
{
namespace
{
uint64_t ParseCount(const char* text) noexcept
{
    if (!text || !*text)
        return 0;
    uint64_t number = 0;
    const char* end = text + std::strlen(text);
    const auto parsed = std::from_chars(text, end, number);
    return parsed.ec == std::errc{} && parsed.ptr == end ? number : 0;
}
}

double TimingPercentile(std::span<const double> sorted, double percent) noexcept
{
    if (sorted.empty() || !std::isfinite(percent) || percent < 0.0 || percent > 100.0)
        return 0.0;
    const double index = percent / 100.0 * static_cast<double>(sorted.size() - 1);
    const auto lower = static_cast<size_t>(index);
    const auto upper = (std::min)(lower + 1, sorted.size() - 1);
    return sorted[lower] + (sorted[upper] - sorted[lower]) * (index - static_cast<double>(lower));
}

EngineFrameTelemetry& EngineFrameTelemetry::Instance()
{
    static EngineFrameTelemetry instance;
    return instance;
}

void EngineFrameTelemetry::InitializeFromEnv()
{
    if (m_initialized)
        return;
    m_initialized = true;
    m_processStart = Clock::now();

    if (const char* env = std::getenv("OGSR_FRAME_TELEMETRY"))
        m_enabled = std::strcmp(env, "0") != 0;

    if (const char* spikeEnv = std::getenv("OGSR_FRAME_SPIKE_MS"))
    {
        const double parsed = std::strtod(spikeEnv, nullptr);
        if (parsed > 1.0 && parsed < 10000.0)
            m_spikeThresholdMs = parsed;
    }
    if (const char* logSpikeEnv = std::getenv("OGSR_FRAME_LOG_SPIKES"))
        m_logSpikes = std::strcmp(logSpikeEnv, "0") != 0;
    m_benchmarkExitFrames = ParseCount(std::getenv("OGSR_BENCHMARK_EXIT_FRAMES"));
    if (m_enabled)
        OpenCsv();
}

EngineFrameTelemetry::~EngineFrameTelemetry()
{
    if (m_csv)
        std::fclose(m_csv);
}

void EngineFrameTelemetry::OpenCsv()
{
    const char* path = std::getenv("OGSR_FRAME_TELEMETRY_CSV");
    if (!path || !*path)
        return;
    const auto requested = ParseCount(std::getenv("OGSR_FRAME_TELEMETRY_MAX_SAMPLES"));
    m_csvLimit = static_cast<size_t>(requested > 0 && requested <= 1'000'000 ? requested : 120'000);
    try
    {
        m_windowAllMs.reserve(m_csvLimit);
        m_windowGameplayMs.reserve(m_csvLimit);
    }
    catch (const std::bad_alloc&)
    {
        Msg("ph_frame_csv: status=memory_unavailable");
        return;
    }
    m_csv = _fsopen(path, "wbx", _SH_DENYWR);
    if (!m_csv)
    {
        Msg("ph_frame_csv: status=open_failed");
        return;
    }
    (void)std::setvbuf(m_csv, m_csvBuffer.data(), _IOFBF, m_csvBuffer.size());
    LARGE_INTEGER frequency{};
    if (QueryPerformanceFrequency(&frequency))
        Msg("ph_frame_present_correlation: pid=%lu qpc_hz=%llu",
            GetCurrentProcessId(), static_cast<unsigned long long>(frequency.QuadPart));
    m_csvError = std::fputs(
        "window,frame,timestamp_us,session,epoch,present_attempt,present,gpu_present,gpu_frame,"
        "width,height,slot,draws,sync_interval,present_flags,fps_limit,nominal_refresh_hz,"
        "native_active,scene_recorded,diagnostic,eligible,present_accepted,scene_present,uncapped,fullscreen,gpu_valid,"
        "bridge_hr,present_hr,fullscreen_hr,total_ms,unattributed_ms,previous_telemetry_ms,win32_ms,imgui_ms,frame_move_ms,"
        "camera_ms,capture_ms,bridge_ms,ttapi_submit_ms,r4_begin_ms,r4_render_ms,r4_capture_rt_ms,r4_end_ms,ttapi_wait_ms,"
        "d3d11_log_ms,ttapi_exec_ms,ttapi_sound_ms,ttapi_parallel_ms,ttapi_lua_ms,ttapi_seq_mt_ms,"
        "gv_total_ms,gv_io_ms,gv_register_ms,gv_scan_inclusive_ms,gv_pose_ms,gv_hemi_ms,gv_details_ms,"
        "record_ms,submit_ms,slot_wait_ms,limiter_ms,swapchain_present_ms,gpu_ms,gpu_shadow_ms,gpu_scene_ms,present_qpc,present_source,window_active,window_foreground\n", m_csv) == EOF;
}

void EngineFrameTelemetry::WriteCsv(const EngineFrameSample& s) noexcept
{
    if (!m_csv || m_csvError || m_windowAllMs.size() >= m_csvLimit)
        return;
    const auto& n = s.native;
    const uint64_t ids[] = {m_csvWindow, s.frameIndex, s.timestampUs, n.session, n.epoch, n.attempt,
        n.present, n.gpuPresent, n.gpuFrame, n.width, n.height, n.slot, n.draws, n.syncInterval,
        n.presentFlags, n.fpsLimit, n.refreshHz, n.active, n.sceneRecorded, n.diagnostic, n.eligible,
        n.accepted, s.successfulScenePresent, n.uncapped, n.fullscreen, n.gpuValid};
    const int32_t statuses[] = {n.bridgeResult, n.presentResult, n.fullscreenResult};
    const double times[] = {s.totalFrameMs, s.unattributedMs, s.previousTelemetryMs, s.win32MsgMs,
        s.imguiNewFrameMs, s.frameMoveMs, s.cameraUpdateMs, s.dx12CaptureMs, s.dx12BridgeMs,
        s.ttapiSubmitMs, s.r4BeginMs, s.r4RenderMs, s.r4CaptureRtMs, s.r4EndMs, s.ttapiWaitMs,
        s.d3d11DebugLogMs, s.ttapiExecTotalMs, s.ttapiSoundMs, s.ttapiSeqParallelMs, s.ttapiLuaGcMs,
        s.ttapiSeqFrameMtMs, s.gvTotalMs, s.gvLoadIoMs, s.gvRegisterMeshesMs, s.gvCaptureMs,
        s.gvPoseBoundsMs, s.gvHemiMs, s.gvDetailsCollectMs, n.recordMs, n.submitMs, n.slotWaitMs,
        n.limiterMs, n.presentMs, n.gpuMs, n.gpuShadowMs, n.gpuSceneMs};
    std::array<char, 2048> row;
    char* pos = row.data();
    char* const end = pos + row.size() - 1;
    auto append = [&](auto value, auto... format)
    {
        if (m_csvError)
            return;
        const auto result = std::to_chars(pos, end, value, format...);
        m_csvError = result.ec != std::errc{};
        if (!m_csvError)
        {
            pos = result.ptr;
            *pos++ = ',';
        }
    };
    for (const auto value : ids)
        append(value);
    for (const auto value : statuses)
        append(value);
    for (const auto value : times)
        append(value, std::chars_format::fixed, 6);
    append(s.presentQpc);
    append(static_cast<unsigned>(s.presentSource));
    append(static_cast<unsigned>(s.windowActive));
    append(static_cast<unsigned>(s.windowForeground));
    if (m_csvError)
        return;
    pos[-1] = '\n';
    const size_t size = static_cast<size_t>(pos - row.data());
    m_csvError = std::fwrite(row.data(), 1, size, m_csv) != size;
    if (!m_csvError)
    {
        m_windowAllMs.push_back(s.totalFrameMs);
        if (s.successfulScenePresent)
            m_windowGameplayMs.push_back(s.totalFrameMs);
    }
}

void EngineFrameTelemetry::FlushCsvSummary()
{
    if (!m_csv)
        return;
    m_csvError |= std::fflush(m_csv) != 0;
    auto log = [&](const char* group, std::vector<double>& samples, uint64_t expected)
    {
        std::ranges::sort(samples);
        const bool valid = !m_csvError && samples.size() == expected && !samples.empty();
        Msg("ph_frame_percentiles: window=%llu group=%s captured=%zu expected=%llu complete=%d "
            "p50_ms=%.6f p95_ms=%.6f p99_ms=%.6f max_ms=%.6f",
            static_cast<unsigned long long>(m_csvWindow), group, samples.size(),
            static_cast<unsigned long long>(expected), valid,
            TimingPercentile(samples, 50.0), TimingPercentile(samples, 95.0),
            TimingPercentile(samples, 99.0), TimingPercentile(samples, 100.0));
        samples.clear();
    };
    log("all", m_windowAllMs, m_totalSamples);
    log("gameplay", m_windowGameplayMs, m_successfulScenePresents);
    ++m_csvWindow;
}

void EngineFrameTelemetry::BeginFrame(uint64_t frameIndex)
{
    if (!m_initialized)
        InitializeFromEnv();
    if (!m_enabled)
        return;

    const auto now = Clock::now();
    m_currentFrameStart = now;
    m_current = EngineFrameSample{};
    m_current.frameIndex = frameIndex;
    m_current.timestampUs = static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::microseconds>(now - m_processStart).count());

    m_workerTotalMs.store(0.0, std::memory_order_relaxed);
    m_workerSoundMs.store(0.0, std::memory_order_relaxed);
    m_workerSeqParallelMs.store(0.0, std::memory_order_relaxed);
    m_workerSeqFrameMtMs.store(0.0, std::memory_order_relaxed);
    m_workerLuaGcMs.store(0.0, std::memory_order_relaxed);
}

void EngineFrameTelemetry::MarkR4Present() noexcept
{
    if (!CollectPresentCorrelation())
        return;
    LARGE_INTEGER counter{};
    if (QueryPerformanceCounter(&counter))
        SetPresentCorrelation(PresentSource::R4, static_cast<uint64_t>(counter.QuadPart));
}

void EngineFrameTelemetry::SetTtapiWorkerTimings(double totalMs, double soundMs, double seqParallelMs, double seqFrameMtMs) noexcept
{
    m_workerTotalMs.store(totalMs, std::memory_order_relaxed);
    m_workerSoundMs.store(soundMs, std::memory_order_relaxed);
    m_workerSeqParallelMs.store(seqParallelMs, std::memory_order_relaxed);
    m_workerSeqFrameMtMs.store(seqFrameMtMs, std::memory_order_relaxed);
}

void EngineFrameTelemetry::SetTtapiLuaGcMs(double ms) noexcept
{
    m_workerLuaGcMs.store(ms, std::memory_order_relaxed);
}

void EngineFrameTelemetry::SetGameVisualsTimings(
    double totalMs, double loadPendingMs, double loadIoMs, double registerMeshesMs,
    double captureMs, double poseBoundsMs, double hemiMs, double detailsCollectMs,
    uint32_t objectsScanned, uint32_t objectsPrepared, uint32_t posesComputed) noexcept
{
    m_current.gvTotalMs = totalMs;
    m_current.gvLoadPendingMs = loadPendingMs;
    m_current.gvLoadIoMs = loadIoMs;
    m_current.gvRegisterMeshesMs = registerMeshesMs;
    m_current.gvCaptureMs = captureMs;
    m_current.gvPoseBoundsMs = poseBoundsMs;
    m_current.gvHemiMs = hemiMs;
    m_current.gvDetailsCollectMs = detailsCollectMs;
    m_current.gvObjectsScanned = objectsScanned;
    m_current.gvObjectsPrepared = objectsPrepared;
    m_current.gvPosesComputed = posesComputed;
}

void EngineFrameTelemetry::EndFrame(bool isPrecache)
{
    if (!m_enabled)
        return;

    const auto now = Clock::now();
    const double totalMs = m_lastFrameEnd == Clock::time_point{}
        ? std::chrono::duration<double, std::milli>(now - m_currentFrameStart).count()
        : std::chrono::duration<double, std::milli>(now - m_lastFrameEnd).count();
    m_lastFrameEnd = now;

    m_current.totalFrameMs = totalMs;
    m_current.previousTelemetryMs = m_previousTelemetryMs;
    const auto& native = m_current.native;
    m_current.successfulScenePresent = CountsScenePresent(native.accepted, native.sceneRecorded, native.draws,
        native.eligible && !isPrecache);
    m_current.ttapiExecTotalMs = m_workerTotalMs.load(std::memory_order_relaxed);
    m_current.ttapiSoundMs = m_workerSoundMs.load(std::memory_order_relaxed);
    m_current.ttapiSeqParallelMs = m_workerSeqParallelMs.load(std::memory_order_relaxed);
    m_current.ttapiSeqFrameMtMs = m_workerSeqFrameMtMs.load(std::memory_order_relaxed);
    m_current.ttapiLuaGcMs = m_workerLuaGcMs.load(std::memory_order_relaxed);

    const double attributedMainMs =
        m_current.win32MsgMs +
        m_current.imguiNewFrameMs +
        m_current.frameMoveMs +
        m_current.cameraUpdateMs +
        m_current.dx12CaptureMs +
        m_current.dx12BridgeMs +
        m_current.ttapiSubmitMs +
        m_current.r4BeginMs +
        m_current.r4RenderMs +
        m_current.r4CaptureRtMs +
        m_current.r4EndMs +
        m_current.ttapiWaitMs +
        m_current.d3d11DebugLogMs + m_current.previousTelemetryMs;

    m_current.unattributedMs = totalMs - attributedMainMs;
    m_lastCompleted = m_current;

    if (isPrecache)
    {
        m_previousTelemetryMs = 0.0;
        return;
    }

    m_ring[m_ringCursor] = m_current;
    m_ringCursor = (m_ringCursor + 1) % kRingCapacity;

    ++m_totalSamples;
    if (m_current.successfulScenePresent)
        ++m_successfulScenePresents;
    m_sumTotalMs += totalMs;
    m_sumWin32MsgMs += m_current.win32MsgMs;
    m_sumFrameMoveMs += m_current.frameMoveMs;
    m_sumCameraMs += m_current.cameraUpdateMs;
    m_sumDx12CaptureMs += m_current.dx12CaptureMs;
    m_sumDx12BridgeMs += m_current.dx12BridgeMs;
    m_sumTtapiSubmitMs += m_current.ttapiSubmitMs;
    m_sumR4BeginMs += m_current.r4BeginMs;
    m_sumR4RenderMs += m_current.r4RenderMs;
    m_sumR4EndMs += m_current.r4EndMs;
    m_sumTtapiWaitMs += m_current.ttapiWaitMs;
    m_sumD3D11DebugMs += m_current.d3d11DebugLogMs;
    m_sumUnattributedMs += m_current.unattributedMs;
    m_sumTtapiExecMs += m_current.ttapiExecTotalMs;
    m_sumTtapiSoundMs += m_current.ttapiSoundMs;
    m_sumTtapiSeqParallelMs += m_current.ttapiSeqParallelMs;
    m_sumTtapiLuaGcMs += m_current.ttapiLuaGcMs;
    m_sumTtapiSeqFrameMtMs += m_current.ttapiSeqFrameMtMs;
    m_sumGvTotalMs += m_current.gvTotalMs;
    m_sumGvLoadPendingMs += m_current.gvLoadPendingMs;
    m_sumGvCaptureMs += m_current.gvCaptureMs;
    m_sumGvHemiMs += m_current.gvHemiMs;
    m_sumGvDetailsMs += m_current.gvDetailsCollectMs;

    if (totalMs > m_maxFrameMs)
    {
        m_maxFrameMs = totalMs;
        m_maxFrameIndex = m_current.frameIndex;
    }
    if (totalMs > 33.3)
        ++m_over33Ms;
    if (totalMs > 50.0)
        ++m_over50Ms;
    if (totalMs > 100.0)
        ++m_over100Ms;

    if (totalMs >= m_spikeThresholdMs)
    {
        ++m_spikeCount;
        // Ограничиваем частоту вывода спайков в лог (первые 20 и затем каждый 10-й),
        // чтобы не усиливать фриз синхронной записью в logstream.
        if (m_logSpikes && (m_spikeCount <= 20 || (m_spikeCount % 10) == 0))
        {
            Msg("ph_frame_spike: frame=%llu total_ms=%.3f win32_ms=%.3f frame_move_ms=%.3f "
                "cam_ms=%.3f dx12_bridge_ms=%.3f gv_ms=%.3f (load=%.3f cap=%.3f hemi=%.3f det=%.3f) "
                "r4_begin_ms=%.3f r4_render_ms=%.3f r4_end_ms=%.3f ttapi_wait_ms=%.3f "
                "ttapi_exec_ms=%.3f (sound=%.3f par=%.3f lua_gc=%.3f mt=%.3f) unattr_ms=%.3f",
                static_cast<unsigned long long>(m_current.frameIndex),
                totalMs, m_current.win32MsgMs, m_current.frameMoveMs,
                m_current.cameraUpdateMs, m_current.dx12BridgeMs,
                m_current.gvTotalMs, m_current.gvLoadPendingMs, m_current.gvCaptureMs,
                m_current.gvHemiMs, m_current.gvDetailsCollectMs,
                m_current.r4BeginMs, m_current.r4RenderMs, m_current.r4EndMs, m_current.ttapiWaitMs,
                m_current.ttapiExecTotalMs, m_current.ttapiSoundMs, m_current.ttapiSeqParallelMs,
                m_current.ttapiLuaGcMs, m_current.ttapiSeqFrameMtMs,
                m_current.unattributedMs);
        }
    }
    WriteCsv(m_current);
    m_previousTelemetryMs = std::chrono::duration<double, std::milli>(Clock::now() - now).count();
}

bool EngineFrameTelemetry::ShouldBenchmarkQuit() const noexcept
{
    return m_benchmarkExitFrames > 0 && m_successfulScenePresents >= m_benchmarkExitFrames;
}

void EngineFrameTelemetry::FlushSummaryAndReset()
{
    if (!m_enabled || m_totalSamples == 0)
        return;

    const double n = static_cast<double>(m_totalSamples);
    Msg("ph_frame_attribution_summary: samples=%llu gameplay=%llu successful_presents=%llu max_ms=%.3f max_frame=%llu "
        "over_33ms=%llu over_50ms=%llu over_100ms=%llu "
        "mean_total_ms=%.3f win32_ms=%.3f frame_move_ms=%.3f cam_ms=%.3f "
        "dx12_cap_ms=%.3f dx12_render_ms=%.3f ttapi_submit_ms=%.3f r4_begin_ms=%.3f r4_render_ms=%.3f r4_end_ms=%.3f "
        "ttapi_wait_ms=%.3f d3d11_log_ms=%.3f unattr_ms=%.3f | "
        "ttapi_exec_ms=%.3f sound_ms=%.3f par_ms=%.3f lua_gc_ms=%.3f seq_mt_ms=%.3f | "
        "gv_total_ms=%.3f gv_load_ms=%.3f gv_cap_ms=%.3f gv_hemi_ms=%.3f gv_det_ms=%.3f",
        static_cast<unsigned long long>(m_totalSamples), static_cast<unsigned long long>(m_successfulScenePresents),
        static_cast<unsigned long long>(m_successfulScenePresents),
        m_maxFrameMs, static_cast<unsigned long long>(m_maxFrameIndex),
        static_cast<unsigned long long>(m_over33Ms), static_cast<unsigned long long>(m_over50Ms), static_cast<unsigned long long>(m_over100Ms),
        m_sumTotalMs / n, m_sumWin32MsgMs / n, m_sumFrameMoveMs / n, m_sumCameraMs / n,
        m_sumDx12CaptureMs / n, m_sumDx12BridgeMs / n, m_sumTtapiSubmitMs / n, m_sumR4BeginMs / n, m_sumR4RenderMs / n, m_sumR4EndMs / n,
        m_sumTtapiWaitMs / n, m_sumD3D11DebugMs / n, m_sumUnattributedMs / n,
        m_sumTtapiExecMs / n, m_sumTtapiSoundMs / n, m_sumTtapiSeqParallelMs / n, m_sumTtapiLuaGcMs / n, m_sumTtapiSeqFrameMtMs / n,
        m_sumGvTotalMs / n, m_sumGvLoadPendingMs / n, m_sumGvCaptureMs / n, m_sumGvHemiMs / n, m_sumGvDetailsMs / n);

    FlushCsvSummary();
    m_ring.fill({});
    m_ringCursor = 0;
    m_lastCompleted = {};
    m_lastFrameEnd = {};
    m_previousTelemetryMs = 0.0;
    m_totalSamples = 0;
    m_successfulScenePresents = 0;
    m_spikeCount = 0;
    m_over33Ms = 0;
    m_over50Ms = 0;
    m_over100Ms = 0;
    m_sumTotalMs = 0.0;
    m_sumWin32MsgMs = 0.0;
    m_sumFrameMoveMs = 0.0;
    m_sumCameraMs = 0.0;
    m_sumDx12CaptureMs = 0.0;
    m_sumDx12BridgeMs = 0.0;
    m_sumTtapiSubmitMs = 0.0;
    m_sumR4BeginMs = 0.0;
    m_sumR4RenderMs = 0.0;
    m_sumR4EndMs = 0.0;
    m_sumTtapiWaitMs = 0.0;
    m_sumD3D11DebugMs = 0.0;
    m_sumUnattributedMs = 0.0;
    m_sumTtapiExecMs = 0.0;
    m_sumTtapiSoundMs = 0.0;
    m_sumTtapiSeqParallelMs = 0.0;
    m_sumTtapiLuaGcMs = 0.0;
    m_sumTtapiSeqFrameMtMs = 0.0;
    m_sumGvTotalMs = 0.0;
    m_sumGvLoadPendingMs = 0.0;
    m_sumGvCaptureMs = 0.0;
    m_sumGvHemiMs = 0.0;
    m_sumGvDetailsMs = 0.0;
    m_maxFrameMs = 0.0;
    m_maxFrameIndex = 0;
}

size_t EngineFrameTelemetry::ExportSamples(EngineFrameSample* out, size_t maxCount) const noexcept
{
    if (!out)
        return 0;
    size_t count = 0;
    size_t available = (m_totalSamples >= kRingCapacity) ? kRingCapacity : m_totalSamples;
    size_t start = (m_ringCursor + kRingCapacity - available) % kRingCapacity;
    for (size_t i = 0; i < available && count < maxCount; ++i)
    {
        out[count++] = m_ring[(start + i) % kRingCapacity];
    }
    return count;
}
} // namespace ogsr_telemetry
