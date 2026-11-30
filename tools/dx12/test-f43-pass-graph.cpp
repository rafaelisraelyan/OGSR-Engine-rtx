#include "GameDx12PassGraph.h"

#include <cstdio>

namespace
{
using namespace gamegraph12;

constexpr auto ReadState = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
constexpr auto WriteState = D3D12_RESOURCE_STATE_COPY_DEST;
constexpr std::array waterResource{Resource{1, ReadState, ReadState, false}};
constexpr std::array definedResource{Resource{1, ReadState, ReadState, true}};
constexpr std::array copy{Access{0, 0, 1, WriteState, Mode::FullWrite}};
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
        range.firstUse == 0 && range.lastUse == 1 && range.firstWrite == 0 && range.lastWrite == 0 &&
        !range.hasFinalTransition;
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
    constexpr std::array otherCopy{Access{0, 1, 1, WriteState, Mode::FullWrite}};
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
    constexpr std::array invalidWrite{Access{0, 0, 1, ReadState, Mode::FullWrite}};
    constexpr std::array invalidRange{Access{0, 0, UINT32_MAX, ReadState, Mode::Read}};
    constexpr std::array combined{
        Access{0, 0, 1, ReadState, Mode::Read}, Access{0, 0, 1, WriteState, Mode::FullWrite}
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
        graph.lifetimes[0][0].firstWrite == NoPass && graph.lifetimes[0][0].lastUse == 1 &&
        graph.lifetimes[0][0].hasFinalTransition;
}

constexpr bool HasNoExecutionPlan(const auto& graph)
{
    if (graph.transitionCount != 0)
        return false;
    for (const uint32_t pass : graph.order)
        if (pass != NoPass)
            return false;
    for (const auto& resource : graph.lifetimes)
        for (const auto& lifetime : resource)
            if (lifetime.firstUse != NoPass || lifetime.lastUse != NoPass ||
                lifetime.firstWrite != NoPass || lifetime.lastWrite != NoPass || lifetime.hasFinalTransition)
                return false;
    return true;
}

constexpr bool FinalBarrierOnly()
{
    constexpr std::array resources{
        Resource{1, ReadState, WriteState, false},
        Resource{1, ReadState, ReadState, true},
        Resource{1, ReadState, WriteState, true, StateOwner::External}
    };
    constexpr std::array<Pass, 0> passes{};
    const auto graph = Compile<3, 0, 1, 1>(resources, passes);
    const auto& lifetime = graph.lifetimes[0][0];
    const auto exhausted = Compile<3, 0, 1, 0>(resources, passes);
    return graph.error == Error::None && graph.transitionCount == 1 &&
        graph.transitions[0] == Transition{NoPass, 0, 0, ReadState, WriteState} &&
        lifetime.firstUse == NoPass && lifetime.lastUse == NoPass &&
        lifetime.firstWrite == NoPass && lifetime.lastWrite == NoPass && lifetime.hasFinalTransition &&
        !graph.lifetimes[1][0].hasFinalTransition && !graph.lifetimes[2][0].hasFinalTransition &&
        exhausted.error == Error::TransitionCapacity && exhausted.errorPass == NoPass &&
        exhausted.errorResource == 0 && HasNoExecutionPlan(exhausted);
}

constexpr bool PartialWritesAndReadModifyWrite()
{
    constexpr auto renderTarget = D3D12_RESOURCE_STATE_RENDER_TARGET;
    constexpr std::array partial{Access{0, 0, 1, renderTarget, Mode::PartialWrite}};
    constexpr std::array clear{Access{0, 0, 1, renderTarget, Mode::FullWrite}};
    constexpr std::array blend{Access{0, 0, 1, renderTarget, Mode::ReadModifyWrite}};
    constexpr std::array depthLoad{
        Access{0, 0, 1, D3D12_RESOURCE_STATE_DEPTH_WRITE, Mode::ReadModifyWrite}
    };
    const std::array partialRead{Pass{partial, {}}, Pass{sample, afterFirst}};
    const std::array clearBlendRead{Pass{clear, {}}, Pass{blend, afterFirst}, Pass{sample, afterSecond}};
    const std::array partialClearRead{Pass{partial, {}}, Pass{clear, afterFirst}, Pass{sample, afterSecond}};
    const auto undefinedRead = Compile<1, 2, 1, 2>(waterResource, partialRead);
    const auto undefinedBlend = Compile<1, 1, 1, 2>(waterResource, std::array{Pass{blend, {}}});
    const auto definedBlend = Compile<1, 3, 1, 2>(waterResource, clearBlendRead);
    const auto depth = Compile<1, 1, 1, 2>(definedResource, std::array{Pass{depthLoad, {}}});
    return undefinedRead.error == Error::UndefinedRead && undefinedRead.errorPass == 1 &&
        undefinedRead.errorResource == 0 && HasNoExecutionPlan(undefinedRead) &&
        undefinedBlend.error == Error::UndefinedRead && HasNoExecutionPlan(undefinedBlend) &&
        Compile<1, 2, 1, 2>(definedResource, partialRead).error == Error::None &&
        Compile<1, 3, 1, 2>(waterResource, partialClearRead).error == Error::None &&
        definedBlend.error == Error::None && definedBlend.lifetimes[0][0].lastWrite == 1 &&
        depth.error == Error::None && depth.lifetimes[0][0].firstWrite == 0;
}

constexpr bool ExternalAccessHazards()
{
    constexpr auto renderTarget = D3D12_RESOURCE_STATE_RENDER_TARGET;
    constexpr std::array external{Resource{1, ReadState, WriteState, true, StateOwner::External}};
    constexpr std::array partial{Access{0, 0, 1, renderTarget, Mode::PartialWrite}};
    constexpr std::array blend{Access{0, 0, 1, renderTarget, Mode::ReadModifyWrite}};
    const std::array ordered{Pass{partial, {}}, Pass{blend, afterFirst}, Pass{sample, afterSecond}};
    const auto graph = Compile<1, 3, 1, 0>(external, ordered);
    return graph.error == Error::None && graph.transitionCount == 0 &&
        !graph.lifetimes[0][0].hasFinalTransition && graph.lifetimes[0][0].lastUse == 2 &&
        graph.lifetimes[0][0].lastWrite == 1 &&
        Compile<1, 2, 1, 0>(external, std::array{Pass{partial, {}}, Pass{sample, {}}}).error ==
            Error::MissingDependency &&
        Compile<1, 2, 1, 0>(external, std::array{Pass{sample, {}}, Pass{blend, {}}}).error ==
            Error::MissingDependency &&
        Compile<1, 2, 1, 0>(external, std::array{Pass{partial, {}}, Pass{blend, {}}}).error ==
            Error::MissingDependency;
}

constexpr bool RejectsUnsupportedDeclarationsAndLateFailure()
{
    constexpr std::array duplicateDependency{0u, 0u};
    constexpr std::array invalidOwner{Resource{1, ReadState, ReadState, true, static_cast<StateOwner>(99)}};
    constexpr std::array invalidMode{Access{0, 0, 1, ReadState, static_cast<Mode>(99)}};
    constexpr std::array uav{
        Access{0, 0, 1, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, Mode::PartialWrite}
    };
    constexpr std::array readWriteBits{
        Access{0, 0, 1, static_cast<D3D12_RESOURCE_STATES>(
            static_cast<uint32_t>(D3D12_RESOURCE_STATE_RENDER_TARGET) | static_cast<uint32_t>(ReadState)),
            Mode::ReadModifyWrite}
    };
    constexpr std::array copyReadModifyWrite{Access{0, 0, 1, WriteState, Mode::ReadModifyWrite}};
    const auto exhausted = Compile<1, 2, 1, 1>(waterResource,
        std::array{Pass{copy, {}}, Pass{sample, afterFirst}});
    return exhausted.error == Error::TransitionCapacity && exhausted.errorPass == 1 &&
        exhausted.errorResource == 0 && HasNoExecutionPlan(exhausted) &&
        Compile<1, 0, 1, 0>(invalidOwner, std::array<Pass, 0>{}).error == Error::InvalidResource &&
        Compile<1, 2, 1, 2>(waterResource, std::array{Pass{copy, {}}, Pass{sample, duplicateDependency}}).error ==
            Error::InvalidDependency &&
        Compile<1, 1, 1, 2>(definedResource, std::array{Pass{invalidMode, {}}}).error == Error::InvalidState &&
        Compile<1, 1, 1, 2>(definedResource, std::array{Pass{uav, {}}}).error == Error::InvalidState &&
        Compile<1, 1, 1, 2>(definedResource, std::array{Pass{readWriteBits, {}}}).error == Error::InvalidState &&
        Compile<1, 1, 1, 2>(definedResource, std::array{Pass{copyReadModifyWrite, {}}}).error == Error::InvalidState;
}

constexpr bool WaterReadsDepthAndRestoresWrite()
{
    constexpr uint32_t depth = 2;
    constexpr auto depthWrite = D3D12_RESOURCE_STATE_DEPTH_WRITE;
    constexpr auto depthRead = static_cast<D3D12_RESOURCE_STATES>(
        static_cast<uint32_t>(D3D12_RESOURCE_STATE_DEPTH_READ) | static_cast<uint32_t>(ReadState));
    std::array resources{waterResource[0], Resource{1, {}, {}, true, StateOwner::External},
        Resource{1, depthWrite, depthWrite, true}};
    constexpr std::array copyInputs{
        Access{1, 0, 1, D3D12_RESOURCE_STATE_COPY_SOURCE, Mode::Read}, copy[0]
    };
    constexpr std::array sampleInputs{sample[0], Access{depth, 0, 1, depthRead, Mode::Read}};
    const std::array passes{Pass{copyInputs, {}}, Pass{sampleInputs, afterFirst}};
    const auto graph = Compile<3, 2, 1, 4>(resources, passes);
    const auto& lifetime = graph.lifetimes[depth][0];
    resources[depth].initiallyDefined = false;
    const auto undefined = Compile<3, 2, 1, 4>(resources, passes);
    return graph.error == Error::None && graph.transitionCount == 4 && graph.transitions == std::array{
            Transition{0, 0, 0, ReadState, WriteState}, Transition{1, 0, 0, WriteState, ReadState},
            Transition{1, depth, 0, depthWrite, depthRead}, Transition{NoPass, depth, 0, depthRead, depthWrite}
        } &&
        lifetime.firstUse == 1 && lifetime.lastUse == 1 && lifetime.firstWrite == NoPass &&
        lifetime.hasFinalTransition && undefined.error == Error::UndefinedRead &&
        undefined.errorPass == 1 && undefined.errorResource == depth && HasNoExecutionPlan(undefined);
}

static_assert(WaterReadsDepthAndRestoresWrite());
static_assert(FinalBarrierOnly());
static_assert(PartialWritesAndReadModifyWrite());
static_assert(ExternalAccessHazards());
static_assert(RejectsUnsupportedDeclarationsAndLateFailure());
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
