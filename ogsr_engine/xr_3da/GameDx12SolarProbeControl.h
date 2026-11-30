#pragma once

#include <cstdint>

namespace gamesolar12
{
enum class ProbePhase { Idle, Queued, Capturing, Completed };

struct ProbeControl
{
    ProbePhase phase = ProbePhase::Idle;
    uint32_t remaining = 0;

    bool Request() noexcept
    {
        if (phase != ProbePhase::Idle)
            return false;
        phase = ProbePhase::Queued;
        return true;
    }

    bool Start(const char* waitReason, uint32_t budget) noexcept
    {
        if (phase != ProbePhase::Queued || waitReason || !budget)
            return false;
        remaining = budget;
        phase = ProbePhase::Capturing;
        return true;
    }

    bool Sample(bool accepted) noexcept
    {
        if (!accepted || phase != ProbePhase::Capturing || --remaining != 0)
            return false;
        phase = ProbePhase::Completed;
        return true;
    }

    bool Interrupt(bool discardQueued) noexcept
    {
        if (phase != ProbePhase::Capturing && !(discardQueued && phase == ProbePhase::Queued))
            return false;
        remaining = 0;
        phase = ProbePhase::Idle;
        return true;
    }
};
}
