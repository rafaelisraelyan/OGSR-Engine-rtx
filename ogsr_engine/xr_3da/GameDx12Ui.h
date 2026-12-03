#pragma once

#include "GameDx12UiCommands.h"
#include "GameDx12UiFrameMode.h"
#include "GameDx12FrameStructuredUpload.h"
#include "GameDx12NativeFrame.h"
#include "GameDx12SelectedPass.h"
#include <DirectXMath.h>
#include <d3d12.h>
#include <memory>
#include <string_view>

class CGameFont;
class CTexture;
class GameDx12StaticScene12;
struct Shader;
class IUIShader;
void GameDx12DrawGameScreenUi(bool readyLevel);
namespace xrvideo { struct CpuFrame; }

namespace gameui12
{
// Значения получены из активного элемента R4, включая Lua override.
enum class Pixel : uint8_t { Modulate, Font, InvertedAlpha, Multiply2, Multiply4, MaskAlpha, Movie, Scope, VertexColor };
struct Pass
{
    const char* texture = nullptr;
    Pixel pixel = Pixel::Modulate;
    D3D12_BLEND src = D3D12_BLEND_ONE;
    D3D12_BLEND dst = D3D12_BLEND_ZERO;
    D3D12_BLEND srcAlpha = D3D12_BLEND_ONE;
    D3D12_BLEND dstAlpha = D3D12_BLEND_ZERO;
    uint8_t alphaRef = 0;
    uint8_t colorMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    Cull cull = Cull::None;
    bool blend = false;
    gamepass12::Sampler sampler;
    D3D12_COMPARISON_FUNC depth = D3D12_COMPARISON_FUNC_ALWAYS;
    bool depthTest = false;
    bool depthWrite = false;
    CTexture* movieTexture = nullptr; // Borrowed только для owner-thread SetShader.
};
enum class PassStatus { Ready, Shader, Binding, DepthStencil, Raster, Blend, Sampler };
PassStatus ConvertScreenPass(std::string_view vs, std::string_view ps, const gamepass12::State& state,
    const char* texture, Pass& result, Domain domain = Domain::Screen) noexcept;
struct Image
{
    Material handle;
    int32_t width = 0, height = 0;
};

bool Enabled() noexcept;
PassStatus ReadPass(const Shader* shader, Pass& result, Domain domain = Domain::Screen);
PassStatus ReadPass(IUIShader& shader, Pass& result, Domain domain = Domain::Screen);
bool DrawFont(CGameFont& font, const Shader* shader, float sx, float sy, bool shadows);
bool CapturedMovieTexture(CTexture*& movie) noexcept;
std::shared_ptr<const xrvideo::CpuFrame> ReadMovieFrame(CTexture& movie);

// Один сборщик и один upload на активный frame slot NativeFrame.
class Renderer
{
public:
    HRESULT Render(GameDx12StaticScene12& textures, const GameDx12NativeFrame12::Recording& recording,
        uint64_t epoch, uint64_t serial, void* owner, void (*draw)(void*),
        const DirectX::XMFLOAT4X4* itemViewProjection = nullptr);
    void Reset() noexcept;
    void Quarantine() noexcept;

private:
    struct Pipeline
    {
        uint64_t key;
        Microsoft::WRL::ComPtr<ID3D12PipelineState> state;
    };
    struct Root
    {
        gamepass12::Sampler sampler;
        bool item;
        bool textured;
        Microsoft::WRL::ComPtr<ID3D12RootSignature> signature;
        std::vector<Pipeline> pipelines;
    };
    HRESULT Initialize(bool item);
    Root* RootFor(ID3D12Device& device, const gamepass12::Sampler& sampler, bool item, bool textured);
    ID3D12PipelineState* PipelineFor(ID3D12Device& device, Root& root, Primitive primitive, Cull cull, const Pass& pass);
    Microsoft::WRL::ComPtr<ID3DBlob> m_vs, m_itemVs, m_ps, m_vertexColorPs;
    std::vector<Root> m_roots;
    std::array<game_shadow12::FrameStructuredUpload, GameDx12NativeFrame12::kFrameCount> m_slots;
    std::array<game_shadow12::FrameStructuredUpload, GameDx12NativeFrame12::kFrameCount> m_itemSlots;
};

}
#include "GameDx12UiMaterial.inl"
