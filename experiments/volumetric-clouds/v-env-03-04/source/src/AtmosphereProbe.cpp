#include "AtmosphereProbe.h"
#include "AtmosphereReference.h"
#include "Common.h"
#include "Renderer.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <limits>
#include <string>
#include <utility>
#include <vector>

namespace
{
using atmosphere::Model;
using atmosphere::Ray;
using atmosphere::Vec3;

struct Float4
{
    float x, y, z, w;
};

struct GpuInput
{
    Float4 planet, view, sun, rayleigh, mie, ozone, irradiance;
};
struct GpuOutput
{
    Float4 radiance, transmission, solar, interval;
};
static_assert(sizeof(GpuInput) == 112 && sizeof(GpuOutput) == 64);

struct Fixture
{
    std::string name;
    Model model;
    Ray ray;
};

enum class Pass { Legacy, Direct, Scatter, Finite, Bake };

struct Batch
{
    std::string name;
    uint32_t offset, count, viewSteps, sunSteps;
    Pass pass;
    size_t lut = 0;
    uint32_t width = 0, height = 0;
};

struct Lut
{
    std::array<float, 12> medium;
    uint32_t input, width, height;
    bool storeT;
    DXGI_FORMAT format;
    ComPtr<ID3D12Resource> texture;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};
    UINT64 allocation = 0;
};

Float4 Pack(Vec3 v, double w = 0)
{
    return {static_cast<float>(v.x), static_cast<float>(v.y),
            static_cast<float>(v.z), static_cast<float>(w)};
}

GpuInput Pack(const Model& m, const Ray& r)
{
    const auto in = [](double value, double lo, double hi) { return value >= lo && value <= hi; };
    const auto rgb = [&](Vec3 v) { return in(v.x, 0, 10) && in(v.y, 0, 10) && in(v.z, 0, 10); };
    // Ограниченный диапазон стенда. Ограничения обеспечивают конечные произведения,
    // нормализацию и ненулевые знаменатели после упаковки в FP32.
    if (!in(m.radius, 1, 1e6) || !in(m.thickness, 1e-3, m.radius) ||
        !in(m.rayleighHeight, 1e-3, 1e6) || !in(m.mieHeight, 1e-3, 1e6) ||
        !rgb(m.rayleigh) || !rgb(m.ozone) || !rgb(m.irradiance) ||
        !in(m.mieExtinction, 0, 10) || !in(m.mieAlbedo, 0, 1) || !in(m.g, 0, .999) ||
        !in(r.height, 0, 1e6) || !in(r.cap, 0, 1e8) ||
        !in(r.view.Dot(r.view), 1e-6, 1e6) || !in(r.sun.Dot(r.sun), 1e-6, 1e6))
        return {}; // Оба GPU entry points возвращают безопасный invalid record.
    return {Pack({m.radius, m.thickness, r.height}, r.cap), Pack(r.view, m.homogeneous),
            Pack(r.sun, m.g), Pack(m.rayleigh, m.rayleighHeight),
            Pack({m.mieExtinction, m.mieAlbedo, m.mieHeight}),
            Pack(m.ozone), Pack(m.irradiance)};
}

Vec3 Unpack(Float4 v)
{
    return {v.x, v.y, v.z};
}

Fixture PackedFixture(const Fixture& source)
{
    const auto a = Pack(source.model, source.ray);
    Model m;
    m.radius = a.planet.x;
    m.thickness = a.planet.y;
    m.homogeneous = a.view.w != 0;
    m.g = a.sun.w;
    m.rayleigh = Unpack(a.rayleigh);
    m.rayleighHeight = a.rayleigh.w;
    m.mieExtinction = a.mie.x;
    m.mieAlbedo = a.mie.y;
    m.mieHeight = a.mie.z;
    m.ozone = Unpack(a.ozone);
    m.irradiance = Unpack(a.irradiance);
    return {source.name, m, {a.planet.z, Unpack(a.view), Unpack(a.sun), a.planet.w}};
}

std::array<float, 12> MediumKey(const GpuInput& a)
{
    return {a.planet.x, a.planet.y, a.view.w, a.rayleigh.x, a.rayleigh.y, a.rayleigh.z,
            a.rayleigh.w, a.mie.x, a.mie.z, a.ozone.x, a.ozone.y, a.ozone.z};
}

using atmosphere::Direction;

std::vector<Fixture> Fixtures()
{
    const Model earth = atmosphere::Earth();
    std::vector<Fixture> rays;
    const auto add = [&](std::string name, Ray ray, const Model& model)
    {
        rays.push_back({std::move(name), model, ray});
    };
    for (int elevation : {60, 30, 10, 3, 0, -3, -6, -12, -18})
    {
        const auto sun = Direction(elevation);
        const std::string id = "solar_" + std::to_string(elevation);
        add(id + "_zenith", {.002, {0,1,0}, sun}, earth);
        add(id + "_horizon", {.002, {0,0,1}, sun}, earth);
        add(id + "_sun", {.002, sun, sun}, earth);
        add(id + "_opposite", {.002, sun * -1, sun}, earth);
        add(id + "_antisolar_sky", {.002, Direction(6, 180), sun}, earth);
    }
    add("surface_tangent", {0, {0,0,1}, Direction(10)}, earth);
    add("surface_down", {0, {0,-1,0}, Direction(30)}, earth);
    add("surface_night", {0, {0,1,0}, Direction(-18)}, earth);
    add("outside_miss", {80, {0,1,0}, Direction(60)}, earth);
    add("outside_nadir", {80, {0,-1,0}, Direction(60)}, earth);
    add("outside_limb_clear", {80, Direction(-8), Direction(10,180)}, earth);
    add("outside_limb_ground", {80, Direction(-10), Direction(45)}, earth);
    add("top_grazing", {60, {0,0,1}, Direction(30)}, earth);
    add("top_inward", {60, Direction(-2), Direction(-3)}, earth);
    add("mid_grazing", {30, {0,0,1}, Direction(-3)}, earth);
    add("cap_before_atmosphere", {80, {0,-1,0}, Direction(30), 10}, earth);
    add("cap_inside_atmosphere", {80, {0,-1,0}, Direction(30), 23}, earth);
    add("capped_ground_near", {.002, Direction(-1), Direction(0), .05}, earth);
    add("invalid_direction", {.002, {}, Direction(0)}, earth);
    add("invalid_height", {-1, Direction(30), Direction(0)}, earth);

    Model large = earth;
    large.radius *= 100;
    add("large_radius_limb_h2m", {.002, {0,0,1}, Direction(0.01), 700}, large);
    add("large_radius_ground_h2m", {.002, {0,-1,0}, Direction(60)}, large);
    add("large_radius_top_offset_2m", {60.002, {0,-1,0}, Direction(60)}, large);
    add("large_radius_twilight", {.002, Direction(15), Direction(-.25)}, large);

    Model tangent = earth;
    tangent.radius = 1000;
    tangent.thickness = 300;
    add("planet_tangent", {250, {.8,-.6,0}, Direction(60)}, tangent);
    add("planet_tangent_inside", {250, {.8,-.60001,0}, Direction(60)}, tangent);
    add("planet_tangent_outside", {250, {.8,-.59999,0}, Direction(60)}, tangent);

    Model uniform = earth;
    uniform.homogeneous = true;
    uniform.rayleigh = {.02, .03, .04};
    uniform.ozone = {.01, .02, .03};
    uniform.mieExtinction = 0;
    add("homogeneous_collinear", {0, {0,1,0}, {0,1,0}}, uniform);
    uniform.rayleigh = {};
    add("pure_absorption", {0, {0,1,0}, {0,1,0}}, uniform);
    uniform.ozone = {};
    add("vacuum", {0, {0,1,0}, {0,1,0}}, uniform);
    Model aerosol = earth;
    aerosol.mieExtinction *= 3;
    add("aerosol_3x_low_sun", {.002, Direction(10), Direction(10)}, aerosol);
    Model noOzone = earth;
    noOzone.ozone = {};
    add("ozone_off", {.002, Direction(15), Direction(30)}, noOzone);

    // Направления рядом с границей представлены непосредственно в binary32.
    add("lead_earth_2m", {0.002, {0.999999702f, -0.00079305144f, 0}, Direction(30)}, earth);
    add("lead_earth_80km", {80, {0.987577617f, -0.157131821f, 0}, Direction(30)}, earth);
    add("exact_planet_tangent", {250, {1, -0.75, 0}, {1, -0.75, 0}}, tangent);
    const auto adjacent = [&](const char* tag, const Model& model, double height,
                              double boundaryHeight)
    {
        const double boundary = model.radius + boundaryHeight;
        const double delta = height - boundaryHeight;
        const double slope = -std::sqrt(delta * (2 * boundary + delta)) / boundary;
        float y = static_cast<float>(slope);
        for (int i = 0; i < 2; ++i)
            y = std::nextafter(y, -std::numeric_limits<float>::infinity());
        for (int i = -2; i <= 2; ++i)
        {
            const Vec3 direction{1, y, 0};
            add(std::string(tag) + '_' + std::to_string(i),
                {height, direction, direction}, model);
            y = std::nextafter(y, std::numeric_limits<float>::infinity());
        }
    };
    adjacent("adj_ground_2m", earth, static_cast<double>(0.002f), 0);
    adjacent("adj_ground_30km", earth, 30, 0);
    adjacent("adj_ground_80km", earth, 80, 0);
    adjacent("adj_top_80km", earth, 80, 60);
    adjacent("adj_ground_100x", large, static_cast<double>(0.002f), 0);

    for (int i = 0; i < 40; ++i)
    {
        const auto& model = i % 3 == 0 ? aerosol : (i % 3 == 1 ? earth : noOzone);
        const double t = (i + 0.371) / 40;
        const double height = 60 * t * t;
        const double r = model.radius + height;
        const double horizon = -std::sqrt(height * (2 * model.radius + height)) / r;
        const double u = std::fmod(i * 0.618033988749895 + 0.0221, 1.0);
        const double mu = horizon + (1 - horizon) * u * u;
        const Vec3 direction{std::sqrt(1 - mu * mu), mu, 0};
        add("offgrid_" + std::to_string(i), {height, direction, direction, 3.5 + i}, model);
    }

    const Vec3 along = Direction(7);
    const auto fromPoint = [&](double t, bool reverse, double cap)
    {
        const double r0 = earth.radius + .002;
        const double r = std::hypot(r0 + along.y * t, along.z * t);
        const double mu = (r0 * along.y + t) / r * (reverse ? -1.0 : 1.0);
        return Ray{r - earth.radius, {std::sqrt(1 - mu * mu), mu, 0}, Direction(30), cap};
    };
    add("finite_ab", fromPoint(0, false, 18.75), earth);
    add("finite_ba", fromPoint(18.75, true, 18.75), earth);
    add("finite_bc", fromPoint(18.75, false, 51.5), earth);
    add("finite_ac", fromPoint(0, false, 70.25), earth);
    add("finite_identity", fromPoint(18.75, false, 0), earth);
    add("finite_thin", fromPoint(18.75, false, 1e-6), earth);
    add("finite_ground_block", {2, Direction(-70), Direction(30), 40}, earth);
    add("finite_ground_prefix", {2, Direction(-70), Direction(30), .4}, earth);
    Model dense = uniform;
    dense.ozone = {2, 4, 8};
    add("finite_underflow_tails", {4, {0,1,0}, {0,1,0}, .2}, dense);
    add("finite_underflow_segment", {4, {0,1,0}, {0,1,0}, 50}, dense);
    add("finite_thin_dense", {4, {0,1,0}, {0,1,0}, 1e-6}, dense);

    Model invalid = earth;
    invalid.rayleighHeight = 0;
    add("invalid_scale", {}, invalid);
    invalid = earth;
    invalid.g = 1;
    add("invalid_phase", {}, invalid);
    invalid = earth;
    invalid.ozone.x = std::numeric_limits<double>::quiet_NaN();
    add("invalid_nan", {}, invalid);
    invalid = earth;
    invalid.mieExtinction = std::numeric_limits<double>::max();
    add("invalid_fp32_pack", {}, invalid);
    return rays;
}

ComPtr<ID3D12Resource> Buffer(ID3D12Device* device, uint64_t bytes,
                             D3D12_HEAP_TYPE heapType, D3D12_RESOURCE_STATES state,
                             D3D12_RESOURCE_FLAGS flags = D3D12_RESOURCE_FLAG_NONE)
{
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = heapType;
    heap.CreationNodeMask = heap.VisibleNodeMask = 1;
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width = bytes;
    desc.Height = desc.DepthOrArraySize = desc.MipLevels = 1;
    desc.SampleDesc.Count = 1;
    desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    desc.Flags = flags;
    ComPtr<ID3D12Resource> buffer;
    ThrowIfFailed(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
        state, nullptr, IID_PPV_ARGS(&buffer)), "Create atmosphere probe buffer");
    return buffer;
}

void WriteValues(std::ostream& out, const atmosphere::Result& v)
{
    out << ',' << v.radiance.x << ',' << v.radiance.y << ',' << v.radiance.z
        << ',' << v.litLength << ',' << v.transmittance.x << ',' << v.transmittance.y
        << ',' << v.transmittance.z << ',' << v.view.ground << ',' << v.solarTransmittance.x
        << ',' << v.solarTransmittance.y << ',' << v.solarTransmittance.z << ','
        << v.sunVisible << ',' << v.view.entry << ',' << v.view.exit << ',' << v.valid;
}
const char* PassName(Pass pass)
{
    switch (pass)
    {
    case Pass::Legacy: return "legacy";
    case Pass::Direct: return "direct";
    case Pass::Scatter: return "scatter";
    case Pass::Finite: return "finite";
    case Pass::Bake: return "bake";
    }
    return "";
}

bool SupportsLutFormat(ID3D12Device* device, DXGI_FORMAT format)
{
    D3D12_FEATURE_DATA_FORMAT_SUPPORT support{};
    support.Format = format;
    return SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT, &support,
        sizeof(support))) && (support.Support1 & D3D12_FORMAT_SUPPORT1_SHADER_SAMPLE) &&
        (support.Support2 & D3D12_FORMAT_SUPPORT2_UAV_TYPED_STORE);
}

void WriteCpuTable(const std::filesystem::path& path, const std::vector<Fixture>& rays, bool packed)
{
    std::ofstream cpu(path);
    cpu << std::setprecision(16)
        << "name,Lr,Lg,Lb,lit_km,Tr,Tg,Tb,ground,Sr,Sg,Sb,sun_visible,t0,t1,valid,refine_L,refine_T\n";
    for (const auto& original : rays)
    {
        const auto decoded = PackedFixture(original);
        const auto& f = packed || decoded.model.radius == 0 ? decoded : original;
        auto fine = atmosphere::Integrate(f.model, f.ray, 12);
        const auto coarse = atmosphere::Integrate(f.model, f.ray, 24);
        if (fine.valid && f.ray.height == 0 && f.ray.sun.y >= 0 && !fine.sunVisible)
        {
            // Отдельный эталон для уходящего солнечного луча на поверхности.
            // У FP64 Chord вычитание двух корней иногда даёт ложный farT > 0.
            Ray solar = f.ray;
            solar.cap = 0;
            solar.height = 16 * (std::nextafter(f.model.radius,
                std::numeric_limits<double>::infinity()) - f.model.radius);
            const auto outgoing = atmosphere::Integrate(f.model, solar, 12);
            fine.solarTransmittance = outgoing.solarTransmittance;
            fine.sunVisible = outgoing.sunVisible;
        }
        const auto dL = fine.radiance - coarse.radiance;
        const auto dT = fine.transmittance - coarse.transmittance;
        cpu << f.name;
        WriteValues(cpu, fine);
        cpu << ',' << std::max({std::abs(dL.x), std::abs(dL.y), std::abs(dL.z)})
            << ',' << std::max({std::abs(dT.x), std::abs(dT.y), std::abs(dT.z)}) << '\n';
    }
    if (!cpu)
        Fail("Failed to write atmosphere CPU table");
}
} // namespace

void RunAtmosphereProbe(Renderer& renderer, const std::filesystem::path& directory)
{
    if (std::filesystem::exists(directory))
        Fail("Atmosphere probe output directory already exists");
    std::filesystem::create_directories(directory);
    Log("atmosphere probe adapter: %s", renderer.AdapterInfo().c_str());

    auto* device = renderer.Device();
    D3D12_FEATURE_DATA_D3D12_OPTIONS capabilities{};
    ThrowIfFailed(device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS, &capabilities,
        sizeof(capabilities)), "Read atmosphere geometry capabilities");
    if (!capabilities.DoublePrecisionFloatShaderOps ||
        !SupportsLutFormat(device, DXGI_FORMAT_R32G32B32A32_FLOAT))
        Fail("LUT probe requires double shader arithmetic and RGBA32F typed UAV stores");
    const bool hasHalf = SupportsLutFormat(device, DXGI_FORMAT_R16G16B16A16_FLOAT);

    const auto rays = Fixtures();
    std::vector<GpuInput> inputs;
    std::vector<Batch> batches, baking;
    std::vector<Lut> luts;
    std::vector<std::pair<uint32_t, uint32_t>> rayRecords;
    for (Pass pass : {Pass::Legacy, Pass::Direct})
    {
        const uint32_t offset = static_cast<uint32_t>(inputs.size());
        batches.push_back({"fixtures", offset, static_cast<uint32_t>(rays.size()), 192, 96, pass});
        for (uint32_t i = 0; i < rays.size(); ++i)
        {
            rayRecords.emplace_back(static_cast<uint32_t>(inputs.size()), i);
            inputs.push_back(Pack(rays[i].model, rays[i].ray));
        }
    }

    const auto needLut = [&](uint32_t modelInput, uint32_t w, uint32_t h, bool storeT, bool half)
    {
        const auto key = MediumKey(inputs[modelInput]);
        const DXGI_FORMAT format = half ? DXGI_FORMAT_R16G16B16A16_FLOAT : DXGI_FORMAT_R32G32B32A32_FLOAT;
        for (size_t i = 0; i < luts.size(); ++i)
        {
            const auto& lut = luts[i];
            if (key == lut.medium && w == lut.width && h == lut.height &&
                storeT == lut.storeT && format == lut.format)
                return i;
        }
        const size_t i = luts.size();
        luts.push_back({key, modelInput, w, h, storeT, format, {}});
        baking.push_back({"lut_" + std::to_string(i), 0, 0, 0, 512, Pass::Bake, i, w, h});
        return i;
    };

    struct Grid { uint32_t width, height; bool storeT, half; };
    const Grid grids[] = {{128,32,false,false}, {256,64,false,false}, {512,128,false,false},
                          {512,128,true,false}, {512,128,false,true}};
    for (const auto& grid : grids)
    {
        if (grid.half && !hasHalf)
            continue;
        std::vector<std::pair<size_t, std::vector<uint32_t>>> groups;
        for (uint32_t i = 0; i < rays.size(); ++i)
        {
            const uint32_t representative = inputs[i].planet.x > 0 ? i : 0;
            const auto index = needLut(representative, grid.width, grid.height, grid.storeT, grid.half);
            const auto group = std::find_if(groups.begin(), groups.end(),
                [index](const auto& g) { return g.first == index; });
            if (group == groups.end())
                groups.push_back({index, {i}});
            else
                group->second.push_back(i);
        }
        for (Pass pass : {Pass::Scatter, Pass::Finite})
        {
            if (pass == Pass::Scatter && grid.storeT)
                continue; // T-vs-tau при одинаковой сетке проверяется только на конечных отрезках.
            for (const auto& group : groups)
            {
                batches.push_back({"fixtures", static_cast<uint32_t>(inputs.size()),
                    static_cast<uint32_t>(group.second.size()), 192, 96, pass, group.first});
                for (uint32_t i : group.second)
                {
                    rayRecords.emplace_back(static_cast<uint32_t>(inputs.size()), i);
                    const auto source = inputs[i];
                    inputs.push_back(source);
                }
            }
        }
    }

    constexpr uint32_t width = 112, height = 56;
    const Model earth = atmosphere::Earth();
    const std::pair<const char*, double> scenes[] = {{"day",60}, {"low",10},
        {"sunset",0}, {"twilight",-6}, {"night",-18}, {"aerosol",10}};
    // В одном прогоне пары direct/LUT имеют один бюджет view и одинаковые входы.
    for (const auto& scene : scenes)
    {
        auto model = earth;
        if (std::strcmp(scene.first, "aerosol") == 0)
            model.mieExtinction *= 3;
        const Vec3 sun = Direction(scene.second);
        for (Pass pass : {Pass::Legacy, Pass::Direct, Pass::Scatter})
        {
            const uint32_t offset = static_cast<uint32_t>(inputs.size());
            for (uint32_t y = 0; y < height; ++y)
                for (uint32_t x = 0; x < width; ++x)
                {
                    const double az = 160 * ((x + .5) / width - .5);
                    const double el = 65 * (1.0 - (y + .5) / height);
                    inputs.push_back(Pack(model, {.002, Direction(el, az), sun}));
                }
            const size_t lut = pass == Pass::Scatter ? needLut(offset, 512, 128, false, false) : 0;
            batches.push_back({scene.first, offset, width * height, 128, 64, pass, lut, width, height});
        }
    }
    batches.insert(batches.begin(), baking.begin(), baking.end());

    D3D12_DESCRIPTOR_RANGE ranges[2]{};
    ranges[0] = {D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 1, 0, 0};
    ranges[1] = {D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 1, 1, 0, 0};
    D3D12_ROOT_PARAMETER slots[6]{};
    slots[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
    slots[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
    slots[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    slots[2].Constants.Num32BitValues = 4;
    slots[3].ParameterType = slots[4].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    slots[3].DescriptorTable = {1, &ranges[0]};
    slots[4].DescriptorTable = {1, &ranges[1]};
    slots[5].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    slots[5].Constants = {1, 0, 4};

    D3D12_STATIC_SAMPLER_DESC sampler{};
    sampler.Filter = D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT;
    sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_ALWAYS;
    sampler.MaxAnisotropy = 1;
    sampler.MaxLOD = D3D12_FLOAT32_MAX;
    D3D12_ROOT_SIGNATURE_DESC root{};
    root.NumParameters = static_cast<UINT>(std::size(slots));
    root.pParameters = slots;
    root.NumStaticSamplers = 1;
    root.pStaticSamplers = &sampler;
    ComPtr<ID3DBlob> signature;
    ThrowIfFailed(D3D12SerializeRootSignature(&root, D3D_ROOT_SIGNATURE_VERSION_1,
        &signature, nullptr), "Serialize atmosphere root signature");
    ComPtr<ID3D12RootSignature> layout;
    ThrowIfFailed(device->CreateRootSignature(0, signature->GetBufferPointer(),
        signature->GetBufferSize(), IID_PPV_ARGS(&layout)), "Create atmosphere root signature");

    const char* entries[] = {"AtmosphereProbe", "RobustDirect", "LutScatter", "LutFinite", "BakeTransmittance"};
    std::array<ComPtr<ID3D12PipelineState>, std::size(entries)> psos;
    for (size_t i = 0; i < psos.size(); ++i)
    {
        const auto file = i == 0 ? "AtmosphereProbe.hlsl" : "AtmosphereLutProbe.hlsl";
        const auto shader = CompileShaderFile(ExecutableDirectory() / "shaders" / file, entries[i], "cs_5_1");
        D3D12_COMPUTE_PIPELINE_STATE_DESC pipeline{};
        pipeline.pRootSignature = layout.Get();
        pipeline.CS = {shader->GetBufferPointer(), shader->GetBufferSize()};
        ThrowIfFailed(device->CreateComputePipelineState(&pipeline, IID_PPV_ARGS(&psos[i])),
                      "Create atmosphere probe PSO");
    }

    D3D12_DESCRIPTOR_HEAP_DESC heapDesc{};
    heapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    heapDesc.NumDescriptors = static_cast<UINT>(2 * luts.size());
    heapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    ComPtr<ID3D12DescriptorHeap> descriptors;
    ThrowIfFailed(device->CreateDescriptorHeap(&heapDesc, IID_PPV_ARGS(&descriptors)),
                  "Create atmosphere LUT descriptors");
    const UINT step = device->GetDescriptorHandleIncrementSize(heapDesc.Type);
    const auto cpuHandle = [&](size_t index)
    {
        auto handle = descriptors->GetCPUDescriptorHandleForHeapStart();
        handle.ptr += index * step;
        return handle;
    };
    const auto gpuHandle = [&](size_t index)
    {
        auto handle = descriptors->GetGPUDescriptorHandleForHeapStart();
        handle.ptr += index * step;
        return handle;
    };

    const size_t inputBytes = inputs.size() * sizeof(GpuInput);
    const size_t outputBytes = inputs.size() * sizeof(GpuOutput);
    const uint32_t queryCount = static_cast<uint32_t>(batches.size()) * 2;
    const size_t timingBytes = queryCount * sizeof(uint64_t);
    UINT64 readbackBytes = outputBytes + timingBytes;
    for (size_t i = 0; i < luts.size(); ++i)
    {
        auto& l = luts[i];
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_DEFAULT;
        heap.CreationNodeMask = heap.VisibleNodeMask = 1;
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        desc.Width = l.width;
        desc.Height = l.height;
        desc.DepthOrArraySize = desc.MipLevels = 1;
        desc.Format = l.format;
        desc.SampleDesc.Count = 1;
        desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        ThrowIfFailed(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
            D3D12_RESOURCE_STATE_UNORDERED_ACCESS, nullptr, IID_PPV_ARGS(&l.texture)), "Create atmosphere LUT");
        device->CreateShaderResourceView(l.texture.Get(), nullptr, cpuHandle(i * 2));
        device->CreateUnorderedAccessView(l.texture.Get(), nullptr, nullptr, cpuHandle(i * 2 + 1));
        l.allocation = device->GetResourceAllocationInfo(0, 1, &desc).SizeInBytes;
        constexpr auto alignment = UINT64{D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT};
        readbackBytes = (readbackBytes + alignment - 1) & ~(alignment - 1);
        device->GetCopyableFootprints(&desc, 0, 1, readbackBytes, &l.footprint, nullptr, nullptr, nullptr);
        readbackBytes = l.footprint.Offset + UINT64{l.footprint.Footprint.RowPitch} * l.height;
    }

    const auto input = Buffer(device, inputBytes, D3D12_HEAP_TYPE_UPLOAD,
                              D3D12_RESOURCE_STATE_GENERIC_READ);
    const auto output = Buffer(device, outputBytes, D3D12_HEAP_TYPE_DEFAULT,
        D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    const auto readback = Buffer(device, readbackBytes, D3D12_HEAP_TYPE_READBACK,
                                 D3D12_RESOURCE_STATE_COPY_DEST);

    void* mapped = nullptr;
    const D3D12_RANGE noRead{0, 0};
    const D3D12_RANGE wrote{0, inputBytes};
    ThrowIfFailed(input->Map(0, &noRead, &mapped), "Map atmosphere input");
    std::memcpy(mapped, inputs.data(), inputBytes);
    input->Unmap(0, &wrote);

    D3D12_QUERY_HEAP_DESC timeDesc{};
    timeDesc.Type = D3D12_QUERY_HEAP_TYPE_TIMESTAMP;
    timeDesc.Count = queryCount;
    ComPtr<ID3D12QueryHeap> queries;
    ThrowIfFailed(device->CreateQueryHeap(&timeDesc, IID_PPV_ARGS(&queries)),
                  "Create atmosphere GPU timestamps");
    uint64_t frequency = 0;
    ThrowIfFailed(renderer.Queue()->GetTimestampFrequency(&frequency),
                  "Atmosphere timestamp frequency");
    if (frequency == 0)
        Fail("Atmosphere GPU timestamp counter has zero frequency");

    renderer.ExecuteImmediate([&](ID3D12GraphicsCommandList* list)
    {
        TransitionResource(list, output.Get(), D3D12_RESOURCE_STATE_COMMON,
                           D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        ID3D12DescriptorHeap* heaps[] = {descriptors.Get()};
        list->SetDescriptorHeaps(1, heaps);
        list->SetComputeRootSignature(layout.Get());
        list->SetComputeRootShaderResourceView(0, input->GetGPUVirtualAddress());
        list->SetComputeRootUnorderedAccessView(1, output->GetGPUVirtualAddress());

        for (uint32_t i = 0; i < batches.size(); ++i)
        {
            const auto& b = batches[i];
            const auto& l = luts[b.lut];
            list->SetPipelineState(psos[static_cast<size_t>(b.pass)].Get());
            const uint32_t constants[] = {b.offset, b.count, b.viewSteps, b.sunSteps};
            list->SetComputeRoot32BitConstants(2, 4, constants, 0);
            const uint32_t lutConstants[] = {l.width, l.height, l.input, l.storeT ? 1u : 0u};
            list->SetComputeRoot32BitConstants(5, 4, lutConstants, 0);
            if (b.pass == Pass::Bake)
                list->SetComputeRootDescriptorTable(4, gpuHandle(b.lut * 2 + 1));
            if (b.pass == Pass::Scatter || b.pass == Pass::Finite)
                list->SetComputeRootDescriptorTable(3, gpuHandle(b.lut * 2));

            list->EndQuery(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, i * 2);
            if (b.pass == Pass::Bake)
            {
                list->Dispatch((l.width + 7) / 8, (l.height + 7) / 8, 1);
                TransitionResource(list, l.texture.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
                                   D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
            }
            else
            {
                list->Dispatch((b.count + 31) / 32, 1, 1);
                InsertUavBarrier(list, output.Get());
            }
            list->EndQuery(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, i * 2 + 1);
        }

        TransitionResource(list, output.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
                           D3D12_RESOURCE_STATE_COPY_SOURCE);
        list->CopyBufferRegion(readback.Get(), 0, output.Get(), 0, outputBytes);
        list->ResolveQueryData(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 0, queryCount,
                               readback.Get(), outputBytes);
        for (const auto& l : luts)
        {
            TransitionResource(list, l.texture.Get(), D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,
                               D3D12_RESOURCE_STATE_COPY_SOURCE);
            D3D12_TEXTURE_COPY_LOCATION target{};
            target.pResource = readback.Get();
            target.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            target.PlacedFootprint = l.footprint;
            D3D12_TEXTURE_COPY_LOCATION source{};
            source.pResource = l.texture.Get();
            source.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            list->CopyTextureRegion(&target, 0, 0, 0, &source, nullptr);
        }
    }, "atmosphere LUT and transport readbacks");

    const D3D12_RANGE readRange{0, static_cast<SIZE_T>(readbackBytes)};
    ThrowIfFailed(readback->Map(0, &readRange, &mapped), "Map atmosphere readback");
    const auto* data = static_cast<const char*>(mapped);
    const auto* ticks = reinterpret_cast<const uint64_t*>(data + outputBytes);
    std::ofstream bin(directory / "transport.rgba32f", std::ios::binary);
    bin.write(data, outputBytes);
    std::ofstream timings(directory / "batches.csv");
    timings << std::setprecision(12)
            << "name,pass,offset,count,view_steps,sun_steps,width,height,lut,start_tick,end_tick,frequency,gpu_ms\n";
    for (size_t i = 0; i < batches.size(); ++i)
    {
        const auto& b = batches[i];
        timings << b.name << ',' << PassName(b.pass) << ',' << b.offset << ',' << b.count
                << ',' << b.viewSteps << ',' << b.sunSteps << ',' << b.width << ',' << b.height
                << ',' << (b.pass == Pass::Legacy || b.pass == Pass::Direct ? -1 : static_cast<int>(b.lut))
                << ',' << ticks[2*i] << ',' << ticks[2*i+1] << ',' << frequency << ','
                << (static_cast<double>(ticks[2*i+1] - ticks[2*i]) * 1e3 / frequency) << '\n';
    }

    std::ofstream tables(directory / "luts.csv");
    tables << "index,input,width,height,encoding,component_bits,logical_bytes,allocation_bytes,file\n";
    bool tableWritesOk = true;
    for (size_t i = 0; i < luts.size(); ++i)
    {
        const auto& l = luts[i];
        const int bits = l.format == DXGI_FORMAT_R32G32B32A32_FLOAT ? 32 : 16;
        const size_t rowBytes = l.width * (bits / 8) * 4;
        const auto file = "lut_" + std::to_string(i) + ".rgba" + std::to_string(bits) + "f";
        std::ofstream table(directory / file, std::ios::binary);
        const char* row = data + l.footprint.Offset;
        for (uint32_t y = 0; y < l.height; ++y, row += l.footprint.Footprint.RowPitch)
            table.write(row, rowBytes);
        tableWritesOk = tableWritesOk && static_cast<bool>(table);
        tables << i << ',' << l.input << ',' << l.width << ',' << l.height << ','
               << (l.storeT ? "T" : "tau") << ',' << bits << ',' << rowBytes * l.height << ','
               << l.allocation << ',' << file << '\n';
    }
    readback->Unmap(0, &noRead);

    std::ofstream parameters(directory / "inputs.f32", std::ios::binary);
    parameters.write(reinterpret_cast<const char*>(inputs.data()), inputBytes);
    std::ofstream mapping(directory / "rays.csv");
    mapping << "record,fixture\n";
    for (const auto& record : rayRecords)
        mapping << record.first << ',' << rays[record.second].name << '\n';
    if (!bin || !timings || !parameters || !mapping || !tables || !tableWritesOk)
        Fail("Failed to write atmosphere LUT evidence");
    WriteCpuTable(directory / "cpu.csv", rays, false);
    WriteCpuTable(directory / "cpu_packed.csv", rays, true);
    Log("atmosphere LUT: %zu fixtures, %zu records, %zu texture builds, %zu dispatches",
        rays.size(), inputs.size(), luts.size(), batches.size());
}
