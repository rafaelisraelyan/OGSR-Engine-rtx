#include <Windows.h>
#include "GameDx12J2APreparation.h"
#include "GameDx12ParticleDrawPlan.h"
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

#include "particle-gr-source.inc"

int main()
{
    using namespace gameparticle12;
    constexpr uint32_t quads = 40001;
    constexpr uint32_t emitters = 5003;
    Snapshot snapshot;
    snapshot.session = 1; snapshot.epoch = 2; snapshot.frame = 3;
    snapshot.mode = CaptureMode::Native;
    uint32_t cursor = 0;
    for (uint32_t e = 0; e < emitters; ++e)
    {
        const uint32_t last = quads * (e + 1) / emitters;
        snapshot.emitters.push_back({"e", "s", "t", 0, Cull::None, cursor, last - cursor});
        cursor = last;
    }
    snapshot.quads.resize(quads);
    for (uint32_t i = 0; i < quads; ++i)
    {
        snapshot.quads[i][0].x = float(i);
        if (i % 67 == 0)
            snapshot.quads[i][1].z = std::numeric_limits<float>::quiet_NaN();
    }
    std::vector<uint8_t> serial(quads, 255), parallel(quads, 255);
    std::vector<std::atomic<uint32_t>> visits(quads);
    ClassifyRange(snapshot.quads, serial, 0, quads);
    Prepared a, b;
    if (!BuildPackets(snapshot, 1, 2, serial, a))
        return 1;
    GameDx12GRRangeStats12 stats{};
    std::string reason;
    const auto classify = [&](uint32_t first, uint32_t last, uint32_t)
    {
        for (uint32_t i = first; i < last; ++i)
            if (visits[i].fetch_add(1) != 0)
                throw std::runtime_error("overlap");
        ClassifyRange(snapshot.quads, parallel, first, last);
    };
    if (!GameDx12GR_RunRanges(quads, 256, classify, stats, reason) ||
        serial != parallel || !BuildPackets(snapshot, 1, 2, parallel, b) || a != b)
        return 2;
    for (const auto& visit : visits)
        if (visit.load() != 1) return 3;
    const std::vector<DrawMaterial> material(emitters, {5});
    DrawPlan order;
    if (!BuildDrawPlan(b, 1, 2, 3, material, order) || order.batches.size() != emitters)
        return 4;
    uint32_t vertex = 0, index = 0;
    for (uint32_t e = 0; e < emitters; ++e)
    {
        const auto& batch = order.batches[e];
        if (batch.emitter != e || batch.firstIndex != index ||
            batch.blendId != 5 || batch.indexCount == 0 || batch.indexCount % 6)
            return 7;
        const uint32_t begin = quads * e / emitters;
        const uint32_t end = quads * (e + 1) / emitters;
        for (uint32_t q = begin; q < end; ++q)
        {
            if (q % 67 == 0)
                continue;
            if (b.indices[index] != vertex || b.vertices[vertex].x != float(q))
                return 8;
            vertex += 4;
            index += 6;
        }
        if (index != batch.firstIndex + batch.indexCount)
            return 9;
    }
    if (index != b.indices.size())
        return 10;
    std::printf("PASS serial/parallel/verify quads=%u indices=%zu workers=%u submitted=%llu completed=%llu\n",
        quads, b.indices.size(), stats.backgroundWorkers, static_cast<unsigned long long>(stats.submitted),
        static_cast<unsigned long long>(stats.completed));
    const auto failing = [](uint32_t first, uint32_t, uint32_t) {
        if (!first) throw std::runtime_error("particle-range-control");
    };
    if (GameDx12GR_RunRanges(quads, 256, failing, stats, reason) ||
        stats.submitted != stats.completed || stats.failures != 1 || stats.unobservedFailures ||
        reason != "particle-range-control")
        return 5;
    if (!GameDx12GR_RunRanges(quads, 256, [](uint32_t, uint32_t, uint32_t) {}, stats, reason))
        return 6;
    GameDx12J2A_Shutdown();
    std::puts("PASS actual GR worker failure drained and retry completed");
    return 0;
}
