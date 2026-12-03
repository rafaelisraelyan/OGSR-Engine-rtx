#include <Windows.h>
#include "GameDx12J2APreparation.h"
#include "GameDx12ParticleRenderer.h"
#include "gr/jobs/JobGroup.h"
#include "gr/jobs/JobSystem.h"

#include <atomic>
#include <charconv>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <stdexcept>

void Msg(const char* format, ...)
{
    va_list args;
    va_start(args, format);
    std::vprintf(format, args);
    va_end(args);
    std::puts("");
}

#include "gr-ranges-source.inc"
#include "particle-preparation-source.inc"

namespace
{
using namespace gameparticle12;

void Check(bool condition, const char* message)
{
    if (!condition)
        throw std::runtime_error(message);
}

Snapshot MakeSnapshot(const gameorder12::Frame& frame, uint32_t quads, uint32_t emitters, float tag)
{
    Snapshot snapshot;
    snapshot.session = frame.session;
    snapshot.epoch = frame.epoch;
    snapshot.frame = frame.frame;
    snapshot.mode = CaptureMode::Submitted;
    for (uint32_t i = 0; i < emitters; ++i)
    {
        const uint32_t first = quads * i / emitters;
        const uint32_t end = quads * (i + 1) / emitters;
        snapshot.emitters.push_back({"emitter", "particle/particle", "fx\\sheet", i, Cull::None, first, end - first});
    }
    snapshot.quads.resize(quads);
    for (uint32_t i = 0; i < quads; ++i)
    {
        snapshot.quads[i][0].x = static_cast<float>(i);
        snapshot.quads[i][0].z = tag;
        if (i % 67 == 0)
            snapshot.quads[i][1].u = std::numeric_limits<float>::quiet_NaN();
    }
    return snapshot;
}

HudCapture MakeHud(const gameorder12::Frame& world)
{
    HudCapture capture;
    capture.snapshot = MakeSnapshot(world, 3073, 9, 2.0f);
    auto& view = capture.submitted.view;
    view.identity = world;
    view.identity.domain = gameorder12::Domain::Hud;
    view.identity.viewProjection = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1.001f, 1, 0, 0, -0.01f, 0};
    view.projectionDepth = {1.001f, -0.01f, 1.0f, 0.0f};
    for (uint32_t i = 0; i < capture.snapshot.emitters.size(); ++i)
    {
        SelectedDraw draw{};
        draw.order.phase = gameorder12::Phase::ForwardDynamic;
        draw.order.ordinal = i + 1;
        draw.order.part = i + 1;
        draw.order.pass = 1;
        draw.material = {i % 2 ? 2u : 5u, 1, true, false};
        draw.sampler.address[0] = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        capture.submitted.particles.push_back(draw);
    }
    return capture;
}

void CheckPackets(const Snapshot& snapshot, const Prepared& prepared, float tag)
{
    Check(prepared.session == snapshot.session && prepared.epoch == snapshot.epoch &&
        prepared.frame == snapshot.frame && prepared.packets.size() == snapshot.emitters.size(), "packet identity");
    size_t index = 0;
    size_t vertex = 0;
    for (size_t emitter = 0; emitter < snapshot.emitters.size(); ++emitter)
    {
        const auto& span = snapshot.emitters[emitter];
        const auto& packet = prepared.packets[emitter];
        Check(packet.emitter == emitter && packet.firstIndex == index, "emitter order");
        for (uint32_t q = span.first; q < span.first + span.count; ++q)
        {
            if (q % 67 == 0)
                continue;
            Check(vertex < prepared.vertices.size() && index < prepared.indices.size(), "packet bounds");
            Check(prepared.vertices[vertex].x == static_cast<float>(q) &&
                prepared.vertices[vertex].z == tag && prepared.indices[index] == vertex, "producer order and domain");
            vertex += 4;
            index += 6;
        }
        Check(index == packet.firstIndex + packet.indexCount, "emitter index range");
    }
    Check(index == prepared.indices.size() && vertex == prepared.vertices.size(), "geometry extent");
}

void Gate()
{
    const gameorder12::Frame world{11, 22, 33, 44};
    const auto worldCapture = MakeSnapshot(world, 8193, 17, 1.0f);
    const auto sourceHud = MakeHud(world);
    Prepared serialWorld;
    std::optional<HudRenderInput> serialHud;
    for (const int mode : {0, 1, 2})
    {
        Prepared prepared;
        GameDx12GRRangeStats12 stats{};
        std::string reason;
        Check(!PrepareGeometry(worldCapture, mode != 0, mode == 2, prepared, stats, reason), "world geometry");
        const bool ranRanges = stats.submitted == 1 && stats.completed == stats.submitted;
        Check(mode == 0 ? stats.submitted == 0 : ranRanges, "actual GR ranges");
        auto capture = sourceHud;
        auto hud = PrepareHud(capture, world, mode != 0, mode == 2);
        Check(hud.has_value(), "HUD production preparation");
        Check(hud->submitted.view.identity.domain == gameorder12::Domain::Hud &&
            hud->keys.size() == sourceHud.snapshot.emitters.size() &&
            hud->inventory.names == std::vector<std::string>{"fx\\sheet"}, "HUD pass and texture ownership");
        for (size_t i = 0; i < hud->keys.size(); ++i)
            Check(hud->keys[i].selectedSampler == sourceHud.submitted.particles[i].sampler &&
                hud->keys[i].blend == sourceHud.submitted.particles[i].material.blendId, "selected pass material");
        CheckPackets(worldCapture, prepared, 1.0f);
        CheckPackets(sourceHud.snapshot, hud->geometry, 2.0f);
        if (mode == 0)
        {
            serialWorld = std::move(prepared);
            serialHud = std::move(hud);
        }
        else
            Check(serialWorld == prepared && serialHud->geometry == hud->geometry &&
                serialHud->keys == hud->keys, "serial/parallel/verify mismatch");
        std::printf("mode=%d workers=%u submitted=%llu completed=%llu world=8193 hud=3073\n",
            mode, stats.backgroundWorkers, static_cast<unsigned long long>(stats.submitted),
            static_cast<unsigned long long>(stats.completed));
    }

    auto bad = sourceHud;
    bad.submitted.view.identity.domain = gameorder12::Domain::World;
    Check(!PrepareHud(bad, world, true, true), "wrong domain accepted");
    bad = sourceHud;
    ++bad.submitted.view.identity.scene;
    Check(!PrepareHud(bad, world, true, true), "stale scene accepted");
    bad = sourceHud;
    bad.submitted.particles[1].order.ordinal = bad.submitted.particles[0].order.ordinal;
    Check(!PrepareHud(bad, world, true, true), "duplicate order accepted");
    bad = sourceHud;
    bad.submitted.particles.pop_back();
    Check(!PrepareHud(bad, world, true, true), "missing selected pass accepted");

    GameDx12GRRangeStats12 stats{};
    std::string reason;
    std::vector<std::atomic<unsigned>> visits(8193);
    std::atomic<uint32_t> rangeCount{0};
    std::atomic<uint64_t> threadMask{0};
    Check(GameDx12GR_RunRanges(8193, 256, [&](uint32_t first, uint32_t last, uint32_t worker)
    {
        ++rangeCount;
        if (worker < 64)
            threadMask.fetch_or(uint64_t{1} << worker);
        for (auto i = first; i < last; ++i)
            ++visits[i];
    }, stats, reason), "range ownership witness");
    for (const auto& visit : visits)
        Check(visit.load() == 1, "overlapping or missing GR ranges");
    std::printf("range_callbacks=%u thread_mask=0x%llx\n", rangeCount.load(),
        static_cast<unsigned long long>(threadMask.load()));
    const auto failOnce = [](uint32_t first, uint32_t, uint32_t)
    {
        if (first == 0)
            throw std::runtime_error("world-hud-worker-control");
    };
    Check(!GameDx12GR_RunRanges(8193, 256, failOnce, stats, reason) &&
        stats.submitted == stats.completed && stats.failures == 1 && !stats.unobservedFailures &&
        reason == "world-hud-worker-control", "worker failure did not drain");
    auto retry = sourceHud;
    auto hud = PrepareHud(retry, world, true, true);
    Check(hud && hud->geometry == serialHud->geometry, "retry after worker failure");
}
}

int main()
{
    try
    {
        Gate();
        GameDx12J2A_Shutdown();
        std::puts("PASS World/HUD production preparation, disjoint identity and order, fail/drain/retry");
        return 0;
    }
    catch (const std::exception& error)
    {
        std::fprintf(stderr, "FAIL %s\n", error.what());
        GameDx12J2A_Shutdown();
        return 1;
    }
}
