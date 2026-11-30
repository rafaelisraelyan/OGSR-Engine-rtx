#include "AtmosphereTransportFixtures.h"
#include "celestial/CelestialRadiometry.h"
#include "celestial/CelestialState.h"
#include "celestial/LunarEphemeris.h"
#include "celestial/StarField.h"
#include "Renderer.h"
#include "Window.h"

#include <array>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <string_view>
#include <vector>

namespace
{
using namespace atmosphere;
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

ComPtr<ID3D12RootSignature> Layout(ID3D12Device* device)
{
    const D3D12_DESCRIPTOR_RANGE ranges[] = {
        {D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 1, 0, 0},
        {D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 1, 1, 0, 0},
        {D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 1, 2, 0, 0},
        {D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 2, 0, 0},
        {D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 3, 0, 0},
        {D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 1, 3, 0, 0}};
    D3D12_ROOT_PARAMETER parameters[15]{};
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
    D3D12_STATIC_SAMPLER_DESC sampler{};
    sampler.Filter = D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT;
    sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    sampler.MaxAnisotropy = 1;
    sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_ALWAYS;
    sampler.MaxLOD = D3D12_FLOAT32_MAX;
    D3D12_ROOT_SIGNATURE_DESC desc{};
    desc.NumParameters = UINT(std::size(parameters));
    desc.pParameters = parameters;
    desc.NumStaticSamplers = 1;
    desc.pStaticSamplers = &sampler;
    ComPtr<ID3DBlob> bytes;
    ThrowIfFailed(D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1,
        &bytes, nullptr), "Serialize transport root signature");
    ComPtr<ID3D12RootSignature> layout;
    ThrowIfFailed(device->CreateRootSignature(0, bytes->GetBufferPointer(),
        bytes->GetBufferSize(), IID_PPV_ARGS(&layout)), "Create transport root signature");
    return layout;
}

ComPtr<ID3D12PipelineState> Pipeline(ID3D12Device* device, ID3D12RootSignature* layout,
                                    const char* shader, const char* entry)
{
    const auto bytecode = CompileShaderFile(ShaderDirectory() / shader, entry, "cs_5_1");
    D3D12_COMPUTE_PIPELINE_STATE_DESC desc{};
    desc.pRootSignature = layout;
    desc.CS = {bytecode->GetBufferPointer(), bytecode->GetBufferSize()};
    ComPtr<ID3D12PipelineState> pso;
    ThrowIfFailed(device->CreateComputePipelineState(&desc, IID_PPV_ARGS(&pso)), entry);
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

void Bake(Renderer& renderer, ID3D12RootSignature* layout, ID3D12PipelineState* tauPso,
          ID3D12PipelineState* multiplePso, const TransportFixture& fixture, Grid grid,
          const std::filesystem::path& directory, std::ostream& csv,
          const SkyPipelines* skyShaders, const ApPipelines* apShaders = nullptr,
          ID3D12PipelineState* twilight = nullptr, const CelestialPipelines* celestial = nullptr)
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
    timer.Count = 4;
    ComPtr<ID3D12QueryHeap> queries;
    ThrowIfFailed(device->CreateQueryHeap(&timer, IID_PPV_ARGS(&queries)), "Create transport timestamps");
    UINT64 frequency = 0;
    ThrowIfFailed(renderer.Queue()->GetTimestampFrequency(&frequency), "Transport timestamp frequency");
    if (!frequency)
        Fail("Transport timestamp frequency is zero");

    const auto multipleDesc = multiple->GetDesc();
    const auto tauDesc = tau->GetDesc();
    const auto diagAndTicks = diagBytes + 4 * sizeof(UINT64);
    constexpr UINT64 align = D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT;
    const auto multipleOffset = (diagAndTicks + align-1) / align * align;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT multipleFoot{}, tauFoot{};
    UINT64 multipleBytes = 0, tauBytes = 0;
    device->GetCopyableFootprints(&multipleDesc, 0, 1, multipleOffset, &multipleFoot, nullptr, nullptr, &multipleBytes);
    const auto tauOffset = (multipleOffset + multipleBytes + align-1) / align * align;
    device->GetCopyableFootprints(&tauDesc, 0, 1, tauOffset, &tauFoot, nullptr, nullptr, &tauBytes);
    const auto readBytes = tauOffset + tauBytes;
    const auto readback = Buffer(device, readBytes, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST);
    renderer.ExecuteImmediate([&](ID3D12GraphicsCommandList* list)
    {
        TransitionResource(list, output.Get(), D3D12_RESOURCE_STATE_COMMON,
                           D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        ID3D12DescriptorHeap* heaps[]{descriptors.Get()};
        list->SetDescriptorHeaps(1, heaps);
        list->SetComputeRootSignature(layout);
        list->SetComputeRootShaderResourceView(0, input->GetGPUVirtualAddress());
        list->SetComputeRootUnorderedAccessView(1, output->GetGPUVirtualAddress());
        const UINT lut[]{TauWidth, TauHeight, 0, 0};
        list->SetComputeRoot32BitConstants(3, 4, lut, 0);
        list->SetPipelineState(tauPso);
        const UINT tauBatch[]{0, 0, 0, 512};
        list->SetComputeRoot32BitConstants(2, 4, tauBatch, 0);
        list->SetComputeRootDescriptorTable(6, {gpu+stride});
        list->EndQuery(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 0);
        list->Dispatch(TauWidth/8, TauHeight/8, 1);
        TransitionResource(list, tau.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
                           D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        list->EndQuery(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 1);

        list->SetPipelineState(multiplePso);
        const UINT batch[]{0, 0, grid.steps, 0};
        list->SetComputeRoot32BitConstants(2, 4, batch, 0);
        list->SetComputeRootDescriptorTable(5, {gpu});
        list->SetComputeRootDescriptorTable(7, {gpu+2*stride});
        Options options{grid.width, grid.height, grid.zenith, grid.azimuth, 0,
                        0, float(fixture.groundAlbedo), MinSeriesDenominator};
        list->EndQuery(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 2);
        for (UINT row = 0; row < grid.height; row += 4)
        {
            options.row = row;
            list->SetComputeRoot32BitConstants(4, 8, &options, 0);
            list->Dispatch(DispatchGroupCount(grid.width, 8), 1, 1);
            InsertUavBarrier(list, output.Get());
            InsertUavBarrier(list, multiple.Get());
        }
        TransitionResource(list, output.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
                           D3D12_RESOURCE_STATE_COPY_SOURCE);
        TransitionResource(list, multiple.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
                           D3D12_RESOURCE_STATE_COPY_SOURCE);
        list->EndQuery(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 3);
        list->CopyBufferRegion(readback.Get(), 0, output.Get(), 0, diagBytes);
        list->ResolveQueryData(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 0, 4, readback.Get(), diagBytes);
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
    }, "atmosphere multiple scattering");

    const D3D12_RANGE read{0, SIZE_T(readBytes)};
    ThrowIfFailed(readback->Map(0, &read, &map), "Map transport readback");
    const auto* data = static_cast<const char*>(map);
    std::vector<char> diagnostic(data, data+diagBytes);
    std::array<UINT64, 4> ticks{};
    std::memcpy(ticks.data(), data+diagBytes, sizeof(ticks));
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
    if (grid.width == 24 || skyShaders || apShaders || twilight || celestial)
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
    for (auto t : ticks)
        csv << ',' << t;
    csv << ',' << frequency << '\n';
    if (!csv)
        Fail("Write transport metadata");
    for (UINT i = 0; i < cellCount; ++i)
    {
        Diagnostic cell;
        std::memcpy(&cell, diagnostic.data()+sizeof(cell)*i, sizeof(cell));
        if (cell.state.w != 1.0f)
            Fail("Unsupported multiple scattering configuration, consult preserved raw output");
    }
    if (skyShaders || apShaders || twilight || celestial)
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
        const bool twilightMode = argc == 3 && std::wstring(argv[2]) == L"--twilight-ap";
        const bool unifiedMode = argc == 3 && std::wstring(argv[2]) == L"--unified";
        const bool lunarMode = unifiedMode || (argc == 3 && std::wstring(argv[2]) == L"--lunar");
        const bool celestialMode = lunarMode || (argc == 3 && std::wstring(argv[2]) == L"--celestial");
        if (argc < 2 || argc > 3 || (argc == 3 && !skyMode && !apMode && !timing && !twilightMode && !celestialMode))
            Fail("Expected new output directory [--timing|--sky|--ap|--twilight-ap|--celestial|--lunar|--unified]");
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
        options.debugLayer = !timing;
        options.vsync = false;
        renderer.Initialize(window.Handle(), options);
        if (options.debugLayer && (!renderer.DebugLayerEnabled() || !renderer.InfoQueueAvailable()))
            Fail("D3D12 Debug Layer is unavailable");
        auto* device = renderer.Device();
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
            const auto layout = Layout(device);
            const auto tau = Pipeline(device, layout.Get(), "AtmosphereLutProbe.hlsl", "BakeTransmittance");
            const auto ms = Pipeline(device, layout.Get(), "AtmosphereTransport.hlsl", "BakeMultiple");
            SkyPipelines sky;
            ApPipelines ap;
            CelestialPipelines celestial;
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
            auto fixtures = TransportFixtures();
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
                if (celestialMode && name != "earth_ground" && name != "vacuum")
                    continue;
                if (twilightMode && name != "earth_ground")
                    continue;
                if (skyMode && name != "earth_ground" && name != "aerosol3")
                    continue;
                if (apMode && name != "earth_ground" && name != "vacuum" && name != "dense")
                    continue;
                Log("Multiple scattering fixture: %s", fixture.name);
                if (skyMode)
                    Bake(renderer, layout.Get(), tau.Get(), ms.Get(), fixture, {48, 24, 24, 32, 64}, directory, csv, &sky);
                else if (apMode)
                    Bake(renderer, layout.Get(), tau.Get(), ms.Get(), fixture, {48, 24, 24, 32, 64}, directory, csv, nullptr, &ap);
                else if (twilightMode)
                    Bake(renderer, layout.Get(), tau.Get(), ms.Get(), fixture, {48, 24, 24, 32, 64}, directory, csv, nullptr, nullptr, twilight.Get());
                else if (celestialMode)
                    Bake(renderer, layout.Get(), tau.Get(), ms.Get(), fixture, {48, 24, 24, 32, 64}, directory, csv, nullptr, nullptr, nullptr, &celestial);
                else
                    for (const auto& grid : {Grid{24, 12, 12, 16, 48}, Grid{48, 24, 24, 32, 64}})
                        Bake(renderer, layout.Get(), tau.Get(), ms.Get(), fixture, grid, directory, csv, nullptr);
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
