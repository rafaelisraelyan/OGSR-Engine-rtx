#include "GameDx12PassGraph.h"

#include <cstdio>

namespace
{
using namespace gamegraph12;

constexpr auto ReadState = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
constexpr auto WriteState = D3D12_RESOURCE_STATE_COPY_DEST;
constexpr std::array waterResource{Resource{1, ReadState, ReadState, false}};
constexpr std::array definedResource{Resource{1, ReadState, ReadState, true}};
constexpr std::array copy{Access{0, 0, 1, WriteState, Mode::Write}};
constexpr std::array sample{Access{0, 0, 1, ReadState, Mode::Read}};
constexpr std::array<uint32_t, 1> afterFirst{0};
constexpr std::array<uint32_t, 1> afterSecond{1};
constexpr std::array<uint32_t, 1> afterThird{2};

constexpr bool WaterCopy()
{
    const std::array passes{Pass{copy, {}}, Pass{sample, afterFirst}};
    const auto graph = Compile<1, 2, 1, 2>(waterResource, passes);
    if (graph.error != Error::None || graph.transitionCount != 2 ||
        graph.order != std::array<uint32_t, 2>{0, 1})
        return false;
    const auto& toCopy = graph.transitions[0];
    const auto& toRead = graph.transitions[1];
    const auto& range = graph.lifetimes[0][0];
    return toCopy.pass == 0 && toCopy.resource == 0 && toCopy.subresource == 0 &&
        toCopy.before == ReadState && toCopy.after == WriteState &&
        toRead.pass == 1 && toRead.resource == 0 && toRead.subresource == 0 &&
        toRead.before == WriteState && toRead.after == ReadState &&
        range.firstUse == 0 && range.lastUse == 1 && range.firstWrite == 0 && range.lastWrite == 0;
}

constexpr bool WaterCopyReadsExternalBackbuffer()
{
    constexpr uint32_t backbuffer = 1;
    std::array resources{waterResource[0], Resource{1, {}, {}, true, StateOwner::External}};
    constexpr std::array copyInputs{
        Access{backbuffer, 0, 1, D3D12_RESOURCE_STATE_COPY_SOURCE, Mode::Read}, copy[0]
    };
    const std::array passes{Pass{copyInputs, {}}, Pass{sample, afterFirst}};
    const auto graph = Compile<2, 2, 1, 4>(resources, passes);
    const auto& external = graph.lifetimes[backbuffer][0];
    if (graph.error != Error::None || graph.transitionCount != 2 ||
        graph.transitions[0].resource != 0 || graph.transitions[1].resource != 0 ||
        external.firstUse != 0 || external.lastUse != 0 || external.firstWrite != NoPass)
        return false;

    resources[backbuffer].initiallyDefined = false;
    const auto undefined = Compile<2, 2, 1, 4>(resources, passes);
    return undefined.error == Error::UndefinedRead && undefined.errorPass == 0 &&
        undefined.errorResource == backbuffer;
}

constexpr bool TransitiveAndDeterministic()
{
    const std::array passes{
        Pass{sample, afterSecond}, Pass{{}, afterThird}, Pass{copy, {}}, Pass{{}, {}}
    };
    const auto graph = Compile<1, 4, 1, 2>(waterResource, passes);
    return graph.error == Error::None && graph.order == std::array<uint32_t, 4>{2, 1, 0, 3} &&
        graph.transitionCount == 2 &&
        graph.transitions[0].pass == 2 && graph.transitions[1].pass == 0;
}

constexpr bool IndependentSubresources()
{
    constexpr std::array resources{Resource{2, ReadState, ReadState, false}};
    constexpr std::array otherCopy{Access{0, 1, 1, WriteState, Mode::Write}};
    const std::array noDependencies{Pass{copy, {}}, Pass{otherCopy, {}}};
    const auto graph = Compile<1, 2, 2, 4>(resources, noDependencies);
    return graph.error == Error::None && graph.transitionCount == 4 &&
        graph.transitions[0].subresource == 0 && graph.transitions[1].subresource == 1 &&
        graph.transitions[2].pass == NoPass && graph.transitions[2].subresource == 0 &&
        graph.transitions[3].pass == NoPass && graph.transitions[3].subresource == 1 &&
        graph.lifetimes[0][0].firstWrite == 0 && graph.lifetimes[0][1].firstWrite == 1;
}

constexpr bool RejectsInvalidGraphs()
{
    const std::array raw{Pass{copy, {}}, Pass{sample, {}}};
    const std::array war{Pass{sample, {}}, Pass{copy, {}}};
    const std::array waw{Pass{copy, {}}, Pass{copy, {}}};
    const std::array cycle{Pass{copy, afterSecond}, Pass{sample, afterFirst}};
    const std::array undefined{Pass{sample, {}}};
    const std::array ordered{Pass{copy, {}}, Pass{sample, afterFirst}};
    constexpr std::array invalidWrite{Access{0, 0, 1, ReadState, Mode::Write}};
    constexpr std::array invalidRange{Access{0, 0, UINT32_MAX, ReadState, Mode::Read}};
    constexpr std::array combined{
        Access{0, 0, 1, ReadState, Mode::Read}, Access{0, 0, 1, WriteState, Mode::Write}
    };
    return Compile<1, 2, 1, 2>(waterResource, raw).error == Error::MissingDependency &&
        Compile<1, 2, 1, 2>(definedResource, war).error == Error::MissingDependency &&
        Compile<1, 2, 1, 2>(definedResource, waw).error == Error::MissingDependency &&
        Compile<1, 2, 1, 2>(waterResource, cycle).error == Error::Cycle &&
        Compile<1, 1, 1, 2>(waterResource, undefined).error == Error::UndefinedRead &&
        Compile<1, 2, 1, 1>(waterResource, ordered).error == Error::TransitionCapacity &&
        Compile<1, 1, 1, 2>(definedResource, std::array{Pass{invalidWrite, {}}}).error == Error::InvalidState &&
        Compile<1, 1, 1, 2>(definedResource, std::array{Pass{invalidRange, {}}}).error == Error::InvalidRange &&
        Compile<1, 1, 1, 2>(definedResource, std::array{Pass{combined, {}}}).error == Error::DuplicateAccess &&
        Compile<1, 1, 1, 2>(definedResource, std::array{Pass{{}, afterSecond}}).error == Error::InvalidDependency;
}

constexpr bool ReadHazardsAndFinalState()
{
    constexpr std::array otherRead{Access{0, 0, 1, D3D12_RESOURCE_STATE_COPY_SOURCE, Mode::Read}};
    const std::array readRead{Pass{sample, {}}, Pass{sample, {}}};
    const std::array mismatchedRead{Pass{sample, {}}, Pass{otherRead, {}}};
    const std::array orderedRead{Pass{sample, {}}, Pass{otherRead, afterFirst}};
    const auto graph = Compile<1, 2, 1, 2>(definedResource, orderedRead);
    return Compile<1, 2, 1, 0>(definedResource, readRead).error == Error::None &&
        Compile<1, 2, 1, 2>(definedResource, mismatchedRead).error == Error::MissingDependency &&
        graph.error == Error::None && graph.transitionCount == 2 &&
        graph.transitions[1].pass == NoPass && graph.transitions[1].after == ReadState &&
        graph.lifetimes[0][0].firstWrite == NoPass;
}

static_assert(WaterCopy());
static_assert(WaterCopyReadsExternalBackbuffer());
static_assert(TransitiveAndDeterministic());
static_assert(IndependentSubresources());
static_assert(RejectsInvalidGraphs());
static_assert(ReadHazardsAndFinalState());
}

int main()
{
    std::puts("PASS legacy pass graph dependencies, order, state transitions and subresource lifetime");
}
