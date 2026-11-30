#pragma once

#include <algorithm>
#include <cstddef>

namespace gameaux12
{
struct PreparedGeometryDiagnostics
{
    std::size_t visibleStatics = 0;
    std::size_t visibleObjects = 0;
    std::size_t staticCasterPackets = 0;
    std::size_t objectCasterPackets = 0;
    bool operator==(const PreparedGeometryDiagnostics&) const = default;
};

// После fallback буферы подготовки могут содержать частичный результат.
// Диагностика учитывает только принятые данные текущего кадра.
template <class PreparedFrame>
constexpr PreparedGeometryDiagnostics DescribePreparedGeometry(const PreparedFrame& frame, bool accepted) noexcept
{
    if (!accepted)
        return {};
    const auto visible = [](const auto& mask) {
        return static_cast<std::size_t>(std::ranges::count_if(mask, [](auto value) { return value != 0; }));
    };
    PreparedGeometryDiagnostics result{visible(frame.statics), visible(frame.objects)};
    for (const auto& view : frame.shadows)
    {
        for (const auto& layout : view.statics)
            result.staticCasterPackets += layout.size();
        result.objectCasterPackets += view.objects.size();
    }
    return result;
}
}
