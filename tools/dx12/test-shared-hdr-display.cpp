#include <GameDx12FrameComposition.h>

#include <DirectXPackedVector.h>
#include <dxgi1_6.h>
#include <d3d12sdklayers.h>
#include <algorithm>
#include <array>
#include <cstddef>
#include <memory>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <stdexcept>

using Microsoft::WRL::ComPtr;
using DirectX::PackedVector::XMConvertHalfToFloat;
using DirectX::PackedVector::XMConvertFloatToHalf;

constexpr UINT Width = 7;

void Check(HRESULT hr)
{
    if (FAILED(hr))
    {
        std::fprintf(stderr, "HRESULT=0x%08X\n", static_cast<unsigned>(hr));
        throw std::runtime_error("D3D12 operation failed");
    }
}

D3D12_RESOURCE_DESC Image(DXGI_FORMAT format)
{
    D3D12_RESOURCE_DESC d{};
    d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    d.Width = Width;
    d.DepthOrArraySize = d.MipLevels = 1;
    d.Height = d.SampleDesc.Count = 1;
    d.Format = format;
    d.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    return d;
}

ComPtr<ID3D12Resource> Allocate(ID3D12Device& device, const D3D12_RESOURCE_DESC& d,
    D3D12_HEAP_TYPE type, D3D12_RESOURCE_STATES state)
{
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = type;
    heap.CreationNodeMask = heap.VisibleNodeMask = 1;
    ComPtr<ID3D12Resource> result;
    Check(device.CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &d, state, nullptr, IID_PPV_ARGS(&result)));
    return result;
}

void Barrier(ID3D12GraphicsCommandList& list, ID3D12Resource& resource,
    D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after)
{
    D3D12_RESOURCE_BARRIER b{};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition = {&resource, 0, before, after};
    list.ResourceBarrier(1, &b);
}

struct Readback
{
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT layout{};
    ComPtr<ID3D12Resource> buffer;

    Readback() = default;
    Readback(ID3D12Device& device, const D3D12_RESOURCE_DESC& image)
    {
        UINT64 bytes = 0;
        device.GetCopyableFootprints(&image, 0, 1, 0, &layout, nullptr, nullptr, &bytes);
        D3D12_RESOURCE_DESC d{};
        d.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        d.Width = bytes;
        d.DepthOrArraySize = d.MipLevels = 1;
        d.Height = d.SampleDesc.Count = 1;
        d.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        buffer = Allocate(device, d, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST);
    }

    void Record(ID3D12GraphicsCommandList& list, ID3D12Resource& image)
    {
        D3D12_TEXTURE_COPY_LOCATION src{};
        src.pResource = &image;
        src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        D3D12_TEXTURE_COPY_LOCATION dst{};
        dst.pResource = buffer.Get();
        dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        dst.PlacedFootprint = layout;
        list.CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
    }

    void Read(void* output, SIZE_T bytes)
    {
        const D3D12_RANGE range{0, bytes};
        void* mapped = nullptr;
        Check(buffer->Map(0, &range, &mapped));
        std::memcpy(output, mapped, bytes);
        const D3D12_RANGE written{};
        buffer->Unmap(0, &written);
    }
};

float Encode(float x)
{
    return x <= 0.0031308f ? 12.92f * x : 1.055f * std::pow(x, 1.f / 2.4f) - 0.055f;
}

float Display(float x)
{
    const float h = (std::max)(x - 0.5f, 0.f);
    return Encode((std::min)(x, 0.5f) + 0.5f * h / (0.5f + h));
}

float Dist(float a, float b)
{
    return std::abs(a - b);
}

int main(int argc, char** argv)
try
{
    const bool warp = argc < 2 || std::strcmp(argv[1], "warp") == 0;
    const bool gbv = argc >= 3 && std::strcmp(argv[2], "gbv") == 0;
    ComPtr<ID3D12Debug> debug;
    Check(D3D12GetDebugInterface(IID_PPV_ARGS(&debug)));
    debug->EnableDebugLayer();
    if (gbv)
    {
        ComPtr<ID3D12Debug1> debug1;
        Check(debug.As(&debug1));
        debug1->SetEnableGPUBasedValidation(TRUE);
    }

    ComPtr<IDXGIFactory6> factory;
    Check(CreateDXGIFactory2(0, IID_PPV_ARGS(&factory)));
    ComPtr<IDXGIAdapter1> adapter;
    if (warp)
        Check(factory->EnumWarpAdapter(IID_PPV_ARGS(&adapter)));
    else
        Check(factory->EnumAdapterByGpuPreference(0, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, IID_PPV_ARGS(&adapter)));
    DXGI_ADAPTER_DESC1 adapterInfo{};
    Check(adapter->GetDesc1(&adapterInfo));
    if (!warp && (adapterInfo.Flags & DXGI_ADAPTER_FLAG_SOFTWARE))
        throw std::runtime_error("hardware run picked software");
    std::printf("adapter=%ls vendor=%04X gbv=%d\n", adapterInfo.Description, adapterInfo.VendorId, gbv);

    ComPtr<ID3D12Device> device;
    Check(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device)));
    ComPtr<ID3D12InfoQueue> info;
    Check(device.As(&info));
    const auto displayDescription = Image(gamecompose12::DisplayFormat);
    const auto hdrDescription = Image(gamecompose12::HdrFormat);
    gamecompose12::DisplayPass pass;
    Check(pass.Initialize(*device.Get(), 2));

    const D3D12_DESCRIPTOR_HEAP_DESC views{D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 6};
    ComPtr<ID3D12DescriptorHeap> rtv;
    Check(device->CreateDescriptorHeap(&views, IID_PPV_ARGS(&rtv)));
    const auto handle = [&](UINT index)
    {
        return D3D12_CPU_DESCRIPTOR_HANDLE{rtv->GetCPUDescriptorHandleForHeapStart().ptr +
            SIZE_T(index) * device->GetDescriptorHandleIncrementSize(views.Type)};
    };

    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> list;
    const D3D12_COMMAND_QUEUE_DESC queueDescription{};
    ComPtr<ID3D12CommandQueue> queue;
    Check(device->CreateCommandQueue(&queueDescription, IID_PPV_ARGS(&queue)));
    Check(device->CreateCommandAllocator(queueDescription.Type, IID_PPV_ARGS(&allocator)));
    Check(device->CreateCommandList(0, queueDescription.Type, allocator.Get(), nullptr, IID_PPV_ARGS(&list)));
    constexpr auto target = D3D12_RESOURCE_STATE_RENDER_TARGET;
    constexpr auto copy = D3D12_RESOURCE_STATE_COPY_SOURCE;
    constexpr auto read = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    constexpr std::array radiance{0.f, 0.18f, 0.5f, 1.f, 2.f, 4.f, 8.f};
    struct Slot
    {
        ComPtr<ID3D12Resource> scene, display, intermediate, upload;
        Readback sceneRead, displayRead, ppeRead;
    };
    Slot slots[2];
    for (UINT s = 0; s < 2; ++s)
    {
        auto& slot = slots[s];
        slot.scene = Allocate(*device.Get(), hdrDescription, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COPY_DEST);
        slot.display = Allocate(*device.Get(), displayDescription, D3D12_HEAP_TYPE_DEFAULT, target);
        slot.sceneRead = Readback(*device.Get(), hdrDescription);
        slot.displayRead = Readback(*device.Get(), displayDescription);
        slot.intermediate = Allocate(*device.Get(), hdrDescription, D3D12_HEAP_TYPE_DEFAULT, target);
        slot.ppeRead = Readback(*device.Get(), displayDescription);
        const auto srcHandle = handle(3 * s);
        const auto dstHandle = handle(3 * s + 1);
        const auto ppHandle = handle(3 * s + 2);
        device->CreateRenderTargetView(slot.intermediate.Get(), nullptr, ppHandle);
        device->CreateRenderTargetView(slot.scene.Get(), nullptr, srcHandle);
        device->CreateRenderTargetView(slot.display.Get(), nullptr, dstHandle);
        pass.PublishSceneView(*device.Get(), s, *slot.scene.Get());
        const auto uploadLayout = slot.sceneRead.layout;
        auto uploadDesc = slot.sceneRead.buffer->GetDesc();
        slot.upload = Allocate(*device.Get(), uploadDesc, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ);
        void* mapped = nullptr;
        const D3D12_RANGE noRead{};
        Check(slot.upload->Map(0, &noRead, &mapped));
        auto* pixel = static_cast<uint16_t*>(mapped);
        for (UINT x = 0; x < Width; ++x)
        {
            const auto half = XMConvertFloatToHalf(radiance[s == 0 ? x : Width - 1 - x]);
            *pixel++ = half;
            *pixel++ = half;
            *pixel++ = half;
            *pixel++ = XMConvertFloatToHalf(1.f);
        }
        slot.upload->Unmap(0, nullptr);
        D3D12_TEXTURE_COPY_LOCATION src{}, dst{};
        src.pResource = slot.upload.Get();
        src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        src.PlacedFootprint = uploadLayout;
        dst.pResource = slot.scene.Get();
        dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
        Barrier(*list.Get(), *slot.scene.Get(), D3D12_RESOURCE_STATE_COPY_DEST, copy);
        slot.sceneRead.Record(*list.Get(), *slot.scene.Get());
        Barrier(*list.Get(), *slot.scene.Get(), copy, read);
        pass.Record(*list.Get(), s, dstHandle, Width, 1);
        Barrier(*list.Get(), *slot.display.Get(), target, copy);
        slot.displayRead.Record(*list.Get(), *slot.display.Get());
        Barrier(*list.Get(), *slot.display.Get(), copy, target);
        pass.Record(*list.Get(), s, ppHandle, Width, 1, true);
        list->OMSetRenderTargets(0, nullptr, FALSE, nullptr);
        Barrier(*list.Get(), *slot.intermediate.Get(), target, read);

        gamecompose12::CameraPostprocess ppe;
        ppe.add[0] = 0.1f;
        gamecompose12::PostprocessNoise clock;
        const std::array<gamecompose12::PostprocessTexture, 3> textures{};
        auto constants = clock.Prepare(ppe, Width, 1, textures, 0.0f);
        // Проверяем цветовой контракт без подвыборки соседнего пикселя.
        constants.coordinates = {};
        pass.PublishPostprocessViews(*device.Get(), s, *slot.intermediate.Get(), textures);
        pass.RecordPostprocess(*list.Get(), s, dstHandle, Width, 1, constants);
        Barrier(*list.Get(), *slot.display.Get(), target, copy);
        slot.ppeRead.Record(*list.Get(), *slot.display.Get());
        Barrier(*list.Get(), *slot.scene.Get(), read, target);
    }
    Check(list->Close());
    ID3D12CommandList* batch[]{list.Get()};
    queue->ExecuteCommandLists(1, batch);
    ComPtr<ID3D12Fence> fence;
    Check(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)));
    HANDLE completion = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!completion)
        throw std::runtime_error("CreateEvent failed");
    Check(queue->Signal(fence.Get(), 1));
    Check(fence->SetEventOnCompletion(1, completion));
    const auto wait = WaitForSingleObject(completion, 10000);
    CloseHandle(completion);
    if (wait != WAIT_OBJECT_0)
        throw std::runtime_error("fence timeout");
    Check(device->GetDeviceRemovedReason());

    for (UINT s = 0; s < 2; ++s)
    {
        std::array<std::array<uint16_t, 4>, Width> hdr{};
        std::array<std::array<uint8_t, 4>, Width> sdr{};
        std::array<std::array<uint8_t, 4>, Width> ppe{};
        slots[s].ppeRead.Read(&ppe, sizeof(ppe));
        slots[s].sceneRead.Read(&hdr, sizeof(hdr));
        slots[s].displayRead.Read(&sdr, sizeof(sdr));
        for (UINT x = 0; x < Width; ++x)
        {
            const float expected = radiance[s == 0 ? x : Width - 1 - x];
            const float observed = XMConvertHalfToFloat(hdr[x][0]);
            const float encoded = sdr[x][0] / 255.f;
            const float tolerance = 1.01f / 255.f;
            std::printf("slot=%u pixel=%u expected=%g fp16=%g rgba8=%u\n", s, x, expected, observed, sdr[x][0]);
            if (Dist(expected, observed) > 0.0001f || Dist(encoded, Display(expected)) > tolerance ||
                sdr[x][0] != sdr[x][1] || sdr[x][1] != sdr[x][2] || sdr[x][3] != 255)
                throw std::runtime_error("radiance/display oracle");
            const float ppeGreen = (std::min)(1.0f, Display(expected) * (256.f / 255.f));
            const float ppeRed = (std::min)(1.0f, ppeGreen + 0.2f);
            if (Dist(ppe[x][0] / 255.f, ppeRed) > tolerance ||
                Dist(ppe[x][1] / 255.f, ppeGreen) > tolerance || ppe[x][1] != ppe[x][2] || ppe[x][3] != 255)
                throw std::runtime_error("PPE packed base and additive brightness oracle");
            std::printf("slot=%u pixel=%u ppe_rgb=%u,%u,%u\n", s, x, ppe[x][0], ppe[x][1], ppe[x][2]);
            if (expected > 1.f && Dist(encoded, Display(1.f)) <= tolerance)
                throw std::runtime_error("early clipping was not rejected");
            if (expected == 0.18f && Dist(encoded, Encode(Display(expected))) <= tolerance)
                throw std::runtime_error("double gamma was not rejected");
            if ((expected == 0.f || expected == 8.f) &&
                Dist(encoded, Display(radiance[s == 0 ? Width - 1 - x : x])) <= tolerance)
                throw std::runtime_error("wrong snapshot was not rejected");
        }
    }

    size_t errors = 0, warnings = 0;
    for (UINT64 i = 0; i < info->GetNumStoredMessages(); ++i)
    {
        SIZE_T bytes = 0;
        Check(info->GetMessage(i, nullptr, &bytes));
        auto message = std::make_unique<std::byte[]>(bytes);
        auto* msg = reinterpret_cast<D3D12_MESSAGE*>(message.get());
        Check(info->GetMessage(i, msg, &bytes));
        if (msg->Severity <= D3D12_MESSAGE_SEVERITY_ERROR) ++errors;
        if (msg->Severity == D3D12_MESSAGE_SEVERITY_WARNING) ++warnings;
        if (msg->Severity <= D3D12_MESSAGE_SEVERITY_WARNING)
            std::fprintf(stderr, "%s\n", msg->pDescription);
    }
    std::printf("errors=%zu warnings=%zu\n", errors, warnings);
    return (errors || warnings) ? 1 : 0;
}
catch (const std::exception& e)
{
    std::fprintf(stderr, "%s\n", e.what());
    return 1;
}
