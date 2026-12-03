#pragma once

#include "dx12xrayasset.h"

#include <cstring>
#include <limits>

namespace gametexture12
{
struct UploadLayout
{
    D3D12_RESOURCE_DESC image{};
    DXGI_FORMAT srgb = DXGI_FORMAT_UNKNOWN;
    std::vector<D3D12_PLACED_SUBRESOURCE_FOOTPRINT> mips;
    std::vector<UINT> rows;
    uint64_t bytes = 0;
};

inline bool Layout(ID3D12Device& device, const XrayTextureData12& dds, UploadLayout& out)
{
    if (!ValidateXrayTextureSource(dds, nullptr))
        return false;
    UploadLayout plan;
    plan.image.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    plan.image.Width = dds.width;
    plan.image.Height = dds.height;
    plan.image.MipLevels = static_cast<UINT16>(dds.mipCount);
    plan.image.DepthOrArraySize = static_cast<UINT16>(dds.arraySize);
    plan.image.SampleDesc.Count = 1;
    plan.image.Format = dds.format;
    plan.srgb = dds.format;
    const auto subresources = static_cast<UINT>(dds.mips.size());
    plan.mips.resize(subresources);
    plan.rows.resize(subresources);
    std::vector<UINT64> rowBytes(subresources);
    device.GetCopyableFootprints(&plan.image, 0, subresources, 0,
        plan.mips.data(), plan.rows.data(), rowBytes.data(), &plan.bytes);
    if (plan.bytes == UINT64_MAX || plan.bytes > (std::numeric_limits<size_t>::max)() ||
        !ValidateXrayTextureCopy(dds, plan.mips.data(), plan.rows.data(), rowBytes.data(),
            subresources, plan.bytes, nullptr))
        return false;
    switch (dds.format)
    {
    case DXGI_FORMAT_A8_UNORM: break;
    case DXGI_FORMAT_BC1_UNORM: plan.image.Format = DXGI_FORMAT_BC1_TYPELESS; plan.srgb = DXGI_FORMAT_BC1_UNORM_SRGB; break;
    case DXGI_FORMAT_BC2_UNORM: plan.image.Format = DXGI_FORMAT_BC2_TYPELESS; plan.srgb = DXGI_FORMAT_BC2_UNORM_SRGB; break;
    case DXGI_FORMAT_BC3_UNORM: plan.image.Format = DXGI_FORMAT_BC3_TYPELESS; plan.srgb = DXGI_FORMAT_BC3_UNORM_SRGB; break;
    case DXGI_FORMAT_BC4_UNORM: plan.image.Format = DXGI_FORMAT_BC4_TYPELESS; break;
    case DXGI_FORMAT_BC5_UNORM: plan.image.Format = DXGI_FORMAT_BC5_TYPELESS; break;
    case DXGI_FORMAT_BC7_UNORM: plan.image.Format = DXGI_FORMAT_BC7_TYPELESS; plan.srgb = DXGI_FORMAT_BC7_UNORM_SRGB; break;
    case DXGI_FORMAT_R8G8B8A8_UNORM:
        plan.image.Format = DXGI_FORMAT_R8G8B8A8_TYPELESS;
        plan.srgb = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
        break;
    case DXGI_FORMAT_B8G8R8A8_UNORM:
        plan.image.Format = DXGI_FORMAT_B8G8R8A8_TYPELESS;
        plan.srgb = DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
        break;
    default: return false;
    }
    out = std::move(plan);
    return true;
}

inline D3D12_SHADER_RESOURCE_VIEW_DESC Srv(DXGI_FORMAT format, uint32_t mips) noexcept
{
    D3D12_SHADER_RESOURCE_VIEW_DESC view{};
    view.Format = format;
    view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    view.Texture2D.MipLevels = mips;
    return view;
}

inline bool RecordUpload(ID3D12GraphicsCommandList& list, ID3D12Resource& image,
    ID3D12Resource& staging, void* mapped, uint64_t base,
    const XrayTextureData12& dds, const UploadLayout& layout) noexcept
{
    const auto capacity = staging.GetDesc().Width;
    if (!mapped || base % D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT != 0 ||
        base > capacity || layout.bytes > capacity - base)
        return false;
    for (uint32_t mip = 0; mip < dds.mips.size(); ++mip)
    {
        const auto& source = dds.mips[mip];
        D3D12_TEXTURE_COPY_LOCATION from{};
        from.pResource = &staging;
        from.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        from.PlacedFootprint = layout.mips[mip];
        from.PlacedFootprint.Offset += base;
        for (UINT row = 0; row < layout.rows[mip]; ++row)
            std::memcpy(static_cast<uint8_t*>(mapped) + from.PlacedFootprint.Offset +
                static_cast<uint64_t>(row) * from.PlacedFootprint.Footprint.RowPitch,
                dds.data.data() + source.dataOffset + static_cast<uint64_t>(row) * source.rowPitch,
                source.rowPitch);
        D3D12_TEXTURE_COPY_LOCATION into{};
        into.pResource = &image;
        into.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        into.SubresourceIndex = mip;
        list.CopyTextureRegion(&into, 0, 0, 0, &from, nullptr);
    }
    D3D12_RESOURCE_BARRIER transition{};
    transition.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    transition.Transition = {&image, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
        D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE};
    list.ResourceBarrier(1, &transition);
    return true;
}
}
