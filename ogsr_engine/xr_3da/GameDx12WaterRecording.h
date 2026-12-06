#pragma once

#ifdef OGSR_ENABLE_EXPERIMENTAL_DX12_GAME_BRIDGE

#include "GameDx12NativeFrame.h"

#include <array>
#include <cmath>

namespace gamewater12
{
inline constexpr uint32_t SectionSrvCount = 3;
inline constexpr uint32_t SceneWaterTable = 7;
inline constexpr uint32_t SceneEnvironmentTable = 18;
inline constexpr uint32_t SceneEnvironmentConstants = SceneEnvironmentTable + 2;
inline constexpr uint32_t EnvironmentTextureRegister = 18;
inline constexpr uint32_t EnvironmentConstantRegister = 9;
inline constexpr uint32_t SceneRainTable = SceneEnvironmentConstants + 1;
inline constexpr uint32_t RainTextureRegister = 20;
inline constexpr uint32_t SurfaceTextureCount = 2;

struct EnvironmentConstants
{
    float cosine, sine, blend;
    uint32_t flags;
};
static_assert(sizeof(EnvironmentConstants) == 4 * sizeof(uint32_t));

inline void DescribeEnvironmentRoot(D3D12_ROOT_PARAMETER* parameters,
    std::array<D3D12_DESCRIPTOR_RANGE, 2>& ranges)
{
    for (uint32_t slot = 0; slot < ranges.size(); ++slot)
    {
        ranges[slot] = {D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, EnvironmentTextureRegister + slot, 0, 0};
        auto& table = parameters[SceneEnvironmentTable + slot];
        table.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        table.DescriptorTable = {1, &ranges[slot]};
        table.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    }
    auto& constants = parameters[SceneEnvironmentConstants];
    constants.ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    constants.Constants = {EnvironmentConstantRegister, 0, sizeof(EnvironmentConstants) / sizeof(uint32_t)};
    constants.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
}

inline void DescribeRainRoot(D3D12_ROOT_PARAMETER& parameter, D3D12_DESCRIPTOR_RANGE& range)
{
    range = {D3D12_DESCRIPTOR_RANGE_TYPE_SRV, SurfaceTextureCount, RainTextureRegister, 0, 0};
    parameter.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    parameter.DescriptorTable = {1, &range};
    parameter.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
}

// Cubemap SRV опубликованы после завершения загрузки и живут в общем heap сцены.
inline void BindEnvironment(ID3D12GraphicsCommandList& list, ID3D12DescriptorHeap& heap, uint32_t stride,
    const std::array<uint32_t, 2>& sources, float rotation, float weight, uint32_t nullCube,
    bool distortionResident = false)
{
    const bool resident = sources[0] || sources[1];
    const uint32_t first = sources[0] ? sources[0] : sources[1];
    const uint32_t second = sources[1] ? sources[1] : sources[0];
    const auto base = heap.GetGPUDescriptorHandleForHeapStart().ptr;
    list.SetGraphicsRootDescriptorTable(SceneEnvironmentTable,
        {base + UINT64(resident ? first : nullCube) * stride});
    list.SetGraphicsRootDescriptorTable(SceneEnvironmentTable + 1,
        {base + UINT64(resident ? second : nullCube) * stride});
    const uint32_t flags = (resident ? 1u : 0u) | (distortionResident ? 2u : 0u);
    const EnvironmentConstants constants{std::cos(rotation), std::sin(rotation), weight, flags};
    list.SetGraphicsRoot32BitConstants(SceneEnvironmentConstants, sizeof(constants) / sizeof(uint32_t), &constants, 0);
}

struct SurfaceTexture
{
    ID3D12Resource* resource = nullptr;
    DXGI_FORMAT format = DXGI_FORMAT_R8G8B8A8_UNORM;
};

// Отдельные t20/t21 на слот: данные ряби и DuDv остаются линейными.
inline D3D12_GPU_DESCRIPTOR_HANDLE PublishSurfaceViews(ID3D12Device& device, ID3D12DescriptorHeap& heap,
    uint32_t stride, uint32_t firstDescriptor, const std::array<SurfaceTexture, SurfaceTextureCount>& sources)
{
    auto cpu = heap.GetCPUDescriptorHandleForHeapStart();
    cpu.ptr += static_cast<SIZE_T>(firstDescriptor) * stride;
    D3D12_SHADER_RESOURCE_VIEW_DESC view{};
    view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    for (const auto& source : sources)
    {
        view.Format = source.format;
        view.Texture2D.MipLevels = source.resource ? source.resource->GetDesc().MipLevels : 1;
        device.CreateShaderResourceView(source.resource, &view, cpu);
        cpu.ptr += stride;
    }
    auto gpu = heap.GetGPUDescriptorHandleForHeapStart();
    gpu.ptr += uint64_t{firstDescriptor} * stride;
    return gpu;
}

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
    view.Format = recording.ColorFormat() == gamecompose12::HdrFormat ?
        gamecompose12::HdrFormat : DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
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
