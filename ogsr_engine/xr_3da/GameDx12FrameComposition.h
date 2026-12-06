#pragma once

#include <d3d12.h>
#include <wrl/client.h>

#include <array>
#include <cstdint>
#include <string>

namespace gamecompose12
{
inline constexpr DXGI_FORMAT DisplayFormat = DXGI_FORMAT_R8G8B8A8_UNORM;
inline constexpr DXGI_FORMAT HdrFormat = DXGI_FORMAT_R16G16B16A16_FLOAT;

// Числа для LinearToDisplay и DisplayToLinear соответствуют sRGB. Альфа
// остаётся линейной, а данные нормалей и масок обходят эти функции.
inline constexpr char ColorTransferHlsl[] = R"(
float3 DisplayToLinear(float3 color)
{
    color = max(color, 0.0f);
    return lerp(color / 12.92f, pow((color + 0.055f) / 1.055f, 2.4f),
        step(0.04045f, color));
}

float3 LinearToDisplay(float3 color)
{
    color = max(color, 0.0f);
    return lerp(12.92f * color, 1.055f * pow(color, 1.0f / 2.4f) - 0.055f,
        step(0.0031308f, color));
}
)";

struct CameraPostprocess
{
    uint32_t base = 0x00808080;
    uint32_t gray = 0x00555555;
    std::array<float, 3> add{};
    float grayAmount = 0.0f;
    float blur = 0.0f;
    float dualityH = 0.0f, dualityV = 0.0f;
    float noiseAmount = 0.0f, noiseGrain = 1.0f, noiseFps = 30.0f;
    float colormapInfluence = 0.0f, colormapInterpolate = 1.0f;
    // Шум, первая и вторая градиентные текстуры. Владелец копирует имена с камеры.
    std::array<std::string, 3> textures;

    bool Active() const noexcept;
};

struct PostprocessConstants
{
    std::array<float, 4> baseNoise, gray, addInfluence;
    std::array<float, 4> coordinates, noiseCoordinates;
    float colormapInterpolate;
};
static_assert(sizeof(PostprocessConstants) == 21 * sizeof(uint32_t));

struct PostprocessTexture
{
    ID3D12Resource* resource = nullptr;
    DXGI_FORMAT format = DXGI_FORMAT_R8G8B8A8_UNORM;
};

class PostprocessNoise
{
public:
    PostprocessConstants Prepare(const CameraPostprocess& ppe, UINT width, UINT height,
        const std::array<PostprocessTexture, 3>& textures, float gameDelta) noexcept;

private:
    uint32_t step_ = 0;
    double remaining_ = 0.0;
};

class DisplayPass
{
public:
    HRESULT Initialize(ID3D12Device& device, UINT slotCount);
    void PublishSceneView(ID3D12Device& device, UINT slot, ID3D12Resource& scene) const noexcept;
    void Record(ID3D12GraphicsCommandList& list, UINT slot, D3D12_CPU_DESCRIPTOR_HANDLE target,
        UINT width, UINT height, bool intermediate = false) const noexcept;
    void PublishPostprocessViews(ID3D12Device& device, UINT slot, ID3D12Resource& source,
        const std::array<PostprocessTexture, 3>& textures) const noexcept;
    void RecordPostprocess(ID3D12GraphicsCommandList& list, UINT slot, D3D12_CPU_DESCRIPTOR_HANDLE target,
        UINT width, UINT height, const PostprocessConstants& constants) const noexcept;
    void Reset() noexcept;
    void Quarantine() noexcept;

private:
    void Bind(ID3D12GraphicsCommandList& list, UINT table, D3D12_CPU_DESCRIPTOR_HANDLE target,
        UINT width, UINT height) const noexcept;
    D3D12_CPU_DESCRIPTOR_HANDLE View(UINT index) const noexcept;

    Microsoft::WRL::ComPtr<ID3D12RootSignature> root_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> pipeline_, intermediate_, postprocess_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> views_;
    UINT viewStride_ = 0;
};
}
