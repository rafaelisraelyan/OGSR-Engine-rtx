#include "GameDx12RenderDiagnostics.h"

#include <array>
#include <cstdio>
#include <cstdint>
#include <span>

struct DiagnosticShadow
{
    std::array<std::span<const uint32_t>, 2> statics;
    std::span<const uint32_t> objects;
};

struct DiagnosticPreparation
{
    std::span<const uint8_t> statics;
    std::span<const uint8_t> objects;
    std::span<const DiagnosticShadow> shadows;
};

constexpr bool ChecksOnlyAcceptedPreparedOutputs()
{
    const uint8_t statics[]{1, 0, 1};
    const uint8_t objects[]{0, 1, 0, 1, 1};
    const uint32_t staticIndices[]{1, 1, 2};
    const uint32_t objectIndices[]{3, 5};
    const DiagnosticShadow shadows[] = {
        {{std::span(staticIndices), {}}, objectIndices},
        {{std::span(staticIndices).first(1), std::span(staticIndices).last(1)}, {}}
    };
    const DiagnosticPreparation prep{statics, objects, shadows};
    using gameaux12::DescribePreparedGeometry;
    using gameaux12::PreparedGeometryDiagnostics;
    return DescribePreparedGeometry(prep, true) == PreparedGeometryDiagnostics{2, 3, 5, 2} &&
        DescribePreparedGeometry(prep, false) == PreparedGeometryDiagnostics{} &&
        DescribePreparedGeometry(DiagnosticPreparation{}, true) == PreparedGeometryDiagnostics{};
}

static_assert(ChecksOnlyAcceptedPreparedOutputs());

int main()
{
    std::puts("PASS render inspector counts only accepted preparation and preserves packet multiplicity");
}
