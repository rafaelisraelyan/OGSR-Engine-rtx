#pragma once

#include <d3d12.h>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace gamegraph12
{
inline constexpr uint32_t NoPass = UINT32_MAX;

enum class StateOwner { Graph, External };

struct Resource
{
    uint32_t subresources;
    // Граничные состояния применяются только для Graph. Для External их ведёт владелец.
    D3D12_RESOURCE_STATES initialState;
    D3D12_RESOURCE_STATES finalState;
    bool initiallyDefined;
    StateOwner stateOwner = StateOwner::Graph;
};

// FullWrite определяет весь подресурс, например при полной копии или очистке.
// PartialWrite сохраняет определённость входа. ReadModifyWrite требует определённого входа.
enum class Mode { Read, FullWrite, PartialWrite, ReadModifyWrite };

struct Access
{
    uint32_t resource;
    uint32_t firstSubresource;
    uint32_t count;
    D3D12_RESOURCE_STATES state;
    Mode mode;
};

// Идентификаторы ресурсов и проходов — индексы массивов, переданных Compile.
struct Pass
{
    std::span<const Access> accesses;
    std::span<const uint32_t> dependencies;
};

enum class Error
{
    None, InvalidResource, InvalidDependency, InvalidRange, InvalidState, DuplicateAccess,
    Cycle, MissingDependency, UndefinedRead, TransitionCapacity,
};

struct Transition
{
    uint32_t pass;
    uint32_t resource;
    uint32_t subresource;
    D3D12_RESOURCE_STATES before;
    D3D12_RESOURCE_STATES after;

    constexpr bool operator==(const Transition&) const noexcept = default;
};

// Индексы обычных проходов в порядке исполнения. Финальный переход при наличии
// использует подресурс после этих проходов, даже если их нет. Освобождением
// ресурсов управляет владелец отправки команд по фактическому fence.
struct Lifetime
{
    uint32_t firstUse = NoPass;
    uint32_t lastUse = NoPass;
    uint32_t firstWrite = NoPass;
    uint32_t lastWrite = NoPass;
    bool hasFinalTransition = false;
};

template <size_t ResourceCount, size_t PassCount, size_t MaxSubresources, size_t MaxTransitions>
struct Plan
{
    Error error = Error::None;
    uint32_t errorPass = NoPass;
    uint32_t errorResource = UINT32_MAX;
    std::array<uint32_t, PassCount> order{};
    std::array<std::array<Lifetime, MaxSubresources>, ResourceCount> lifetimes{};
    size_t transitionCount = 0;
    std::array<Transition, MaxTransitions> transitions{};
};

namespace detail
{
// Tracker описывает переходы direct queue для растровых проходов и копирования.
// UAV, DXR и видео требуют дополнительных правил синхронизации.
template <typename... States>
constexpr uint32_t StateMask(States... states) noexcept
{
    return (static_cast<uint32_t>(states) | ...);
}

inline constexpr uint32_t ReadStates = StateMask(
    D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER, D3D12_RESOURCE_STATE_INDEX_BUFFER,
    D3D12_RESOURCE_STATE_DEPTH_READ, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,
    D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT,
    D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_RESOLVE_SOURCE,
    D3D12_RESOURCE_STATE_SHADING_RATE_SOURCE);
inline constexpr uint32_t WriteStates = StateMask(
    D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_DEPTH_WRITE,
    D3D12_RESOURCE_STATE_STREAM_OUT, D3D12_RESOURCE_STATE_COPY_DEST,
    D3D12_RESOURCE_STATE_RESOLVE_DEST);

constexpr bool ValidRead(uint32_t bits) noexcept
{
    return bits != 0 && (bits & ~ReadStates) == 0;
}

constexpr bool ValidWrite(uint32_t bits) noexcept
{
    return bits != 0 && (bits & ~WriteStates) == 0 && (bits & (bits - 1)) == 0;
}

constexpr bool ValidAccess(const Access& access) noexcept
{
    const auto bits = static_cast<uint32_t>(access.state);
    switch (access.mode)
    {
    case Mode::Read:
        return ValidRead(bits);
    case Mode::FullWrite:
    case Mode::PartialWrite:
        return ValidWrite(bits);
    case Mode::ReadModifyWrite:
        // Смешивание и сохранение содержимого растровых целей.
        return access.state == D3D12_RESOURCE_STATE_RENDER_TARGET ||
            access.state == D3D12_RESOURCE_STATE_DEPTH_WRITE;
    }
    return false;
}

constexpr bool ValidBoundary(D3D12_RESOURCE_STATES state) noexcept
{
    const auto bits = static_cast<uint32_t>(state);
    return bits == 0 || ValidRead(bits) || ValidWrite(bits);
}

constexpr bool Overlap(const Access& left, const Access& right) noexcept
{
    return left.resource == right.resource &&
        left.firstSubresource < right.firstSubresource + right.count &&
        right.firstSubresource < left.firstSubresource + left.count;
}
}

template <size_t ResourceCount, size_t PassCount, size_t MaxSubresources, size_t MaxTransitions>
constexpr auto Compile(const std::array<Resource, ResourceCount>& resources,
                       const std::array<Pass, PassCount>& passes) noexcept
{
    static_assert(ResourceCount < UINT32_MAX && PassCount < NoPass);
    using Result = Plan<ResourceCount, PassCount, MaxSubresources, MaxTransitions>;
    Result result{};
    const auto fail = [](Error error, uint32_t pass, uint32_t resource = UINT32_MAX)
    {
        Result rejected{};
        rejected.error = error;
        rejected.errorPass = pass;
        rejected.errorResource = resource;
        rejected.order.fill(NoPass);
        return rejected;
    };

    struct State
    {
        D3D12_RESOURCE_STATES current{};
        bool defined = false;
    };
    std::array<std::array<State, MaxSubresources>, ResourceCount> states{};
    for (uint32_t resource = 0; resource < ResourceCount; ++resource)
    {
        const auto& imported = resources[resource];
        if (imported.subresources == 0 || imported.subresources > MaxSubresources ||
            (imported.stateOwner != StateOwner::Graph && imported.stateOwner != StateOwner::External))
            return fail(Error::InvalidResource, NoPass, resource);
        const bool ownsState = imported.stateOwner == StateOwner::Graph;
        if (ownsState && (!detail::ValidBoundary(imported.initialState) || !detail::ValidBoundary(imported.finalState)))
            return fail(Error::InvalidState, NoPass, resource);
        for (uint32_t subresource = 0; subresource < imported.subresources; ++subresource)
        {
            auto& state = states[resource][subresource];
            state.defined = imported.initiallyDefined;
            if (ownsState)
                state.current = imported.initialState;
        }
    }

    std::array<std::array<bool, PassCount>, PassCount> requiresPass{};
    for (uint32_t pass = 0; pass < PassCount; ++pass)
    {
        for (const uint32_t dependency : passes[pass].dependencies)
        {
            if (dependency >= PassCount || requiresPass[pass][dependency])
                return fail(Error::InvalidDependency, pass);
            requiresPass[pass][dependency] = true;
        }
        const auto accesses = passes[pass].accesses;
        for (size_t index = 0; index < accesses.size(); ++index)
        {
            const auto& access = accesses[index];
            if (access.resource >= ResourceCount)
                return fail(Error::InvalidResource, pass, access.resource);
            const auto subresources = resources[access.resource].subresources;
            if (access.count == 0 || access.firstSubresource >= subresources ||
                access.count > subresources - access.firstSubresource)
                return fail(Error::InvalidRange, pass, access.resource);
            if (!detail::ValidAccess(access))
                return fail(Error::InvalidState, pass, access.resource);
            for (size_t previous = 0; previous < index; ++previous)
            {
                if (detail::Overlap(access, accesses[previous]))
                    return fail(Error::DuplicateAccess, pass, access.resource);
            }
        }
    }

    std::array<bool, PassCount> scheduled{};
    for (size_t position = 0; position < PassCount; ++position)
    {
        uint32_t next = NoPass;
        for (uint32_t pass = 0; pass < PassCount; ++pass)
        {
            if (scheduled[pass])
                continue;
            bool ready = true;
            for (const uint32_t dependency : passes[pass].dependencies)
                ready &= scheduled[dependency];
            if (!ready)
                continue;
            next = pass;
            break;
        }
        if (next == NoPass)
            return fail(Error::Cycle, NoPass);
        scheduled[next] = true;
        result.order[position] = next;
        for (const uint32_t dependency : passes[next].dependencies)
            for (uint32_t ancestor = 0; ancestor < PassCount; ++ancestor)
                if (requiresPass[dependency][ancestor])
                    requiresPass[next][ancestor] = true;
    }

    for (size_t position = 0; position < PassCount; ++position)
    {
        const uint32_t pass = result.order[position];
        for (size_t previous = 0; previous < position; ++previous)
        {
            const uint32_t earlier = result.order[previous];
            if (requiresPass[pass][earlier])
                continue;
            for (const auto& access : passes[pass].accesses)
                for (const auto& other : passes[earlier].accesses)
                    if (detail::Overlap(access, other) &&
                        (access.mode != Mode::Read || other.mode != Mode::Read || access.state != other.state))
                        return fail(Error::MissingDependency, pass, access.resource);
        }
    }

    const auto transition = [&](uint32_t pass, uint32_t resource, uint32_t subresource,
                                D3D12_RESOURCE_STATES required)
    {
        if (resources[resource].stateOwner != StateOwner::Graph)
            return true;
        auto& current = states[resource][subresource].current;
        if (current == required)
            return true;
        if (result.transitionCount == MaxTransitions)
            return false;
        result.transitions[result.transitionCount++] = {pass, resource, subresource, current, required};
        if (pass == NoPass)
            result.lifetimes[resource][subresource].hasFinalTransition = true;
        current = required;
        return true;
    };

    for (const uint32_t pass : result.order)
    {
        for (const auto& access : passes[pass].accesses)
        {
            for (uint32_t subresource = access.firstSubresource;
                 subresource < access.firstSubresource + access.count; ++subresource)
            {
                auto& state = states[access.resource][subresource];
                auto& lifetime = result.lifetimes[access.resource][subresource];
                if ((access.mode == Mode::Read || access.mode == Mode::ReadModifyWrite) && !state.defined)
                    return fail(Error::UndefinedRead, pass, access.resource);
                if (!transition(pass, access.resource, subresource, access.state))
                    return fail(Error::TransitionCapacity, pass, access.resource);
                if (lifetime.firstUse == NoPass)
                    lifetime.firstUse = pass;
                lifetime.lastUse = pass;
                if (access.mode != Mode::Read)
                {
                    if (access.mode == Mode::FullWrite)
                        state.defined = true;
                    if (lifetime.firstWrite == NoPass)
                        lifetime.firstWrite = pass;
                    lifetime.lastWrite = pass;
                }
            }
        }
    }
    for (uint32_t resource = 0; resource < ResourceCount; ++resource)
        for (uint32_t subresource = 0; subresource < resources[resource].subresources; ++subresource)
            if (!transition(NoPass, resource, subresource, resources[resource].finalState))
                return fail(Error::TransitionCapacity, NoPass, resource);
    return result;
}

// Ресурсы и границы плана определяет владелец проходов. Здесь применяется
// только пакет переходов, уже проверенный компилятором графа.
template <size_t ResourceCount, size_t PassCount, size_t MaxSubresources, size_t MaxTransitions>
void RecordTransitions(ID3D12GraphicsCommandList& list,
    const Plan<ResourceCount, PassCount, MaxSubresources, MaxTransitions>& plan,
    uint32_t pass, const std::array<ID3D12Resource*, ResourceCount>& resources) noexcept
{
    std::array<D3D12_RESOURCE_BARRIER, MaxTransitions> barriers{};
    UINT count = 0;
    for (size_t i = 0; i < plan.transitionCount; ++i)
    {
        const auto& transition = plan.transitions[i];
        if (transition.pass != pass)
            continue;
        auto& barrier = barriers[count++];
        barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barrier.Transition = {resources[transition.resource], transition.subresource,
            transition.before, transition.after};
    }
    if (count != 0)
        list.ResourceBarrier(count, barriers.data());
}

}
