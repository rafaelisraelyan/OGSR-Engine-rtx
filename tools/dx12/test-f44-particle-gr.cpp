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
    constexpr uint32_t quads = 4097;
    Snapshot snapshot;
    snapshot.session = 1; snapshot.epoch = 2; snapshot.frame = 3;
    snapshot.emitters.push_back({"e", "s", "t", 0, Cull::None, 0, quads});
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
    const std::array<DrawMaterial, 1> material{{{5}}};
    DrawPlan order;
    if (!BuildDrawPlan(b, 1, 2, 3, material, order) || order.batches.size() != 1 ||
        order.batches[0].firstIndex != 0 || order.batches[0].indexCount != a.indices.size())
        return 4;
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
