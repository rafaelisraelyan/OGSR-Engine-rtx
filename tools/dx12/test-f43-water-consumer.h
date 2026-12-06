#pragma once

namespace
{
class WaterConsumer
{
public:
    explicit WaterConsumer(ID3D12Device& device) : m_device(device),
        m_descriptorStride(device.GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV))
    {
        const auto split = kScenePixelShader.find("float3 TerrainAlbedo");
        Check(split != std::string::npos, "production water split marker");
        const auto waterSource =
            "#define LEGACY_DIAGNOSTIC_LIGHT_SCALE " + std::to_string(gamelight12::LegacyDiagnosticLightScale) +
            "\n#define OGSR_DX12_WATER_SURFACE 1\n"
            "#define OGSR_DX12_CONTINUOUS_SUN 0\n"
            "#define OGSR_DX12_CONTINUOUS_LOCAL 1\n"
            "#define OGSR_DX12_SOLAR_PROBE 0\n" +
            kFrameShaderConstants + kScenePixelShader.substr(0, split) + gamewater12::kWaterPixelShaderHlsl;
        const auto pixel = Compile(waterSource.c_str(), "waterMain", "ps_5_0");
        VerifyBindings(*pixel.Get());
        const auto vertex = Compile(R"(
struct WaterProbeInput
{
    float4 position : SV_Position;
    float3 normal : NORMAL;
    float2 uv : TEXCOORD0;
    float3 world : TEXCOORD1;
    float hemi : TEXCOORD2;
    float2 lmapUv : TEXCOORD3;
    float4 waterWaveUv : TEXCOORD4;
    float3 waterTangent : TEXCOORD5;
    float3 waterBinormal : TEXCOORD6;
};

WaterProbeInput waterProbeVertex(uint vertex : SV_VertexID)
{
    const float2 uv = float2((vertex << 1u) & 2u, vertex & 2u);
    const float2 position = uv * float2(2.0f, -2.0f) + float2(-1.0f, 1.0f);
    WaterProbeInput output;
    output.position = float4(position, 0.5f, 1.0f);
    output.normal = float3(0.0f, 1.0f, 0.0f);
    output.uv = uv;
    output.world = float3(position.x, 0.0f, position.y);
    output.hemi = 0.0f;
    output.lmapUv = uv;
    output.waterWaveUv = float4(uv, uv);
    output.waterTangent = float3(1, 0, 0);
    output.waterBinormal = float3(0, 0, 1);
    return output;
}
)", "waterProbeVertex", "vs_5_0");
        CreateRoot();
        CreatePipeline(*vertex.Get(), *pixel.Get());

        D3D12_HEAP_PROPERTIES upload{};
        upload.Type = D3D12_HEAP_TYPE_UPLOAD;
        upload.CreationNodeMask = upload.VisibleNodeMask = 1;
        D3D12_RESOURCE_DESC buffer{};
        buffer.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        // Хвост служит нулевым входом для root SRV отключённых локальных источников.
        buffer.Width = kFrameConstantsSize + 256;
        buffer.Height = buffer.DepthOrArraySize = buffer.MipLevels = buffer.SampleDesc.Count = 1;
        buffer.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        Require(device.CreateCommittedResource(&upload, D3D12_HEAP_FLAG_NONE, &buffer,
            D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&m_constants)), "water consumer frame upload");
        SceneFrameConstants constants{};
        DirectX::XMStoreFloat4x4(&constants.viewProjection, DirectX::XMMatrixIdentity());
        DirectX::XMStoreFloat4x4(&constants.inverseViewProjection, DirectX::XMMatrixIdentity());
        constants.cameraPosition = {0.f, 4.f, 0.f, 1.f};
        const D3D12_RANGE noRead{};
        void* mapped = nullptr;
        Require(m_constants->Map(0, &noRead, &mapped), "map water consumer frame constants");
        std::memset(mapped, 0, static_cast<size_t>(buffer.Width));
        std::memcpy(mapped, &constants, sizeof(constants));
        m_constants->Unmap(0, nullptr);
    }

    ComPtr<ID3D12DescriptorHeap> Bind(const Frame::Recording& recording) const
    {
        Check(recording.device == &m_device && recording.opaqueColor && recording.depth,
            "water consumer recording resources");
        D3D12_DESCRIPTOR_HEAP_DESC desc{};
        desc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        desc.NumDescriptors = kSurfaceOffset + 2;
        desc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        ComPtr<ID3D12DescriptorHeap> heap;
        Require(m_device.CreateDescriptorHeap(&desc, IID_PPV_ARGS(&heap)), "water consumer descriptor heap");
        auto destination = heap->GetCPUDescriptorHandleForHeapStart();
        for (const auto copyFormat : {DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, DXGI_FORMAT_R8G8B8A8_UNORM})
        {
            const auto makeView = [&](ID3D12Resource* resource, DXGI_FORMAT format, bool array)
            {
                D3D12_SHADER_RESOURCE_VIEW_DESC view{};
                view.Format = format;
                view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
                if (array)
                {
                    view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
                    view.Texture2DArray.MipLevels = 1;
                    view.Texture2DArray.ArraySize = 1;
                }
                else
                {
                    view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
                    view.Texture2D.MipLevels = 1;
                }
                m_device.CreateShaderResourceView(resource, &view, destination);
                destination.ptr += m_descriptorStride;
            };
            makeView(nullptr, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, false); // t0 BaseColor
            makeView(nullptr, DXGI_FORMAT_R8G8B8A8_UNORM, false);
            makeView(nullptr, DXGI_FORMAT_R32_FLOAT, true); // t2 SunShadow
            makeView(nullptr, DXGI_FORMAT_R8G8B8A8_UNORM, false); // t3 WaterNormal
            makeView(recording.opaqueColor, copyFormat, false);
            makeView(recording.depth, DXGI_FORMAT_R32_FLOAT, false);
            makeView(nullptr, DXGI_FORMAT_R32_FLOAT, true); // t6 LocalShadow
        }
        const D3D12_CONSTANT_BUFFER_VIEW_DESC frameView{m_constants->GetGPUVirtualAddress(),
            static_cast<UINT>(kFrameConstantsSize)};
        m_device.CreateConstantBufferView(&frameView, destination);
        destination.ptr += m_descriptorStride;
        D3D12_SHADER_RESOURCE_VIEW_DESC nullView{};
        nullView.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        nullView.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        nullView.ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBE;
        nullView.TextureCube.MipLevels = 1;
        for (UINT index = 0; index < 2; ++index)
        {
            m_device.CreateShaderResourceView(nullptr, &nullView, destination);
            destination.ptr += m_descriptorStride;
        }
        nullView = {};
        nullView.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        nullView.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        nullView.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        nullView.Texture2D.MipLevels = 1;
        for (UINT index = 0; index < 2; ++index)
        {
            m_device.CreateShaderResourceView(nullptr, &nullView, destination);
            destination.ptr += m_descriptorStride;
        }
        return heap;
    }

    void Draw(const Frame::Recording& recording, ID3D12DescriptorHeap& heap, bool wrongFormat) const
    {
        auto& list = *recording.list;
        const D3D12_VIEWPORT viewport{0.f, 0.f, static_cast<float>(recording.width),
            static_cast<float>(recording.height), 0.f, 1.f};
        const D3D12_RECT scissor{0, 0, static_cast<LONG>(recording.width), static_cast<LONG>(recording.height)};
        list.RSSetViewports(1, &viewport);
        list.RSSetScissorRects(1, &scissor);
        list.SetPipelineState(m_pipeline.Get());
        list.SetGraphicsRootSignature(m_root.Get());
        ID3D12DescriptorHeap* heaps[] = {&heap};
        list.SetDescriptorHeaps(1, heaps);
        const auto constants = m_constants->GetGPUVirtualAddress();
        const auto heapStart = heap.GetGPUDescriptorHandleForHeapStart();
        auto frameView = heapStart;
        frameView.ptr += static_cast<UINT64>(kFrameCbvOffset) * m_descriptorStride;
        list.SetGraphicsRootDescriptorTable(0, frameView);
        const uint32_t material[] = {128u, 0u, gamewater12::kViewModeWaterRefraction, 0u};
        list.SetGraphicsRoot32BitConstants(1, static_cast<UINT>(std::size(material)), material, 0);
        auto table = heapStart;
        if (wrongFormat)
            table.ptr += static_cast<UINT64>(kTableSize) * m_descriptorStride;
        list.SetGraphicsRootDescriptorTable(2, table);
        for (UINT root = 3; root != 7; ++root)
            list.SetGraphicsRootShaderResourceView(root, constants + kFrameConstantsSize);
        list.SetGraphicsRootDescriptorTable(7, {heapStart.ptr + uint64_t{kEnvironmentOffset} * m_descriptorStride});
        list.SetGraphicsRootDescriptorTable(8, {heapStart.ptr + uint64_t{kSurfaceOffset} * m_descriptorStride});
        const uint32_t environment[]{0, 0, 0, 0};
        list.SetGraphicsRoot32BitConstants(9, std::size(environment), environment, 0);
        list.IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        list.DrawInstanced(3, 1, 0, 0);
    }

    void Detach() noexcept
    {
        m_constants.Detach();
        m_pipeline.Detach();
        m_root.Detach();
    }

private:
    static constexpr UINT kTableSize = 7;
    static constexpr UINT kFrameCbvOffset = 2 * kTableSize;
    static constexpr UINT kEnvironmentOffset = kFrameCbvOffset + 1;
    static constexpr UINT kSurfaceOffset = kEnvironmentOffset + 2;

    static void VerifyBindings(ID3DBlob& bytecode)
    {
        ComPtr<ID3D12ShaderReflection> reflection;
        Require(D3DReflect(bytecode.GetBufferPointer(), bytecode.GetBufferSize(), IID_ID3D12ShaderReflection,
            reinterpret_cast<void**>(reflection.GetAddressOf())), "reflect water consumer shader");
        const auto binding = [&](const char* name, UINT slot, D3D_SHADER_INPUT_TYPE type)
        {
            D3D12_SHADER_INPUT_BIND_DESC desc{};
            Require(reflection->GetResourceBindingDescByName(name, &desc), name);
            Check(desc.BindPoint == slot && desc.BindCount == 1 && desc.Space == 0 && desc.Type == type, name);
        };
        binding("FrameCB", 0, D3D_SIT_CBUFFER);
        binding("MaterialCB", 1, D3D_SIT_CBUFFER);
        binding("WaterNormal", 3, D3D_SIT_TEXTURE);
        binding("OpaqueColor", 4, D3D_SIT_TEXTURE);
        binding("OpaqueDepth", 5, D3D_SIT_TEXTURE);
        binding("WallmarkSampler", 1, D3D_SIT_SAMPLER);
        D3D12_SHADER_BUFFER_DESC frame{};
        Require(reflection->GetConstantBufferByName("FrameCB")->GetDesc(&frame), "water FrameCB reflection");
        Check(frame.Size == sizeof(SceneFrameConstants), "water FrameCB size");
    }

    void CreateRoot()
    {
        const D3D12_DESCRIPTOR_RANGE frameTable{D3D12_DESCRIPTOR_RANGE_TYPE_CBV, 1, 0, 0, 0};
        const D3D12_DESCRIPTOR_RANGE table{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, kTableSize, 0, 0, 0};
        const D3D12_DESCRIPTOR_RANGE environment{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 2, 18, 0, 0};
        const D3D12_DESCRIPTOR_RANGE surface{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 2, 20, 0, 0};
        D3D12_ROOT_PARAMETER params[10]{};
        params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[0].DescriptorTable = {1, &frameTable};
        params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        params[1].Constants = {1, 0, 4};
        params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        params[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[2].DescriptorTable = {1, &table};
        params[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        constexpr UINT buffers[] = {13, 14, 16, 17};
        for (UINT index = 0; index != std::size(buffers); ++index)
        {
            auto& param = params[index + 3];
            param.ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
            param.Descriptor.ShaderRegister = buffers[index];
            param.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        }

        params[7].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[7].DescriptorTable = {1, &environment};
        params[7].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        params[8].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[8].DescriptorTable = {1, &surface};
        params[8].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        params[9].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        params[9].Constants = {9, 0, 4};
        params[9].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

        D3D12_STATIC_SAMPLER_DESC samplers[5]{};
        auto& base = samplers[0];
        base.Filter = D3D12_FILTER_ANISOTROPIC;
        base.AddressU = base.AddressV = base.AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
        base.MaxAnisotropy = 8;
        base.ComparisonFunc = D3D12_COMPARISON_FUNC_ALWAYS;
        base.BorderColor = D3D12_STATIC_BORDER_COLOR_OPAQUE_BLACK;
        base.MaxLOD = D3D12_FLOAT32_MAX;
        base.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        auto& wallmark = samplers[1];
        wallmark = base;
        wallmark.Filter = D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT;
        wallmark.AddressU = wallmark.AddressV = wallmark.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        wallmark.MaxAnisotropy = 1;
        wallmark.ShaderRegister = 1;
        auto& shadow = samplers[2];
        shadow = wallmark;
        shadow.Filter = D3D12_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT;
        shadow.AddressU = shadow.AddressV = shadow.AddressW = D3D12_TEXTURE_ADDRESS_MODE_BORDER;
        shadow.BorderColor = D3D12_STATIC_BORDER_COLOR_OPAQUE_WHITE;
        shadow.ComparisonFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
        shadow.ShaderRegister = 2;
        auto& pointShadow = samplers[3];
        pointShadow = shadow;
        pointShadow.Filter = D3D12_FILTER_COMPARISON_MIN_MAG_MIP_POINT;
        pointShadow.ShaderRegister = 3;
        auto& ripple = samplers[4];
        ripple = base;
        ripple.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
        ripple.MaxAnisotropy = 1;
        ripple.ShaderRegister = 5;

        const D3D12_ROOT_SIGNATURE_DESC desc{static_cast<UINT>(std::size(params)), params,
            static_cast<UINT>(std::size(samplers)), samplers, D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT};
        ComPtr<ID3DBlob> serialized;
        Require(D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &serialized, nullptr),
            "serialize water consumer root");
        Require(m_device.CreateRootSignature(0, serialized->GetBufferPointer(), serialized->GetBufferSize(),
            IID_PPV_ARGS(&m_root)), "water consumer root");
    }

    void CreatePipeline(ID3DBlob& vertex, ID3DBlob& pixel)
    {
        D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
        desc.pRootSignature = m_root.Get();
        desc.VS = {vertex.GetBufferPointer(), vertex.GetBufferSize()};
        desc.PS = {pixel.GetBufferPointer(), pixel.GetBufferSize()};
        auto& blend = desc.BlendState.RenderTarget[0];
        blend.BlendEnable = TRUE;
        blend.SrcBlend = D3D12_BLEND_SRC_ALPHA;
        blend.DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
        blend.BlendOp = D3D12_BLEND_OP_ADD;
        blend.SrcBlendAlpha = D3D12_BLEND_ONE;
        blend.DestBlendAlpha = D3D12_BLEND_ZERO;
        blend.BlendOpAlpha = D3D12_BLEND_OP_ADD;
        blend.LogicOp = D3D12_LOGIC_OP_NOOP;
        blend.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_RED |
            D3D12_COLOR_WRITE_ENABLE_GREEN | D3D12_COLOR_WRITE_ENABLE_BLUE;
        desc.SampleMask = UINT_MAX;
        desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        desc.RasterizerState.DepthClipEnable = TRUE;
        desc.DepthStencilState.DepthEnable = TRUE;
        desc.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
        desc.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
        desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        desc.NumRenderTargets = 1;
        desc.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.DSVFormat = DXGI_FORMAT_D32_FLOAT;
        desc.SampleDesc.Count = 1;
        Require(m_device.CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(&m_pipeline)), "water consumer PSO");
    }

    ID3D12Device& m_device;
    UINT m_descriptorStride;
    ComPtr<ID3D12RootSignature> m_root;
    ComPtr<ID3D12PipelineState> m_pipeline;
    ComPtr<ID3D12Resource> m_constants;
};
}
