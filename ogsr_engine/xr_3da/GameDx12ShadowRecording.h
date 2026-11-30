#pragma once

#include "GameDx12NativeFrame.h"
#include "GameDx12ShadowSchedule.h"
#include "GameDx12ShadowBatchPlan.h"

#include <array>
#include <chrono>

namespace game_shadow12
{
enum class FixedShadowStage { None, Open, Dispatch, Close, Color };

template <class Draws>
struct FixedShadowResult
{
    Draws draws;
    HRESULT closed = E_PENDING;
    DWORD thread = 0;
    std::chrono::steady_clock::time_point start{};
    std::chrono::steady_clock::time_point end{};
};

// Для фиксированных карт входные переходы записываются в основной список,
// а обратные — в цветной. Dispatch ждёт все принятые задачи и при ошибке.
// Отменой кадра после возврата владеет вызывающий код.
template <class Pass, class Draw, class Accumulate, class Report, class Dispatch>
FixedShadowStage RecordFixedShadowPasses(GameDx12NativeFrame12::Recording& recording,
    std::span<const Pass> passes, bool prepared, bool sample, Draw&& draw, Accumulate&& accumulate,
    Report&& report, Dispatch&& dispatch)
{
    if (passes.empty())
        return FixedShadowStage::None;
    constexpr size_t maxViews = GameDx12NativeFrame12::kShadowListCount;
    if (passes.size() > maxViews)
        return FixedShadowStage::Open;
    const auto count = static_cast<uint32_t>(passes.size());
    const auto transition = [&](std::span<const Pass> batch, D3D12_RESOURCE_STATES before,
                                D3D12_RESOURCE_STATES after)
    {
        std::array<D3D12_RESOURCE_BARRIER, maxViews> barriers{};
        for (size_t index = 0; index < batch.size(); ++index)
        {
            const auto& pass = batch[index];
            barriers[index].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            barriers[index].Transition = {pass.resource, pass.slice, before, after};
        }
        recording.list->ResourceBarrier(static_cast<UINT>(batch.size()), barriers.data());
    };
    constexpr auto sampled = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    constexpr auto writable = D3D12_RESOURCE_STATE_DEPTH_WRITE;

    if (!recording.UsesShadowLists())
    {
        for (uint32_t index = 0; index < count; ++index)
        {
            const auto batch = passes.subspan(index, 1);
            transition(batch, sampled, writable);
            accumulate(index, draw(*recording.list, index));
            recording.list->OMSetRenderTargets(0, nullptr, FALSE, nullptr);
            transition(batch, writable, sampled);
        }
        return FixedShadowStage::None;
    }

    transition(passes, sampled, writable);
    using Draws = decltype(draw(*recording.list, 0u));
    std::array<ID3D12GraphicsCommandList*, maxViews> lists{};
    std::array<FixedShadowResult<Draws>, maxViews> results{};
    for (uint32_t index = 0; index < count; ++index)
        if (FAILED(recording.OpenShadowList(index, lists[index])))
            return FixedShadowStage::Open;

    const bool parallel = recording.UsesParallelShadowLists() && count > 1 && prepared;
    const auto work = [&](uint32_t first, uint32_t last, uint32_t)
    {
        for (uint32_t index = first; index < last; ++index)
        {
            auto& result = results[index];
            if (sample)
            {
                result.thread = GetCurrentThreadId();
                result.start = std::chrono::steady_clock::now();
            }
            result.draws = draw(*lists[index], index);
            result.closed = recording.CloseShadowList(index);
            if (sample)
                result.end = std::chrono::steady_clock::now();
        }
    };
    if (parallel)
    {
        if (!dispatch(count, work))
            return FixedShadowStage::Dispatch;
    }
    else
        work(0, count, 0);
    for (uint32_t index = 0; index < count; ++index)
    {
        if (FAILED(results[index].closed))
            return FixedShadowStage::Close;
        accumulate(index, results[index].draws);
    }
    report(parallel, std::span<const FixedShadowResult<Draws>>(results.data(), count));
    if (FAILED(recording.BeginColorList()))
        return FixedShadowStage::Color;
    transition(passes, writable, sampled);
    return FixedShadowStage::None;
}

struct ShadowRecordingPass
{
    uint32_t projection = 0;
    ShadowPageResources::View target{};
    uint32_t estimatedDraws = 1;
};

struct ShadowBatchOptions
{
    bool enabled = false;
    uint32_t maxParallelBatches = 1;
    uint32_t* outBatchCount = nullptr;
};

// Draw и Dispatch заимствуют неизменяемый снимок. Dispatch ждёт всех
// принятых работ и на ошибке. Владелец переводит кадр в цвет ровно один раз.
template<class Draw, class Dispatch>
HRESULT RecordShadowPasses(GameDx12NativeFrame12::Recording& recording,
    std::span<const ShadowRecordingPass> passes, Draw&& draw, Dispatch&& dispatch,
    ShadowBatchOptions options = {})
{
    if (options.outBatchCount)
        *options.outBatchCount = 0;
    if (passes.empty())
        return S_OK;
    if (!recording.frame || !recording.list || passes.size() >= UINT32_MAX - 2)
        return E_INVALIDARG;

    const auto record = [&]() -> HRESULT
    {
        const auto count = static_cast<uint32_t>(passes.size());
        std::vector<uint32_t> ids;
        ids.reserve(count);
        for (const auto& pass : passes)
        {
            if (!pass.target.resource || !pass.target.dsv.ptr || !pass.target.resolution ||
                (!ids.empty() && ids.back() >= pass.projection))
                return E_INVALIDARG;
            ids.push_back(pass.projection);
        }

        const auto timing = recording.SetShadowTimingViews(ids);
        if (FAILED(timing))
            return timing;
        const bool separate = recording.UsesShadowLists();
        std::vector<ShadowBatchRange> batches;
        if (separate && options.enabled)
        {
            std::vector<uint32_t> weights;
            weights.reserve(count);
            for (const auto& pass : passes)
                weights.push_back(pass.estimatedDraws);
            if (!options.maxParallelBatches || !PlanShadowBatches(weights,
                recording.UsesParallelShadowLists() ? options.maxParallelBatches : 1u, batches))
                return E_INVALIDARG;
        }
        else
            for (uint32_t i = 0; i < count; ++i)
                batches.push_back({i, i + 1});
        const auto batchCount = static_cast<uint32_t>(batches.size());
        std::vector<ID3D12GraphicsCommandList*> lists(batchCount, recording.list);
        std::vector<HRESULT> results(count, E_PENDING);
        if (separate)
            for (uint32_t i = 0; i < batchCount; ++i)
            {
                const auto hr = recording.OpenShadowList(i, lists[i]);
                if (FAILED(hr))
                    return hr;
            }

        const auto work = [&](uint32_t first, uint32_t last, uint32_t)
        {
            for (uint32_t batch = first; batch < last; ++batch)
            {
              for (uint32_t i = batches[batch].first; i < batches[batch].last; ++i)
              {
                const auto& pass = passes[i];
                const auto& target = pass.target;
                auto& list = *lists[batch];
                recording.StampShadow(list, pass.projection, false);
                D3D12_RESOURCE_BARRIER barrier{};
                barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
                barrier.Transition = {target.resource, target.slice,
                    D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_DEPTH_WRITE};
                list.ResourceBarrier(1, &barrier);
                const D3D12_VIEWPORT viewport{0, 0, static_cast<float>(target.resolution),
                    static_cast<float>(target.resolution), 0, 1};
                const D3D12_RECT scissor{0, 0, static_cast<LONG>(target.resolution),
                    static_cast<LONG>(target.resolution)};
                list.RSSetViewports(1, &viewport);
                list.RSSetScissorRects(1, &scissor);
                list.OMSetRenderTargets(0, nullptr, FALSE, &target.dsv);
                list.ClearDepthStencilView(target.dsv, D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0, nullptr);
                const auto hr = draw(list, i);
                std::swap(barrier.Transition.StateBefore, barrier.Transition.StateAfter);
                list.ResourceBarrier(1, &barrier);
                recording.StampShadow(list, pass.projection, true);
                results[i] = hr;
              }
              const auto close = separate ? recording.CloseShadowList(batch) : S_OK;
              if (FAILED(close) && SUCCEEDED(results[batches[batch].last - 1]))
                  results[batches[batch].last - 1] = close;
            }
        };

        if (separate && recording.UsesParallelShadowLists() && batchCount > 1)
        {
            const auto hr = dispatch(batchCount, work);
            if (FAILED(hr))
                return hr;
        }
        else
            work(0, batchCount, 0);

        for (const auto hr : results)
            if (FAILED(hr))
                return hr;
        const auto color = separate ? recording.BeginColorList() : S_OK;
        if (SUCCEEDED(color) && options.outBatchCount)
            *options.outBatchCount = separate ? batchCount : 1;
        return color;
    };

    HRESULT hr;
    try { hr = record(); }
    catch (const std::bad_alloc&) { hr = E_OUTOFMEMORY; }
    catch (...) { hr = E_FAIL; }
    if (FAILED(hr))
        recording.frame->Cancel();
    return hr;
}

template<class Draw, class Dispatch>
HRESULT RecordShadowSchedule(GameDx12NativeFrame12::Recording& recording, const ShadowPageResources& pages,
    std::span<const ScheduledShadowView> views, Draw&& draw, Dispatch&& dispatch,
    ShadowBatchOptions options = {})
{
    if (options.outBatchCount)
        *options.outBatchCount = 0;
    std::vector<ShadowRecordingPass> passes;
    passes.reserve(views.size());
    for (const auto& view : views)
    {
        ShadowPageResources::View target;
        if (!pages.GetView(view.page, view.slice, target) || target.resolution != view.resolution)
        {
            if (recording.frame)
                recording.frame->Cancel();
            return E_INVALIDARG;
        }
        passes.push_back({view.projection, target, view.packets.count});
    }
    return RecordShadowPasses(recording, passes, [&](ID3D12GraphicsCommandList& list, uint32_t index)
    {
        return draw(list, views[index], passes[index].target);
    }, std::forward<Dispatch>(dispatch), options);
}
}
