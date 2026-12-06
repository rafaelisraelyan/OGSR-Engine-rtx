#include "stdafx.h"
#include "GameDx12Hud.h"
#include "GameDx12HudContact.h"
#include "GameDx12NativeFrame.h"
#include "GameDx12PresentationPolicy.h"
#include "GameDx12Water.h"

#ifdef OGSR_ENABLE_EXPERIMENTAL_DX12_GAME_BRIDGE

#include "GameDx12PassGraph.h"
#include <cmath>

#include <algorithm>
#include <cstdlib>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <limits>
#include <utility>

namespace
{
constexpr DXGI_FORMAT colorFormat = gamecompose12::DisplayFormat;
constexpr DXGI_FORMAT depthFormat = DXGI_FORMAT_D32_FLOAT;
constexpr DWORD fenceTimeoutMs = 10000;
constexpr uint64_t removedFenceValue = UINT64_MAX;
constexpr uint32_t captureFrames = 30;
constexpr uint32_t captureMaxWidth = 1920;
constexpr uint32_t captureMaxHeight = 1080;
constexpr uint32_t captureSceneStart = 120;
constexpr uint32_t particleTimingFirst = 7;
constexpr uint32_t frameTimingQueries = particleTimingFirst + 4;
constexpr uint32_t shadowPhaseCount = static_cast<uint32_t>(GameDx12NativeFrame12::ShadowPhase::Count);
constexpr uint32_t shadowPhaseQueries = 2 * shadowPhaseCount;
constexpr uint32_t maxShadowTimingViews = UINT32_MAX / (2 + shadowPhaseQueries);

// Каждая секция воды копирует текущий цвет в текстуру слота с одним подресурсом.
// Глубина определена полной очисткой в Begin и доступна для чтения из воды.
// План секции возвращает глубину в режим записи для следующих проходов.
constexpr auto renderTargetState = D3D12_RESOURCE_STATE_RENDER_TARGET;
constexpr auto opaqueColorState = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
constexpr uint32_t opaqueColorResource = 0;
constexpr uint32_t waterSceneResource = 1;
constexpr uint32_t waterDepthResource = 2;
constexpr auto waterDepthWriteState = D3D12_RESOURCE_STATE_DEPTH_WRITE;
constexpr auto waterDepthReadState = D3D12_RESOURCE_STATE_DEPTH_READ | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
constexpr uint32_t copyOpaqueColor = 0;
constexpr uint32_t sampleOpaqueColor = 1;
constexpr auto waterPlan = []
{
    using namespace gamegraph12;
    // Вход текущей секции уже определён предыдущими командами активного color list.
    const std::array resources{
        Resource{1, opaqueColorState, opaqueColorState, false},
        Resource{1, renderTargetState, renderTargetState, true},
        Resource{1, waterDepthWriteState, waterDepthWriteState, true}
    };
    const std::array copy{
        Access{waterSceneResource, 0, 1, D3D12_RESOURCE_STATE_COPY_SOURCE, Mode::Read},
        Access{opaqueColorResource, 0, 1, D3D12_RESOURCE_STATE_COPY_DEST, Mode::FullWrite}
    };
    const std::array sample{
        Access{waterSceneResource, 0, 1, renderTargetState, Mode::ReadModifyWrite},
        Access{opaqueColorResource, 0, 1, opaqueColorState, Mode::Read},
        Access{waterDepthResource, 0, 1, waterDepthReadState, Mode::Read}
    };
    const std::array copyDependency{copyOpaqueColor};
    const std::array passes{Pass{copy, {}}, Pass{sample, copyDependency}};
    return Compile<3, 2, 1, 6>(resources, passes);
}();
static_assert(waterPlan.error == gamegraph12::Error::None && waterPlan.transitionCount == 6 &&
    waterPlan.order == std::array{copyOpaqueColor, sampleOpaqueColor} &&
    !waterPlan.lifetimes[waterSceneResource][0].hasFinalTransition &&
    waterPlan.lifetimes[waterDepthResource][0].hasFinalTransition);

constexpr uint32_t compositionScene = 0;
constexpr uint32_t compositionOutput = 1;
constexpr uint32_t displayPass = 0;
constexpr uint32_t screenOverlayPass = 1;
constexpr auto compositionPlan = []
{
    using namespace gamegraph12;
    const std::array resources{
        Resource{1, renderTargetState, renderTargetState, true},
        Resource{1, D3D12_RESOURCE_STATE_PRESENT, renderTargetState, false}
    };
    const std::array display{
        Access{compositionScene, 0, 1, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, Mode::Read},
        Access{compositionOutput, 0, 1, renderTargetState, Mode::FullWrite}
    };
    const std::array overlay{Access{compositionOutput, 0, 1, renderTargetState, Mode::ReadModifyWrite}};
    const std::array displayDependency{displayPass};
    const std::array passes{Pass{display, {}}, Pass{overlay, displayDependency}};
    return Compile<2, 2, 1, 3>(resources, passes);
}();
static_assert(compositionPlan.error == gamegraph12::Error::None &&
    compositionPlan.order == std::array{displayPass, screenOverlayPass} &&
    compositionPlan.transitionCount == 3 &&
    compositionPlan.lifetimes[compositionScene][0].hasFinalTransition);

constexpr uint32_t postprocessResource = 2;
constexpr uint32_t postprocessPass = 1;
constexpr auto postprocessPlan = []
{
    using namespace gamegraph12;
    constexpr auto read = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    const std::array resources{
        Resource{1, renderTargetState, renderTargetState, true},
        Resource{1, D3D12_RESOURCE_STATE_PRESENT, renderTargetState, false},
        Resource{1, read, read, false}
    };
    const std::array display{
        Access{compositionScene, 0, 1, read, Mode::Read},
        Access{postprocessResource, 0, 1, renderTargetState, Mode::FullWrite}
    };
    const std::array postprocess{
        Access{postprocessResource, 0, 1, read, Mode::Read},
        Access{compositionOutput, 0, 1, renderTargetState, Mode::FullWrite}
    };
    const std::array overlay{Access{compositionOutput, 0, 1, renderTargetState, Mode::ReadModifyWrite}};
    const std::array afterDisplay{displayPass};
    const std::array afterPostprocess{postprocessPass};
    const std::array passes{Pass{display, {}}, Pass{postprocess, afterDisplay}, Pass{overlay, afterPostprocess}};
    return Compile<3, 3, 1, 5>(resources, passes);
}();
static_assert(postprocessPlan.error == gamegraph12::Error::None && postprocessPlan.transitionCount == 5 &&
    postprocessPlan.order == std::array{displayPass, postprocessPass, 2u} &&
    postprocessPlan.lifetimes[postprocessResource][0].firstWrite == displayPass);

// ABI с StoreSolarProbe в пиксельном шейдере сцены.
struct SolarProbeData
{
    float screenDepth;
    uint32_t frame, slot, material;
    float world[3];
    uint32_t textureMode;
    uint32_t primary, secondary;
    float blend, fade;
    struct Sample
    {
        float u, v, receiver, stored;
        float raw, normalOffset, bias, delta;
    } samples[2];
    uint32_t texels[2][2];
};
static_assert(sizeof(SolarProbeData) == 128 && offsetof(SolarProbeData, samples) == 48 &&
    offsetof(SolarProbeData, texels) == 112);

void ReadSceneClear(bool scene, bool hdr, float (&clear)[4]) noexcept
{
    clear[0] = scene ? 0.42f : 0.0f;
    clear[1] = scene ? 0.50f : 0.0f;
    clear[2] = scene ? 0.62f : 0.0f;
    clear[3] = 1.0f;
    const char* clearSpec = scene ? std::getenv("OGSR_DX12_CLEAR") : nullptr;
    if (clearSpec)
    {
        float r = 0.0f;
        float g = 0.0f;
        float b = 0.0f;
        if (std::sscanf(clearSpec, "%f,%f,%f", &r, &g, &b) == 3)
        {
            clear[0] = r;
            clear[1] = g;
            clear[2] = b;
        }
    }
    if (hdr)
    {
        for (size_t channel = 0; channel < 3; ++channel)
        {
            const float encoded = (std::max)(clear[channel], 0.0f);
            clear[channel] = encoded <= 0.04045f ? encoded / 12.92f :
                std::pow((encoded + 0.055f) / 1.055f, 2.4f);
        }
    }
}

uint32_t ShadowPhaseQuery(uint32_t views, uint32_t index, uint32_t phase) noexcept
{
    return 2 * views + shadowPhaseQueries * index + 2 * phase;
}

D3D12_RESOURCE_BARRIER ColorBarrier(ID3D12Resource* resource,
                                   D3D12_RESOURCE_STATES before,
                                   D3D12_RESOURCE_STATES after)
{
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition = {resource, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                          before, after};
    return barrier;
}

}

GameDx12NativeFrame12::~GameDx12NativeFrame12()
{
    Release();
}

void GameDx12NativeFrame12::UpdateRefreshRate(HWND window) noexcept
{
    m_monitor = MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST);
    m_refreshHz = 0;
    Microsoft::WRL::ComPtr<IDXGIOutput> output;
    if (FAILED(m_swapchain->GetContainingOutput(output.GetAddressOf())) || !output)
        return;
    DXGI_OUTPUT_DESC desc{};
    if (FAILED(output->GetDesc(&desc)))
        return;
    DEVMODEW mode{};
    mode.dmSize = sizeof(mode);
    if (EnumDisplaySettingsW(desc.DeviceName, ENUM_CURRENT_SETTINGS, &mode) && mode.dmDisplayFrequency > 1)
        m_refreshHz = mode.dmDisplayFrequency;
}

HRESULT GameDx12NativeFrame12::Initialize(HWND window, IDXGIFactory2& factory,
                                         const Owner& owner, bool requestHdr)
{
    RECT rect{};
    if (m_swapchain || m_unknown || !window || !GetClientRect(window, &rect) ||
        rect.right <= rect.left || rect.bottom <= rect.top)
        return E_INVALIDARG;
    m_tearingSupported = false;
    m_swapchainFlags = 0;
    m_refreshHz = 0;
    {
        Microsoft::WRL::ComPtr<IDXGIFactory5> factory5;
        BOOL allowTearing = FALSE;
        if (SUCCEEDED(factory.QueryInterface(IID_PPV_ARGS(factory5.GetAddressOf()))) &&
            SUCCEEDED(factory5->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING, &allowTearing, sizeof(allowTearing))) &&
            allowTearing)
        {
            m_tearingSupported = true;
            m_swapchainFlags = DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING;
        }
    }

    DXGI_SWAP_CHAIN_DESC1 desc{};
    desc.Width = static_cast<UINT>(rect.right - rect.left);
    desc.Height = static_cast<UINT>(rect.bottom - rect.top);
    desc.Format = colorFormat;
    desc.SampleDesc.Count = 1;
    desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.BufferCount = kFrameCount;
    desc.Scaling = DXGI_SCALING_STRETCH;
    desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    desc.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
    desc.Flags = m_swapchainFlags;

    Microsoft::WRL::ComPtr<IDXGISwapChain1> swapchain;
    HRESULT hr = factory.CreateSwapChainForHwnd(&owner.queue, window, &desc, nullptr,
                                                nullptr, swapchain.GetAddressOf());
    if (FAILED(hr) && m_swapchainFlags != 0)
    {
        m_tearingSupported = false;
        m_swapchainFlags = 0;
        desc.Flags = 0;
        hr = factory.CreateSwapChainForHwnd(&owner.queue, window, &desc, nullptr,
                                            nullptr, swapchain.GetAddressOf());
    }
    if (FAILED(hr))
        return hr;
    hr = factory.MakeWindowAssociation(window, DXGI_MWA_NO_ALT_ENTER);
    if (FAILED(hr))
        return hr;
    hr = swapchain.As(&m_swapchain);
    if (FAILED(hr))
        return hr;

    UpdateRefreshRate(window);
    Msg("ph_dx12_native: display_diagnostics tearing_supported=%d refresh_hz=%u size=%ux%u",
        m_tearingSupported ? 1 : 0, m_refreshHz, desc.Width, desc.Height);
    if (requestHdr)
    {
        hr = m_displayPass.Initialize(owner.device, kFrameCount);
        if (SUCCEEDED(hr))
            m_hdr = true;
        else
        {
            m_displayPass.Reset();
            Msg("ph_dx12_native: FP16 display path unavailable hr=0x%08X profile=LDR",
                static_cast<unsigned>(hr));
        }
    }
    D3D12_DESCRIPTOR_HEAP_DESC descriptors{};
    descriptors.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
    descriptors.NumDescriptors = m_hdr ? 3 * kFrameCount : kFrameCount;
    hr = owner.device.CreateDescriptorHeap(&descriptors, IID_PPV_ARGS(m_rtv.GetAddressOf()));
    if (FAILED(hr))
        return hr;
    m_rtvStride = owner.device.GetDescriptorHandleIncrementSize(descriptors.Type);
    descriptors.Type = D3D12_DESCRIPTOR_HEAP_TYPE_DSV;
    descriptors.NumDescriptors = gamehud12::Enabled() ? 5 : 2;
    m_dsvStride = owner.device.GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_DSV);
    hr = owner.device.CreateDescriptorHeap(&descriptors, IID_PPV_ARGS(m_dsv.GetAddressOf()));
    if (FAILED(hr))
        return hr;
    const char* commandLists = std::getenv("OGSR_DX12_GAME_COMMAND_LISTS");
    m_parallelShadowLists = commandLists && std::strcmp(commandLists, "parallel") == 0;
    m_separateShadowLists = m_parallelShadowLists || (commandLists && std::strcmp(commandLists, "multi") == 0);
    for (auto& slot : m_slots)
    {
        hr = CreateList(owner.device, slot.allocator, slot.list);
        if (FAILED(hr))
            return hr;
        if (!m_separateShadowLists)
            continue;
        hr = CreateList(owner.device, slot.colorPass.allocator, slot.colorPass.list);
        if (FAILED(hr))
            return hr;
    }
    hr = CreateTargets(owner.device, desc.Width, desc.Height);
    if (FAILED(hr))
        return hr;

#ifdef OGSR_ENABLE_EXPERIMENTAL_DX12_GAME_CAMERA_CAPTURE
    const DWORD directory = GetEnvironmentVariableW(L"OGSR_DX12_NATIVE_CAPTURE_DIR",
                                                  m_capturePath, MAX_PATH);
    if (directory >= MAX_PATH ||
        (directory != 0 && wcscat_s(m_capturePath, L"\\native-frames.rgba") != 0))
    {
        m_capturePath[0] = L'\0';
        Msg("ph_dx12_capture: invalid capture path");
    }
#endif

    const char* measure = std::getenv("OGSR_DX12_GAME_METRICS");
    const char* sceneLog = std::getenv("OGSR_DX12_GAME_SCENE_LOG");
    const char* shadowPhases = std::getenv("OGSR_DX12_GAME_SHADOW_PHASE_TIMING");
    const char* telemetryCsv = std::getenv("OGSR_FRAME_TELEMETRY_CSV");
    m_measureFrame = (measure != nullptr && std::strcmp(measure, "1") == 0) ||
        (sceneLog != nullptr && std::strcmp(sceneLog, "1") == 0) || (telemetryCsv && *telemetryCsv);
    m_measureShadowPhases = m_measureFrame && shadowPhases && std::strcmp(shadowPhases, "1") == 0;
    m_timestampFrequency = 0;
    if (m_measureFrame && FAILED(owner.queue.GetTimestampFrequency(&m_timestampFrequency)))
        m_timestampFrequency = 0;
    return S_OK;
}

D3D12_CPU_DESCRIPTOR_HANDLE GameDx12NativeFrame12::Rtv(uint32_t index) const noexcept
{
    auto handle = m_rtv->GetCPUDescriptorHandleForHeapStart();
    handle.ptr += static_cast<SIZE_T>(index) * m_rtvStride;
    return handle;
}

HRESULT GameDx12NativeFrame12::CreateTargets(ID3D12Device& device,
                                            uint32_t width, uint32_t height)
{
    for (uint32_t index = 0; index < kFrameCount; ++index)
    {
        auto& slot = m_slots[index];
        const HRESULT hr = m_swapchain->GetBuffer(index, IID_PPV_ARGS(slot.backbuffer.GetAddressOf()));
        if (FAILED(hr))
            return hr;
        device.CreateRenderTargetView(slot.backbuffer.Get(), nullptr, Rtv(index));
    }
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_DEFAULT;
    if (m_hdr)
    {
        D3D12_RESOURCE_DESC scene{};
        scene.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        scene.Width = width;
        scene.Height = height;
        scene.DepthOrArraySize = 1;
        scene.MipLevels = 1;
        scene.Format = SceneColorFormat();
        scene.SampleDesc.Count = 1;
        scene.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
        D3D12_CLEAR_VALUE clear{};
        clear.Format = scene.Format;
        ReadSceneClear(true, true, clear.Color);
        for (uint32_t index = 0; index < kFrameCount; ++index)
        {
            auto& target = m_slots[index].sceneColor;
            const HRESULT result = device.CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE,
                &scene, renderTargetState, &clear, IID_PPV_ARGS(target.GetAddressOf()));
            if (FAILED(result))
                return result;
            device.CreateRenderTargetView(target.Get(), nullptr, Rtv(kFrameCount + index));
            m_displayPass.PublishSceneView(device, index, *target.Get());
        }
        const auto allocation = device.GetResourceAllocationInfo(0, 1, &scene);
        Msg("ph_dx12_native: profile=HDR scene=R16G16B16A16_FLOAT display=R8G8B8A8_UNORM "
            "exposure=1 display_operator=test_shoulder scene_bytes_per_slot=%llu size=%ux%u",
            static_cast<unsigned long long>(allocation.SizeInBytes), width, height);
    }
    D3D12_RESOURCE_DESC depth{};
    depth.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    depth.Width = width;
    depth.Height = height;
    depth.DepthOrArraySize = 1;
    depth.MipLevels = 1;
    depth.Format = DXGI_FORMAT_R32_TYPELESS;
    depth.SampleDesc.Count = 1;
    depth.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
    D3D12_CLEAR_VALUE clear{};
    clear.Format = depthFormat;
    clear.DepthStencil.Depth = 1.0f;
    const HRESULT hr = device.CreateCommittedResource(
        &heap, D3D12_HEAP_FLAG_NONE, &depth, D3D12_RESOURCE_STATE_DEPTH_WRITE,
        &clear, IID_PPV_ARGS(m_depth.GetAddressOf()));
    if (FAILED(hr))
        return hr;
    D3D12_DEPTH_STENCIL_VIEW_DESC depthView{};
    depthView.Format = depthFormat;
    depthView.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
    auto dsv = m_dsv->GetCPUDescriptorHandleForHeapStart();
    device.CreateDepthStencilView(m_depth.Get(), &depthView, dsv);
    dsv.ptr += m_dsvStride;
    depthView.Flags = D3D12_DSV_FLAG_READ_ONLY_DEPTH;
    device.CreateDepthStencilView(m_depth.Get(), &depthView, dsv);

    if (gamehud12::Enabled())
    {
        const HRESULT hudHr = device.CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &depth,
            D3D12_RESOURCE_STATE_DEPTH_WRITE, &clear, IID_PPV_ARGS(m_hudDepth.GetAddressOf()));
        if (FAILED(hudHr))
            return hudHr;
        dsv.ptr += m_dsvStride;
        depthView.Flags = D3D12_DSV_FLAG_NONE;
        device.CreateDepthStencilView(m_hudDepth.Get(), &depthView, dsv);
        depthView.Flags = D3D12_DSV_FLAG_READ_ONLY_DEPTH;
        device.CreateDepthStencilView(m_hudDepth.Get(), &depthView, {dsv.ptr + 2 * m_dsvStride});
    }
    if (gamehud12::ContactShadowsEnabled())
    {
        const HRESULT contactHr = device.CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &depth,
            D3D12_RESOURCE_STATE_DEPTH_WRITE, &clear, IID_PPV_ARGS(m_hudContactDepth.GetAddressOf()));
        if (FAILED(contactHr))
            return contactHr;
        dsv.ptr += m_dsvStride;
        depthView.Flags = D3D12_DSV_FLAG_NONE;
        device.CreateDepthStencilView(m_hudContactDepth.Get(), &depthView, dsv);
    }

    if (gamewater12::WaterEnabled() || gamewater12::PuddlesEnabled())
    {
        auto colorCopy = depth;
        colorCopy.Format = m_hdr ? gamecompose12::HdrFormat : DXGI_FORMAT_R8G8B8A8_TYPELESS;
        colorCopy.Flags = D3D12_RESOURCE_FLAG_NONE;
        for (auto& slot : m_slots)
        {
            const HRESULT copyHr = device.CreateCommittedResource(
                &heap, D3D12_HEAP_FLAG_NONE, &colorCopy,
                opaqueColorState, nullptr,
                IID_PPV_ARGS(slot.opaqueColor.GetAddressOf()));
            if (FAILED(copyHr))
                Msg("ph_dx12_f43e: water scene copy unavailable hr=0x%08X", static_cast<unsigned>(copyHr));
        }
    }
    m_width = width;
    m_height = height;
    return S_OK;
}

HRESULT GameDx12NativeFrame12::Wait(const Owner& owner, uint64_t value) noexcept
{
    if (value == 0)
        return S_OK;
    HRESULT hr = S_OK;
    if (owner.fence.GetCompletedValue() < value)
    {
#ifdef TRACY_ENABLE
        ZoneScopedN("DX12 Fence Wait");
#endif
        hr = owner.fence.SetEventOnCompletion(value, owner.event);
        if (SUCCEEDED(hr) && WaitForSingleObject(owner.event, fenceTimeoutMs) != WAIT_OBJECT_0)
            hr = HRESULT_FROM_WIN32(ERROR_TIMEOUT);
    }
    if (SUCCEEDED(hr))
        hr = owner.device.GetDeviceRemovedReason();
    const uint64_t completed = owner.fence.GetCompletedValue();
    if (SUCCEEDED(hr) && (completed == removedFenceValue || completed < value))
        hr = E_FAIL;
    if (FAILED(hr))
        m_unknown = true;
    return hr;
}

HRESULT GameDx12NativeFrame12::Drain(const Owner& owner) noexcept
{
    if (m_unknown || m_recording)
        return E_FAIL;
    if (!m_submitted)
        return S_OK;
    if (owner.fenceValue >= removedFenceValue - 1)
    {
        m_unknown = true;
        return E_FAIL;
    }
    const uint64_t barrier = owner.fenceValue + 1;
    const HRESULT hr = owner.queue.Signal(&owner.fence, barrier);
    if (FAILED(hr))
    {
        m_unknown = true;
        return hr;
    }
    owner.fenceValue = barrier;
    const HRESULT complete = Wait(owner, barrier);
    if (SUCCEEDED(complete))
    {
        m_submitted = false;
        for (uint32_t index = 0; index < kFrameCount; ++index)
        {
            ReadSolarProbe(m_slots[index], index);
            m_slots[index].fence = 0;
        }
    }
    return complete;
}

HRESULT GameDx12NativeFrame12::Resize(const Owner& owner, uint32_t width, uint32_t height)
{
    m_lastPresentTimestamp = {};
    HRESULT hr = Drain(owner);
    if (FAILED(hr))
        return hr;
    if (m_captureReadback)
    {
        Msg("ph_dx12_capture: cancelled on viewport resize after %u frames", m_captureCount);
        m_capturePath[0] = L'\0';
        m_captureReadback.Reset();
    }
    m_depth.Reset();
    m_hudDepth.Reset();
    m_hudContactDepth.Reset();
    for (auto& slot : m_slots)
    {
        slot.backbuffer.Reset();
        slot.postprocessColor.Reset();
        slot.sceneColor.Reset();
        slot.opaqueColor.Reset();
    }
    m_width = m_height = 0;
    hr = m_swapchain->ResizeBuffers(kFrameCount, width, height, colorFormat, m_swapchainFlags);
    if (FAILED(hr))
        return hr;
    return CreateTargets(owner.device, width, height);
}

HRESULT GameDx12NativeFrame12::Recording::StagePostprocess(const gamecompose12::CameraPostprocess& ppe,
    std::array<gamecompose12::PostprocessTexture, 3> textures, float gameDelta, uint64_t session) const noexcept
{
    if (!frame || !device || !frame->m_recording || slot != frame->m_slot || list != frame->m_activeList)
        return E_UNEXPECTED;
    if (!frame->m_displayPending || !ppe.Active())
        return S_FALSE;

    auto& storage = frame->m_slots[slot].postprocessColor;
    const auto target = frame->Rtv(2 * kFrameCount + slot);
    if (!storage)
    {
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_DEFAULT;
        const auto desc = color->GetDesc();
        const HRESULT result = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, nullptr, IID_PPV_ARGS(storage.GetAddressOf()));
        if (FAILED(result))
            return result;
        device->CreateRenderTargetView(storage.Get(), nullptr, target);
        const auto allocation = device->GetResourceAllocationInfo(0, 1, &desc);
        Msg("ph_dx12_native: ppe_slot=%u display_intermediate_bytes=%llu", slot,
            static_cast<unsigned long long>(allocation.SizeInBytes));
    }

    // Одна штатная градиентная текстура достаточна для предельного значения
    // interpolation. Пока вторая не пришла из VFS, удерживаем первую.
    if (!textures[1].resource)
        textures[1] = textures[2];
    if (!textures[2].resource)
        textures[2] = textures[1];
    if (frame->m_postprocessSession != session)
    {
        frame->m_postprocessSession = session;
        frame->m_postprocessNoise = {};
    }

    // Begin уже дождался last-use fence и записи всех SRV этого слота.
    frame->m_displayPass.PublishPostprocessViews(*device, slot, *storage.Get(), textures);
    frame->m_postprocessConstants = frame->m_postprocessNoise.Prepare(ppe, width, height, textures, gameDelta);
    frame->m_postprocessPending = true;
    return S_OK;
}

HRESULT GameDx12NativeFrame12::Recording::StageShadowPages(game_shadow12::ShadowDescriptors& descriptors,
    game_shadow12::ShadowPageResources& pages, game_shadow12::ShadowAddressPlan& addresses,
    game_shadow12::ShadowDescriptors::Binding& binding) const
{
    if (!frame || !frame->m_recording || !frame->m_recordingFence ||
        slot != frame->m_slot || frame->m_pendingShadowDescriptors)
        return E_UNEXPECTED;
    const auto hr = descriptors.Stage(*frame->m_recordingFence, slot, pages, addresses, binding);
    if (SUCCEEDED(hr))
        frame->m_pendingShadowDescriptors = &descriptors;
    return hr;
}

HRESULT GameDx12NativeFrame12::Recording::StageShadowContentCache(game_shadow12::ShadowContentCache& cache,
    uint64_t submitFence) const noexcept
{
    if (!frame || !frame->m_recording || slot != frame->m_slot ||
        !frame->m_pendingShadowDescriptors || !cache.Expects(submitFence))
        return E_UNEXPECTED;
    auto& staged = frame->m_pendingShadowContent;
    const auto next = std::find(staged.begin(), staged.end(), nullptr);
    if (next == staged.end() || std::find(staged.begin(), staged.end(), &cache) != staged.end())
        return E_UNEXPECTED;
    *next = &cache;
    return S_OK;
}

HRESULT GameDx12NativeFrame12::CreateList(ID3D12Device& device, Ptr<ID3D12CommandAllocator>& allocator,
    Ptr<ID3D12GraphicsCommandList>& list) noexcept
{
    auto hr = device.CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(allocator.GetAddressOf()));
    if (SUCCEEDED(hr))
        hr = device.CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), nullptr,
            IID_PPV_ARGS(list.GetAddressOf()));
    return SUCCEEDED(hr) ? list->Close() : hr;
}

HRESULT GameDx12NativeFrame12::Begin(HWND window, const Owner& owner, Recording& recording,
    uint32_t timingViews, ClearMode clearMode)
{
    recording = {};
    m_lastGpuTiming.present = 0;
    m_lastGpuTiming.milliseconds = m_lastGpuTiming.sceneMilliseconds = m_lastGpuTiming.shadowMilliseconds = 0;
    m_lastGpuTiming.views.clear();
    m_lastGpuTiming.csmMilliseconds = m_lastGpuTiming.localMilliseconds = 0;
    m_lastGpuTiming.opaqueMilliseconds = m_lastGpuTiming.waterMilliseconds = 0;
    m_lastGpuTiming.waterMeasured = false;
    m_lastGpuTiming.particleMask = 0;
    m_lastGpuTiming.particleMilliseconds.fill(0);
    m_lastGpuTiming.localPhaseMilliseconds.fill(0);
    m_lastGpuTiming.localPhasesMeasured = false;
    m_cpuTiming = {};
    m_lastPresentation = {};
    if (!m_swapchain || !m_depth || m_unknown || m_recording)
        return E_FAIL;
    RECT rect{};
    if (IsIconic(window) || !GetClientRect(window, &rect) ||
        rect.right <= rect.left || rect.bottom <= rect.top)
    {
        m_lastPresentTimestamp = {};
        return S_FALSE;
    }
    const auto width = static_cast<uint32_t>(rect.right - rect.left);
    const auto height = static_cast<uint32_t>(rect.bottom - rect.top);
    if (width != m_width || height != m_height)
    {
        const HRESULT hr = Resize(owner, width, height);
        if (FAILED(hr))
            return hr;
    }
    if (MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST) != m_monitor ||
        (m_presentAttempts != 0 && m_presentAttempts % 120 == 0))
        UpdateRefreshRate(window);

    m_slot = m_swapchain->GetCurrentBackBufferIndex();
    if (m_slot >= kFrameCount)
        return E_FAIL;
    auto& slot = m_slots[m_slot];
    using Clock = std::chrono::steady_clock;
    const auto waitStart = m_measureFrame ? Clock::now() : Clock::time_point{};
    HRESULT hr = Wait(owner, slot.fence);
    if (FAILED(hr))
        return hr;
    const double slotFenceWaitMs = m_measureFrame ?
        std::chrono::duration<double, std::milli>(Clock::now() - waitStart).count() : 0.0;
    ReadSolarProbe(slot, m_slot);
    m_solarProbeRecorded = false;
    if (slot.timingQueries && slot.timingPresent)
    {
        const SIZE_T bytes = (frameTimingQueries + 2 * slot.timingViews.size() +
            shadowPhaseQueries * slot.shadowPhaseMask.size()) * sizeof(uint64_t);
        const D3D12_RANGE range{0, bytes};
        void* mapped = nullptr;
        try { m_lastGpuTiming.views.reserve(slot.timingViews.size()); }
        catch (const std::exception&) { return E_OUTOFMEMORY; }
        if (SUCCEEDED(slot.timingReadback->Map(0, &range, &mapped)))
        {
            const auto* ticks = static_cast<const uint64_t*>(mapped);
            if (ticks[1] >= ticks[0])
            {
                m_lastGpuTiming.present = slot.timingPresent;
                const double tickMs = 1000.0 / static_cast<double>(m_timestampFrequency);
                m_lastGpuTiming.milliseconds = tickMs * static_cast<double>(ticks[1] - ticks[0]);
                if (slot.timingScene && ticks[3] >= ticks[2])
                    m_lastGpuTiming.sceneMilliseconds = tickMs * static_cast<double>(ticks[3] - ticks[2]);
                if (slot.timingOpaque && ticks[4] >= ticks[2])
                    m_lastGpuTiming.opaqueMilliseconds = tickMs * static_cast<double>(ticks[4] - ticks[2]);
                if (slot.timingWater && ticks[6] >= ticks[5])
                {
                    m_lastGpuTiming.waterMilliseconds = tickMs * static_cast<double>(ticks[6] - ticks[5]);
                    m_lastGpuTiming.waterMeasured = true;
                }
                for (uint32_t pass = 0; pass < 2; ++pass)
                {
                    const uint32_t first = particleTimingFirst + pass * 2;
                    if ((slot.timingParticleMask & (1u << pass)) && ticks[first + 1] >= ticks[first])
                    {
                        m_lastGpuTiming.particleMask |= 1u << pass;
                        m_lastGpuTiming.particleMilliseconds[pass] = tickMs * static_cast<double>(ticks[first + 1] - ticks[first]);
                    }
                }
                uint64_t firstShadow = UINT64_MAX, lastShadow = 0;
                for (size_t view = 0; view < slot.timingViews.size(); ++view)
                {
                    const auto first = ticks[frameTimingQueries + 2 * view];
                    const auto last = ticks[frameTimingQueries + 2 * view + 1];
                    if (last < first)
                        continue;
                    firstShadow = (std::min)(firstShadow, first);
                    lastShadow = (std::max)(lastShadow, last);
                    const auto projection = slot.timingViews[view];
                    const double ms = tickMs * static_cast<double>(last - first);
                    (game_shadow12::View{projection}.IsSun() ? m_lastGpuTiming.csmMilliseconds :
                        m_lastGpuTiming.localMilliseconds) += ms;
                    m_lastGpuTiming.views.push_back({projection, ms});
                    if (slot.shadowPhaseMask.empty())
                        continue;
                    for (uint32_t phase = 0; phase < shadowPhaseCount; ++phase)
                    {
                        if (!(slot.shadowPhaseMask[view] & (1u << phase)))
                            continue;
                        const auto query = frameTimingQueries + ShadowPhaseQuery(
                            static_cast<uint32_t>(slot.timingViews.size()), static_cast<uint32_t>(view), phase);
                        if (ticks[query + 1] >= ticks[query])
                        {
                            m_lastGpuTiming.localPhaseMilliseconds[phase] +=
                                tickMs * static_cast<double>(ticks[query + 1] - ticks[query]);
                            m_lastGpuTiming.localPhasesMeasured = true;
                        }
                    }
                }
                if (!m_lastGpuTiming.views.empty())
                    m_lastGpuTiming.shadowMilliseconds = tickMs * static_cast<double>(lastShadow - firstShadow);
            }
            const D3D12_RANGE noWrite{};
            slot.timingReadback->Unmap(0, &noWrite);
        }
        slot.timingPresent = 0;
    }
    slot.timingViews.clear();
    slot.shadowPhaseMask.clear();
    if (m_timestampFrequency && !slot.timingQueries)
    {
        if (timingViews > maxShadowTimingViews)
            return E_INVALIDARG;
        D3D12_QUERY_HEAP_DESC query{};
        query.Type = D3D12_QUERY_HEAP_TYPE_TIMESTAMP;
        query.Count = frameTimingQueries;
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_READBACK;
        D3D12_RESOURCE_DESC readback{};
        readback.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        readback.Width = static_cast<uint64_t>(query.Count) * sizeof(uint64_t);
        readback.Height = 1;
        readback.DepthOrArraySize = 1;
        readback.MipLevels = 1;
        readback.SampleDesc.Count = 1;
        readback.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        Ptr<ID3D12QueryHeap> queries;
        Ptr<ID3D12Resource> buffer;
        if (SUCCEEDED(owner.device.CreateQueryHeap(&query, IID_PPV_ARGS(queries.GetAddressOf()))) &&
            SUCCEEDED(owner.device.CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &readback,
                D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(buffer.GetAddressOf()))))
        {
            slot.timingQueries = std::move(queries);
            slot.timingReadback = std::move(buffer);
            slot.timingCapacity = 0;
        }
        else
        {
            slot.timingQueries.Reset();
            slot.timingReadback.Reset();
            Msg("ph_dx12_native: GPU timestamps unavailable");
        }
    }
    if (slot.timingQueries && timingViews)
    {
        hr = PrepareShadowTiming(owner.device, slot, timingViews);
        if (FAILED(hr))
            return hr;
    }
    const auto resetStart = m_measureFrame ? Clock::now() : Clock::time_point{};
    hr = slot.allocator->Reset();
    if (FAILED(hr))
        return hr;
    hr = slot.list->Reset(slot.allocator.Get(), nullptr);
    if (FAILED(hr))
        return hr;
    if (m_measureFrame)
        m_cpuTiming.resetMs = std::chrono::duration<double, std::milli>(Clock::now() - resetStart).count();
    m_recordingFence = &owner.fence;
    m_recording = true;
    m_activeList = slot.list.Get();
    m_shadowCount = 0;

    m_timingScene = m_timingOpaque = false;
    m_waterSections = 0;
    m_particleTiming = 0;
    if (slot.timingQueries)
        slot.list->EndQuery(slot.timingQueries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 0);

    m_postprocessPending = false;
    m_displayPending = m_hdr && clearMode == ClearMode::Scene;
    if (!m_displayPending)
    {
        const auto barrier = ColorBarrier(slot.backbuffer.Get(), D3D12_RESOURCE_STATE_PRESENT, renderTargetState);
        slot.list->ResourceBarrier(1, &barrier);
    }
    const auto rtv = Rtv(m_slot + (m_displayPending ? kFrameCount : 0));
    auto* color = m_displayPending ? slot.sceneColor.Get() : slot.backbuffer.Get();
    const auto dsv = m_dsv->GetCPUDescriptorHandleForHeapStart();
    const D3D12_VIEWPORT viewport{0.0f, 0.0f, static_cast<float>(width),
                                 static_cast<float>(height), 0.0f, 1.0f};
    const D3D12_RECT area{0, 0, static_cast<LONG>(width), static_cast<LONG>(height)};
    // F4.1: статическая сцена рисуется без скайбокса, поэтому цвет очистки
    // задаёт «небо» кадра. OGSR_DX12_CLEAR позволяет переопределить его.
    const bool scene = clearMode != ClearMode::ScreenOnly;
    float clear[4];
    ReadSceneClear(scene, m_displayPending, clear);
    slot.list->OMSetRenderTargets(1, &rtv, FALSE, &dsv);
    slot.list->RSSetViewports(1, &viewport);
    slot.list->RSSetScissorRects(1, &area);
    slot.list->ClearRenderTargetView(rtv, clear, 0, nullptr);
    slot.list->ClearDepthStencilView(dsv, D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0, nullptr);
    recording = {slot.list.Get(), m_slot, width, height, rtv, dsv,
                 {dsv.ptr + m_dsvStride}, color, m_depth.Get(),
                 slot.opaqueColor.Get(), &owner.device, slotFenceWaitMs, this};
    return S_OK;
}

HRESULT GameDx12NativeFrame12::OpenList(AuxiliaryList& pair) noexcept
{
    if (pair.open || !pair.list)
        return E_UNEXPECTED;
    pair.recorded = false;
    HRESULT hr = pair.allocator->Reset();
    if (SUCCEEDED(hr))
        hr = pair.list->Reset(pair.allocator.Get(), nullptr);
    pair.open = SUCCEEDED(hr);
    return hr;
}

HRESULT GameDx12NativeFrame12::CloseList(AuxiliaryList& pair) noexcept
{
    if (!pair.open)
        return E_UNEXPECTED;
    pair.open = false;
    const HRESULT hr = pair.list->Close();
    pair.recorded = SUCCEEDED(hr);
    return hr;
}

bool GameDx12NativeFrame12::Recording::UsesShadowLists() const noexcept
{
    return frame && frame->m_separateShadowLists;
}

bool GameDx12NativeFrame12::Recording::UsesParallelShadowLists() const noexcept
{
    return frame && frame->m_parallelShadowLists;
}

HRESULT GameDx12NativeFrame12::Recording::OpenShadowList(uint32_t index,
    ID3D12GraphicsCommandList*& result) const noexcept
{
    result = nullptr;
    if (!UsesShadowLists() || !frame->m_recording || slot != frame->m_slot ||
        index != frame->m_shadowCount || index >= UINT32_MAX - 2 ||
        frame->m_activeList != frame->m_slots[slot].list.Get())
        return E_UNEXPECTED;
    auto& pool = frame->m_slots[slot].shadows;
    if (index == pool.size())
    {
        AuxiliaryList candidate;
        const auto create = CreateList(*device, candidate.allocator, candidate.list);
        if (FAILED(create))
            return create;
        try { pool.push_back(std::move(candidate)); }
        catch (const std::exception&) { return E_OUTOFMEMORY; }
    }
    auto& pair = pool[index];
    using Clock = std::chrono::steady_clock;
    const auto start = frame->m_measureFrame ? Clock::now() : Clock::time_point{};
    const HRESULT hr = OpenList(pair);
    pair.resetMs = frame->m_measureFrame ? std::chrono::duration<double, std::milli>(Clock::now() - start).count() : 0;
    pair.closeMs = 0;
    if (SUCCEEDED(hr))
    {
        ++frame->m_shadowCount;
        result = pair.list.Get();
    }
    return hr;
}

HRESULT GameDx12NativeFrame12::Recording::CloseShadowList(uint32_t index) const noexcept
{
    if (!UsesShadowLists() || !frame->m_recording || slot != frame->m_slot || index >= frame->m_shadowCount)
        return E_UNEXPECTED;
    using Clock = std::chrono::steady_clock;
    const auto start = frame->m_measureFrame ? Clock::now() : Clock::time_point{};
    auto& pair = frame->m_slots[slot].shadows[index];
    const auto hr = CloseList(pair);
    pair.closeMs = frame->m_measureFrame ? std::chrono::duration<double, std::milli>(Clock::now() - start).count() : 0;
    return hr;
}

HRESULT GameDx12NativeFrame12::Recording::BeginColorList() noexcept
{
    if (!UsesShadowLists() || !frame->m_recording || slot != frame->m_slot || frame->m_shadowCount == 0)
        return E_UNEXPECTED;
    auto& current = frame->m_slots[slot];
    if (frame->m_activeList != current.list.Get())
        return E_UNEXPECTED;
    for (uint32_t index = 0; index < frame->m_shadowCount; ++index)
        if (!current.shadows[index].recorded)
            return E_UNEXPECTED;
    frame->m_activeList = nullptr;
    using Clock = std::chrono::steady_clock;
    const auto start = frame->m_measureFrame ? Clock::now() : Clock::time_point{};
    HRESULT hr = current.list->Close();
    const auto opened = frame->m_measureFrame ? Clock::now() : Clock::time_point{};
    if (SUCCEEDED(hr))
        hr = OpenList(current.colorPass);
    if (frame->m_measureFrame)
    {
        frame->m_cpuTiming.closeMs += std::chrono::duration<double, std::milli>(opened - start).count();
        frame->m_cpuTiming.resetMs += std::chrono::duration<double, std::milli>(Clock::now() - opened).count();
    }
    if (SUCCEEDED(hr))
        list = frame->m_activeList = current.colorPass.list.Get();
    return hr;
}

HRESULT GameDx12NativeFrame12::PrepareShadowTiming(ID3D12Device& device, Slot& slot, uint32_t views) const noexcept
{
    if (views > maxShadowTimingViews)
        return E_INVALIDARG;
    if (views <= slot.timingCapacity)
        return S_OK;
    D3D12_QUERY_HEAP_DESC query{};
    query.Type = D3D12_QUERY_HEAP_TYPE_TIMESTAMP;
    query.Count = (2 + (m_measureShadowPhases ? shadowPhaseQueries : 0)) * views;
    Ptr<ID3D12QueryHeap> queries;
    auto hr = device.CreateQueryHeap(&query, IID_PPV_ARGS(queries.GetAddressOf()));
    if (FAILED(hr))
        return hr;
    auto desc = slot.timingReadback->GetDesc();
    desc.Width = (static_cast<uint64_t>(frameTimingQueries) + query.Count) * sizeof(uint64_t);
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_READBACK;
    Ptr<ID3D12Resource> buffer;
    hr = device.CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
        D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(buffer.GetAddressOf()));
    if (FAILED(hr))
        return hr;
    slot.shadowQueries = std::move(queries);
    slot.timingReadback = std::move(buffer);
    slot.timingCapacity = views;
    return S_OK;
}

HRESULT GameDx12NativeFrame12::Recording::ReserveShadowStorage(uint32_t views, uint32_t listLimit) const noexcept
{
    if (!frame || !frame->m_recording || frame->m_slot != slot || !device || views > maxShadowTimingViews)
        return E_INVALIDARG;
    auto& current = frame->m_slots[slot];
    if (UsesShadowLists())
    {
        try
        {
            const auto lists = (std::min)(views, listLimit);
            current.shadows.reserve(lists);
            while (current.shadows.size() < lists)
            {
                AuxiliaryList candidate;
                const auto create = CreateList(*device, candidate.allocator, candidate.list);
                if (FAILED(create))
                    return create;
                current.shadows.push_back(std::move(candidate));
            }
        }
        catch (const std::exception&) { return E_OUTOFMEMORY; }
    }
    return current.timingQueries ? frame->PrepareShadowTiming(*device, current, views) : S_OK;
}

HRESULT GameDx12NativeFrame12::Recording::SetShadowTimingViews(std::span<const uint32_t> ids) const noexcept
{
    if (!frame || !frame->m_recording || frame->m_slot != slot)
        return E_UNEXPECTED;
    auto& current = frame->m_slots[slot];
    if (!current.timingQueries)
        return S_FALSE;
    if (ids.size() > maxShadowTimingViews || !std::is_sorted(ids.begin(), ids.end()) ||
        std::adjacent_find(ids.begin(), ids.end()) != ids.end())
        return E_INVALIDARG;
    const auto capacity = frame->PrepareShadowTiming(*device, current, static_cast<uint32_t>(ids.size()));
    if (FAILED(capacity))
        return capacity;
    try
    {
        current.timingViews.assign(ids.begin(), ids.end());
        if (frame->m_measureShadowPhases)
            current.shadowPhaseMask.assign(ids.size(), 0);
    }
    catch (const std::exception&) { return E_OUTOFMEMORY; }
    return S_OK;
}

void GameDx12NativeFrame12::Recording::StampShadow(ID3D12GraphicsCommandList& target, uint32_t projection, bool end) const noexcept
{
    if (!frame)
        return;
    const auto& current = frame->m_slots[slot];
    const auto& ids = current.timingViews;
    const auto it = std::lower_bound(ids.begin(), ids.end(), projection);
    if (it != ids.end() && *it == projection)
        target.EndQuery(current.shadowQueries.Get(), D3D12_QUERY_TYPE_TIMESTAMP,
            2 * static_cast<uint32_t>(it - ids.begin()) + (end ? 1 : 0));
}

void GameDx12NativeFrame12::Recording::StampShadowPhase(ID3D12GraphicsCommandList& target,
    uint32_t projection, ShadowPhase phase, bool end) const noexcept
{
    if (!frame || !frame->m_measureShadowPhases || game_shadow12::View{projection}.IsSun())
        return;
    auto& current = frame->m_slots[slot];
    if (current.shadowPhaseMask.empty())
        return;
    const auto& ids = current.timingViews;
    const auto it = std::lower_bound(ids.begin(), ids.end(), projection);
    if (it == ids.end() || *it != projection)
        return;
    const auto index = static_cast<uint32_t>(it - ids.begin());
    const auto phaseIndex = static_cast<uint32_t>(phase);
    const auto query = ShadowPhaseQuery(static_cast<uint32_t>(ids.size()), index, phaseIndex);
    target.EndQuery(current.shadowQueries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, query + (end ? 1 : 0));
    // Запись каждого projection принадлежит ровно одному списку. Владелец
    // читает маски лишь после завершения всех работ GR.
    if (end)
        current.shadowPhaseMask[index] |= static_cast<uint8_t>(1u << phaseIndex);
}

void GameDx12NativeFrame12::Recording::StampSceneStart() const noexcept
{
    if (frame && frame->m_slots[slot].timingQueries)
    {
        frame->m_timingScene = true;
        list->EndQuery(frame->m_slots[slot].timingQueries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 2);
    }
}

HRESULT GameDx12NativeFrame12::Recording::BeginSolarProbe(bool capture, D3D12_GPU_VIRTUAL_ADDRESS& address) const noexcept
{
    if (!frame || !frame->m_recording || slot != frame->m_slot || list != frame->m_activeList)
        return E_UNEXPECTED;
    auto& storage = frame->m_slots[slot];
    if (!storage.solarGpu)
    {
        const auto create = [&](D3D12_HEAP_TYPE type, D3D12_RESOURCE_FLAGS flags,
                                D3D12_RESOURCE_STATES state, ID3D12Resource** result)
        {
            D3D12_HEAP_PROPERTIES heap{};
            heap.Type = type;
            heap.CreationNodeMask = heap.VisibleNodeMask = 1;
            D3D12_RESOURCE_DESC desc{};
            desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
            desc.Width = sizeof(SolarProbeData);
            desc.Height = 1;
            desc.DepthOrArraySize = 1;
            desc.MipLevels = 1;
            desc.SampleDesc.Count = 1;
            desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
            desc.Flags = flags;
            return device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, state,
                nullptr, IID_PPV_ARGS(result));
        };
        Ptr<ID3D12Resource> gpu, clear, readback;
        HRESULT hr = create(D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
            D3D12_RESOURCE_STATE_COMMON, gpu.GetAddressOf());
        if (SUCCEEDED(hr))
            hr = create(D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_FLAG_NONE,
                D3D12_RESOURCE_STATE_GENERIC_READ, clear.GetAddressOf());
        if (SUCCEEDED(hr))
            hr = create(D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_FLAG_NONE,
                D3D12_RESOURCE_STATE_COPY_DEST, readback.GetAddressOf());
        if (FAILED(hr))
            return hr;

        void* mapped = nullptr;
        const D3D12_RANGE noRead{0, 0};
        hr = clear->Map(0, &noRead, &mapped);
        if (FAILED(hr))
            return hr;
        SolarProbeData empty{};
        empty.screenDepth = 1.0f;
        std::memcpy(mapped, &empty, sizeof(empty));
        clear->Unmap(0, nullptr);
        storage.solarClear = std::move(clear);
        storage.solarReadback = std::move(readback);
        storage.solarGpu = std::move(gpu);
    }
    address = storage.solarGpu->GetGPUVirtualAddress();
    if (capture)
    {
        auto* gpu = storage.solarGpu.Get();
        // Буфер возвращается в COMMON между ExecuteCommandLists, копирование повышает его до COPY_DEST.
        list->CopyBufferRegion(gpu, 0, storage.solarClear.Get(), 0, sizeof(SolarProbeData));
        const auto write = ColorBarrier(gpu, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        list->ResourceBarrier(1, &write);
    }
    return S_OK;
}

void GameDx12NativeFrame12::Recording::EndSolarProbe(const SolarProbeFrame& identity) const noexcept
{
    auto& storage = frame->m_slots[slot];
    auto* gpu = storage.solarGpu.Get();
    const auto copy = ColorBarrier(gpu, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
    list->ResourceBarrier(1, &copy);
    list->CopyBufferRegion(storage.solarReadback.Get(), 0, gpu, 0, sizeof(SolarProbeData));
    const auto write = ColorBarrier(gpu, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    list->ResourceBarrier(1, &write);
    storage.solarIdentity = identity;
    frame->m_solarProbeRecorded = true;
}

void GameDx12NativeFrame12::ReadSolarProbe(Slot& slot, uint32_t index) noexcept
{
    const auto present = std::exchange(slot.solarPresent, 0);
    if (!present)
        return;
    SolarProbeData data{};
    void* mapped = nullptr;
    const D3D12_RANGE range{0, sizeof(data)};
    const auto hr = slot.solarReadback->Map(0, &range, &mapped);
    if (SUCCEEDED(hr))
    {
        std::memcpy(&data, mapped, sizeof(data));
        const D3D12_RANGE noWrite{0, 0};
        slot.solarReadback->Unmap(0, &noWrite);
    }
    const auto& key = slot.solarIdentity;
    const auto frame = static_cast<unsigned long long>(key.frame);
    const bool hit = SUCCEEDED(hr) && data.screenDepth < 1.0f;
    const bool consistent = hit && data.frame == static_cast<uint32_t>(key.frame) && data.slot == index;
    const char* status = FAILED(hr) ? "map_error" : !hit ? "no_opaque_receiver" : !consistent ? "frame_slot_mismatch" : "ok";
    const char* kind = (data.textureMode & 16384u) ? "detail" : (data.textureMode & 131072u) ? "object" : "visual";
    Msg("ph_dx12_solar_receiver: frame=%llu session=%llu epoch=%llu generation=%llu slot=%u "
        "present=%llu fence=%llu status=%s gpu_frame=%u gpu_slot=%u receiver_kind=%s receiver_id=%u texture_mode=%u "
        "world=(%.9g,%.9g,%.9g) screen_depth=%.9g primary=%u secondary=%u blend=%.9g fade=%.9g",
        frame, static_cast<unsigned long long>(key.session), static_cast<unsigned long long>(key.epoch),
        static_cast<unsigned long long>(key.generation), index, static_cast<unsigned long long>(present),
        static_cast<unsigned long long>(slot.fence), status, data.frame, data.slot, kind, data.material, data.textureMode,
        data.world[0], data.world[1], data.world[2], data.screenDepth, data.primary, data.secondary, data.blend, data.fade);
    if (!consistent)
        return;
    for (uint32_t i = 0; i < 2; ++i)
    {
        const uint32_t cascade = i == 0 ? data.primary : data.secondary;
        if (cascade >= game_shadow12::MaxSunCascades)
            continue;
        const auto& sample = data.samples[i];
        Msg("ph_dx12_solar_sample: frame=%llu present=%llu role=%s slice=%u uv=(%.9g,%.9g) texel=(%u,%u) "
            "receiver_raw=%.9g receiver=%.9g stored_d32=%.9g normal_offset_m=%.9g bias_constant=%.9g "
            "bias_effective=%.9g delta=%.9g",
            frame, static_cast<unsigned long long>(present), i == 0 ? "primary" : "secondary", cascade,
            sample.u, sample.v, data.texels[i][0], data.texels[i][1], sample.raw, sample.receiver,
            sample.stored, sample.normalOffset, sample.bias, sample.raw - (sample.receiver - sample.bias), sample.delta);
    }
}

void GameDx12NativeFrame12::Recording::StampOpaqueEnd() const noexcept
{
    if (frame && frame->m_timingScene && !frame->m_timingOpaque)
    {
        frame->m_timingOpaque = true;
        list->EndQuery(frame->m_slots[slot].timingQueries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 4);
    }
}

void GameDx12NativeFrame12::Recording::TraceWaterGraph(uint64_t frameId) const noexcept
{
    Msg("ph_dx12_render_graph: frame=%llu slot=%u producer=%u consumer=%u backbuffer=%u opaque_color=%u depth=%u "
        "transitions=%zu color_first_use=%u color_last_use=%u depth_first_use=%u depth_last_use=%u depth_epilogue=%d",
        static_cast<unsigned long long>(frameId), slot, waterPlan.order[0], waterPlan.order[1],
        waterSceneResource, opaqueColorResource, waterDepthResource, waterPlan.transitionCount,
        waterPlan.lifetimes[opaqueColorResource][0].firstUse, waterPlan.lifetimes[opaqueColorResource][0].lastUse,
        waterPlan.lifetimes[waterDepthResource][0].firstUse, waterPlan.lifetimes[waterDepthResource][0].lastUse,
        waterPlan.lifetimes[waterDepthResource][0].hasFinalTransition ? 1 : 0);
}

void GameDx12NativeFrame12::Recording::BeginWater() const noexcept
{
    if (frame && frame->m_slots[slot].timingQueries && ++frame->m_waterSections == 1)
        list->EndQuery(frame->m_slots[slot].timingQueries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 5);
    list->OMSetRenderTargets(0, nullptr, FALSE, nullptr);
    const std::array resources{opaqueColor, color, depth};
    gamegraph12::RecordTransitions(*list, waterPlan, copyOpaqueColor, resources);
    list->CopyResource(opaqueColor, color);
    gamegraph12::RecordTransitions(*list, waterPlan, sampleOpaqueColor, resources);
    list->OMSetRenderTargets(1, &rtv, FALSE, &readOnlyDsv);
}

void GameDx12NativeFrame12::Recording::EndWater() const noexcept
{
    list->OMSetRenderTargets(0, nullptr, FALSE, nullptr);
    const std::array resources{opaqueColor, color, depth};
    gamegraph12::RecordTransitions(*list, waterPlan, gamegraph12::NoPass, resources);
    list->OMSetRenderTargets(1, &rtv, FALSE, &dsv);
    if (frame && frame->m_waterSections == 1)
        list->EndQuery(frame->m_slots[slot].timingQueries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 6);
}

bool GameDx12NativeFrame12::Recording::BeginHudDepth() const noexcept
{
    if (!frame || !frame->m_hudDepth || !list)
        return false;
    const D3D12_CPU_DESCRIPTOR_HANDLE hudDsv{dsv.ptr + 2 * frame->m_dsvStride};
    list->OMSetRenderTargets(1, &rtv, FALSE, &hudDsv);
    list->ClearDepthStencilView(hudDsv, D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0, nullptr);
    return true;
}

void GameDx12NativeFrame12::Recording::EndHudDepth() const noexcept
{
    list->OMSetRenderTargets(1, &rtv, FALSE, &dsv);
}

ID3D12Resource* GameDx12NativeFrame12::Recording::BeginHudParticleDepth() const noexcept
{
    if (!frame || !list || !depth || !frame->m_hudDepth || list != frame->m_activeList ||
        !frame->m_recording || slot != frame->m_slot)
        return nullptr;
    constexpr auto sampled = D3D12_RESOURCE_STATE_DEPTH_READ | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    list->OMSetRenderTargets(0, nullptr, FALSE, nullptr);
    const D3D12_RESOURCE_BARRIER barriers[] = {
        ColorBarrier(depth, D3D12_RESOURCE_STATE_DEPTH_WRITE, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE),
        ColorBarrier(frame->m_hudDepth.Get(), D3D12_RESOURCE_STATE_DEPTH_WRITE, sampled)
    };
    list->ResourceBarrier(2, barriers);
    const D3D12_CPU_DESCRIPTOR_HANDLE readOnlyHud{dsv.ptr + 4 * frame->m_dsvStride};
    list->OMSetRenderTargets(1, &rtv, FALSE, &readOnlyHud);
    return frame->m_hudDepth.Get();
}

void GameDx12NativeFrame12::Recording::EndHudParticleDepth() const noexcept
{
    constexpr auto sampled = D3D12_RESOURCE_STATE_DEPTH_READ | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    list->OMSetRenderTargets(0, nullptr, FALSE, nullptr);
    const D3D12_RESOURCE_BARRIER barriers[] = {
        ColorBarrier(depth, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_DEPTH_WRITE),
        ColorBarrier(frame->m_hudDepth.Get(), sampled, D3D12_RESOURCE_STATE_DEPTH_WRITE)
    };
    list->ResourceBarrier(2, barriers);
    const D3D12_CPU_DESCRIPTOR_HANDLE hudDsv{dsv.ptr + 2 * frame->m_dsvStride};
    list->OMSetRenderTargets(1, &rtv, FALSE, &hudDsv);
}

ID3D12Resource* GameDx12NativeFrame12::Recording::BeginHudContactDepth() const noexcept
{
    if (!frame || !list || !frame->m_hudContactDepth || list != frame->m_activeList ||
        !frame->m_recording || slot != frame->m_slot)
        return nullptr;
    const D3D12_CPU_DESCRIPTOR_HANDLE contactDsv{dsv.ptr + 3 * frame->m_dsvStride};
    list->OMSetRenderTargets(0, nullptr, FALSE, &contactDsv);
    list->ClearDepthStencilView(contactDsv, D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0, nullptr);
    return frame->m_hudContactDepth.Get();
}

void GameDx12NativeFrame12::Recording::SampleHudContactDepth(bool sample) const noexcept
{
    // После prepass штатный HUD D32 принимает цветную геометрию с исходным
    // LESS. Prepass D32 читается только через SRV и сохраняет coverage.
    const D3D12_CPU_DESCRIPTOR_HANDLE hudDsv{dsv.ptr + 2 * frame->m_dsvStride};
    list->OMSetRenderTargets(1, &rtv, FALSE, &hudDsv);
    const auto barrier = ColorBarrier(frame->m_hudContactDepth.Get(),
        sample ? D3D12_RESOURCE_STATE_DEPTH_WRITE : D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
        sample ? D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE : D3D12_RESOURCE_STATE_DEPTH_WRITE);
    list->ResourceBarrier(1, &barrier);
}

void GameDx12NativeFrame12::Recording::SetParticleDepthSampling(bool enabled) const noexcept
{
    constexpr auto sampled = D3D12_RESOURCE_STATE_DEPTH_READ | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    list->OMSetRenderTargets(0, nullptr, FALSE, nullptr);
    const auto transition = ColorBarrier(depth,
        enabled ? D3D12_RESOURCE_STATE_DEPTH_WRITE : sampled,
        enabled ? sampled : D3D12_RESOURCE_STATE_DEPTH_WRITE);
    list->ResourceBarrier(1, &transition);
    const auto view = enabled ? readOnlyDsv : dsv;
    list->OMSetRenderTargets(1, &rtv, FALSE, &view);
}

void GameDx12NativeFrame12::Recording::StampParticles(bool cutout, bool end) const noexcept
{
    if (!frame || !list || slot != frame->m_slot || frame->m_activeList != list)
        return;
    auto& queries = frame->m_slots[slot].timingQueries;
    if (!queries)
        return;
    const uint32_t pass = cutout ? 0u : 1u;
    list->EndQuery(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, particleTimingFirst + pass * 2 + end);
    if (end)
        frame->m_particleTiming |= 1u << pass;
}

bool GameDx12NativeFrame12::Recording::StageParticleUploads(ParticleUploadBatch uploads) const noexcept
{
    if (!frame || !frame->m_recording || frame->m_unknown || frame->m_slot != slot ||
        frame->m_activeList != list || !uploads.owner || !uploads.finish || frame->m_pendingParticleUploads.finish)
        return false;
    frame->m_pendingParticleUploads = uploads;
    return true;
}

HRESULT GameDx12NativeFrame12::Recording::StageScreenUploads(ParticleUploadBatch uploads) const noexcept
{
    if (!frame || !frame->m_recording || frame->m_unknown || frame->m_slot != slot ||
        frame->m_activeList != list || !uploads.owner || !uploads.finish)
        return E_UNEXPECTED;
    const auto& pending = frame->m_pendingScreenUploads;
    if (pending.finish)
        return pending.owner == uploads.owner && pending.finish == uploads.finish ? S_FALSE : E_UNEXPECTED;
    frame->m_pendingScreenUploads = uploads;
    return S_OK;
}

void GameDx12NativeFrame12::CompleteTextureUploads(ParticleUploadOutcome outcome) noexcept
{
    const auto uploads = std::exchange(m_pendingParticleUploads, {});
    const auto screen = std::exchange(m_pendingScreenUploads, {});
    if (uploads.finish)
        uploads.finish(uploads.owner, outcome);
    if (screen.finish)
        screen.finish(screen.owner, outcome);
}

HRESULT GameDx12NativeFrame12::Cancel() noexcept
{
    const auto close = CloseRecording();
    CompleteTextureUploads(FAILED(close) ? ParticleUploadOutcome::Unknown : ParticleUploadOutcome::Cancelled);
    for (auto& entry : m_pendingShadowContent)
        if (auto* cache = std::exchange(entry, nullptr))
            cache->CancelUnsubmitted();
    if (auto* descriptors = std::exchange(m_pendingShadowDescriptors, nullptr))
    {
        const auto cancel = descriptors->CancelUnsubmitted();
        if (FAILED(cancel) && SUCCEEDED(close))
            return cancel;
    }
    return close;
}

HRESULT GameDx12NativeFrame12::CloseRecording() noexcept
{
    if (!m_recording)
        return S_FALSE;
    auto& slot = m_slots[m_slot];
    HRESULT hr = S_OK;
    for (uint32_t index = 0; index < m_shadowCount; ++index)
    {
        auto& pair = slot.shadows[index];
        if (pair.open)
        {
            const HRESULT close = CloseList(pair);
            if (FAILED(close))
                hr = close;
        }
    }
    if (m_activeList)
    {
        const HRESULT close = m_activeList == slot.list.Get() ? m_activeList->Close() : CloseList(slot.colorPass);
        if (FAILED(close))
            hr = close;
    }
    m_activeList = nullptr;
    m_shadowCount = 0;
    m_recordingFence = nullptr;
    m_displayPending = false;
    m_recording = false;
    return hr;
}

bool GameDx12NativeFrame12::RecordCapture(ID3D12Device& device, Slot& slot, ID3D12GraphicsCommandList& list)
{
    if (!m_captureReadback)
    {
        if (m_width > captureMaxWidth || m_height > captureMaxHeight)
        {
            Msg("ph_dx12_capture: viewport exceeds capture limit %ux%u",
                captureMaxWidth, captureMaxHeight);
            return false;
        }
        const auto source = slot.backbuffer->GetDesc();
        uint64_t bytes = 0;
        device.GetCopyableFootprints(&source, 0, 1, 0, &m_captureLayout, nullptr, nullptr, &bytes);
        constexpr uint64_t alignment = D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT;
        m_captureStride = (bytes + alignment - 1) & ~(alignment - 1);
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_READBACK;
        D3D12_RESOURCE_DESC buffer{};
        buffer.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        buffer.Width = m_captureStride * captureFrames;
        buffer.Height = 1;
        buffer.DepthOrArraySize = 1;
        buffer.MipLevels = 1;
        buffer.SampleDesc.Count = 1;
        buffer.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        const HRESULT hr = device.CreateCommittedResource(
            &heap, D3D12_HEAP_FLAG_NONE, &buffer, D3D12_RESOURCE_STATE_COPY_DEST,
            nullptr, IID_PPV_ARGS(m_captureReadback.GetAddressOf()));
        if (FAILED(hr))
        {
            Msg("ph_dx12_capture: readback allocation failed hr=0x%08X", static_cast<unsigned>(hr));
            return false;
        }
    }

    D3D12_TEXTURE_COPY_LOCATION capture{};
    capture.pResource = m_captureReadback.Get();
    capture.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    capture.PlacedFootprint = m_captureLayout;
    capture.PlacedFootprint.Offset = m_captureStride * m_captureCount;
    D3D12_TEXTURE_COPY_LOCATION source{};
    source.pResource = slot.backbuffer.Get();
    source.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    const auto toCopy = ColorBarrier(slot.backbuffer.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET,
                                      D3D12_RESOURCE_STATE_COPY_SOURCE);
    list.ResourceBarrier(1, &toCopy);
    list.CopyTextureRegion(&capture, 0, 0, 0, &source, nullptr);
    return true;
}

HRESULT GameDx12NativeFrame12::FinishCapture(const Owner& owner, uint64_t fence)
{
    const HRESULT complete = Wait(owner, fence);
    if (FAILED(complete))
        return complete;
    const D3D12_RANGE range{0, static_cast<SIZE_T>(m_captureStride * captureFrames)};
    void* pixels = nullptr;
    const HRESULT map = m_captureReadback->Map(0, &range, &pixels);
    bool written = false;
    if (SUCCEEDED(map))
    {
        std::FILE* output = nullptr;
        if (_wfopen_s(&output, m_capturePath, L"wb") == 0)
        {
            written = std::fwrite(pixels, 1, range.End, output) == range.End;
            written = std::fclose(output) == 0 && written;
        }
        const D3D12_RANGE noWrite{};
        m_captureReadback->Unmap(0, &noWrite);
    }
    Msg("ph_dx12_capture: %s frames=%u first_present=%llu last_present=%llu fence=%llu "
        "width=%u height=%u pitch=%u stride=%llu",
        written ? "saved" : "write failed", captureFrames,
        static_cast<unsigned long long>(m_presentCount - captureFrames + 1),
        static_cast<unsigned long long>(m_presentCount), static_cast<unsigned long long>(fence),
        m_width, m_height, m_captureLayout.Footprint.RowPitch,
        static_cast<unsigned long long>(m_captureStride));
    m_capturePath[0] = L'\0';
    m_captureReadback.Reset();
    return S_OK;
}

void GameDx12NativeFrame12::ComposeDisplay() noexcept
{
    if (!m_displayPending)
        return;

    auto& slot = m_slots[m_slot];
    auto& list = *m_activeList;
    list.OMSetRenderTargets(0, nullptr, FALSE, nullptr);
    if (m_postprocessPending)
    {
        const std::array resources{slot.sceneColor.Get(), slot.backbuffer.Get(), slot.postprocessColor.Get()};
        gamegraph12::RecordTransitions(list, postprocessPlan, displayPass, resources);
        m_displayPass.Record(list, m_slot, Rtv(2 * kFrameCount + m_slot), m_width, m_height, true);
        list.OMSetRenderTargets(0, nullptr, FALSE, nullptr);
        gamegraph12::RecordTransitions(list, postprocessPlan, postprocessPass, resources);
        m_displayPass.RecordPostprocess(list, m_slot, Rtv(m_slot), m_width, m_height, m_postprocessConstants);
        gamegraph12::RecordTransitions(list, postprocessPlan, gamegraph12::NoPass, resources);
    }
    else
    {
        const std::array resources{slot.sceneColor.Get(), slot.backbuffer.Get()};
        gamegraph12::RecordTransitions(list, compositionPlan, displayPass, resources);
        m_displayPass.Record(list, m_slot, Rtv(m_slot), m_width, m_height);
        gamegraph12::RecordTransitions(list, compositionPlan, gamegraph12::NoPass, resources);
    }
    m_displayPending = false;
}

HRESULT GameDx12NativeFrame12::BeginScreenOverlay(ID3D12GraphicsCommandList*& list) noexcept
{
    list = nullptr;
    // m_submitted остаётся установленным до Drain. Begin уже дождался
    // fence текущего слота и выдал активный список нового кадра.
    if (!m_recording || m_unknown || !m_activeList ||
        !m_width || !m_height || m_slot >= kFrameCount)
        return E_UNEXPECTED;
    auto& slot = m_slots[m_slot];
    if (m_shadowCount != 0)
    {
        if (m_activeList != slot.colorPass.list.Get() || !slot.colorPass.open)
            return E_UNEXPECTED;
    }
    else if (m_activeList != slot.list.Get())
        return E_UNEXPECTED;
    // Screen UI получает готовый SDR-цвет и работает без scene DSV.
    ComposeDisplay();
    const auto rtv = Rtv(m_slot);
    const D3D12_VIEWPORT viewport{0.0f, 0.0f, static_cast<float>(m_width),
        static_cast<float>(m_height), 0.0f, 1.0f};
    const D3D12_RECT scissor{0, 0, static_cast<LONG>(m_width), static_cast<LONG>(m_height)};
    m_activeList->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
    m_activeList->RSSetViewports(1, &viewport);
    m_activeList->RSSetScissorRects(1, &scissor);
    list = m_activeList;
    return S_OK;
}

HRESULT GameDx12NativeFrame12::Present(const Owner& owner, uint64_t sceneFrame, bool correlate)
{
    if (!m_recording || m_unknown)
        return E_FAIL;
    if (owner.fenceValue >= removedFenceValue - 1)
    {
        Cancel();
        return E_FAIL;
    }
    auto& slot = m_slots[m_slot];
    if (!m_activeList || (m_shadowCount != 0 && m_activeList != slot.colorPass.list.Get()))
    {
        Cancel();
        return E_UNEXPECTED;
    }
    ComposeDisplay();
    const bool sceneDrawn = sceneFrame != 0;
    if (slot.timingQueries && sceneDrawn)
    {
        constexpr uint32_t query = 0;
        m_activeList->EndQuery(slot.timingQueries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, query + 1);
        const auto resolve = [&](uint32_t first, uint32_t count)
        {
            m_activeList->ResolveQueryData(slot.timingQueries.Get(), D3D12_QUERY_TYPE_TIMESTAMP,
                first, count, slot.timingReadback.Get(), first * sizeof(uint64_t));
        };
        if (m_timingScene)
            m_activeList->EndQuery(slot.timingQueries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, query + 3);
        resolve(query, m_timingScene ? (m_timingOpaque ? 5u : 4u) : 2u);
        if (m_waterSections == 1)
            resolve(5, 2);
        for (uint32_t pass = 0; pass < 2; ++pass)
            if (m_particleTiming & (1u << pass))
                resolve(particleTimingFirst + pass * 2, 2);
        const auto views = static_cast<uint32_t>(slot.timingViews.size());
        if (views != 0)
            m_activeList->ResolveQueryData(slot.shadowQueries.Get(), D3D12_QUERY_TYPE_TIMESTAMP,
                0, 2 * views, slot.timingReadback.Get(), frameTimingQueries * sizeof(uint64_t));
        for (uint32_t view = 0; view < slot.shadowPhaseMask.size(); ++view)
        {
            for (uint32_t phase = 0; phase < shadowPhaseCount; ++phase)
            {
                if (!(slot.shadowPhaseMask[view] & (1u << phase)))
                    continue;
                const auto first = ShadowPhaseQuery(views, view, phase);
                m_activeList->ResolveQueryData(slot.shadowQueries.Get(), D3D12_QUERY_TYPE_TIMESTAMP,
                    first, 2, slot.timingReadback.Get(),
                    (static_cast<uint64_t>(frameTimingQueries) + first) * sizeof(uint64_t));
            }
        }
    }
    bool captured = false;
    if (m_capturePath[0] && sceneFrame >= captureSceneStart)
    {
        captured = RecordCapture(owner.device, slot, *m_activeList);
        if (!captured)
            m_capturePath[0] = L'\0';
    }
    else if (m_captureReadback)
    {
        // The batch must contain consecutive scene presents.
        m_captureCount = 0;
    }
    const auto barrier = ColorBarrier(slot.backbuffer.Get(), captured ? D3D12_RESOURCE_STATE_COPY_SOURCE
                                                                  : D3D12_RESOURCE_STATE_RENDER_TARGET,
                                      D3D12_RESOURCE_STATE_PRESENT);
    m_activeList->ResourceBarrier(1, &barrier);
    // Один batch гарантирует порядок: начало кадра, карты, цвет и Present.
    auto& lists = m_submitLists;
    lists.clear();
    try
    {
        lists.reserve(static_cast<size_t>(m_shadowCount) + 2);
        lists.push_back(slot.list.Get());
        for (uint32_t index = 0; index < m_shadowCount; ++index)
            lists.push_back(slot.shadows[index].list.Get());
        if (m_shadowCount != 0)
            lists.push_back(slot.colorPass.list.Get());
    }
    catch (const std::exception&)
    {
        Cancel();
        return E_OUTOFMEMORY;
    }
    const uint64_t value = owner.fenceValue + 1;
    if ((m_pendingShadowDescriptors && !m_pendingShadowDescriptors->Expects(owner.fence, value)) ||
        std::any_of(m_pendingShadowContent.begin(), m_pendingShadowContent.end(),
            [value](const auto* cache) { return cache && !cache->Expects(value); }))
    {
        Cancel();
        return E_UNEXPECTED;
    }
    using Clock = std::chrono::steady_clock;
    const auto now = [&] { return m_measureFrame ? Clock::now() : Clock::time_point{}; };
    const auto ms = [](auto a, auto b) { return std::chrono::duration<double, std::milli>(b - a).count(); };
    for (uint32_t index = 0; index < m_shadowCount; ++index)
    {
        m_cpuTiming.resetMs += slot.shadows[index].resetMs;
        m_cpuTiming.closeMs += slot.shadows[index].closeMs;
    }
    const auto closing = now();
    const HRESULT close = CloseRecording();
    m_cpuTiming.closeMs += ms(closing, now());
    if (FAILED(close))
    {
        CompleteTextureUploads(ParticleUploadOutcome::Unknown);
        Cancel();
        return close;
    }

    m_submitted = true;
    const auto executing = now();
    {
#ifdef TRACY_ENABLE
        ZoneScopedN("DX12 Execute Command Lists");
#endif
        owner.queue.ExecuteCommandLists(static_cast<UINT>(lists.size()), lists.data());
    }
    m_cpuTiming.executeMs = ms(executing, now());
    if (m_presentCount == 79)
    {
        const char* probe = std::getenv("OGSR_DX12_GAME_NATIVE_REMOVE_DEVICE");
        if (probe && std::strcmp(probe, "1") == 0)
        {
            Ptr<ID3D12Device5> removable;
            if (SUCCEEDED(owner.device.QueryInterface(IID_PPV_ARGS(removable.GetAddressOf()))))
            {
                Msg("ph_dx12_f42: fault device removal after ExecuteCommandLists present=80");
                removable->RemoveDevice();
            }
            else
                Msg("ph_dx12_f42: fault device removal unavailable (ID3D12Device5)");
        }
    }
    const auto signaling = now();
    const HRESULT signal = owner.queue.Signal(&owner.fence, value);
    m_cpuTiming.signalMs = ms(signaling, now());
    auto* descriptors = std::exchange(m_pendingShadowDescriptors, nullptr);
    const auto caches = std::exchange(m_pendingShadowContent, {});
    const auto quarantineCaches = [&] { for (auto* cache : caches) if (cache) cache->Quarantine(); };
    if (FAILED(signal))
    {
        CompleteTextureUploads(ParticleUploadOutcome::Unknown);
        if (descriptors)
            descriptors->Quarantine();
        quarantineCaches();
        m_unknown = true;
        return signal;
    }
    owner.fenceValue = slot.fence = value;
    CompleteTextureUploads(ParticleUploadOutcome::Submitted);
    if (descriptors)
    {
        const auto commit = descriptors->CommitSubmitted(owner.fence, value);
        if (FAILED(commit))
        {
            quarantineCaches();
            m_unknown = true;
            return commit;
        }
    }
    for (auto* cache : caches)
        if (cache && !cache->CommitSubmitted(value))
        {
            quarantineCaches();
            m_unknown = true;
            return E_UNEXPECTED;
        }
    PresentationConfig effective = m_presentationConfig;
    if (const char* envUncapped = std::getenv("OGSR_DX12_UNCAPPED"))
        if (std::strcmp(envUncapped, "1") == 0)
            effective.uncapped = true;
    if (const char* envVsync = std::getenv("OGSR_DX12_VSYNC"))
    {
        if (std::strcmp(envVsync, "0") == 0)
            effective.vsync = false;
        else if (std::strcmp(envVsync, "1") == 0)
            effective.vsync = true;
    }
    effective.fpsLimit = game_present12::FpsLimit(std::getenv("OGSR_DX12_FPS_LIMIT"), effective.fpsLimit);
    BOOL fullscreen = FALSE;
    const HRESULT fullscreenResult = m_swapchain->GetFullscreenState(&fullscreen, nullptr);
    const auto pacing = game_present12::EffectivePacing(effective.vsync, effective.uncapped, effective.fpsLimit,
        m_tearingSupported, effective.allowTearing, SUCCEEDED(fullscreenResult), fullscreen != FALSE);
    const UINT presentFlags = pacing.tearing ? DXGI_PRESENT_ALLOW_TEARING : 0u;

    double limiterWaitMs = 0.0;
    if (pacing.fpsLimit > 0)
    {
        const auto nowTp = Clock::now();
        if (m_lastPresentTimestamp != Clock::time_point{})
        {
            const int64_t targetUs = 1000000ll / static_cast<int64_t>(pacing.fpsLimit);
            const int64_t elapsedUs = std::chrono::duration_cast<std::chrono::microseconds>(nowTp - m_lastPresentTimestamp).count();
            if (elapsedUs < targetUs)
            {
                const auto limiterStart = now();
                const int64_t remainUs = targetUs - elapsedUs;
                const int64_t sleepMs = remainUs / 1000ll;
                if (sleepMs > 2ll)
                    Sleep(static_cast<DWORD>(sleepMs - 2ll));
                const auto spinEnd = m_lastPresentTimestamp + std::chrono::microseconds(targetUs);
                while (Clock::now() < spinEnd)
                    YieldProcessor();
                limiterWaitMs = ms(limiterStart, now());
            }
        }
    }

    const auto presenting = now();
    LARGE_INTEGER qpc{};
    HRESULT hr;
    {
#ifdef TRACY_ENABLE
        ZoneScopedN("DX12 Swapchain Present");
#endif
        if (correlate)
            (void)QueryPerformanceCounter(&qpc);
        hr = m_swapchain->Present(pacing.syncInterval, presentFlags);
    }
    // Успешный Signal подтверждает отправку. При потере устройства до
    // Present завершение слота неизвестно, поэтому reuse запрещён.
    if (FAILED(hr) && (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET ||
        FAILED(owner.device.GetDeviceRemovedReason())))
        m_unknown = true;
    m_cpuTiming.presentMs = ms(presenting, now());
    m_cpuTiming.limiterWaitMs = limiterWaitMs;
    m_lastPresentTimestamp = hr == S_OK ? Clock::now() : Clock::time_point{};
    const auto attempt = ++m_presentAttempts;
    m_lastPresentation = {attempt, hr, fullscreenResult, pacing.syncInterval, presentFlags,
        pacing.fpsLimit, m_refreshHz, effective.uncapped, fullscreen != FALSE, static_cast<uint64_t>(qpc.QuadPart)};
    if (attempt == 1 || attempt % 120 == 0)
    {
        Msg("ph_dx12_present: attempt=%llu accepted=%d hr=0x%08X sync_interval=%u tearing=%d uncapped=%d "
            "fps_limit=%u limiter_wait_ms=%.3f present_ms=%.3f fullscreen=%d fullscreen_hr=0x%08X refresh_hz=%u",
            static_cast<unsigned long long>(attempt), hr == S_OK, static_cast<unsigned>(hr), pacing.syncInterval,
            pacing.tearing, effective.uncapped, pacing.fpsLimit, limiterWaitMs, m_cpuTiming.presentMs,
            fullscreen != FALSE, static_cast<unsigned>(fullscreenResult), m_refreshHz);
    }
    if (hr == S_OK)
    {
        ++m_presentCount;
        if (m_solarProbeRecorded && sceneDrawn)
            slot.solarPresent = m_presentCount;
        if (slot.timingQueries && sceneDrawn)
        {
            slot.timingPresent = m_presentCount;

            slot.timingScene = m_timingScene;
            slot.timingOpaque = m_timingOpaque;
            slot.timingWater = m_waterSections == 1;
            slot.timingParticleMask = m_particleTiming;
        }
        if (captured)
        {
            Msg("ph_dx12_capture: sequence=%u present=%llu scene_frame=%llu fence=%llu slot=%u",
                m_captureCount + 1, static_cast<unsigned long long>(m_presentCount),
                static_cast<unsigned long long>(sceneFrame), static_cast<unsigned long long>(value), m_slot);
            if (++m_captureCount == captureFrames)
                return FinishCapture(owner, value);
        }
    }
    else if (captured)
        m_captureCount = 0;

    return hr;
}

void GameDx12NativeFrame12::Release() noexcept
{
    if (m_unknown || m_submitted)
    {
        Quarantine();
        return;
    }
    Cancel();
    for (auto& slot : m_slots)
        slot = {};
    m_depth.Reset();
    m_hudDepth.Reset();
    m_hudContactDepth.Reset();
    m_dsv.Reset();
    m_displayPass.Reset();
    m_hdr = false;
    m_rtv.Reset();
    m_swapchain.Reset();
    m_captureReadback.Reset();
}

void GameDx12NativeFrame12::Quarantine() noexcept
{
    CompleteTextureUploads(ParticleUploadOutcome::Unknown);
    if (auto* descriptors = std::exchange(m_pendingShadowDescriptors, nullptr))
        descriptors->Quarantine();
    for (auto& entry : m_pendingShadowContent)
        if (auto* cache = std::exchange(entry, nullptr))
            cache->Quarantine();
    m_recordingFence = nullptr;
    // Fence без подтверждения: ссылки живут до завершения процесса.
    m_unknown = true;
    m_recording = false;
    m_activeList = nullptr;
    m_shadowCount = 0;
    for (auto& slot : m_slots)
    {
        slot.backbuffer.Detach();
        slot.postprocessColor.Detach();
        slot.sceneColor.Detach();
        slot.opaqueColor.Detach();
        slot.allocator.Detach();
        slot.list.Detach();
        for (auto& pair : slot.shadows)
        {
            pair.allocator.Detach();
            pair.list.Detach();
        }
        slot.colorPass.allocator.Detach();
        slot.colorPass.list.Detach();
        slot.timingQueries.Detach();
        slot.shadowQueries.Detach();
        slot.timingReadback.Detach();
        slot.solarGpu.Detach();
        slot.solarClear.Detach();
        slot.solarReadback.Detach();
    }
    m_depth.Detach();
    m_hudDepth.Detach();
    m_hudContactDepth.Detach();
    m_dsv.Detach();
    m_displayPass.Quarantine();
    m_rtv.Detach();
    m_swapchain.Detach();
    m_captureReadback.Detach();
}

#endif
