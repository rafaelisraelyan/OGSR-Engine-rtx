#include <Windows.h>
#include <d3d12sdklayers.h>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <stdexcept>
#include <string_view>

#include "GameDx12StaticScene.h"

void Msg(const char* format, ...)
{
    va_list args;
    va_start(args, format);
    std::vprintf(format, args);
    va_end(args);
    std::puts("");
}

// Уровень в этом стенде не загружается. До его уничтожения NativeFrame
// подтверждает fence. Cache и lifecycle используют production TU.
GameDx12StaticScene12::~GameDx12StaticScene12() = default;

namespace
{
using namespace gameparticle12;
using Frame = GameDx12NativeFrame12;
std::wstring ddsPath;
uint32_t reads = 0;
bool retryRead = false;

void Check(bool ok, const char* reason)
{
    if (!ok) throw std::runtime_error(reason);
}

RenderInput Input(uint64_t frame, bool includeFailures = false)
{
    constexpr uint64_t session = 9, epoch = 12;
    Snapshot source;
    source.session = session; source.epoch = epoch; source.frame = frame;
    constexpr Quad quad{{{-1,1,.5f,0xffffffff,.4375f,.1875f}, {1,1,.5f,0xffffffff,.4375f,.1875f},
        {-1,-1,.5f,0xffffffff,.4375f,.1875f}, {1,-1,.5f,0xffffffff,.4375f,.1875f}}};
    RenderInput input;
    auto& inv = input.inventory;
    inv.session = session; inv.epoch = epoch; inv.frame = frame;
    inv.names = {"fx\\rain_splash"};
    if (includeFailures)
    {
        inv.names.emplace_back("missing");
        inv.names.emplace_back("unsupported");
    }
    const uint32_t count = includeFailures ? 5 : 3;
    for (uint32_t i = 0; i < count; ++i)
    {
        const uint32_t texture = i < 3 ? 0 : i - 2;
        const uint32_t mode = i == 2 ? 1u : 0u;
        source.quads.push_back(quad);
        source.emitters.push_back({"effect", "shader", inv.names[texture], 0, Cull::None, i, 1});
        inv.bindings.push_back({{mode, 1, true, false}, texture});
        input.keys.push_back({"shader", inv.names[texture], mode, 1, Cull::None, true, false});
    }
    const std::vector<uint8_t> valid(count, 1);
    Check(BuildPackets(source, session, epoch, valid, input.geometry), "build production packets");
    return input;
}
}

// Детерминированная подстановка только на границе VFS. Для успешного запроса
// используются байты DDS из Game/ и штатный декодер.
void GameDx12J2ABatch_ReadTextureNames(const std::vector<std::string>& names,
    std::vector<GameDx12SceneTexture12>& textures, GameDx12TextureReadStats12& stats, uint64_t) noexcept
{
    try
    {
        stats = {};
        textures.resize(names.size());
        for (size_t i = 0; i < names.size(); ++i)
        {
            ++reads;
            auto& entry = textures[i];
            entry.name = names[i];
            if (entry.name == "missing") ++stats.missing;
            else if (entry.name == "unsupported") ++stats.unsupported;
            else if (std::exchange(retryRead, false)) ++stats.retryable;
            else if (LoadXrayDds12(ddsPath, entry.dds, nullptr))
            {
                ++stats.decoded;
                stats.bytes += entry.dds.data.size();
            }
        }
    }
    catch (...)
    {
        textures.clear();
    }
}

struct GameDx12ProductionPsoProbe
{
    static void Run(HWND window, IDXGIFactory2& factory, const Frame::Owner& owner, std::wstring_view fault)
    {
        GameDx12StaticScene12 scene;
        scene.m_levelSession = 9;
        scene.m_levelEpoch = 12;
        scene.m_generation = 16;
        const D3D12_DESCRIPTOR_HEAP_DESC heap{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,
            4, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, 0};
        Check(SUCCEEDED(owner.device.CreateDescriptorHeap(&heap, IID_PPV_ARGS(scene.m_textureHeap.GetAddressOf()))),
            "create shared scene heap");
        scene.m_textureDescriptorSize = owner.device.GetDescriptorHandleIncrementSize(heap.Type);
        Frame frame;
        Check(SUCCEEDED(frame.Initialize(window, factory, owner)), "native initialize");
        frame.SetPresentationConfig({false, true, true, 0});
        Frame::Recording recording;
        uint64_t id = 0;
        bool slots[2]{};
        const auto begin = [&] {
            Check(frame.Begin(window, owner, recording) == S_OK, "begin frame");
            slots[recording.slot] = true;
        };
        RenderFrame resolved;
        const auto prepare = [&](uint32_t capacity, bool failures = false, uint64_t budget = 16u * 1024u * 1024u) {
            Check(SUCCEEDED(scene.PrepareParticles(recording, nullptr, Input(++id, failures),
                capacity, budget, resolved)), "prepare production material/cache");
        };
        const auto record = [&](const RenderFrame& input, bool cutout) {
            constexpr float identity[16]{1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1};
            return scene.m_particleRenderer.Record(*recording.list, input, cutout,
                *scene.m_textureHeap.Get(), scene.m_textureDescriptorSize, scene.LiveParticleTextures(), identity, .7f);
        };
        const auto draws = [&] {
            return record(resolved, true).draws + record(resolved, false).draws;
        };
        const auto present = [&] {
            const auto before = owner.fenceValue;
            const auto hr = frame.Present(owner, 0);
            Check((hr == S_OK || hr == DXGI_STATUS_OCCLUDED) && owner.fenceValue == before + 1,
                "native copy/draw submitted");
        };
        const auto retained = [&] {
            Check(scene.m_gpuUnknown && scene.m_textures.size() == 1 && scene.m_textures[0].image &&
                scene.m_textures[0].upload, "unknown completion retains image and staging");
            frame.Quarantine();
            scene.m_particleRenderer.Quarantine();
            scene.m_textureHeap.Detach();
            scene.m_textures[0].image.Detach();
            scene.m_textures[0].upload.Detach();
        };
        if (fault == L"delta" || fault == L"allocation")
        {
            retryRead = fault == L"delta";
            begin();
            prepare(3, true);
            Check(reads == 3 && resolved.plan.unresolvedQuads == 5 && scene.m_textures.empty() &&
                !scene.m_textureKeys.contains("fx\\rain_splash") && scene.m_textureKeys.size() == 2,
                "temporary pressure remains retryable while permanent failures are cached");
            Check(frame.Cancel() == S_OK, "cancel pressure before retry");
            begin();
            prepare(3, true);
            Check(reads == 4 && scene.m_textures.size() == 1 && resolved.plan.unresolvedQuads == 2,
                "retry succeeds without rereading missing or unsupported DDS");
            std::puts("PASS transient pressure retried, permanent DDS failures cached");

            const auto cancelled = resolved;
            Check(frame.Cancel() == S_OK && scene.m_textures.empty(), "cancel renderer binding");
            begin();
            --id; // Повтор того же кадра и слота проверяет именно версию SRV.
            prepare(3, true);
            Check(reads == 5 && cancelled.slot == resolved.slot && cancelled.plan.frame == resolved.plan.frame &&
                cancelled.vertices.BufferLocation == resolved.vertices.BufferLocation &&
                cancelled.indices.BufferLocation == resolved.indices.BufferLocation &&
                cancelled.materials[0].texture.descriptor == resolved.materials[0].texture.descriptor &&
                cancelled.materials[0].texture.version != resolved.materials[0].texture.version,
                "reuse the same slot, frame, buffer addresses and descriptor with a new version");
            std::printf("descriptor reused=%u old_version=%llu new_version=%llu\n", resolved.materials[0].texture.descriptor,
                static_cast<unsigned long long>(cancelled.materials[0].texture.version),
                static_cast<unsigned long long>(resolved.materials[0].texture.version));
            const auto rejected = record(cancelled, true);
            Check(!rejected.draws && !rejected.quads, "cancelled version rejected");
            resolved.materials[0] = cancelled.materials[0];
            const auto set = record(resolved, true);
            const auto transparent = record(resolved, false);
            uint32_t eligible = 0;
            for (const auto& batch : resolved.plan.batches)
                eligible += batch.indexCount / 6;
            Check(eligible == 3 && set.draws == 1 && set.quads == 1 &&
                transparent.draws == 1 && transparent.quads == 1, "eligible and recorded counts differ");
            present();
            const auto recorded = set.quads + transparent.quads;
            std::printf("PASS cancelled version rejected eligible=%u recorded=%u submitted=%u\n",
                eligible, recorded, recorded);
            Check(SUCCEEDED(frame.Drain(owner)), "drain delta fixture");
            frame.Release();
            return;
        }
        if (!fault.empty())
        {
            begin();
            prepare(3);
            Check(draws() == 3, "draw before device-removal fault");
            if (fault == L"fault")
            {
                ComPtr<ID3D12Device5> device5;
                Check(SUCCEEDED(owner.device.QueryInterface(IID_PPV_ARGS(device5.GetAddressOf()))), "removal injection");
                device5->RemoveDevice();
            }
            const auto previous = owner.fenceValue;
            const auto result = frame.Present(owner, 0);
            Check(FAILED(result), "fault cannot Present");
            if (fault == L"present")
            {
                Check(owner.fenceValue == previous + 1 && !scene.m_gpuUnknown &&
                    scene.m_textures[0].upload, "failed Present retains successfully signaled storage");
                Check(SUCCEEDED(frame.Drain(owner)), "failed Present still permits fence drain");
                frame.Release();
                std::puts("PASS fault=present retains storage with known fence");
                return;
            }
            // Драйвер может принять Signal до публикации факта removal.
            // В этом случае исход завершения устанавливается при Drain.
            if (owner.fenceValue != previous)
            {
                Check(fault == L"fault", "Close and Signal faults do not publish fence");
                Check(FAILED(frame.Drain(owner)), "removed device cannot drain");
                scene.m_gpuUnknown = true;
            }
            retained();
            std::printf("PASS fault=%.*ls retains storage result=0x%08x signaled=%d\n",
                static_cast<int>(fault.size()), fault.data(), static_cast<unsigned>(result), owner.fenceValue != previous);
            return;
        }
        begin();
        prepare(0);
        Check(reads == 0 && resolved.plan.unresolvedQuads == 3 && scene.m_textures.empty(), "capacity pressure");
        Check(frame.Cancel() == S_OK, "cancel pressure frame");
        begin();
        prepare(3, false, 1);
        Check(reads == 1 && resolved.plan.unresolvedQuads == 3 && scene.m_textures.empty(), "upload pressure");
        Check(frame.Cancel() == S_OK, "cancel budget frame");
        begin();
        prepare(3, true);
        Check(reads == 4 && scene.m_textures.size() == 1 && resolved.plan.unresolvedQuads == 2, "cold read and errors");
        Check(resolved.materials[0].stamp == resolved.materials[1].stamp &&
            resolved.materials[0].stamp.material != resolved.materials[2].stamp.material &&
            resolved.materials[0].texture == resolved.materials[2].texture, "stable material dedup and shared image");
        const auto cancelled = resolved.materials[0].stamp;
        Check(draws() == 3 && frame.Cancel() == S_OK && scene.m_textures.empty(), "discard recorded DDS/draw on cancel");
        Check(scene.m_textureKeys.size() == 2 && frame.Present(owner, 0) == E_FAIL, "cancel leaves only negative cache");
        begin();
        prepare(3, true);
        Check(reads == 5 && draws() == 3 && scene.m_textures[0].upload, "retry upload");
        Check(resolved.materials[0].stamp.texture != cancelled.texture &&
            resolved.materials[0].stamp.material != cancelled.material, "retry creates a new version");
        const auto texture = scene.m_textures[0].image.Get();
        const auto material = resolved.materials[0].stamp;
        auto colorDesc = recording.color->GetDesc();
        D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};
        uint64_t bytes = 0;
        owner.device.GetCopyableFootprints(&colorDesc, 0, 1, 0, &footprint, nullptr, nullptr, &bytes);
        D3D12_RESOURCE_DESC buffer{};
        buffer.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        buffer.Width = bytes;
        buffer.Height = buffer.DepthOrArraySize = buffer.MipLevels = 1;
        buffer.SampleDesc.Count = 1;
        buffer.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        const D3D12_HEAP_PROPERTIES readbackHeap{D3D12_HEAP_TYPE_READBACK};
        ComPtr<ID3D12Resource> readback;
        Check(SUCCEEDED(owner.device.CreateCommittedResource(&readbackHeap, D3D12_HEAP_FLAG_NONE,
            &buffer, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(readback.GetAddressOf()))), "readback buffer");
        D3D12_RESOURCE_BARRIER transition{};
        transition.Transition = {recording.color, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
            D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE};
        recording.list->ResourceBarrier(1, &transition);
        D3D12_TEXTURE_COPY_LOCATION src{}, dst{};
        src.pResource = recording.color;
        dst.pResource = readback.Get();
        dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        dst.PlacedFootprint = footprint;
        recording.list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
        std::swap(transition.Transition.StateBefore, transition.Transition.StateAfter);
        recording.list->ResourceBarrier(1, &transition);
        present();
        Check(SUCCEEDED(owner.fence.SetEventOnCompletion(owner.fenceValue, owner.event)) &&
            WaitForSingleObject(owner.event, 30000) == WAIT_OBJECT_0, "readback completion");
        void* mapped = nullptr;
        const D3D12_RANGE read{0, static_cast<SIZE_T>(bytes)};
        Check(SUCCEEDED(readback->Map(0, &read, &mapped)), "map real DDS readback");
        const auto* pixel = static_cast<const uint8_t*>(mapped) + 24 * footprint.Footprint.RowPitch + 24 * 4;
        const std::array<uint8_t, 4> rgba{pixel[0], pixel[1], pixel[2], pixel[3]};
        const D3D12_RANGE written{};
        readback->Unmap(0, &written);
        // BC2 блок из оригинального DDS. Endpoint 0 = 0x719c, alpha nibble = 15
        // для текселя (3, 1). Expand RGB565 независимо от загрузчика.
        constexpr std::array<uint8_t, 4> expected{115, 48, 231, 255};
        std::printf("real DDS raw RGBA=%u,%u,%u,%u expected=115,48,231,255\n", rgba[0], rgba[1], rgba[2], rgba[3]);
        for (uint32_t i = 0; i < 4; ++i)
            Check(std::abs(int(rgba[i]) - int(expected[i])) <= 2, "real DDS RGBA");
        for (uint32_t i = 0; i < 4; ++i)
        {
            begin();
            prepare(3, true);
            Check(reads == 5 && scene.m_textures.size() == 1 && scene.m_textures[0].image.Get() == texture &&
                resolved.materials[0].stamp == material && draws() == 3, "warm cache ignores VFS");
            present();
        }
        Check(slots[0] && slots[1] && !scene.m_textures[0].upload, "staging cleared only after slot completion");
        Check(SetWindowPos(window, nullptr, 0, 0, 96, 56, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE) != 0, "resize");
        begin();
        prepare(3, true);
        Check(recording.width == 96 && recording.height == 56 && reads == 5 && draws() == 3, "resize retains cache");
        present();
        Check(SUCCEEDED(frame.Drain(owner)), "drain native");
        frame.Release();
        std::printf("PASS NativeFrame cache: misses=%u real_DDS=rain_splash slots=2 cancel retry resize\n", reads);
    }
};

int wmain(int argc, wchar_t** argv)
{
    try
    {
        Check(argc == 3 || argc == 4, "adapter and real DDS path");
        const std::wstring_view fault = argc == 4 ? argv[3] : L"";
        Check(fault.empty() || fault == L"fault" || fault == L"close" ||
            fault == L"signal" || fault == L"present" || fault == L"delta" || fault == L"allocation", "known scenario");
        ddsPath = argv[2];
        ComPtr<ID3D12Debug1> debug;
        Check(SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(debug.GetAddressOf()))), "Debug Layer");
        debug->EnableDebugLayer();
        debug->SetEnableGPUBasedValidation(TRUE);
        ComPtr<IDXGIFactory6> factory;
        Check(SUCCEEDED(CreateDXGIFactory2(0, IID_PPV_ARGS(factory.GetAddressOf()))), "factory");
        ComPtr<IDXGIAdapter1> adapter;
        if (std::wcscmp(argv[1], L"warp") == 0)
            Check(SUCCEEDED(factory->EnumWarpAdapter(IID_PPV_ARGS(adapter.GetAddressOf()))), "WARP adapter");
        else
            for (uint32_t i = 0;; ++i)
            {
                Check(SUCCEEDED(factory->EnumAdapters1(i, adapter.ReleaseAndGetAddressOf())), "find RTX");
                DXGI_ADAPTER_DESC1 d{};
                Check(SUCCEEDED(adapter->GetDesc1(&d)), "adapter description");
                if (std::wcsstr(d.Description, argv[1])) break;
            }
        DXGI_ADAPTER_DESC1 d{};
        Check(SUCCEEDED(adapter->GetDesc1(&d)), "adapter description");
        std::printf("adapter=%ls DebugLayer=1 GBV=1\n", d.Description);
        ComPtr<ID3D12Device> device;
        Check(SUCCEEDED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(device.GetAddressOf()))), "device");
        ComPtr<ID3D12InfoQueue> info;
        Check(SUCCEEDED(device.As(&info)), "info queue");
        ComPtr<ID3D12CommandQueue> queue;
        const D3D12_COMMAND_QUEUE_DESC desc{};
        Check(SUCCEEDED(device->CreateCommandQueue(&desc, IID_PPV_ARGS(queue.GetAddressOf()))), "queue");
        ComPtr<ID3D12Fence> fence;
        Check(SUCCEEDED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(fence.GetAddressOf()))), "fence");
        const auto signal = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        const auto window = CreateWindowExW(0, L"STATIC", L"DX12 particles fixture", WS_POPUP,
            0, 0, 48, 48, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
        Check(signal && window, "synthetic HWND and event");
        ShowWindow(window, SW_SHOWNOACTIVATE);
        uint64_t value = 0;
        const Frame::Owner owner{*device.Get(), *queue.Get(), *fence.Get(), signal, value};
        GameDx12ProductionPsoProbe::Run(window, *factory.Get(), owner, fault);
        DestroyWindow(window);
        CloseHandle(signal);
        uint32_t errors = 0;
        for (UINT64 i = 0; i < info->GetNumStoredMessages(); ++i)
        {
            SIZE_T bytes = 0;
            Check(SUCCEEDED(info->GetMessage(i, nullptr, &bytes)), "info length");
            std::vector<uint8_t> data(bytes);
            auto* message = reinterpret_cast<D3D12_MESSAGE*>(data.data());
            Check(SUCCEEDED(info->GetMessage(i, message, &bytes)), "debug message");
            std::printf("severity=%u id=%u %s\n", message->Severity, message->ID, message->pDescription);
            errors += message->Severity <= D3D12_MESSAGE_SEVERITY_ERROR;
        }
        Check(fault == L"fault" || errors == 0, "Debug Layer errors");
        return 0;
    }
    catch (const std::exception& error)
    {
        std::fprintf(stderr, "FAIL %s\n", error.what());
        return 1;
    }
}
