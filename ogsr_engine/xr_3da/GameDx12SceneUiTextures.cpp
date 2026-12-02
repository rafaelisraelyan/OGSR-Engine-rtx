#include "stdafx.h"

#ifdef OGSR_ENABLE_EXPERIMENTAL_DX12_GAME_BRIDGE
#include "GameDx12StaticScene.h"
#include "GameDx12J2ABatch.h"
#include "GameDx12TextureUpload.h"

gameui12::Image GameDx12StaticScene12::ScreenTexture(const GameDx12NativeFrame12::Recording& recording, const char* name)
{
    if (!name || !*name || *name == '$' || !m_textureHeap || !m_screenDescriptorCount ||
        recording.slot >= m_screenTransfers.size() || recording.slot != m_screenUploadSlot || m_gpuUnknown)
        return {};
    std::string canonical(name);
    for (char& c : canonical)
        if (c >= 'A' && c <= 'Z') c = char(c + ('a' - 'A'));
    auto key = '\n' + canonical;
    const auto image = [this](uint32_t slot) -> gameui12::Image
    {
        if (slot >= m_screenTextures.size())
            return {};
        const auto& resource = m_screenTextures[slot];
        const auto desc = resource.image->GetDesc();
        return {{uint64_t(m_screenDescriptorFirst) + slot, resource.particleVersion},
            static_cast<int32_t>(desc.Width), static_cast<int32_t>(desc.Height)};
    };
    if (const auto found = m_textureKeys.find(key); found != m_textureKeys.end())
        return image(found->second);
    if (m_screenTextures.size() >= m_screenDescriptorCount || m_nextParticleTextureVersion == UINT64_MAX)
    {
        Msg("ph_dx12_ui: texture rejected name='%s' reason=descriptor_pressure", name);
        return {};
    }
    std::vector<GameDx12SceneTexture12> sources;
    GameDx12TextureReadStats12 read{};
    GameDx12J2ABatch_ReadTextureNames({canonical}, sources, read, UINT64_MAX);
    if (sources.size() != 1 || sources[0].dds.data.empty())
    {
        const bool retry = read.retryable || (!read.missing && !read.unsupported);
        if (!retry)
            m_textureKeys.try_emplace(std::move(key), UINT32_MAX);
        Msg("ph_dx12_ui: texture unavailable name='%s' retry=%d", name, retry);
        return {};
    }
    const auto& dds = sources.front().dds;
    gametexture12::UploadLayout layout;
    auto& device = *recording.device;
    if (!gametexture12::Layout(device, dds, layout))
    {
        m_textureKeys.try_emplace(std::move(key), UINT32_MAX);
        Msg("ph_dx12_ui: texture rejected name='%s' reason=layout", name);
        return {};
    }

    TextureGpu12 texture;
    texture.srvFormat = dds.format;
    texture.footprintBytes = layout.bytes;
    D3D12_RESOURCE_DESC staging{};
    staging.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    staging.Width = layout.bytes;
    staging.Height = 1;
    staging.DepthOrArraySize = staging.MipLevels = 1;
    staging.SampleDesc.Count = 1;
    staging.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    const D3D12_HEAP_PROPERTIES gpu{D3D12_HEAP_TYPE_DEFAULT}, cpu{D3D12_HEAP_TYPE_UPLOAD};
    auto hr = device.CreateCommittedResource(&gpu, D3D12_HEAP_FLAG_NONE, &layout.image,
        D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(texture.image.GetAddressOf()));
    if (SUCCEEDED(hr))
        hr = device.CreateCommittedResource(&cpu, D3D12_HEAP_FLAG_NONE, &staging,
            D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(texture.upload.GetAddressOf()));
    auto& transfer = m_screenTransfers[recording.slot];
    if (FAILED(hr))
    {
        Msg("ph_dx12_ui: texture unavailable name='%s' upload_hr=0x%08X", name, static_cast<unsigned>(hr));
        return {};
    }
    const auto index = static_cast<uint32_t>(m_screenTextures.size());
    texture.particleVersion = m_nextParticleTextureVersion++;
    m_screenTextures.push_back(std::move(texture));
    ++transfer.end;
    auto& stored = m_screenTextures.back();
    void* mapped = nullptr;
    const D3D12_RANGE noRead{};
    hr = stored.upload->Map(0, &noRead, &mapped);
    if (SUCCEEDED(hr))
    {
        const bool ok = gametexture12::RecordUpload(*recording.list, *stored.image.Get(),
            *stored.upload.Get(), mapped, 0, dds, layout);
        stored.upload->Unmap(0, nullptr);
        if (!ok)
            hr = E_INVALIDARG;
    }
    if (FAILED(hr))
    {
        --transfer.end;
        m_screenTextures.pop_back();
        Msg("ph_dx12_ui: texture unavailable name='%s' copy_hr=0x%08X", name, static_cast<unsigned>(hr));
        return {};
    }
    // При исключении до Present транзакция уберёт и запись, и staging
    // после подтверждённой отмены списка команд.
    m_textureKeys.try_emplace(std::move(key), index);
    const auto view = gametexture12::Srv(stored.srvFormat, dds.mipCount);
    auto descriptor = m_textureHeap->GetCPUDescriptorHandleForHeapStart();
    descriptor.ptr += static_cast<SIZE_T>(m_screenDescriptorFirst + index) * m_textureDescriptorSize;
    device.CreateShaderResourceView(stored.image.Get(), &view, descriptor);
    return image(index);
}

bool GameDx12StaticScene12::LiveScreenTexture(gameui12::Material handle) const noexcept
{
    if (m_gpuUnknown || !m_textureHeap || !handle.generation || handle.id < m_screenDescriptorFirst)
        return false;
    const auto slot = handle.id - m_screenDescriptorFirst;
    return slot < m_screenTextures.size() && m_screenTextures[slot].image &&
        m_screenTextures[slot].particleVersion == handle.generation;
}

void GameDx12StaticScene12::CompleteScreenUploads(GameDx12NativeFrame12::ParticleUploadOutcome outcome) noexcept
{
    using Outcome = GameDx12NativeFrame12::ParticleUploadOutcome;
    const auto slot = std::exchange(m_screenUploadSlot, UINT32_MAX);
    if (outcome == Outcome::Unknown)
    {
        m_gpuUnknown = true;
        return;
    }
    if (outcome != Outcome::Cancelled)
        return;
    if (slot >= m_screenTransfers.size())
    {
        m_gpuUnknown = true;
        return;
    }
    auto& transfer = m_screenTransfers[slot];
    std::erase_if(m_textureKeys, [&](const auto& entry) {
        return entry.first.starts_with('\n') && entry.second >= transfer.first && entry.second < transfer.end;
    });
    m_screenTextures.resize(transfer.first);
    transfer = {};
}
#endif
