#pragma once

#include "GameDx12Surface.h"

#include <algorithm>
#include <vector>

namespace gameaux12
{
template <class Draw>
void SortDeferredDraws(std::vector<Draw>& draws, bool sortTransparency)
{
    // R1 сохраняет порядок непрозрачных накладок. В B4 вода (R4 priority 2)
    // идёт перед стеклом (priority 3), внутри группы порядок от дальних к ближним.
    const auto passPriority = [sortTransparency](const Draw& entry)
    {
        if (sortTransparency && entry.surface == SurfaceMode::Translucent)
        {
            const auto category = entry.transparency == TransparentMaterial::None
                ? TransparentMaterial::Glass : entry.transparency;
            return static_cast<unsigned>(category);
        }
        return IsBlended(entry.surface) ? 1u : 0u;
    };
    std::stable_sort(draws.begin(), draws.end(), [&](const Draw& left, const Draw& right)
    {
        const unsigned leftPriority = passPriority(left);
        const unsigned rightPriority = passPriority(right);
        if (leftPriority != rightPriority)
            return leftPriority < rightPriority;
        return leftPriority != 0 && left.depth > right.depth;
    });
}
}
