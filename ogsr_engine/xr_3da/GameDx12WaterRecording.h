#pragma once

#ifdef OGSR_ENABLE_EXPERIMENTAL_DX12_GAME_BRIDGE

#include "GameDx12NativeFrame.h"

namespace gamewater12
{
inline constexpr uint32_t SectionSrvCount = 3;
inline constexpr uint32_t SceneWaterTable = 7;

// Владелец кадра уже подтвердил доступность текущего descriptor slot.
// Между секциями меняется содержимое opaqueColor, адреса SRV остаются прежними.
inline D3D12_GPU_DESCRIPTOR_HANDLE PublishSectionViews(
    const GameDx12NativeFrame12::Recording& recording, ID3D12DescriptorHeap& heap,
    uint32_t stride, uint32_t firstDescriptor, ID3D12Resource& normal, DXGI_FORMAT normalFormat)
{
    auto cpu = heap.GetCPUDescriptorHandleForHeapStart();
    cpu.ptr += static_cast<SIZE_T>(firstDescriptor) * stride;

    D3D12_SHADER_RESOURCE_VIEW_DESC view{};
    view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    view.Format = normalFormat;
    view.Texture2D.MipLevels = normal.GetDesc().MipLevels;
    recording.device->CreateShaderResourceView(&normal, &view, cpu);
    cpu.ptr += stride;
    view.Texture2D.MipLevels = 1;
    view.Format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
    recording.device->CreateShaderResourceView(recording.opaqueColor, &view, cpu);
    cpu.ptr += stride;
    view.Format = DXGI_FORMAT_R32_FLOAT;
    recording.device->CreateShaderResourceView(recording.depth, &view, cpu);

    auto gpu = heap.GetGPUDescriptorHandleForHeapStart();
    gpu.ptr += static_cast<UINT64>(firstDescriptor) * stride;
    return gpu;
}
inline void BeginSection(const GameDx12NativeFrame12::Recording& recording, D3D12_GPU_DESCRIPTOR_HANDLE views)
{
    recording.BeginWater();
    recording.list->SetGraphicsRootDescriptorTable(SceneWaterTable, views);
}

inline void EndSection(const GameDx12NativeFrame12::Recording& recording, D3D12_GPU_DESCRIPTOR_HANDLE nullViews)
{
    recording.EndWater();
    recording.list->SetGraphicsRootDescriptorTable(SceneWaterTable, nullViews);
}
}

#endif
