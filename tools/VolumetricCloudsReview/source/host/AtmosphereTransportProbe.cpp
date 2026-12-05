#include "AtmosphereTransportFixtures.h"
#include "CloudTypes.h"
#include "DiskCandidateMode.h"
#include "NoiseVolume.h"
#include "WeatherMap.h"
#include "WeatherTimeline.h"
#include "celestial/CelestialRadiometry.h"
#include "celestial/CelestialState.h"
#include "celestial/LunarEphemeris.h"
#include "celestial/StarField.h"
#include "Renderer.h"
#include "SharedCloudAuditLayout.h"
#include "Window.h"

#include <d3dcompiler.h>
#include <array>
#include <chrono>
#include <cmath>
#include <cstring>
#include <deque>
#include <fstream>
#include <iomanip>
#include <memory>
#include <string_view>
#include <thread>
#include <vector>

namespace
{
using namespace atmosphere;

struct ViewFrontend
{
    bool enabled = false;
    UINT phase = 0; // 0 — полный кадр, 1–4 — фазы.
    UINT fixtures = 0;
    bool history = false;
    UINT startPhase = 0;
};

UINT ReadViewOption(const wchar_t* name, UINT maximum)
{
    wchar_t value[2]{};
    SetLastError(ERROR_SUCCESS);
    const DWORD length = GetEnvironmentVariableW(name,value,2);
    if (!length && GetLastError() == ERROR_ENVVAR_NOT_FOUND)
        return 0;
    if (length == 1 && value[0] >= L'0' && value[0] <= L'0'+int(maximum))
        return UINT(value[0]-L'0');
    throw std::invalid_argument("Invalid view frontend option: "+WideToUtf8(name));
}

struct Float4 { float x, y, z, w; };
struct Input { Float4 planet, view, sun, rayleigh, mie, ozone, irradiance; };
struct Diagnostic { Float4 air, ground, feedback, state; };
static_assert(sizeof(Input) == 112 && sizeof(Diagnostic) == 64);

Float4 Pack(Vec3 value, double w = 0)
{
    return {float(value.x), float(value.y), float(value.z), float(w)};
}

Input PackMedium(const Model& m)
{
    return {Pack({m.radius, m.thickness, 0}, 1e8), Pack({0, 1, 0}, m.homogeneous),
        Pack({0, 1, 0}, m.g), Pack(m.rayleigh, m.rayleighHeight),
        Pack({m.mieExtinction, m.mieAlbedo, m.mieHeight}), Pack(m.ozone), Pack(m.irradiance)};
}

D3D12_HEAP_PROPERTIES Heap(D3D12_HEAP_TYPE type)
{
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = type;
    heap.CreationNodeMask = heap.VisibleNodeMask = 1;
    return heap;
}

ComPtr<ID3D12Resource> Buffer(ID3D12Device* device, UINT64 bytes, D3D12_HEAP_TYPE type,
                             D3D12_RESOURCE_STATES state,
                             D3D12_RESOURCE_FLAGS flags = D3D12_RESOURCE_FLAG_NONE)
{
    const auto heap = Heap(type);
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width = bytes;
    desc.Height = desc.DepthOrArraySize = desc.MipLevels = 1;
    desc.SampleDesc.Count = 1;
    desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    desc.Flags = flags;
    ComPtr<ID3D12Resource> resource;
    ThrowIfFailed(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
        state, nullptr, IID_PPV_ARGS(&resource)), "Create transport buffer");
    return resource;
}

ComPtr<ID3D12Resource> Texture(ID3D12Device* device, UINT w, UINT h, UINT16 layers = 1)
{
    const auto heap = Heap(D3D12_HEAP_TYPE_DEFAULT);
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    desc.Width = w;
    desc.Height = h;
    desc.DepthOrArraySize = layers;
    desc.MipLevels = 1;
    desc.SampleDesc.Count = 1;
    desc.Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
    desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    ComPtr<ID3D12Resource> texture;
    ThrowIfFailed(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
        D3D12_RESOURCE_STATE_UNORDERED_ACCESS, nullptr, IID_PPV_ARGS(&texture)), "Create transport LUT");
    return texture;
}

ComPtr<ID3D12RootSignature> Layout(ID3D12Device* device, bool sharedCloud, bool perspective)
{
    const D3D12_DESCRIPTOR_RANGE ranges[] = {
        {D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 1, 0, 0},
        {D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 1, 1, 0, 0},
        {D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 1, 2, 0, 0},
        {D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 2, 0, 0},
        {D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 3, 0, 0},
        {D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 1, 3, 0, 0}};
    constexpr UINT baseParameterCount = 15;
    D3D12_ROOT_PARAMETER parameters[baseParameterCount + 7]{};
    parameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
    parameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
    for (UINT i = 0; i < 3; ++i)
    {
        parameters[i+2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        parameters[i+2].Constants = {i, 0, i == 2 ? 8u : 4u};
        parameters[i+5].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        parameters[i+5].DescriptorTable = {1, ranges+i};
    }
    for (UINT i = 3; i < std::size(ranges); ++i)
    {
        parameters[i+5].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        parameters[i+5].DescriptorTable = {1, ranges+i};
    }
    parameters[11].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    parameters[11].Constants = {3, 0, 4};
    parameters[12].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    parameters[12].Constants = {4, 0, 12};
    for (UINT i = 0; i < 2; ++i)
    {
        parameters[13+i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
        parameters[13+i].Descriptor = {4+i, 0};
    }
    const D3D12_DESCRIPTOR_RANGE clouds{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 2, 6, 0, 0};
    parameters[15].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    parameters[15].Descriptor = {5, 0};
    parameters[16].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    parameters[16].DescriptorTable = {1, &clouds};
    parameters[17].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    parameters[17].Constants = {6, 0, 4};
    parameters[18].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
    parameters[18].Descriptor = {5, 0};
    parameters[19].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
    parameters[19].Descriptor = {8, 0};
    parameters[20].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    parameters[20].Descriptor = {7, 0};
    parameters[21].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    parameters[21].Constants = {8,0,4};
    D3D12_STATIC_SAMPLER_DESC samplers[2]{};
    auto& sampler = samplers[0];
    sampler.Filter = D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT;
    sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    sampler.MaxAnisotropy = 1;
    sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_ALWAYS;
    sampler.MaxLOD = D3D12_FLOAT32_MAX;
    samplers[1] = sampler;
    samplers[1].ShaderRegister = 1;
    samplers[1].Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
    samplers[1].AddressU = samplers[1].AddressV = samplers[1].AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    D3D12_ROOT_SIGNATURE_DESC desc{};
    const bool denoise = GetEnvironmentVariableW(L"OGSR_DENOISE",nullptr,0) > 0;
    desc.NumParameters = sharedCloud ? (denoise ? 22u : perspective ? 21u : 20u) : baseParameterCount;
    desc.pParameters = parameters;
    desc.NumStaticSamplers = sharedCloud ? 2 : 1;
    desc.pStaticSamplers = samplers;
    ComPtr<ID3DBlob> bytes;
    ThrowIfFailed(D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1,
        &bytes, nullptr), "Serialize transport root signature");
    ComPtr<ID3D12RootSignature> layout;
    ThrowIfFailed(device->CreateRootSignature(0, bytes->GetBufferPointer(),
        bytes->GetBufferSize(), IID_PPV_ARGS(&layout)), "Create transport root signature");
    return layout;
}

ComPtr<ID3D12PipelineState> Pipeline(ID3D12Device* device, ID3D12RootSignature* layout,
                                    const char* shader, const char* entry, bool useBuiltShader = false,
                                    const char* suffix = "")
{
    ComPtr<ID3DBlob> bytecode;
    if (useBuiltShader)
    {
        const auto product = ExecutableDirectory() /
            (std::string(entry)+"-"+std::filesystem::path(shader).stem().string()+suffix+".dxbc");
        if (std::filesystem::exists(product))
        {
            ThrowIfFailed(D3DReadFileToBlob(product.c_str(),&bytecode), "Read checked standalone shader product");
            Log("standalone FXC product: %s", WideToUtf8(product.wstring()).c_str());
        }
        else if (*suffix)
            Fail("Missing checked view frontend DXBC");
    }
    if (!bytecode)
        bytecode = CompileShaderFile(ShaderDirectory() / shader, entry, "cs_5_1");
    D3D12_COMPUTE_PIPELINE_STATE_DESC desc{};
    desc.pRootSignature = layout;
    desc.CS = {bytecode->GetBufferPointer(), bytecode->GetBufferSize()};
    ComPtr<ID3D12PipelineState> pso;
    const bool diagnostics = GetEnvironmentVariableW(L"OGSR_DISK_GBV",nullptr,0) > 0;
    if (diagnostics) Log("GBV PSO start: %s [%s]",shader,entry);
    ThrowIfFailed(device->CreateComputePipelineState(&desc, IID_PPV_ARGS(&pso)), entry);
    if (diagnostics) Log("GBV PSO ready: %s [%s]",shader,entry);
    return pso;
}

void Write(const std::filesystem::path& path, const void* bytes, size_t size)
{
    std::ofstream out(path, std::ios::binary);
    out.write(static_cast<const char*>(bytes), size);
    if (!out)
        Fail("Write transport evidence");
}

struct Grid { UINT width, height, zenith, azimuth, steps; };
struct Options
{
    UINT width, height, zenith, azimuth, row, padding;
    float albedo, minDenominator;
};
static_assert(sizeof(Options) == 32);
constexpr UINT TauWidth = 512, TauHeight = 128;
constexpr float MinSeriesDenominator = .025f;

#include "AtmosphereTransportSky.inl"
#include "AtmosphereTransportAP.inl"
#include "AtmosphereTwilightProbe.inl"
#include "CelestialStarProbe.inl"
#include "CelestialProbe.inl"
#include "DynamicAtmosphereLut.inl"
#include "SharedCloudPerspective.h"
#include "SharedCloudProbe.inl"

ComPtr<ID3D12Resource> LoadDiskGateLut(Renderer& renderer, const std::filesystem::path& path,
                                    UINT width, UINT height)
{
    auto* device = renderer.Device();
    const auto texture = Texture(device,width,height);
    const auto desc = texture->GetDesc();
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};
    UINT64 bytes = 0;
    device->GetCopyableFootprints(&desc,0,1,0,&footprint,nullptr,nullptr,&bytes);
    const auto upload = Buffer(device,bytes,D3D12_HEAP_TYPE_UPLOAD,D3D12_RESOURCE_STATE_GENERIC_READ);
    std::ifstream file(path,std::ios::binary);
    void* memory = nullptr;
    const D3D12_RANGE noRead{0,0};
    ThrowIfFailed(upload->Map(0,&noRead,&memory),"Map disk gate LUT");
    for (UINT y = 0; y < height; ++y)
        file.read(static_cast<char*>(memory)+footprint.Offset+y*footprint.Footprint.RowPitch,width*16);
    upload->Unmap(0,nullptr);
    if (!file || file.peek() != std::char_traits<char>::eof())
        Fail("Invalid disk gate LUT");
    renderer.ExecuteImmediate([&](ID3D12GraphicsCommandList* list)
    {
        TransitionResource(list,texture.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS,D3D12_RESOURCE_STATE_COPY_DEST);
        D3D12_TEXTURE_COPY_LOCATION src{upload.Get(),D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
        src.PlacedFootprint = footprint;
        D3D12_TEXTURE_COPY_LOCATION dst{texture.Get(),D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
        dst.SubresourceIndex = 0;
        list->CopyTextureRegion(&dst,0,0,0,&src,nullptr);
        TransitionResource(list,texture.Get(),D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    },"upload disk gate LUT");
    return texture;
}

void Bake(Renderer& renderer, ID3D12RootSignature* layout, ID3D12PipelineState* tauPso,
          ID3D12PipelineState* multiplePso, const TransportFixture& fixture, Grid grid,
          const std::filesystem::path& directory, std::ostream& csv,
          const SkyPipelines* skyShaders, const ApPipelines* apShaders = nullptr,
          ID3D12PipelineState* twilight = nullptr, const CelestialPipelines* celestial = nullptr,
          ID3D12PipelineState* rowPso = nullptr, const SharedCloudPipelines* shared = nullptr,
          bool dynamicShared = false)
{
    auto* device = renderer.Device();
    const auto cellCount = grid.width * grid.height;
    const UINT64 diagBytes = UINT64(cellCount) * sizeof(Diagnostic);
    const auto input = Buffer(device, sizeof(Input), D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ);
    const auto output = Buffer(device, diagBytes, D3D12_HEAP_TYPE_DEFAULT,
        D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    const auto tau = Texture(device, TauWidth, TauHeight);
    const auto multiple = Texture(device, grid.width, grid.height);
    const auto packed = PackMedium(fixture.medium);
    const D3D12_RANGE noRead{0, 0};
    void* map = nullptr;
    ThrowIfFailed(input->Map(0, &noRead, &map), "Map transport input");
    std::memcpy(map, &packed, sizeof(packed));
    input->Unmap(0, nullptr);
    const std::string name = std::string(fixture.name) + "_" + std::to_string(grid.width);
    Write(directory / (name + ".input.f32"), &packed, sizeof(packed));

    D3D12_DESCRIPTOR_HEAP_DESC desc{};
    desc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    desc.NumDescriptors = 3;
    desc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    ComPtr<ID3D12DescriptorHeap> descriptors;
    ThrowIfFailed(device->CreateDescriptorHeap(&desc, IID_PPV_ARGS(&descriptors)), "Create transport descriptors");
    const auto stride = device->GetDescriptorHandleIncrementSize(desc.Type);
    const auto cpu = descriptors->GetCPUDescriptorHandleForHeapStart().ptr;
    const auto gpu = descriptors->GetGPUDescriptorHandleForHeapStart().ptr;
    device->CreateShaderResourceView(tau.Get(), nullptr, {cpu});
    device->CreateUnorderedAccessView(tau.Get(), nullptr, nullptr, {cpu+stride});
    device->CreateUnorderedAccessView(multiple.Get(), nullptr, nullptr, {cpu+2*stride});

    D3D12_QUERY_HEAP_DESC timer{};
    timer.Type = D3D12_QUERY_HEAP_TYPE_TIMESTAMP;
    timer.Count = rowPso ? 4 + 2*grid.height : 4;
    ComPtr<ID3D12QueryHeap> queries;
    ThrowIfFailed(device->CreateQueryHeap(&timer, IID_PPV_ARGS(&queries)), "Create transport timestamps");
    UINT64 frequency = 0;
    ThrowIfFailed(renderer.Queue()->GetTimestampFrequency(&frequency), "Transport timestamp frequency");
    if (!frequency)
        Fail("Transport timestamp frequency is zero");

    const auto multipleDesc = multiple->GetDesc();
    const auto tauDesc = tau->GetDesc();
    const auto diagAndTicks = diagBytes + UINT64(timer.Count) * sizeof(UINT64);
    constexpr UINT64 align = D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT;
    const auto multipleOffset = (diagAndTicks + align-1) / align * align;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT multipleFoot{}, tauFoot{};
    UINT64 multipleBytes = 0, tauBytes = 0;
    device->GetCopyableFootprints(&multipleDesc, 0, 1, multipleOffset, &multipleFoot, nullptr, nullptr, &multipleBytes);
    const auto tauOffset = (multipleOffset + multipleBytes + align-1) / align * align;
    device->GetCopyableFootprints(&tauDesc, 0, 1, tauOffset, &tauFoot, nullptr, nullptr, &tauBytes);
    const auto readBytes = tauOffset + tauBytes;
    const auto readback = Buffer(device, readBytes, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST);
    const auto bind = [&](ID3D12GraphicsCommandList* list)
    {
        ID3D12DescriptorHeap* heaps[]{descriptors.Get()};
        list->SetDescriptorHeaps(1, heaps);
        list->SetComputeRootSignature(layout);
        list->SetComputeRootShaderResourceView(0, input->GetGPUVirtualAddress());
        list->SetComputeRootUnorderedAccessView(1, output->GetGPUVirtualAddress());
        const UINT lut[]{TauWidth, TauHeight, 0, 0};
        list->SetComputeRoot32BitConstants(3, 4, lut, 0);
    };
    const auto bakeTau = [&](ID3D12GraphicsCommandList* list)
    {
        if (!rowPso)
            TransitionResource(list, output.Get(), D3D12_RESOURCE_STATE_COMMON,
                               D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        bind(list);
        list->SetPipelineState(tauPso);
        const UINT tauBatch[]{0, 0, 0, 512};
        list->SetComputeRoot32BitConstants(2, 4, tauBatch, 0);
        list->SetComputeRootDescriptorTable(6, {gpu+stride});
        list->EndQuery(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 0);
        list->Dispatch(TauWidth/8, TauHeight/8, 1);
        TransitionResource(list, tau.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
                           D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        list->EndQuery(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 1);
    };

    const auto bindMultiple = [&](ID3D12GraphicsCommandList* list, ID3D12PipelineState* pipeline)
    {
        bind(list);
        list->SetPipelineState(pipeline);
        const UINT batch[]{0, 0, grid.steps, 0};
        list->SetComputeRoot32BitConstants(2, 4, batch, 0);
        list->SetComputeRootDescriptorTable(5, {gpu});
        list->SetComputeRootDescriptorTable(7, {gpu+2*stride});
    };
    const auto dispatchRows = [&](ID3D12GraphicsCommandList* list, UINT row, UINT groups)
    {
        const Options options{grid.width, grid.height, grid.zenith, grid.azimuth, row,
                              0, float(fixture.groundAlbedo), MinSeriesDenominator};
        list->SetComputeRoot32BitConstants(4, 8, &options, 0);
        list->Dispatch(groups, 1, 1);
        InsertUavBarrier(list, output.Get());
        InsertUavBarrier(list, multiple.Get());
    };
    const auto copyBake = [&](ID3D12GraphicsCommandList* list)
    {
        // Буфер в sliced-пути продвигается из COMMON в каждом отдельном
        // ExecuteCommandLists и возвращается в COMMON между отправками.
        if (!rowPso)
            TransitionResource(list, output.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
                               D3D12_RESOURCE_STATE_COPY_SOURCE);
        TransitionResource(list, multiple.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
                           D3D12_RESOURCE_STATE_COPY_SOURCE);
        list->EndQuery(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 3);
        list->CopyBufferRegion(readback.Get(), 0, output.Get(), 0, diagBytes);
        list->ResolveQueryData(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 0, timer.Count, readback.Get(), diagBytes);
        TransitionResource(list, tau.Get(), D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,
                           D3D12_RESOURCE_STATE_COPY_SOURCE);
        const auto copy = [&](ID3D12Resource* src, D3D12_PLACED_SUBRESOURCE_FOOTPRINT foot)
        {
            D3D12_TEXTURE_COPY_LOCATION to{}, from{};
            to.pResource = readback.Get();
            to.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            to.PlacedFootprint = foot;
            from.pResource = src;
            from.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
        };
        copy(multiple.Get(), multipleFoot);
        copy(tau.Get(), tauFoot);
    };
    std::vector<double> submitMs;
    double readinessMs = 0;
    if (rowPso)
    {
        submitMs.reserve(grid.height + 2);
        const auto start = std::chrono::steady_clock::now();
        const auto submit = [&](const auto& record)
        {
            const auto begin = std::chrono::steady_clock::now();
            auto frame = renderer.BeginFrame();
            if (!frame.valid)
                Fail("LUT readiness frame unavailable");
            record(frame.list);
            renderer.Present(frame, nullptr);
            submitMs.push_back(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now()-begin).count());
        };
        try
        {
            submit(bakeTau);
            for (UINT row = 0; row < grid.height; ++row)
            {
                submit([&](ID3D12GraphicsCommandList* list)
                {
                    bindMultiple(list, rowPso);
                    if (row == 0)
                        list->EndQuery(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 2);
                    list->EndQuery(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 4+2*row);
                    dispatchRows(list, row, grid.width);
                    list->EndQuery(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 5+2*row);
                });
            }
            submit(copyBake);
            // Единственная общая синхронизация в успешном прогоне нужна для readback.
            if (!renderer.TryWaitForGpu())
                TerminalFailClosed("LUT readiness readback fence");
            readinessMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now()-start).count();
        }
        catch (...)
        {
            if (!renderer.TryWaitForGpu())
                TerminalFailClosed("LUT readiness resource ownership");
            throw;
        }
    }
    else
    {
        renderer.ExecuteImmediate([&](ID3D12GraphicsCommandList* list)
        {
            bakeTau(list);
            bindMultiple(list, multiplePso);
            list->EndQuery(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 2);
            for (UINT row = 0; row < grid.height; row += 4)
                dispatchRows(list, row, DispatchGroupCount(grid.width, 8));
            copyBake(list);
        }, "atmosphere multiple scattering");
    }

    const D3D12_RANGE read{0, SIZE_T(readBytes)};
    ThrowIfFailed(readback->Map(0, &read, &map), "Map transport readback");
    const auto* data = static_cast<const char*>(map);
    std::vector<char> diagnostic(data, data+diagBytes);
    std::vector<UINT64> ticks(timer.Count);
    std::memcpy(ticks.data(), data+diagBytes, ticks.size()*sizeof(UINT64));
    const auto unpack = [data](const auto& foot, UINT w, UINT h)
    {
        const size_t rowBytes = size_t(w) * sizeof(Float4);
        std::vector<char> bytes(rowBytes*h);
        for (UINT y = 0; y < h; ++y)
            std::memcpy(bytes.data()+rowBytes*y, data+foot.Offset+UINT64(y)*foot.Footprint.RowPitch, rowBytes);
        return bytes;
    };
    const auto texture = unpack(multipleFoot, grid.width, grid.height);
    const auto tauTexture = unpack(tauFoot, TauWidth, TauHeight);
    readback->Unmap(0, &noRead);
    Write(directory / (name + ".diag.f32"), diagnostic.data(), diagnostic.size());
    Write(directory / (name + ".ms.rgba32f"), texture.data(), texture.size());
    // Во втором разрешении та же среда и тот же τ32. Выход сохраняет одну таблицу.
    if (grid.width == 24 || skyShaders || apShaders || twilight || celestial || rowPso || shared)
        Write(directory / (std::string(fixture.name) + ".tau.rgba32f"), tauTexture.data(), tauTexture.size());
    else
    {
        std::ifstream previous(directory / (std::string(fixture.name) + ".tau.rgba32f"), std::ios::binary);
        std::vector<char> canonical(tauTexture.size());
        previous.read(canonical.data(), canonical.size());
        if (!previous || canonical != tauTexture)
            Fail("Repeated transmittance generation differs");
    }
    const auto allocation = device->GetResourceAllocationInfo(0, 1, &multipleDesc).SizeInBytes;
    csv << name << ',' << grid.width << ',' << grid.height << ',' << grid.zenith << ',' << grid.azimuth
        << ',' << grid.steps << ',' << fixture.groundAlbedo << ',' << MinSeriesDenominator
        << ',' << texture.size() << ',' << allocation;
    for (size_t i = 0; i < 4; ++i)
        csv << ',' << ticks[i];
    csv << ',' << frequency << '\n';
    if (!csv)
        Fail("Write transport metadata");
    if (rowPso)
    {
        std::ofstream rows(directory / (name + ".rows.csv"));
        rows << "row,begin,end,frequency,cpu_submit_ms,generation_completion_fence\n" << std::setprecision(10);
        for (UINT row = 0; row < grid.height; ++row)
            rows << row << ',' << ticks[4+2*row] << ',' << ticks[5+2*row] << ',' << frequency
                 << ',' << submitMs[row+1] << ',' << renderer.LastSubmittedFenceValue() << '\n';
        std::ofstream readiness(directory / (name + ".ready.csv"));
        readiness << "complete_set_readback_ms,tau_submit_ms,copy_submit_ms,completion_fence\n"
                  << readinessMs << ',' << submitMs.front() << ',' << submitMs.back() << ','
                  << renderer.LastSubmittedFenceValue() << '\n';
        if (!rows || !readiness)
            Fail("Write LUT readiness timestamps");
    }
    for (UINT i = 0; i < cellCount; ++i)
    {
        Diagnostic cell;
        std::memcpy(&cell, diagnostic.data()+sizeof(cell)*i, sizeof(cell));
        if (cell.state.w != 1.0f)
            Fail("Unsupported multiple scattering configuration, consult preserved raw output");
    }
    if (skyShaders || apShaders || twilight || celestial || shared)
    {
        renderer.ExecuteImmediate([&](ID3D12GraphicsCommandList* list)
        {
            for (auto* table : {tau.Get(), multiple.Get()})
                TransitionResource(list, table, D3D12_RESOURCE_STATE_COPY_SOURCE,
                                   D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        }, "publish atmosphere transport dependencies");
        if (skyShaders)
            ProbeSky(renderer, layout, *skyShaders, fixture, grid, tau.Get(), multiple.Get(), directory);
        if (apShaders)
            ProbeAp(renderer, layout, *apShaders, fixture, grid, tau.Get(), multiple.Get(), directory);
        if (twilight)
            ProbeTwilight(renderer, layout, twilight, fixture, grid, tau.Get(), multiple.Get(), directory);
        if (celestial)
            ProbeCelestial(renderer, layout, *celestial, fixture, grid, tau.Get(), multiple.Get(), directory);
        if (shared)
            ProbeSharedCloud(renderer, layout, *shared, fixture, grid, tau.Get(), multiple.Get(), directory, dynamicShared);
    }
}
}

int wmain(int argc, wchar_t** argv)
{
    try
    {
        const bool skyMode = argc == 3 && std::wstring(argv[2]) == L"--sky";
        const bool apMode = argc == 3 && std::wstring(argv[2]) == L"--ap";
        const bool timing = argc == 3 && std::wstring(argv[2]) == L"--timing";
        const bool lutReadiness = argc == 3 && std::wstring(argv[2]) == L"--lut-readiness";
        const bool dynamicShared = argc == 3 && std::wstring(argv[2]) == L"--dynamic-shared";
        const bool sharedCloud = dynamicShared || (argc == 3 && std::wstring(argv[2]) == L"--shared-cloud");
        const bool twilightMode = argc == 3 && std::wstring(argv[2]) == L"--twilight-ap";
        const bool unifiedMode = argc == 3 && std::wstring(argv[2]) == L"--unified";
        const bool lunarMode = unifiedMode || (argc == 3 && std::wstring(argv[2]) == L"--lunar");
        const bool celestialMode = lunarMode || (argc == 3 && std::wstring(argv[2]) == L"--celestial");
        if (argc < 2 || argc > 3 || (argc == 3 && !skyMode && !apMode && !timing && !lutReadiness &&
            !sharedCloud && !twilightMode && !celestialMode))
            Fail("Expected new output directory [--timing|--sky|--ap|--twilight-ap|--celestial|--lunar|--unified|--lut-readiness|--shared-cloud|--dynamic-shared]");
        const bool diskCandidate = sharedCloud && ReadDiskCandidateMode();
        const ViewFrontend frontend{ReadViewOption(L"OGSR_VIEW_FRONTEND",1) != 0,
            ReadViewOption(L"OGSR_VIEW_PHASE",4),ReadViewOption(L"OGSR_VIEW_FIXTURES",5),
            ReadViewOption(L"OGSR_VIEW_HISTORY",1) != 0,ReadViewOption(L"OGSR_VIEW_START",3)};
        const bool fixedGate = sharedCloud && !dynamicShared &&
            GetEnvironmentVariableW(L"OGSR_DISK_GATE",nullptr,0) > 0;
        const UINT projection = ReadViewOption(L"OGSR_VIEW_PROJECTION",3);
        const UINT visualSmoke = ReadViewOption(L"OGSR_VISUAL_SMOKE",2);
        const UINT form = ReadViewOption(L"OGSR_CLOUD_FORM_CAPTURE",4);
        if (form && !visualSmoke)
            Fail("Cloud form capture requires the existing visual smoke route");
        if (!form && (GetEnvironmentVariableW(L"OGSR_CLOUD_FORM_ABLATION",nullptr,0)>0 ||
            GetEnvironmentVariableW(L"OGSR_CLOUD_FORM_DENSER",nullptr,0)>0))
            Fail("Cloud form controls require capture mode");
        const UINT diversity = ReadViewOption(L"OGSR_DIVERSITY_MODE",3);
        if (diversity && (!fixedGate || !diskCandidate || frontend.history || frontend.phase))
            Fail("Diversity requires dense standalone 03A");
        GroundShadowRun ground{};
        ground.mode = ReadViewOption(L"OGSR_GROUND_SHADOW",GroundCalibration);
        ground.fix01 = ReadViewOption(L"OGSR_GROUND_FIX_01",1) != 0;
        const UINT groundSteps = ReadGroundShadowSteps();
        const UINT groundMap = ReadGroundShadowMap();
        if (groundSteps && !ground.mode) Fail("OGSR_GROUND_STEPS requires OGSR_GROUND_SHADOW");
        if (groundSteps) ground.steps=groundSteps;
        if (groundMap && ground.mode!=GroundQuality && ground.mode!=GroundTiming)
            Fail("OGSR_GROUND_MAP requires ground shadow quality or timing mode");
        if (groundMap) ground.mapWidth=groundMap;
        const bool denoiseGbv = ReadViewOption(L"OGSR_DENOISE",1) && ground.mode==GroundGbv &&
            ReadViewOption(L"OGSR_DIVERSITY_GBV",2)==1;
        if (visualSmoke && (!fixedGate || !diskCandidate || frontend.history || frontend.phase ||
            (GetEnvironmentVariableW(L"OGSR_DISK_GBV",nullptr,0)>0 && !denoiseGbv) ||
            GetEnvironmentVariableW(L"OGSR_DISK_AUDIT",nullptr,0)>0 ||
            GetEnvironmentVariableW(L"OGSR_DISK_TIMES_ONLY",nullptr,0)>0 ||
            (visualSmoke==1 ? projection || ground.mode || frontend.enabled || frontend.fixtures :
                              projection!=1 || (ground.mode!=GroundQuality && !denoiseGbv) || ground.steps!=96 || ground.fix01)))
            Fail("Visual smoke requires frozen panorama or direct96 dense perspective");
        if (ground.fix01 && (ground.mode<GroundQuality || ground.mode>GroundGbv || ground.steps!=96 || groundMap))
            Fail("FIX-01 fixes 96 steps and schedules its own map sizes in quality, timing or GBV mode");
        if (ground.mode && (projection!=1 || !fixedGate || !diskCandidate || !frontend.enabled ||
            frontend.fixtures!=1 || frontend.history || frontend.phase || frontend.startPhase ||
            GetEnvironmentVariableW(L"OGSR_DISK_AUDIT",nullptr,0)>0))
            Fail("Ground shadow qualification uses dense 03A standalone perspective only");
        if (projection && (!fixedGate || !diskCandidate || !frontend.enabled || frontend.fixtures != 1 ||
            frontend.history || GetEnvironmentVariableW(L"OGSR_DISK_AUDIT",nullptr,0) > 0))
            Fail("Perspective qualification requires fixed-gate primary transport without measured history");
        const bool qualification = frontend.fixtures==3 ? dynamicShared : fixedGate;
        wchar_t validationMode[32]{};
        const DWORD validationLength=GetEnvironmentVariableW(L"OGSR_DISK_GBV",validationMode,std::size(validationMode));
        const bool historyValidation=frontend.fixtures==5 && validationLength<std::size(validationMode) &&
            std::wstring_view(validationMode,validationLength)==L"history-fixed";
        const bool groundValidation=ground.mode==GroundGbv && validationLength==1 && validationMode[0]==L'1';
        if ((ground.mode==GroundGbv && !groundValidation) ||
            (ground.mode && ground.mode!=GroundGbv && validationLength>0))
            Fail("Ground shadow GBV requires mode 3 and OGSR_DISK_GBV=1");
        if ((frontend.enabled || frontend.fixtures) && (!diskCandidate || !qualification ||
            ReadViewOption(L"OGSR_PRIMARY_EXPERIMENT",1) ||
            (validationLength>0 && !historyValidation && !groundValidation)))
            Fail("View qualification requires standalone B0 and an authorized validation mode");
        if (frontend.phase && !frontend.enabled)
            Fail("OGSR_VIEW_PHASE requires OGSR_VIEW_FRONTEND=1");
        if ((frontend.history && (!frontend.enabled || frontend.fixtures < 2 || frontend.phase)) ||
            (frontend.startPhase && !frontend.history))
            Fail("View history requires frontend fixtures and automatic phase selection");
        if (frontend.fixtures>=4 && (!frontend.history || (frontend.fixtures==5 && !historyValidation)))
            Fail("Benchmark and addressed validation require the history path");
        const std::filesystem::path directory(argv[1]);
        if (std::filesystem::exists(directory) || !std::filesystem::create_directories(directory))
            Fail("Expected a new output directory");
        InitLogging();
        Window window;
        if (!window.Create(L"Atmosphere transport probe", 320, 200, {}))
            Fail("Create atmosphere probe window");
        Renderer renderer;
        Renderer::Options options;
        options.adapterIndex = 0;
        options.debugLayer = !timing && frontend.fixtures!=4 && ground.mode!=GroundTiming && !ReadViewOption(L"OGSR_DENOISE_TIMING",1);
        options.gpuValidation = sharedCloud && GetEnvironmentVariableW(L"OGSR_DISK_GBV",nullptr,0) > 0;
        options.vsync = false;
        renderer.Initialize(window.Handle(), options);
        if (options.debugLayer && (!renderer.DebugLayerEnabled() || !renderer.InfoQueueAvailable()))
            Fail("D3D12 Debug Layer is unavailable");
        auto* device = renderer.Device();
        if (options.gpuValidation)
        {
            if (!renderer.GpuValidationEnabled() || renderer.UsingWarp() || dynamicShared)
                Fail("Disk GBV requires hardware validation in --shared-cloud mode");
            ComPtr<ID3D12DebugDevice1> debug;
            ThrowIfFailed(device->QueryInterface(IID_PPV_ARGS(&debug)), "Disk GBV debug device");
            D3D12_DEBUG_DEVICE_GPU_BASED_VALIDATION_SETTINGS settings{};
            ThrowIfFailed(debug->GetDebugParameter(D3D12_DEBUG_DEVICE_PARAMETER_GPU_BASED_VALIDATION_SETTINGS,
                &settings,sizeof(settings)), "Read GBV settings");
            if (settings.DefaultShaderPatchMode != D3D12_GPU_BASED_VALIDATION_SHADER_PATCH_MODE_UNGUARDED_VALIDATION &&
                settings.DefaultShaderPatchMode != D3D12_GPU_BASED_VALIDATION_SHADER_PATCH_MODE_GUARDED_VALIDATION)
                Fail("Disk GBV requires full shader validation");
            settings.PipelineStateCreateFlags = settings.DefaultShaderPatchMode ==
                D3D12_GPU_BASED_VALIDATION_SHADER_PATCH_MODE_GUARDED_VALIDATION ?
                D3D12_GPU_BASED_VALIDATION_PIPELINE_STATE_CREATE_FLAG_FRONT_LOAD_CREATE_GUARDED_VALIDATION_SHADERS :
                D3D12_GPU_BASED_VALIDATION_PIPELINE_STATE_CREATE_FLAG_FRONT_LOAD_CREATE_UNGUARDED_VALIDATION_SHADERS;
            ThrowIfFailed(debug->SetDebugParameter(D3D12_DEBUG_DEVICE_PARAMETER_GPU_BASED_VALIDATION_SETTINGS,
                &settings,sizeof(settings)), "Front-load GBV instrumentation");
            Log("GBV full shader patch mode=%u flags=%u",UINT(settings.DefaultShaderPatchMode),
                UINT(settings.PipelineStateCreateFlags));
        }
        D3D12_FEATURE_DATA_D3D12_OPTIONS caps{};
        D3D12_FEATURE_DATA_FORMAT_SUPPORT format{DXGI_FORMAT_R32G32B32A32_FLOAT};
        ThrowIfFailed(device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS, &caps, sizeof(caps)), "Transport double operations");
        ThrowIfFailed(device->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT, &format, sizeof(format)), "Transport LUT format");
        if (!caps.DoublePrecisionFloatShaderOps || !(format.Support2 & D3D12_FORMAT_SUPPORT2_UAV_TYPED_STORE) ||
            !(format.Support1 & D3D12_FORMAT_SUPPORT1_SHADER_SAMPLE))
            Fail("Transport probe requires FP64 geometry, RGBA32F sampling and typed UAV stores");
        std::ofstream csv(directory / "multiple.csv");
        csv << std::setprecision(10)
            << "case,width,height,zenith,azimuth,steps,albedo,min_denominator,bytes,allocation,tau_start,tau_end,ms_start,ms_end,frequency\n";
        {
            const auto layout = Layout(device, sharedCloud, projection != 0);
            const bool diskGate = sharedCloud && !dynamicShared &&
                GetEnvironmentVariableW(L"OGSR_DISK_GATE",nullptr,0) > 0;
            const auto tau = diskGate ? nullptr : Pipeline(device, layout.Get(), "AtmosphereLutProbe.hlsl", "BakeTransmittance");
            const auto ms = diskGate ? nullptr : Pipeline(device, layout.Get(), "AtmosphereTransport.hlsl", "BakeMultiple");
            SkyPipelines sky;
            ApPipelines ap;
            CelestialPipelines celestial;
            SharedCloudPipelines shared;
            if (sharedCloud)
                shared = MakeSharedCloudPipelines(device, layout.Get(), diskCandidate,frontend,projection,ground,diversity);
            if (celestialMode)
            {
                celestial.bake = Pipeline(device, layout.Get(), "AtmosphereTransportSky.hlsl", "BakeSky");
                celestial.lookup = Pipeline(device, layout.Get(), "CelestialSky.hlsl", "LookupCelestialSky");
                celestial.disk = Pipeline(device, layout.Get(), "CelestialSky.hlsl", "DrawSolarDisk");
                celestial.compose = Pipeline(device, layout.Get(), "CelestialSky.hlsl", "ComposeCelestialSky");
                celestial.ap = Pipeline(device, layout.Get(), "AtmosphereTransportAP.hlsl", "TwilightAp");
                if (lunarMode)
                {
                    celestial.moonDisk = Pipeline(device, layout.Get(), "CelestialSky.hlsl", "DrawLunarDisk");
                    celestial.moonPortrait = Pipeline(device, layout.Get(), "CelestialSky.hlsl", "LunarPortrait");
                }
                if (unifiedMode)
                    celestial.stars = Pipeline(device, layout.Get(), "CelestialSky.hlsl", "DrawStars");
            }
            ComPtr<ID3D12PipelineState> twilight;
            if (twilightMode)
                twilight = Pipeline(device, layout.Get(), "AtmosphereTransportAP.hlsl", "TwilightAp");
            if (skyMode)
            {
                sky.bake = Pipeline(device, layout.Get(), "AtmosphereTransportSky.hlsl", "BakeSky");
                sky.direct = Pipeline(device, layout.Get(), "AtmosphereTransportSky.hlsl", "DirectSky");
                sky.lookup = Pipeline(device, layout.Get(), "AtmosphereTransportSky.hlsl", "LookupSky");
            }
            auto fixtures = lutReadiness ? LutReadinessFixtures() : TransportFixtures();
            ComPtr<ID3D12PipelineState> rowMs;
            std::ofstream rowCsv;
            const auto sliced = directory / "sliced";
            if (lutReadiness)
            {
                rowMs = Pipeline(device, layout.Get(), "AtmosphereTransport.hlsl", "BakeMultipleRow");
                std::filesystem::create_directory(sliced);
                rowCsv.open(sliced / "multiple.csv");
                rowCsv << std::setprecision(10)
                       << "case,width,height,zenith,azimuth,steps,albedo,min_denominator,bytes,allocation,tau_start,tau_end,ms_start,ms_end,frequency\n";
            }
            if (apMode)
            {
                ap.bake = Pipeline(device, layout.Get(), "AtmosphereTransportAP.hlsl", "BakeAp");
                ap.direct = Pipeline(device, layout.Get(), "AtmosphereTransportAP.hlsl", "DirectAp");
                ap.lookup = Pipeline(device, layout.Get(), "AtmosphereTransportAP.hlsl", "LookupAp");
                ap.compose = Pipeline(device, layout.Get(), "AtmosphereTransportAP.hlsl", "ComposeAp");
                auto dense = fixtures.front().medium;
                dense.homogeneous = true;
                dense.mieExtinction = 2;
                dense.mieAlbedo = 0;
                dense.ozone = {0, .5, 1.25};
                fixtures.push_back({"dense", dense, 0});
            }
            for (const auto& fixture : fixtures)
            {
                const std::string name = fixture.name;
                if (diskGate)
                {
                    if (name == "earth_ground")
                    {
                        constexpr Grid grid{48,24,24,32,64};
                        const auto inputs = ExecutableDirectory()/"inputs";
                        const auto fixedTau = LoadDiskGateLut(renderer,inputs/"earth_ground.tau.rgba32f",TauWidth,TauHeight);
                        const auto fixedPsi = LoadDiskGateLut(renderer,inputs/"earth_ground_48.ms.rgba32f",grid.width,grid.height);
                        ProbeSharedCloud(renderer,layout.Get(),shared,fixture,grid,fixedTau.Get(),fixedPsi.Get(),directory,false);
                    }
                    continue;
                }
                if (sharedCloud && name != "earth_ground" && name != "vacuum")
                    continue;
                if (dynamicShared && name != "earth_ground")
                    continue;
                if (celestialMode && name != "earth_ground" && name != "vacuum")
                    continue;
                if (twilightMode && name != "earth_ground")
                    continue;
                if (skyMode && name != "earth_ground" && name != "aerosol3")
                    continue;
                if (apMode && name != "earth_ground" && name != "vacuum" && name != "dense")
                    continue;
                Log("Multiple scattering fixture: %s", fixture.name);
                if (sharedCloud)
                    Bake(renderer, layout.Get(), tau.Get(), ms.Get(), fixture, {48, 24, 24, 32, 64},
                         directory, csv, nullptr, nullptr, nullptr, nullptr, nullptr, &shared, dynamicShared);
                else if (skyMode)
                    Bake(renderer, layout.Get(), tau.Get(), ms.Get(), fixture, {48, 24, 24, 32, 64}, directory, csv, &sky);
                else if (apMode)
                    Bake(renderer, layout.Get(), tau.Get(), ms.Get(), fixture, {48, 24, 24, 32, 64}, directory, csv, nullptr, &ap);
                else if (twilightMode)
                    Bake(renderer, layout.Get(), tau.Get(), ms.Get(), fixture, {48, 24, 24, 32, 64}, directory, csv, nullptr, nullptr, twilight.Get());
                else if (celestialMode)
                    Bake(renderer, layout.Get(), tau.Get(), ms.Get(), fixture, {48, 24, 24, 32, 64}, directory, csv, nullptr, nullptr, nullptr, &celestial);
                else
                {
                    for (const auto& grid : {Grid{24, 12, 12, 16, 48}, Grid{48, 24, 24, 32, 64}})
                        Bake(renderer, layout.Get(), tau.Get(), ms.Get(), fixture, grid, directory, csv, nullptr);
                    if (rowMs)
                        Bake(renderer, layout.Get(), tau.Get(), ms.Get(), fixture, {48, 24, 24, 32, 64},
                             sliced, rowCsv, nullptr, nullptr, nullptr, nullptr, rowMs.Get());
                }
            }
        }
        renderer.PollDebugMessages("atmosphere transport");
        renderer.Shutdown();
        Log("Atmosphere transport errors=%llu warnings=%llu",
            static_cast<unsigned long long>(renderer.DebugErrorCount()),
            static_cast<unsigned long long>(renderer.DebugWarningCount()));
        return renderer.DebugErrorCount() == 0 && !renderer.DeviceRemoved() ? 0 : 1;
    }
    catch (const std::exception& error)
    {
        LogError("%s", error.what());
        return 1;
    }
}
