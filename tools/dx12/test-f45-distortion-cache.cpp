#include <Windows.h>
#include <d3d12sdklayers.h>
#include <dxgi1_6.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#include "GameDx12Distortion.h"

namespace
{
using Microsoft::WRL::ComPtr;

void Check(bool ok, const char* msg)
{
    if (!ok)
    {
        std::fprintf(stderr, "FAIL: %s\n", msg);
        std::exit(1);
    }
}

void Require(HRESULT hr, const char* msg)
{
    if (FAILED(hr))
    {
        std::fprintf(stderr, "FAIL: %s hr=0x%08X\n", msg, static_cast<unsigned>(hr));
        std::exit(1);
    }
}

void FillQuads(gamedistortion12::Frame& frame, size_t count)
{
    frame.draws.clear();
    frame.particles.quads.resize(count);
    for (size_t i = 0; i < count; ++i)
    {
        auto& q = frame.particles.quads[i];
        for (int v = 0; v < 4; ++v)
            q[v] = {(v == 1 || v == 3) ? 0.5f : -0.5f, (v < 2) ? 0.5f : -0.5f, 0.5f, 0xffffffffu,
                (v == 1 || v == 3) ? 1.0f : 0.0f, (v < 2) ? 0.0f : 1.0f};
    }
    if (count > 0)
    {
        gamedistortion12::Draw draw{};
        draw.program = gamedistortion12::Program::Particle;
        draw.firstQuad = 0;
        draw.quadCount = static_cast<uint32_t>(count);
        draw.state.depthWrite = false;
        draw.state.sourceColor = false;
        draw.state.cull = D3D12_CULL_MODE_NONE;
        frame.draws.push_back(draw);
    }
    frame.identity.viewProjection = {1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
    frame.projectionDepth = {1.0f, 0.0f, 1.0f, 0.0f};
}

void ExecuteSlotDraw(
    ID3D12Device& device,
    ID3D12CommandQueue& queue,
    ID3D12CommandAllocator& alloc,
    ID3D12GraphicsCommandList& list,
    ID3D12Fence& fence,
    UINT64& fenceValue,
    gamedistortion12::Renderer& renderer,
    uint32_t slot,
    ID3D12Resource& color,
    D3D12_CPU_DESCRIPTOR_HANDLE rtv,
    ID3D12Resource& depth,
    D3D12_CPU_DESCRIPTOR_HANDLE dsv,
    ID3D12DescriptorHeap& texturesHeap,
    D3D12_GPU_DESCRIPTOR_HANDLE textureGpu,
    const gamedistortion12::Frame& frame)
{
    Require(alloc.Reset(), "CommandAllocator::Reset");
    Require(list.Reset(&alloc, nullptr), "CommandList::Reset");
    const float clearColor[4]{0.1f, 0.2f, 0.3f, 1.0f};
    list.ClearRenderTargetView(rtv, clearColor, 0, nullptr);
    list.ClearDepthStencilView(dsv, D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0, nullptr);
    const D3D12_VIEWPORT vp{0.0f, 0.0f, 64.0f, 64.0f, 0.0f, 1.0f};
    const D3D12_RECT scissor{0, 0, 64, 64};
    list.RSSetViewports(1, &vp);
    list.RSSetScissorRects(1, &scissor);

    renderer.SaveOpaqueDepth(list, slot, depth);
    std::vector<gamedistortion12::Renderer::Binding> bindings;
    for (const auto& draw : frame.draws)
    {
        gamedistortion12::Renderer::Binding b{};
        b.draw = &draw;
        b.texture = textureGpu;
        bindings.push_back(b);
    }
    const size_t recorded = renderer.Record(list, slot, color, rtv, dsv, texturesHeap, frame, bindings);
    Check(recorded == bindings.size(), "Record count mismatch");
    Require(list.Close(), "CommandList::Close");
    ID3D12CommandList* lists[] = {&list};
    queue.ExecuteCommandLists(1, lists);
    const UINT64 signal = ++fenceValue;
    Require(queue.Signal(&fence, signal), "Queue::Signal");
    Require(fence.SetEventOnCompletion(signal, nullptr), "Fence::Wait");
    Require(device.GetDeviceRemovedReason(), "DeviceRemovedReason");
}
} // namespace

int main(int argc, char** argv)
{
    const bool useWarp = argc > 1 && std::strcmp(argv[1], "warp") == 0;
    const bool enableGbv = !(argc > 2 && std::strcmp(argv[2], "nogbv") == 0);
    ComPtr<ID3D12Debug1> debug;
    Require(D3D12GetDebugInterface(IID_PPV_ARGS(&debug)), "debug");
    debug->EnableDebugLayer();
    debug->SetEnableGPUBasedValidation(enableGbv ? TRUE : FALSE);

    ComPtr<IDXGIFactory6> factory;
    Require(CreateDXGIFactory2(0, IID_PPV_ARGS(&factory)), "factory");
    ComPtr<IDXGIAdapter1> adapter;
    if (useWarp)
        Require(factory->EnumWarpAdapter(IID_PPV_ARGS(&adapter)), "warp");
    else
        Require(factory->EnumAdapterByGpuPreference(0, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, IID_PPV_ARGS(&adapter)), "gpu");

    DXGI_ADAPTER_DESC1 desc{};
    Require(adapter->GetDesc1(&desc), "adapter desc");
    std::printf("adapter=%ls DebugLayer=1 GBV=%d\n", desc.Description, enableGbv ? 1 : 0);

    ComPtr<ID3D12Device> device;
    Require(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device)), "device");
    ComPtr<ID3D12InfoQueue> queueInfo;
    Require(device.As(&queueInfo), "infoqueue");

    D3D12_COMMAND_QUEUE_DESC qd{};
    ComPtr<ID3D12CommandQueue> queue;
    Require(device->CreateCommandQueue(&qd, IID_PPV_ARGS(&queue)), "queue");
    ComPtr<ID3D12CommandAllocator> alloc;
    Require(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&alloc)), "alloc");
    ComPtr<ID3D12GraphicsCommandList> list;
    Require(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, alloc.Get(), nullptr, IID_PPV_ARGS(&list)), "list");
    Require(list->Close(), "initial close");
    ComPtr<ID3D12Fence> fence;
    Require(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)), "fence");
    UINT64 fenceValue = 0;

    D3D12_RESOURCE_DESC colorDesc{};
    colorDesc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    colorDesc.Width = 64;
    colorDesc.Height = 64;
    colorDesc.DepthOrArraySize = 1;
    colorDesc.MipLevels = 1;
    colorDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    colorDesc.SampleDesc.Count = 1;
    colorDesc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;

    D3D12_RESOURCE_DESC depthDesc = colorDesc;
    depthDesc.Format = DXGI_FORMAT_R32_TYPELESS;
    depthDesc.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;

    D3D12_RESOURCE_DESC texDesc = colorDesc;
    texDesc.Width = 2;
    texDesc.Height = 2;
    texDesc.Flags = D3D12_RESOURCE_FLAG_NONE;

    D3D12_CLEAR_VALUE colorClear{};
    colorClear.Format = colorDesc.Format;
    colorClear.Color[0] = 0.1f;
    colorClear.Color[1] = 0.2f;
    colorClear.Color[2] = 0.3f;
    colorClear.Color[3] = 1.0f;

    D3D12_CLEAR_VALUE depthClear{};
    depthClear.Format = DXGI_FORMAT_D32_FLOAT;
    depthClear.DepthStencil.Depth = 1.0f;

    D3D12_HEAP_PROPERTIES defHeap{D3D12_HEAP_TYPE_DEFAULT};
    ComPtr<ID3D12Resource> color, depth, tex;
    Require(device->CreateCommittedResource(&defHeap, D3D12_HEAP_FLAG_NONE, &colorDesc,
        D3D12_RESOURCE_STATE_RENDER_TARGET, &colorClear, IID_PPV_ARGS(&color)), "color");
    Require(device->CreateCommittedResource(&defHeap, D3D12_HEAP_FLAG_NONE, &depthDesc,
        D3D12_RESOURCE_STATE_DEPTH_WRITE, &depthClear, IID_PPV_ARGS(&depth)), "depth");
    Require(device->CreateCommittedResource(&defHeap, D3D12_HEAP_FLAG_NONE, &texDesc,
        D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, nullptr, IID_PPV_ARGS(&tex)), "tex");

    ComPtr<ID3D12DescriptorHeap> rtvHeap, dsvHeap, srvHeap;
    D3D12_DESCRIPTOR_HEAP_DESC rtvHd{D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 1, D3D12_DESCRIPTOR_HEAP_FLAG_NONE, 0};
    D3D12_DESCRIPTOR_HEAP_DESC dsvHd{D3D12_DESCRIPTOR_HEAP_TYPE_DSV, 1, D3D12_DESCRIPTOR_HEAP_FLAG_NONE, 0};
    D3D12_DESCRIPTOR_HEAP_DESC srvHd{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 1, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, 0};
    Require(device->CreateDescriptorHeap(&rtvHd, IID_PPV_ARGS(&rtvHeap)), "rtvHeap");
    Require(device->CreateDescriptorHeap(&dsvHd, IID_PPV_ARGS(&dsvHeap)), "dsvHeap");
    Require(device->CreateDescriptorHeap(&srvHd, IID_PPV_ARGS(&srvHeap)), "srvHeap");

    const auto rtv = rtvHeap->GetCPUDescriptorHandleForHeapStart();
    const auto dsv = dsvHeap->GetCPUDescriptorHandleForHeapStart();
    device->CreateRenderTargetView(color.Get(), nullptr, rtv);
    D3D12_DEPTH_STENCIL_VIEW_DESC dsvViewDesc{};
    dsvViewDesc.Format = DXGI_FORMAT_D32_FLOAT;
    dsvViewDesc.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
    device->CreateDepthStencilView(depth.Get(), &dsvViewDesc, dsv);
    device->CreateShaderResourceView(tex.Get(), nullptr, srvHeap->GetCPUDescriptorHandleForHeapStart());
    const auto texGpu = srvHeap->GetGPUDescriptorHandleForHeapStart();

    constexpr D3D12_INPUT_ELEMENT_DESC meshElems[]{
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 24, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"BLENDINDICES", 0, DXGI_FORMAT_R32G32B32A32_UINT, 0, 32, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"BLENDWEIGHT", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 48, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
    };
    gamedistortion12::Renderer renderer;
    Require(renderer.Initialize(*device.Get(), {meshElems, 5}), "Initialize");

    gamedistortion12::Frame frame;

    // Invalid slot rejection boundary
    Check(renderer.Prepare(*device.Get(), gamedistortion12::Renderer::SlotCount, *color.Get(), *depth.Get(), frame) == E_INVALIDARG,
        "Expected E_INVALIDARG for out-of-range slot");

    // Slot 0: grow (2) -> shrink (1, cached) -> re-grow (5) -> shrink empty (0) -> re-grow (6)
    FillQuads(frame, 2);
    Require(renderer.Prepare(*device.Get(), 0, *color.Get(), *depth.Get(), frame), "Slot0 Prepare 2 (grow)");
    ExecuteSlotDraw(*device.Get(), *queue.Get(), *alloc.Get(), *list.Get(), *fence.Get(), fenceValue,
        renderer, 0, *color.Get(), rtv, *depth.Get(), dsv, *srvHeap.Get(), texGpu, frame);

    FillQuads(frame, 1);
    Require(renderer.Prepare(*device.Get(), 0, *color.Get(), *depth.Get(), frame), "Slot0 Prepare 1 (shrink cached)");
    ExecuteSlotDraw(*device.Get(), *queue.Get(), *alloc.Get(), *list.Get(), *fence.Get(), fenceValue,
        renderer, 0, *color.Get(), rtv, *depth.Get(), dsv, *srvHeap.Get(), texGpu, frame);

    FillQuads(frame, 5);
    Require(renderer.Prepare(*device.Get(), 0, *color.Get(), *depth.Get(), frame), "Slot0 Prepare 5 (re-grow)");
    ExecuteSlotDraw(*device.Get(), *queue.Get(), *alloc.Get(), *list.Get(), *fence.Get(), fenceValue,
        renderer, 0, *color.Get(), rtv, *depth.Get(), dsv, *srvHeap.Get(), texGpu, frame);

    FillQuads(frame, 0);
    Require(renderer.Prepare(*device.Get(), 0, *color.Get(), *depth.Get(), frame), "Slot0 Prepare 0 (empty)");
    ExecuteSlotDraw(*device.Get(), *queue.Get(), *alloc.Get(), *list.Get(), *fence.Get(), fenceValue,
        renderer, 0, *color.Get(), rtv, *depth.Get(), dsv, *srvHeap.Get(), texGpu, frame);

    FillQuads(frame, 6);
    Require(renderer.Prepare(*device.Get(), 0, *color.Get(), *depth.Get(), frame), "Slot0 Prepare 6 (re-grow after empty)");
    ExecuteSlotDraw(*device.Get(), *queue.Get(), *alloc.Get(), *list.Get(), *fence.Get(), fenceValue,
        renderer, 0, *color.Get(), rtv, *depth.Get(), dsv, *srvHeap.Get(), texGpu, frame);

    // Slot 1: independent grow (3) -> shrink (1, cached) -> re-grow (7) -> shrink (2, cached)
    FillQuads(frame, 3);
    Require(renderer.Prepare(*device.Get(), 1, *color.Get(), *depth.Get(), frame), "Slot1 Prepare 3 (grow)");
    ExecuteSlotDraw(*device.Get(), *queue.Get(), *alloc.Get(), *list.Get(), *fence.Get(), fenceValue,
        renderer, 1, *color.Get(), rtv, *depth.Get(), dsv, *srvHeap.Get(), texGpu, frame);

    FillQuads(frame, 1);
    Require(renderer.Prepare(*device.Get(), 1, *color.Get(), *depth.Get(), frame), "Slot1 Prepare 1 (shrink cached)");
    ExecuteSlotDraw(*device.Get(), *queue.Get(), *alloc.Get(), *list.Get(), *fence.Get(), fenceValue,
        renderer, 1, *color.Get(), rtv, *depth.Get(), dsv, *srvHeap.Get(), texGpu, frame);

    FillQuads(frame, 7);
    Require(renderer.Prepare(*device.Get(), 1, *color.Get(), *depth.Get(), frame), "Slot1 Prepare 7 (re-grow)");
    ExecuteSlotDraw(*device.Get(), *queue.Get(), *alloc.Get(), *list.Get(), *fence.Get(), fenceValue,
        renderer, 1, *color.Get(), rtv, *depth.Get(), dsv, *srvHeap.Get(), texGpu, frame);

    FillQuads(frame, 2);
    Require(renderer.Prepare(*device.Get(), 1, *color.Get(), *depth.Get(), frame), "Slot1 Prepare 2 (shrink cached)");
    ExecuteSlotDraw(*device.Get(), *queue.Get(), *alloc.Get(), *list.Get(), *fence.Get(), fenceValue,
        renderer, 1, *color.Get(), rtv, *depth.Get(), dsv, *srvHeap.Get(), texGpu, frame);

    // Reset + re-Initialize + retry both slots (grow -> shrink -> re-grow)
    renderer.Reset();
    Require(renderer.Initialize(*device.Get(), {meshElems, 5}), "Re-Initialize post-Reset");

    FillQuads(frame, 4);
    Require(renderer.Prepare(*device.Get(), 0, *color.Get(), *depth.Get(), frame), "Post-Reset Slot0 Prepare 4");
    ExecuteSlotDraw(*device.Get(), *queue.Get(), *alloc.Get(), *list.Get(), *fence.Get(), fenceValue,
        renderer, 0, *color.Get(), rtv, *depth.Get(), dsv, *srvHeap.Get(), texGpu, frame);

    FillQuads(frame, 1);
    Require(renderer.Prepare(*device.Get(), 0, *color.Get(), *depth.Get(), frame), "Post-Reset Slot0 Prepare 1");

    FillQuads(frame, 6);
    Require(renderer.Prepare(*device.Get(), 0, *color.Get(), *depth.Get(), frame), "Post-Reset Slot0 Prepare 6");
    ExecuteSlotDraw(*device.Get(), *queue.Get(), *alloc.Get(), *list.Get(), *fence.Get(), fenceValue,
        renderer, 0, *color.Get(), rtv, *depth.Get(), dsv, *srvHeap.Get(), texGpu, frame);

    FillQuads(frame, 2);
    Require(renderer.Prepare(*device.Get(), 1, *color.Get(), *depth.Get(), frame), "Post-Reset Slot1 Prepare 2");
    FillQuads(frame, 8);
    Require(renderer.Prepare(*device.Get(), 1, *color.Get(), *depth.Get(), frame), "Post-Reset Slot1 Prepare 8");
    ExecuteSlotDraw(*device.Get(), *queue.Get(), *alloc.Get(), *list.Get(), *fence.Get(), fenceValue,
        renderer, 1, *color.Get(), rtv, *depth.Get(), dsv, *srvHeap.Get(), texGpu, frame);

    // Quarantine + re-Initialize + retry both slots
    renderer.Quarantine();
    Require(renderer.Initialize(*device.Get(), {meshElems, 5}), "Re-Initialize post-Quarantine");

    FillQuads(frame, 3);
    Require(renderer.Prepare(*device.Get(), 0, *color.Get(), *depth.Get(), frame), "Post-Quarantine Slot0 Prepare 3");
    ExecuteSlotDraw(*device.Get(), *queue.Get(), *alloc.Get(), *list.Get(), *fence.Get(), fenceValue,
        renderer, 0, *color.Get(), rtv, *depth.Get(), dsv, *srvHeap.Get(), texGpu, frame);

    FillQuads(frame, 5);
    Require(renderer.Prepare(*device.Get(), 1, *color.Get(), *depth.Get(), frame), "Post-Quarantine Slot1 Prepare 5");
    ExecuteSlotDraw(*device.Get(), *queue.Get(), *alloc.Get(), *list.Get(), *fence.Get(), fenceValue,
        renderer, 1, *color.Get(), rtv, *depth.Get(), dsv, *srvHeap.Get(), texGpu, frame);

    renderer.Reset();

    uint32_t errors = 0;
    for (UINT64 i = 0; i < queueInfo->GetNumStoredMessages(); ++i)
    {
        SIZE_T len = 0;
        queueInfo->GetMessage(i, nullptr, &len);
        std::vector<uint8_t> buf(len);
        auto* m = reinterpret_cast<D3D12_MESSAGE*>(buf.data());
        queueInfo->GetMessage(i, m, &len);
        if (m->Severity <= D3D12_MESSAGE_SEVERITY_WARNING)
        {
            std::fprintf(stderr, "D3D12[%u]: %s\n", m->ID, m->pDescription);
            ++errors;
        }
    }
    Check(errors == 0, "D3D12 debug layer reported warnings/errors");
    std::printf("PASS GameDx12Distortion index cache (both slots, grow/shrink/re-grow, Reset/Quarantine/retry, GPU draw)\n");
    return 0;
}
