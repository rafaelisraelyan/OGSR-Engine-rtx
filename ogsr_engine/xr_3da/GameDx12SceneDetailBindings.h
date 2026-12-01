#pragma once

#include <bit>
#include <cstdint>
#include <d3d12.h>

namespace gamescene12
{
inline constexpr uint32_t kHemiSrvRoot = 10;
inline constexpr uint32_t kTerrainSrvRoot = 11;
inline constexpr uint32_t kTerrainScaleRoot = 12;
inline constexpr uint32_t kTerrainTextureCount = 5;

// Кэш отражает только состояние текущей scene root signature.
class DetailBindings
{
public:
    DetailBindings(D3D12_GPU_DESCRIPTOR_HANDLE hemiBase, D3D12_GPU_DESCRIPTOR_HANDLE terrainBase,
        uint32_t descriptorSize) noexcept
        : hemiBase_(hemiBase), terrainBase_(terrainBase), descriptorSize_(descriptorSize) {}

    void Reset(ID3D12GraphicsCommandList& list) noexcept
    {
        list.SetGraphicsRootDescriptorTable(kHemiSrvRoot, hemiBase_);
        list.SetGraphicsRootDescriptorTable(kTerrainSrvRoot, terrainBase_);
        list.SetGraphicsRoot32BitConstant(kTerrainScaleRoot, 0u, 0);
        hemi_ = terrain_ = scale_ = 0;
    }

    void Apply(ID3D12GraphicsCommandList& list, uint32_t hemi, uint32_t terrain, float scale) noexcept
    {
        if (hemi != 0 && hemi_ != hemi)
        {
            list.SetGraphicsRootDescriptorTable(kHemiSrvRoot,
                {hemiBase_.ptr + static_cast<uint64_t>(hemi) * descriptorSize_});
            hemi_ = hemi;
        }
        if (terrain == 0)
            return;
        if (terrain_ != terrain)
        {
            list.SetGraphicsRootDescriptorTable(kTerrainSrvRoot,
                {terrainBase_.ptr + static_cast<uint64_t>(terrain) * kTerrainTextureCount * descriptorSize_});
            terrain_ = terrain;
        }
        const auto bits = std::bit_cast<uint32_t>(scale);
        if (scale_ != bits)
        {
            list.SetGraphicsRoot32BitConstant(kTerrainScaleRoot, bits, 0);
            scale_ = bits;
        }
    }

private:
    D3D12_GPU_DESCRIPTOR_HANDLE hemiBase_, terrainBase_;
    uint32_t descriptorSize_;
    uint32_t hemi_ = 0, terrain_ = 0, scale_ = 0;
};
}
