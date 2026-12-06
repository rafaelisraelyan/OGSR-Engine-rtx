// Включается в production PSO probe после объявления его GPU fixtures.
namespace worldorder
{
using Pixel = std::array<uint8_t, 4>;
constexpr UINT Size = 32;
constexpr Pixel Background{30, 50, 70, 255}, Glass{40, 200, 120, 128}, Water{110, 85, 25, 200};
constexpr Pixel Red{235, 20, 30, 160}, Blue{24, 80, 225, 96};
constexpr Pixel GlassBackFace{180, 90, 50, 255}, GlassFrontFace{40, 30, 210, 255};
constexpr Pixel GlassFog{10, 25, 45, 255}, GlassHighAlpha{Glass[0], Glass[1], Glass[2], 220};
constexpr float GlassVisibility = .86f;
constexpr float WaterZ = 0.35f, ClearZ = 0.97f;
constexpr std::array<float, 16> Identity{1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};

enum View : uint32_t { GlassBase, WaterBase, ParticleBase, Sun, NullWater, ActiveWater = 7,
                       Hemi = 11, Terrain, ParticleDepth = 20, StaleWater = 21, GlassEnv = 26,
                       NullWaterCube = 27, WaterSurface = 28, Local = 31 };
enum class Mutation { None, EarlyCopy, BaseTexture, StrictTie, NoCube, WrongReflection, HighAlpha, NoFog,
                      WrongBlend, NoGlass, SurfaceOnly };

void Check(bool ok, const char* reason)
{
    if (!ok)
        throw std::runtime_error(reason);
}

void Transition(ID3D12GraphicsCommandList& list, ID3D12Resource* resource,
    D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after)
{
    D3D12_RESOURCE_BARRIER state{};
    state.Transition = {resource, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, before, after};
    list.ResourceBarrier(1, &state);
}

D3D12_RESOURCE_DESC Image(UINT size, DXGI_FORMAT format, D3D12_RESOURCE_FLAGS flags = D3D12_RESOURCE_FLAG_NONE)
{
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    desc.Width = desc.Height = size;
    desc.DepthOrArraySize = desc.MipLevels = 1;
    desc.Format = format;
    desc.SampleDesc.Count = 1;
    desc.Flags = flags;
    return desc;
}

double Linear(uint8_t value)
{
    const double s = double(value) / 255;
    return s <= 0.04045 ? s / 12.92 : std::pow((s + 0.055) / 1.055, 2.4);
}

uint8_t Display(double value)
{
    const double s = value <= 0.0031308 ? value * 12.92 : 1.055 * std::pow(value, 1 / 2.4) - 0.055;
    return static_cast<uint8_t>(std::lround(std::clamp(s, 0.0, 1.0) * 255));
}

Pixel Blend(Pixel dst, Pixel src, bool writeAlpha = true)
{
    for (size_t i = 0; i < 3; ++i)
        dst[i] = static_cast<uint8_t>(std::lround((dst[i] * (255 - src[3]) + src[i] * src[3]) / 255.0));
    if (writeAlpha)
        dst[3] = static_cast<uint8_t>(std::lround((dst[3] * (255 - src[3]) + src[3] * src[3]) / 255.0));
    return dst;
}

Pixel GlassReference(Pixel dst, const Pixel& base = Glass, const Pixel& cube = GlassBackFace,
    double visibility = GlassVisibility)
{
    const double alpha = base[3] / 255.0;
    const double weight = alpha * visibility * visibility;
    for (size_t c = 0; c < 3; ++c)
    {
        const double lit = std::lerp(double(cube[c]), double(base[c]), alpha);
        const double fogged = std::lerp(double(GlassFog[c]), lit, visibility);
        dst[c] = static_cast<uint8_t>(std::lround(std::lerp(double(dst[c]), fogged, weight)));
    }
    dst[3] = static_cast<uint8_t>(std::lround(std::lerp(double(dst[3]), 255 * weight, weight)));
    return dst;
}

// Независимый расчёт для плоского цвета, постоянной normal map и геометрии
// с единичной проекцией. В записанных точках нет SSR, локального/прямого
// света, заметного преломления координат и берегового перехода.
Pixel WaterReference(Pixel dst)
{
    const double turbidity = 1 - std::exp(-0.55 * double(ClearZ - WaterZ));
    constexpr std::array baseDefault{0.025, 0.055, 0.043};
    for (size_t i = 0; i < 3; ++i)
    {
        const double material = std::lerp(baseDefault[i], Linear(Water[i]), Water[3] / 255.0 * .35);
        dst[i] = Display(std::lerp(Linear(dst[i]), material, turbidity) * .98);
    }
    return dst;
}

struct FrameSample
{
    std::vector<Pixel> steps;
    Pixel cut{}, blocked{};
};

FrameSample Record(ID3D12Device& device, ID3D12RootSignature& root, ID3D12PipelineState& water,
    bool pages, bool beforeWater, Mutation mutation, const char* output)
{
    Msg("record begin: %s fixture slot=%u", output, beforeWater ? 1u : 0u);
    using namespace gameparticle12;
    const bool surfaceOnly = mutation == Mutation::SurfaceOnly;
    auto desc = Image(Size, DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET);
    D3D12_CLEAR_VALUE colorClear{};
    colorClear.Format = desc.Format;
    for (uint32_t i = 0; i < 4; ++i)
        colorClear.Color[i] = Background[i] / 255.0f;
    auto color = Resource(device, D3D12_HEAP_TYPE_DEFAULT, desc, D3D12_RESOURCE_STATE_RENDER_TARGET, &colorClear);
    auto copy = Resource(device, D3D12_HEAP_TYPE_DEFAULT, Image(Size, DXGI_FORMAT_R8G8B8A8_TYPELESS),
        D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    auto stale = Resource(device, D3D12_HEAP_TYPE_DEFAULT, Image(Size, DXGI_FORMAT_R8G8B8A8_TYPELESS),
        D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    auto depth = Resource(device, D3D12_HEAP_TYPE_DEFAULT,
        Image(Size, DXGI_FORMAT_R32_TYPELESS, D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL),
        D3D12_RESOURCE_STATE_COPY_DEST);
    const auto rtvHeap = Heap(device, D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 1);
    const auto dsvHeap = Heap(device, D3D12_DESCRIPTOR_HEAP_TYPE_DSV, 2);
    const auto rtv = rtvHeap->GetCPUDescriptorHandleForHeapStart();
    const auto dsv = dsvHeap->GetCPUDescriptorHandleForHeapStart();
    const D3D12_CPU_DESCRIPTOR_HANDLE readOnlyDsv{dsv.ptr +
        device.GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_DSV)};
    device.CreateRenderTargetView(color.Get(), nullptr, rtv);
    D3D12_DEPTH_STENCIL_VIEW_DESC ds{};
    ds.Format = DXGI_FORMAT_D32_FLOAT;
    ds.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
    device.CreateDepthStencilView(depth.Get(), &ds, dsv);
    ds.Flags = D3D12_DSV_FLAG_READ_ONLY_DEPTH;
    device.CreateDepthStencilView(depth.Get(), &ds, readOnlyDsv);

    const auto heap = Heap(device, D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 32, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE);
    const UINT stride = device.GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    const auto gpu = [&](UINT offset)
    {
        auto result = heap->GetGPUDescriptorHandleForHeapStart();
        result.ptr += UINT64(offset) * stride;
        return result;
    };
    const auto write = [&](UINT offset, ID3D12Resource* res, DXGI_FORMAT format, bool array = false)
    {
        auto dst = heap->GetCPUDescriptorHandleForHeapStart();
        dst.ptr += SIZE_T(offset) * stride;
        D3D12_SHADER_RESOURCE_VIEW_DESC view{};
        view.Format = format;
        view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        view.ViewDimension = array ? D3D12_SRV_DIMENSION_TEXTURE2DARRAY : D3D12_SRV_DIMENSION_TEXTURE2D;
        if (array)
        {
            view.Texture2DArray.MipLevels = 1;
            view.Texture2DArray.ArraySize = 1;
        }
        else
            view.Texture2D.MipLevels = 1;
        device.CreateShaderResourceView(res, &view, dst);
    };
    write(Sun, nullptr, DXGI_FORMAT_R32_FLOAT, true);
    // Обе production ветки ожидают Texture2DArray; неограниченная таблица
    // начинается в отдельном хвосте и в этой сцене содержит единственный null.
    write(Local, nullptr, DXGI_FORMAT_R32_FLOAT, true);
    for (UINT i = Hemi; i < Terrain + kTerrainTextureCount; ++i)
        write(i, nullptr, DXGI_FORMAT_R8G8B8A8_UNORM);
    write(NullWater, nullptr, DXGI_FORMAT_R32G32B32A32_FLOAT);
    write(NullWater + 1, nullptr, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB);
    write(NullWater + 2, nullptr, DXGI_FORMAT_R32_FLOAT);
    write(ParticleDepth, depth.Get(), DXGI_FORMAT_R32_FLOAT);
    for (UINT i = 0; i < gamewater12::SurfaceTextureCount; ++i)
        write(WaterSurface + i, nullptr, DXGI_FORMAT_R8G8B8A8_UNORM);

    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> list;
    ComPtr<ID3D12Fence> fence;
    const D3D12_COMMAND_QUEUE_DESC queueDesc{};
    Require(device.CreateCommandQueue(&queueDesc, IID_PPV_ARGS(&queue)));
    Require(device.CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator)));
    Require(device.CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), nullptr, IID_PPV_ARGS(&list)));
    Require(device.CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)));
    constexpr UINT cubeOffset = 8192, depthOffset = 12288;
    constexpr UINT depthRowPitch = D3D12_TEXTURE_DATA_PITCH_ALIGNMENT;
    constexpr UINT uploadBytes = depthOffset + depthRowPitch * Size;
    const auto upload = Resource(device, D3D12_HEAP_TYPE_UPLOAD, Buffer(uploadBytes), D3D12_RESOURCE_STATE_GENERIC_READ);
    SceneFrameConstants scene{};
    std::memcpy(&scene.viewProjection, Identity.data(), sizeof(scene.viewProjection));
    scene.inverseViewProjection = scene.viewProjection;
    scene.cameraPosition = {0, 14, 0, 1};
    scene.ambient = {1, 1, 1, 1};
    scene.sunDirection = {0, -1, 0, 0};
    scene.lightingFlags[0] = 1;
    const D3D12_RANGE noReads{};
    void* mapped = nullptr;
    Require(upload->Map(0, &noReads, &mapped));
    auto* bytes = static_cast<uint8_t*>(mapped);
    std::memset(bytes, 0, uploadBytes);
    std::memcpy(bytes, &scene, sizeof(scene));
    for (UINT y = 0; y < Size; ++y)
    {
        auto* row = reinterpret_cast<float*>(bytes + depthOffset + y * depthRowPitch);
        for (UINT x = 0; x < Size; ++x)
            row[x] = x >= 24 && x < 28 && y >= 4 && y < 28 ? 0.0f : ClearZ;
    }
    struct Vertex { float position[3]; uint32_t nh, tangent, binormal, color; int16_t uv[2]; };
    static_assert(sizeof(Vertex) == 32);
    const Vertex vertices[] = {{{-1,-1,WaterZ},0xff80ff80},{{-1,3,WaterZ},0xff80ff80},{{3,-1,WaterZ},0xff80ff80}};
    std::memcpy(bytes + 2048, vertices, sizeof(vertices));
    Vertex glassVertices[std::size(vertices)]{};
    std::copy(std::begin(vertices), std::end(vertices), std::begin(glassVertices));
    const bool wrongDirection = mutation == Mutation::WrongReflection;
    for (auto& vertex : glassVertices)
        vertex.nh = wrongDirection ? 0xffff8080 : 0xff8080ff;
    std::memcpy(bytes + 2240, glassVertices, sizeof(glassVertices));
    std::array<gameaux12::Vertex, std::size(vertices)> glassSkinned{};
    for (size_t i = 0; i < glassSkinned.size(); ++i)
    {
        auto& vertex = glassSkinned[i];
        std::ranges::copy(vertices[i].position, vertex.position);
        vertex.normal[wrongDirection ? 0 : 2] = 1;
        vertex.weights[0] = 1;
    }
    std::memcpy(bytes + 2432, glassSkinned.data(), sizeof(glassSkinned));
    std::memcpy(bytes + 2688, Identity.data(), sizeof(Identity));
    constexpr uint16_t indices[]{0, 1, 2};
    std::memcpy(bytes + 2816, indices, sizeof(indices));
    const auto makeTexel = [&](const void* pixel, size_t length, UINT offset, DXGI_FORMAT physical, DXGI_FORMAT format)
    {
        std::memcpy(bytes + offset, pixel, length);
        auto tex = Resource(device, D3D12_HEAP_TYPE_DEFAULT, Image(1, physical), D3D12_RESOURCE_STATE_COPY_DEST);
        D3D12_TEXTURE_COPY_LOCATION dst{}, src{};
        dst.pResource = tex.Get();
        dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        src.pResource = upload.Get();
        src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        src.PlacedFootprint = {offset, {format, 1, 1, 1, 256}};
        list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
        Transition(*list.Get(), tex.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        return tex;
    };
    constexpr Pixel white{255,255,255,255};
    constexpr std::array neutralNormal{.5f, .5f, 1.0f, 1.0f};
    const auto material = [&](const Pixel& p, UINT i)
    {
        return makeTexel(p.data(), p.size(), 4096 + i * 512,
            DXGI_FORMAT_R8G8B8A8_TYPELESS, DXGI_FORMAT_R8G8B8A8_UNORM);
    };
    const auto glassImage = material(mutation == Mutation::HighAlpha ? GlassHighAlpha : Glass, GlassBase);
    const auto waterImage = material(Water, WaterBase);
    const auto atlas = material(white, ParticleBase);
    const auto normal = makeTexel(neutralNormal.data(), sizeof(neutralNormal), 4096 + 3 * 512,
        DXGI_FORMAT_R32G32B32A32_FLOAT, DXGI_FORMAT_R32G32B32A32_FLOAT);
    auto cubeDesc = Image(1, DXGI_FORMAT_R8G8B8A8_UNORM);
    cubeDesc.DepthOrArraySize = 6;
    auto cube = Resource(device, D3D12_HEAP_TYPE_DEFAULT, cubeDesc, D3D12_RESOURCE_STATE_COPY_DEST);
    for (UINT face = 0; face < 6; ++face)
    {
        const auto offset = cubeOffset + face * D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT;
        const auto& texel = face == 5 ? GlassBackFace : GlassFrontFace;
        std::memcpy(bytes + offset, texel.data(), texel.size());
        D3D12_TEXTURE_COPY_LOCATION dst{}, src{};
        dst.pResource = cube.Get();
        dst.SubresourceIndex = face;
        dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        src.pResource = upload.Get();
        src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        src.PlacedFootprint = {offset, {cubeDesc.Format, 1, 1, 1, 256}};
        list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
    }
    Transition(*list.Get(), cube.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    D3D12_SHADER_RESOURCE_VIEW_DESC cubeView{};
    cubeView.Format = cubeDesc.Format;
    cubeView.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    cubeView.ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBE;
    cubeView.TextureCube.MipLevels = 1;
    const auto cubeCpu = heap->GetCPUDescriptorHandleForHeapStart();
    device.CreateShaderResourceView(mutation == Mutation::NoCube ? nullptr : cube.Get(), &cubeView,
        {cubeCpu.ptr + SIZE_T(GlassEnv) * stride});
    device.CreateShaderResourceView(nullptr, &cubeView, {cubeCpu.ptr + SIZE_T(NullWaterCube) * stride});
    upload->Unmap(0, nullptr);
    write(GlassBase, glassImage.Get(), DXGI_FORMAT_R8G8B8A8_UNORM);
    write(WaterBase, waterImage.Get(), DXGI_FORMAT_R8G8B8A8_UNORM_SRGB);
    write(ParticleBase, atlas.Get(), DXGI_FORMAT_R8G8B8A8_UNORM);
    D3D12_TEXTURE_COPY_LOCATION depthDst{}, depthSrc{};
    depthDst.pResource = depth.Get();
    depthDst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    depthSrc.pResource = upload.Get();
    depthSrc.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    depthSrc.PlacedFootprint = {depthOffset, {DXGI_FORMAT_R32_TYPELESS, Size, Size, 1, depthRowPitch}};
    list->CopyTextureRegion(&depthDst, 0, 0, 0, &depthSrc, nullptr);
    Transition(*list.Get(), depth.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_DEPTH_WRITE);

    GameDx12NativeFrame12::Recording rec{};
    rec.device = &device;
    rec.list = list.Get();
    rec.color = color.Get();
    rec.depth = depth.Get();
    rec.opaqueColor = copy.Get();
    rec.rtv = rtv;
    rec.dsv = dsv;
    rec.readOnlyDsv = readOnlyDsv;
    const auto activeViews = gamewater12::PublishSectionViews(rec, *heap.Get(), stride,
        ActiveWater, *normal.Get(), DXGI_FORMAT_R32G32B32A32_FLOAT);
    auto staleRec = rec;
    staleRec.opaqueColor = stale.Get();
    const auto staleViews = gamewater12::PublishSectionViews(staleRec, *heap.Get(), stride,
        StaleWater, *normal.Get(), DXGI_FORMAT_R32G32B32A32_FLOAT);
    list->ClearRenderTargetView(rtv, colorClear.Color, 0, nullptr);
    list->OMSetRenderTargets(0, nullptr, FALSE, nullptr);
    Transition(*list.Get(), color.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE);
    Transition(*list.Get(), stale.Get(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_DEST);
    list->CopyResource(stale.Get(), color.Get());
    Transition(*list.Get(), stale.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    Transition(*list.Get(), color.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
    list->OMSetRenderTargets(1, &rtv, FALSE, &dsv);
    const D3D12_VIEWPORT viewport{0, 0, Size, Size, 0, 1};
    const D3D12_RECT scissors{4, 4, 28, 28};
    list->RSSetViewports(1, &viewport);
    list->RSSetScissorRects(1, &scissors);
    const auto bindFrame = [&]
    {
        list->SetGraphicsRootSignature(&root);
        ID3D12DescriptorHeap* heaps[] = {heap.Get()};
        list->SetDescriptorHeaps(1, heaps);
        const auto cb = upload->GetGPUVirtualAddress();
        list->SetGraphicsRootConstantBufferView(0, cb);
        list->SetGraphicsRoot32BitConstants(3, 16, Identity.data(), 0);
        list->SetGraphicsRootShaderResourceView(4, cb + 1024);
        list->SetGraphicsRootDescriptorTable(6, gpu(Sun));
        list->SetGraphicsRootDescriptorTable(gamewater12::SceneWaterTable, gpu(NullWater));
        list->SetGraphicsRootDescriptorTable(gamewater12::SceneRainTable, gpu(WaterSurface));
        gamewater12::BindEnvironment(*list.Get(), *heap.Get(), stride, {}, 0.0f, 0.0f, NullWaterCube);
        list->SetGraphicsRoot32BitConstant(kShadowLayerRoot, 0, 0);
        list->SetGraphicsRootDescriptorTable(kLocalShadowSrvRoot, gpu(Local));
        list->SetGraphicsRootDescriptorTable(kHemiSrvRoot, gpu(Hemi));
        list->SetGraphicsRootDescriptorTable(kTerrainSrvRoot, gpu(Terrain));
        list->SetGraphicsRoot32BitConstant(kTerrainScaleRoot, 0, 0);
        for (UINT i : {kLocalLightBufferRoot, kLocalProjectionBufferRoot, kClusterGridRoot, kClusterIndicesRoot})
            list->SetGraphicsRootShaderResourceView(i, cb + 1024);
        if (pages)
            list->SetGraphicsRootShaderResourceView(kLocalPageShapesRoot, cb + 1024);
        const D3D12_VERTEX_BUFFER_VIEW vb{cb + 2048, sizeof(vertices), sizeof(Vertex)};
        list->IASetVertexBuffers(0, 1, &vb);
        list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    };
    bindFrame();

    gamestockforward12::Pipelines stock;
    gamestockforward12::PipelineKey glassKey{};
    glassKey.family = beforeWater ? gamestockforward12::Family::DynamicGlass : gamestockforward12::Family::StaticGlass;
    glassKey.cull = D3D12_CULL_MODE_NONE;
    glassKey.srcAlpha = mutation == Mutation::WrongBlend ? D3D12_BLEND_ONE : D3D12_BLEND_SRC_ALPHA;
    glassKey.dstAlpha = D3D12_BLEND_INV_SRC_ALPHA;
    gamestockforward12::Draw pane{};
    Require(stock.Resolve(device, glassKey, beforeWater ? kAuxInputLayout : kStaticInputLayouts[0], pane.binding));
    pane.textures = {GlassBase, GlassEnv};
    pane.textureCount = 2;
    const auto vb = upload->GetGPUVirtualAddress();
    pane.vb = beforeWater ?
        D3D12_VERTEX_BUFFER_VIEW{vb + 2432, sizeof(glassSkinned), sizeof(glassSkinned[0])} :
        D3D12_VERTEX_BUFFER_VIEW{vb + 2240, sizeof(glassVertices), sizeof(glassVertices[0])};
    pane.ib = {vb + 2816, sizeof(indices), DXGI_FORMAT_R16_UINT};
    pane.indexCount = std::size(indices);
    pane.poseBuffer = beforeWater ? vb + 2688 : 0;
    gamestockforward12::Constants glassFrame{};
    glassFrame.viewProjection = Identity;
    glassFrame.camera = {0, 0, -8, 1};
    glassFrame.ambient = {.5f, .5f, .5f, 0};
    glassFrame.fogPlane[3] = mutation == Mutation::NoFog ? 1.0f : GlassVisibility;
    glassFrame.fogColor = {GlassFog[0] / 255.0f, GlassFog[1] / 255.0f, GlassFog[2] / 255.0f, 0};

    using namespace gameorder12;
    const auto selected = [](uint32_t id, uint64_t ordinal, Phase phase, uint32_t pass)
    {
        Draw result{};
        result.levelVisualId = id;
        result.ordinal = ordinal;
        result.phase = phase;
        result.squaredDistance = 16;
        result.priorityGroup = 1;
        result.pass = pass;
        result.part = pass;
        result.placement = Identity;
        return result;
    };
    std::vector source{
        SelectedSurface{selected(51, 1, Phase::ForwardStatic, 101),
            Surface::Water, "water\\water_water"},
        SelectedSurface{selected(52, mutation == Mutation::StrictTie ? 6 : 4, Phase::ForwardStrict, 102),
            Surface::Glass, "glass\\pane"}};
    std::vector native{
        NativeSurface{52, Surface::Glass, "glass\\pane", GlassBase, Identity},
        NativeSurface{51, Surface::Water, "water\\water_water", WaterBase, Identity}};
    if (beforeWater)
    {
        source.push_back({selected(53, 3, Phase::ForwardStatic, 101), Surface::Water, "water\\water_water"});
        native.push_back({53, Surface::Water, "water\\water_water", WaterBase, Identity});
        auto& selectedGlass = source[1];
        selectedGlass.draw.objectId = 1926;
        selectedGlass.draw.instance = 9;
        selectedGlass.draw.levelVisualId = UINT32_MAX;
        selectedGlass.dynamic = SelectedDynamicSurface{58, 0, {0, {0, 3, 3}}};
        auto& nativeGlass = native[0];
        nativeGlass.visualId = UINT32_MAX;
        nativeGlass.dynamic = NativeDynamicSurface{Key(selectedGlass), {}, 3, 3};
    }
    const std::array particles{
        // Синтетическая ordinary static подача проверяет новый copy между двумя водными секциями.
        ParticleRange{selected(UINT32_MAX, 2, beforeWater ? Phase::ForwardStatic : Phase::ForwardDynamic, 201), 0, 1},
        ParticleRange{selected(UINT32_MAX, 5, Phase::ForwardStrict, 202), 1, 1}};
    Snapshot snapshot;
    snapshot.session = snapshot.epoch = snapshot.frame = 1;
    snapshot.mode = CaptureMode::Submitted;
    constexpr WorldSoftSurface soft{{1,0,0,1},{0,0,0,1}};
    RenderInput input;
    input.inventory.session = input.inventory.epoch = input.inventory.frame = 1;
    if (!surfaceOnly)
    {
        input.worldSoft = soft;
        input.inventory.names = {"particle_atlas"};
    }
    auto& submitted = input.submitted.emplace();
    submitted.frame = {1, 1, 1, 1, Domain::World, Identity};
    submitted.surfaces.assign(source.begin(), source.end());
    const gamepass12::Sampler sampler;
    const Pixel particleColors[]{Red, Blue};
    const auto particleRanges = surfaceOnly ? std::span<const ParticleRange>{} :
        std::span<const ParticleRange>(particles);
    for (const auto& range : particleRanges)
    {
        const uint32_t emitter = static_cast<uint32_t>(snapshot.emitters.size());
        const auto& rgba = particleColors[emitter];
        const uint32_t argb = uint32_t(rgba[3]) << 24 | uint32_t(rgba[0]) << 16 | uint32_t(rgba[1]) << 8 | rgba[2];
        snapshot.emitters.push_back({"effect", "particle", "particle_atlas", 0, Cull::None, emitter, 1});
        snapshot.quads.push_back({gameparticle12::Vertex{-1, 1, .01f, argb, 0, 0}, {1, 1, .01f, argb, 1, 0},
                                  {-1, -1, .01f, argb, 0, 1}, {1, -1, .01f, argb, 1, 1}});
        const bool strict = range.draw.phase == Phase::ForwardStrict;
        const ClassicMaterialSource material{1, 1, false, strict};
        input.inventory.bindings.push_back({material, 0});
        input.keys.push_back({"particle", "particle_atlas", 1, 1, Cull::None, false, strict, sampler});
        submitted.particles.push_back({range.draw, material, sampler});
    }
    const std::array<uint8_t, 2> valid{1, 1};
    Check(BuildPackets(snapshot, 1, 1, std::span<const uint8_t>(valid).first(particleRanges.size()), input.geometry),
        "production particle packets");
    const TextureBinding texture{Residency::Ready, ParticleBase, 21, DXGI_FORMAT_R8G8B8A8_UNORM};
    const LiveTextureBindings live{&texture, [](const void* context, uint32_t descriptor) noexcept
    {
        const auto& value = *static_cast<const TextureBinding*>(context);
        return value.descriptor == descriptor ? value : TextureBinding{};
    }};
    Renderer renderer;
    if (!surfaceOnly)
        Require(renderer.Initialize(device, DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_D32_FLOAT, true));
    RenderFrame prepared;
    Require(renderer.Prepare(device, beforeWater ? 1u : 0u, 1, input,
        std::span(&texture, surfaceOnly ? 0u : 1u), prepared));
    Check(prepared.plan.batches.size() == particleRanges.size(), "prepared production particle draw order");
    std::vector<Step> steps;
    const char* rejection = nullptr;
    if (!Build(submitted.surfaces, native, particleRanges, steps, &rejection, StaticMembership::Exact,
        nullptr, prepared.plan.batches.size()))
        throw std::runtime_error(rejection ? rejection : "ordered draw plan refused");
    Check(steps.size() == source.size() + particleRanges.size(), "selected water/glass identity and complete particle coverage");
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT layout{};
    UINT64 readBytes = 0;
    device.GetCopyableFootprints(&desc, 0, 1, 0, &layout, nullptr, nullptr, &readBytes);
    const auto outputStride = (readBytes + 511) & ~UINT64{511};
    const auto readback = Resource(device, D3D12_HEAP_TYPE_READBACK,
        Buffer(outputStride * steps.size()), D3D12_RESOURCE_STATE_COPY_DEST);
    for (size_t i = 0; i < steps.size(); ++i)
    {
        const auto& step = steps[i];
        if (step.particles)
        {
            rec.SetParticleDepthSampling(true);
            const auto result = renderer.Record(*list.Get(), prepared, false, *heap.Get(), stride, live,
                Identity.data(), .5f, &soft, ParticleDepth, step.first, step.count);
            Check(result.draws == 1 && result.quads == 1, "production particle step recorded");
            rec.SetParticleDepthSampling(false);
            bindFrame();
        }
        else if (step.first == WaterBase)
        {
            gamewater12::BeginSection(rec, mutation == Mutation::EarlyCopy && step.draw.levelVisualId == 53 ?
                staleViews : activeViews);
            list->SetPipelineState(&water);
            list->SetGraphicsRootDescriptorTable(1, gpu(mutation == Mutation::BaseTexture ? GlassBase : WaterBase));
            const uint32_t materialConstants[]{1u | 8u | 128u, step.draw.levelVisualId, 0, 0};
            const uint32_t geometry[]{0, 0, 1u, 0};
            list->SetGraphicsRoot32BitConstants(2, 4, materialConstants, 0);
            list->SetGraphicsRoot32BitConstants(5, 4, geometry, 0);
            list->DrawInstanced(3, 1, 0, 0);
            gamewater12::EndSection(rec, gpu(NullWater));
        }
        else if (mutation != Mutation::NoGlass)
        {
            Check(gamestockforward12::Record(*list.Get(), pane, glassFrame, gpu(0), stride),
                "production glass recording");
            bindFrame();
        }
        // Сохраняем полный снимок после каждого шага, не меняя scissor.
        list->OMSetRenderTargets(0, nullptr, FALSE, nullptr);
        Transition(*list.Get(), color.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE);
        D3D12_TEXTURE_COPY_LOCATION from{}, to{};
        from.pResource = color.Get();
        from.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        to.pResource = readback.Get();
        to.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        to.PlacedFootprint = layout;
        to.PlacedFootprint.Offset += outputStride * i;
        list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
        Transition(*list.Get(), color.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
        list->OMSetRenderTargets(1, &rtv, FALSE, &dsv);
    }
    Require(list->Close());
    Msg("execute: %s steps=%zu", output, steps.size());
    ID3D12CommandList* lists[]{list.Get()};
    queue->ExecuteCommandLists(1, lists);
    const auto signal = queue->Signal(fence.Get(), 1);
    const auto wait = SUCCEEDED(signal) ? fence->SetEventOnCompletion(1, nullptr) : signal;
    if (FAILED(wait) || fence->GetCompletedValue() != 1 || FAILED(device.GetDeviceRemovedReason()))
    {
        renderer.Quarantine();
        Msg("isolated queue did not confirm completion, signal=%08lx wait=%08lx", signal, wait);
        std::fflush(stdout);
        // Не запускаем деструкторы ресурсов, если судьба отправленного списка неизвестна.
        std::quick_exit(3);
    }
    Msg("fence complete: %s", output);
    std::ofstream raw(output, std::ios::binary);
    Check(raw.good(), "readback output");
    Require(readback->Map(0, nullptr, &mapped));
    const auto* data = static_cast<const uint8_t*>(mapped);
    const auto pixel = [&](size_t step, UINT x, UINT y)
    {
        Pixel p;
        std::memcpy(p.data(), data + outputStride * step + y * layout.Footprint.RowPitch + x * 4, p.size());
        return p;
    };
    FrameSample result;
    for (size_t i = 0; i < steps.size(); ++i)
    {
        result.steps.push_back(pixel(i, 12, 14));
        for (UINT y = 0; y < Size; ++y)
            raw.write(reinterpret_cast<const char*>(data + outputStride * i + y * layout.Footprint.RowPitch), Size * 4);
    }
    result.cut = pixel(steps.size() - 1, 1, 14);
    result.blocked = pixel(steps.size() - 1, 26, 14);
    readback->Unmap(0, &noReads);
    raw.flush();
    Check(raw.good(), "readback write");
    return result;
}

bool Matches(const Pixel& lhs, const Pixel& rhs)
{
    for (size_t i = 0; i < lhs.size(); ++i)
        if (std::abs(int(lhs[i]) - rhs[i]) > 3)
            return false;
    return true;
}
}

bool DrawWorldOrder(ID3D12Device& device, ID3D12RootSignature& root, ID3D12PipelineState& water, bool pages)
{
    using namespace worldorder;
    for (bool before : {false, true})
    {
        const auto output = before ? "particle-before-water.rgba" : "particle-after-water.rgba";
        const auto sample = Record(device, root, water, pages, before, Mutation::None, output);
        std::vector<Pixel> expected{WaterReference(Background)};
        expected.push_back(Blend(expected.back(), Red));
        if (before)
            expected.push_back(WaterReference(expected.back()));
        expected.push_back(GlassReference(expected.back()));
        expected.push_back(Blend(expected.back(), Blue));
        for (size_t i = 0; i < expected.size(); ++i)
        {
            const auto actual = sample.steps[i], ref = expected[i];
            Msg("before_water=%d step=%zu rgba=%u,%u,%u,%u expected=%u,%u,%u,%u", before, i,
                actual[0], actual[1], actual[2], actual[3], ref[0], ref[1], ref[2], ref[3]);
            Check(Matches(actual, ref), "production shader composition oracle");
        }
        Check(sample.cut == Background && sample.blocked == Background, "original scissor and D32 after interleave");
    }
    const auto surfaceOnly = Record(device, root, water, pages, false, Mutation::SurfaceOnly, "glass-no-particles.rgba");
    Check(Matches(surfaceOnly.steps.back(), GlassReference(WaterReference(Background))),
        "Glass Forward with no prepared particles");
    Msg("PASS production glass without soft-particle preparation");
    const auto copyMutated = Record(device, root, water, pages, true, Mutation::EarlyCopy, "stale-copy.rgba");
    auto stale = WaterReference(Background);
    const auto afterParticle = Blend(stale, Red);
    stale[3] = afterParticle[3];
    Check(Matches(copyMutated.steps[2], stale) &&
        !Matches(copyMutated.steps[2], WaterReference(afterParticle)), "stale color copy control");
    Msg("PASS stale-current-color mutation rejected by composition oracle");
    const auto wrongBase = Record(device, root, water, pages, false, Mutation::BaseTexture, "wrong-base.rgba");
    Check(!Matches(wrongBase.steps[0], WaterReference(Background)), "wrong base SRV control");
    Msg("PASS wrong base SRV mutation rejected by composition oracle");
    const auto wrongTie = Record(device, root, water, pages, false, Mutation::StrictTie, "wrong-strict-order.rgba");
    const auto afterRed = Blend(WaterReference(Background), Red);
    const auto correctGlass = GlassReference(afterRed);
    Check(Matches(wrongTie.steps.back(), GlassReference(Blend(afterRed, Blue))) &&
        !Matches(wrongTie.steps.back(), Blend(correctGlass, Blue)), "wrong strict tie order control");
    Msg("PASS strict tie order mutation rejected by composition oracle");

    enum { GlassStep = 2 };
    for (const auto& [mutation, label, reference] : {
        std::tuple{Mutation::NoCube, "glass-no-cube.rgba", GlassReference(afterRed, Glass, {})},
        std::tuple{Mutation::WrongReflection, "glass-reflected-wrong-face.rgba", GlassReference(afterRed, Glass, GlassFrontFace)},
        std::tuple{Mutation::HighAlpha, "glass-wrong-base-alpha.rgba", GlassReference(afterRed, GlassHighAlpha)},
        std::tuple{Mutation::NoFog, "glass-no-fog.rgba", GlassReference(afterRed, Glass, GlassBackFace, 1.0)},
        std::tuple{Mutation::NoGlass, "glass-missing-color.rgba", afterRed}})
    {
        const auto read = Record(device, root, water, pages, false, mutation, label).steps[GlassStep];
        Check(Matches(read, reference) && !Matches(read, correctGlass), label);
        Msg("PASS glass negative control %s", label);
    }
    const auto wrongBlend = Record(device, root, water, pages, false, Mutation::WrongBlend, "glass-wrong-blend.rgba");
    const auto& wrong = wrongBlend.steps[GlassStep];
    Check(!Matches(wrong, correctGlass) && std::equal(wrong.begin(), wrong.begin() + 3, correctGlass.begin(),
        [](uint8_t a, uint8_t b) { return std::abs(int(a) - b) <= 3; }), "glass wrong alpha blend control");
    Msg("PASS glass negative control glass-wrong-blend.rgba");
    return true;
}
