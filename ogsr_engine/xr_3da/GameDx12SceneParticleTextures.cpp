#include "GameDx12StaticScene.h"
#include "GameDx12TextureUpload.h"
#include <unordered_set>

#ifdef OGSR_ENABLE_EXPERIMENTAL_DX12_GAME_BRIDGE
extern void Msg(const char* format, ...);

namespace
{
using gameparticle12::Residency;
constexpr uint32_t missingTexture = UINT32_MAX;
constexpr uint32_t unsupportedTexture = UINT32_MAX - 1;

Residency Unavailable(uint32_t index) noexcept
{
    if (index == missingTexture) return Residency::Missing;
    return Residency::Unsupported;
}

D3D12_RESOURCE_DESC UploadBuffer(uint64_t bytes) noexcept
{
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width = bytes;
    desc.Height = desc.DepthOrArraySize = desc.MipLevels = 1;
    desc.SampleDesc.Count = 1;
    desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    return desc;
}
}

gameparticle12::TextureBinding GameDx12StaticScene12::ParticleTextureBinding(uint32_t descriptor) const noexcept
{
    using namespace gameparticle12;
    if (m_gpuUnknown || !descriptor || descriptor > m_textures.size())
        return {};
    const auto& entry = m_textures[descriptor - 1];
    if (!entry.image)
        return {};
    return {Residency::Ready, descriptor, entry.particleVersion ? entry.particleVersion : descriptor, entry.srvFormat};
}

const char* GameDx12StaticScene12::BindStockTexture(const std::string& name, bool cube, uint32_t& descriptor) const
{
    const auto found = m_textureKeys.find(name);
    if (found == m_textureKeys.end())
        return "stock_texture_pending";
    const auto index = found->second;
    if (index == missingTexture)
        return "stock_texture_missing";
    if (index == unsupportedTexture)
        return "stock_texture_unsupported";
    if (index >= m_textures.size())
        return "stock_texture_identity";
    const auto& texture = m_textures[index];
    if (!texture.image || texture.sceneKey != name || texture.image->GetDesc().DepthOrArraySize != (cube ? 6 : 1))
        return "stock_texture_identity";
    descriptor = texture.hudRawDescriptor ? texture.hudRawDescriptor : index + 1;
    return nullptr;
}

gameparticle12::LiveTextureBindings GameDx12StaticScene12::LiveParticleTextures() const noexcept
{
    return {this, [](const void* owner, uint32_t descriptor) noexcept
        { return static_cast<const GameDx12StaticScene12*>(owner)->ParticleTextureBinding(descriptor); }};
}

HRESULT GameDx12StaticScene12::PrepareParticles(const GameDx12NativeFrame12::Recording& recording,
    IDXGIAdapter3* adapter, const gameparticle12::RenderInput& input, uint32_t capacity,
    uint64_t uploadBudget, gameparticle12::RenderFrame& frame, gameparticle12::RenderFrame* hudFrame,
    std::span<const gamedistortion12::Draw> distortion, const gameaux12::Frame* hudMaterials,
    std::span<const std::string> postprocessTextures)
{
    using namespace gameparticle12;
    static_assert(Renderer::SlotCount == GameDx12NativeFrame12::kFrameCount);
    const auto& inventory = input.inventory;
    const auto* hud = hudFrame && input.hud && !input.hud->geometry.packets.empty() ? &*input.hud : nullptr;
    if (!recording.device || !recording.list || recording.slot >= m_particleTransfers.size() ||
        m_gpuUnknown || !m_textureHeap || !m_textureDescriptorSize || inventory.session != LevelSession() ||
        inventory.epoch != LevelEpoch() ||
        (hud && (!input.worldSoft || hud->inventory.session != inventory.session ||
            hud->inventory.epoch != inventory.epoch || hud->inventory.frame != inventory.frame)))
        return E_INVALIDARG;

    auto& device = *recording.device;
    auto& transfer = m_particleTransfers[recording.slot];
    for (size_t index = transfer.first; index < transfer.end; ++index)
        m_textures[index].upload.Reset();
    transfer = {};

    const auto heapDesc = m_textureHeap->GetDesc();
    if (heapDesc.NumDescriptors <= 1 || heapDesc.Type != D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV ||
        !(heapDesc.Flags & D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE))
        return E_NOTIMPL;
    if (m_particleBindingTierDevice != &device)
    {
        D3D12_FEATURE_DATA_D3D12_OPTIONS features{};
        if (FAILED(device.CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS, &features, sizeof(features))) ||
            features.ResourceBindingTier < D3D12_RESOURCE_BINDING_TIER_1)
            return E_NOTIMPL;
        m_particleBindingTierDevice = &device;
    }
    capacity = (std::min)(capacity, heapDesc.NumDescriptors - 1);
    const size_t worldCount = inventory.names.size();
    const size_t hudCount = hud ? hud->inventory.names.size() : 0;
    auto& stockNames = m_particleStockNamesScratch;
    auto& seen = m_particleSeenNamesScratch;
    auto& bindings = m_particleBindingsScratch;
    struct ScratchGuard
    {
        std::vector<const std::string*>& stockNames;
        std::unordered_set<std::string_view>& seen;
        std::vector<TextureBinding>& bindings;
        ~ScratchGuard()
        {
            stockNames.clear();
            seen.clear();
            bindings.clear();
        }
    } scratchGuard{stockNames, seen, bindings};
    stockNames.clear();
    seen.clear();
    const auto add = [&](const std::string& name)
    {
        if (!name.empty() && !m_textureKeys.contains(name) && seen.insert(name).second)
            stockNames.push_back(&name);
    };
    if ((input.submitted && !input.submitted->stockPasses.empty()) || !distortion.empty() || hudMaterials)
    {
        // Не менять порядок заявок: поверхности идут в порядке обхода R4.
        if (input.submitted)
            for (const auto& surface : input.submitted->surfaces)
            {
                if (surface.surface == gameorder12::Surface::Water)
                    continue;
                const auto pass = input.submitted->stockPasses.find(surface.draw.ordinal);
                if (pass == input.submitted->stockPasses.end())
                    return E_INVALIDARG;
                add(surface.image);
                for (const auto& name : pass->second.lightmapHemiEnv)
                    add(name);
            }
        for (const auto& writer : distortion)
            add(writer.texture);
        if (hudMaterials)
        {
            for (const auto& part : hudMaterials->hudMaterials)
            {
                add(part.source.bump);
                add(part.source.bumpX);
            }
            for (const auto& cube : hudMaterials->hudEnvironment.cubes)
                add(cube);
        }
    }

    for (const auto& texture : postprocessTextures)
        add(texture);

    bindings.assign(worldCount + hudCount + stockNames.size(), TextureBinding{});
    if (input.geometry.packets.empty() && !hud && stockNames.empty())
        return m_particleRenderer.Prepare(device, recording.slot, Generation(), input, bindings, frame);

    HRESULT hr = S_OK;
    if (!input.geometry.packets.empty() || hud)
    {
        hr = m_particleRenderer.Initialize(device, recording.ColorFormat(), DXGI_FORMAT_D32_FLOAT, input.worldSoft.has_value());
        if (FAILED(hr))
            return hr;
    }

    m_particleUploadSlot = recording.slot;
    transfer.first = transfer.end = m_textures.size();
    if (!recording.StageParticleUploads({this, [](void* owner, auto outcome) noexcept
        { static_cast<GameDx12StaticScene12*>(owner)->CompleteParticleUploads(outcome); }}))
        return E_UNEXPECTED;

    DXGI_QUERY_VIDEO_MEMORY_INFO budget{};
    uint64_t residentAvailable = UINT64_MAX;
    if (adapter && SUCCEEDED(adapter->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &budget)))
        residentAvailable = budget.Budget - (std::min)(budget.Budget, budget.CurrentUsage);
    const D3D12_HEAP_PROPERTIES gpu{D3D12_HEAP_TYPE_DEFAULT};
    const D3D12_HEAP_PROPERTIES cpu{D3D12_HEAP_TYPE_UPLOAD};
    const D3D12_RANGE noRead{};
    const auto cpuStart = m_textureHeap->GetCPUDescriptorHandleForHeapStart();
    uint64_t uploadBytes = 0, requestedBytes = 0;
    uint32_t hits = 0, misses = 0, uploads = 0, missing = 0, unsupported = 0, pending = 0;
    uint32_t allocationRetries = 0, readRetries = 0;
    // Квота чтений ограничивает работу владельца за кадр. Промахи за
    // её пределами остаются в очереди исходного порядка на следующий кадр.
    constexpr uint32_t readsPerFrame = 16;
    uint32_t reads = 0;
    for (size_t i = 0; i < bindings.size(); ++i)
    {
        const std::string& name = i < worldCount ? inventory.names[i] : i < worldCount + hudCount ?
            hud->inventory.names[i - worldCount] : *stockNames[i - worldCount - hudCount];
        const bool cube = std::string_view(name).starts_with("@cube:");
        auto& binding = bindings[i];
        const auto existing = m_textureKeys.find(name);
        if (existing != m_textureKeys.end())
        {
            ++hits;
            const auto index = existing->second;
            if (index < m_textures.size() && index < capacity && m_textures[index].image)
                binding = ParticleTextureBinding(index + 1);
            else
                binding.state = Unavailable(index);
            continue;
        }
        ++misses;
        // Сохраняем общий диапазон сцены. Лимит временной записи освобождается
        // на следующем слоте и не ограничивает число текстур уровня.
        if (m_textures.size() >= capacity || uploadBytes >= uploadBudget || !residentAvailable || reads == readsPerFrame)
        {
            binding.state = Residency::Pending;
            continue;
        }
        std::vector<GameDx12SceneTexture12> sources;
        GameDx12TextureReadStats12 read{};
        ++reads;
        GameDx12J2ABatch_ReadTextureNames({cube ? name.substr(6) : name}, sources, read, UINT64_MAX, cube);
        if (sources.size() != 1 || sources[0].dds.data.empty())
        {
            if (read.retryable || (!read.missing && !read.unsupported))
            {
                ++readRetries;
                binding.state = Residency::Pending;
                continue;
            }
            const auto index = read.unsupported ? unsupportedTexture : missingTexture;
            m_textureKeys.emplace(name, index);
            binding.state = Unavailable(index);
            continue;
        }
        const auto& source = sources[0];
        gametexture12::UploadLayout layout;
        if (source.dds.arraySize != (cube ? 6u : 1u) || !gametexture12::Layout(device, source.dds, layout))
        {
            m_textureKeys.emplace(name, unsupportedTexture);
            binding.state = Residency::Unsupported;
            continue;
        }
        const auto allocation = device.GetResourceAllocationInfo(0, 1, &layout.image);
        if (allocation.SizeInBytes == UINT64_MAX)
        {
            m_textureKeys.emplace(name, unsupportedTexture);
            binding.state = Residency::Unsupported;
            continue;
        }
        if (layout.bytes > uploadBudget - uploadBytes || allocation.SizeInBytes > residentAvailable)
        {
            binding.state = Residency::Pending;
            continue;
        }

        TextureGpu12 texture;
        texture.alphaTest = source.alphaTest;
        texture.footprintBytes = layout.bytes;
        texture.srvFormat = cube ? source.dds.format : layout.srgb;
        texture.sceneKey = name;
        if (m_nextParticleTextureVersion == UINT64_MAX ||
            allocation.SizeInBytes > UINT64_MAX - m_particleResidentBytes)
            return E_UNEXPECTED;
        const auto uploadDesc = UploadBuffer(layout.bytes);
        void* mapped = nullptr;
        hr = device.CreateCommittedResource(&gpu, D3D12_HEAP_FLAG_NONE, &layout.image,
            D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(texture.image.GetAddressOf()));
        if (SUCCEEDED(hr))
            hr = device.CreateCommittedResource(&cpu, D3D12_HEAP_FLAG_NONE, &uploadDesc,
                D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(texture.upload.GetAddressOf()));
        if (SUCCEEDED(hr))
            hr = texture.upload->Map(0, &noRead, &mapped);
        if (hr == E_OUTOFMEMORY)
        {
            ++allocationRetries;
            binding.state = Residency::Pending;
            continue;
        }
        if (FAILED(hr))
            return hr;
        texture.particleVersion = m_nextParticleTextureVersion++;
        const auto index = static_cast<uint32_t>(m_textures.size());
        m_textures.push_back(std::move(texture));
        ++transfer.end;
        transfer.resident += allocation.SizeInBytes;
        m_particleResidentBytes += allocation.SizeInBytes;
        m_textureKeys.emplace(name, index);
        auto& resource = m_textures.back();
        const bool recorded = gametexture12::RecordUpload(*recording.list, *resource.image.Get(),
            *resource.upload.Get(), mapped, 0, source.dds, layout);
        resource.upload->Unmap(0, nullptr);
        if (!recorded) return E_INVALIDARG;
        auto view = gametexture12::Srv(resource.srvFormat, source.dds.mipCount);
        if (cube)
        {
            view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBE;
            view.TextureCube = {0, source.dds.mipCount, 0};
        }
        device.CreateShaderResourceView(resource.image.Get(), &view,
            {cpuStart.ptr + static_cast<SIZE_T>(index + 1) * m_textureDescriptorSize});
        if (!cube && source.dds.format != layout.srgb)
        {
            resource.hudRawDescriptor = RawSceneTextureDescriptor(index);
            resource.hudRawFormat = source.dds.format;
            const auto raw = gametexture12::Srv(source.dds.format, source.dds.mipCount);
            device.CreateShaderResourceView(resource.image.Get(), &raw,
                {cpuStart.ptr + static_cast<SIZE_T>(resource.hudRawDescriptor) * m_textureDescriptorSize});
        }
        uploadBytes += layout.bytes;
        if (residentAvailable != UINT64_MAX)
            residentAvailable -= allocation.SizeInBytes;
        requestedBytes += allocation.SizeInBytes;
        ++uploads;
        // Копия записана до первого потребителя на той же direct queue.
        binding = ParticleTextureBinding(index + 1);
    }
    for (const auto& binding : bindings)
    {
        missing += binding.state == Residency::Missing;
        unsupported += binding.state == Residency::Unsupported;
        pending += binding.state == Residency::Pending;
    }
    const std::span<const TextureBinding> views(bindings);
    hr = m_particleRenderer.Prepare(device, recording.slot, Generation(), input, views.first(worldCount), frame);
    if (SUCCEEDED(hr) && hud)
        hr = m_particleRenderer.PrepareHud(device, recording.slot, Generation(), *hud, views.subspan(worldCount, hudCount), *hudFrame);
    if (uploads || pending || inventory.frame % 120 == 0)
        Msg("ph_dx12_particles: frame=%llu slot=%u hit=%u miss=%u reads=%u uploads=%u missing=%u unsupported=%u "
            "pending=%u read_retry=%u alloc_retry=%u descriptors=%zu/%u upload_bytes=%llu allocated_bytes=%llu resident_bytes=%llu "
            "geometry_high_water=%llu slot_wait_ms=%.4f",
            static_cast<unsigned long long>(inventory.frame), recording.slot, hits, misses, reads, uploads, missing,
            unsupported, pending, readRetries, allocationRetries, m_textures.size(), capacity,
            static_cast<unsigned long long>(uploadBytes),
            static_cast<unsigned long long>(requestedBytes), static_cast<unsigned long long>(m_particleResidentBytes),
            static_cast<unsigned long long>(m_particleRenderer.GeometryCapacity(recording.slot)), recording.slotFenceWaitMs);
    return hr;
}

HRESULT GameDx12StaticScene12::RecordHudParticles(const GameDx12NativeFrame12::Recording& recording,
    const gameparticle12::RenderInput& input, const gameparticle12::RenderFrame& hudFrame,
    uint32_t firstDepthDescriptor, gameparticle12::RecordedParticles& recorded)
{
    recorded = {};
    if (hudFrame.plan.batches.empty())
        return S_FALSE;
    if (!input.hud || !input.worldSoft || !recording.device || !recording.list || !m_textureHeap ||
        !firstDepthDescriptor || firstDepthDescriptor >= m_screenDescriptorFirst ||
        m_screenDescriptorFirst - firstDepthDescriptor < 2)
        return E_INVALIDARG;
    auto* hudDepth = recording.BeginHudParticleDepth();
    if (!hudDepth)
        return E_UNEXPECTED;
    // Два SRV текущего слота остаются валидны до fence NativeFrame.
    auto cpu = m_textureHeap->GetCPUDescriptorHandleForHeapStart();
    cpu.ptr += static_cast<SIZE_T>(firstDepthDescriptor) * m_textureDescriptorSize;
    D3D12_SHADER_RESOURCE_VIEW_DESC view{};
    view.Format = DXGI_FORMAT_R32_FLOAT;
    view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    view.Texture2D.MipLevels = 1;
    recording.device->CreateShaderResourceView(recording.depth, &view, cpu);
    cpu.ptr += m_textureDescriptorSize;
    recording.device->CreateShaderResourceView(hudDepth, &view, cpu);
    recorded = m_particleRenderer.Record(*recording.list, hudFrame, false, *m_textureHeap.Get(),
        m_textureDescriptorSize, LiveParticleTextures(), nullptr, 0.0f, &*input.worldSoft,
        firstDepthDescriptor, 0, SIZE_MAX, &input.hud->submitted.view);
    recording.EndHudParticleDepth();
    if (hudFrame.plan.frame % 120 == 0)
        Msg("ph_dx12_particles: domain=hud frame=%llu recorded_draws=%u recorded_quads=%u",
            static_cast<unsigned long long>(hudFrame.plan.frame), recorded.draws, recorded.quads);
    return S_OK;
}

void GameDx12StaticScene12::CompleteParticleUploads(GameDx12NativeFrame12::ParticleUploadOutcome outcome) noexcept
{
    using Outcome = GameDx12NativeFrame12::ParticleUploadOutcome;
    auto& transfer = m_particleTransfers[m_particleUploadSlot];
    if (outcome == Outcome::Unknown)
    {
        m_gpuUnknown = true;
        return;
    }
    if (outcome == Outcome::Cancelled)
    {
        for (auto it = m_textureKeys.begin(); it != m_textureKeys.end();)
            if (!it->first.starts_with('\n') && it->second >= transfer.first && it->second < transfer.end)
                it = m_textureKeys.erase(it);
            else
                ++it;
        m_textures.resize(transfer.first);
        m_particleResidentBytes -= transfer.resident;
        transfer = {};
    }
}
#endif
