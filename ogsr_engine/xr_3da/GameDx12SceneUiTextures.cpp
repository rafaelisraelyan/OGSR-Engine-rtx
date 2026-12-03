#include "stdafx.h"

#ifdef OGSR_ENABLE_EXPERIMENTAL_DX12_GAME_BRIDGE
#include "GameDx12StaticScene.h"
#include "GameDx12J2ABatch.h"
#include "GameDx12TextureUpload.h"

namespace
{
std::optional<gameui12::ScreenSequence> ReadScreenSource(const char* name)
{
    string_path path;
    using Source = gameui12::ScreenSequence;
    if (FS.exist(path, fsgame::game_textures, name, ".ogm") ||
        FS.exist(path, fsgame::game_textures, name, ".avi"))
        return Source{Source::Kind::Unsupported, 0, false, {}};
    if (!FS.exist(path, fsgame::game_textures, name, ".seq"))
        return Source{};

    const auto close = [](IReader* reader) { FS.r_close(reader); };
    const std::unique_ptr<IReader, decltype(close)> reader(FS.r_open(path), close);
    if (!reader)
        return std::nullopt;
    const auto* const bytes = static_cast<const char*>(reader->begin());
    if (!bytes || reader->length() == 0)
        return Source{Source::Kind::Unsupported, 0, false, {}};
    return gameui12::ParseScreenSequence({bytes, reader->length()});
}
}

HRESULT GameDx12StaticScene12::BeginScreenTextures(const GameDx12NativeFrame12::Recording& recording)
{
    if (!recording.device || !recording.list || recording.slot >= m_screenTransfers.size() || !gameui12::Enabled())
        return E_INVALIDARG;
    const auto result = EnsureSharedTextureHeap(*recording.device,
        game_shadow12::ShadowDescriptors::Supported(*recording.device));
    if (FAILED(result))
        return result;
    const auto staged = recording.StageScreenUploads({this, [](void* owner, auto outcome) noexcept
        { static_cast<GameDx12StaticScene12*>(owner)->CompleteScreenUploads(outcome); }});
    if (staged != S_OK)
        return staged;
    // NativeFrame уже дождался fence этого слота. Буферы OGM остаются
    // привязаны к слоту и переиспользуются при следующем decoded sample.
    m_screenUploadSlot = recording.slot;
    m_screenContinualTime = Device.dwTimeContinual;
    auto& transfer = m_screenTransfers[recording.slot];
    for (size_t i = transfer.first; i < transfer.end; ++i)
        if (m_screenTextures[i].movieSlot == UINT32_MAX)
            m_screenTextures[i].upload.Reset();
    transfer = {m_screenTextures.size(), m_screenTextures.size(), 0};
    return S_OK;
}

gameui12::Image GameDx12StaticScene12::ScreenTexture(const GameDx12NativeFrame12::Recording& recording, const char* name)
{
    if (!name || !*name || *name == '$' || !m_textureHeap || !m_screenDescriptorCount ||
        recording.slot >= m_screenTransfers.size() || recording.slot != m_screenUploadSlot || m_gpuUnknown)
        return {};
    std::string canonical(name);
    for (char& c : canonical)
        c = gameui12::LowerTextureCharacter(c);
    if (!gameui12::ValidVfsTextureName(canonical))
        return {};

    auto source = m_screenSources.find(canonical);
    if (source == m_screenSources.end())
    {
        auto loaded = ReadScreenSource(canonical.c_str());
        if (!loaded)
            return {};
        if (loaded->kind == gameui12::ScreenSequence::Kind::Unsupported)
            Msg("ph_dx12_ui: texture rejected name='%s' reason=invalid_seq_or_missing_live_provider", name);
        source = m_screenSources.emplace(canonical, std::move(*loaded)).first;
    }
    if (source->second.kind == gameui12::ScreenSequence::Kind::Unsupported)
        return {};
    if (source->second.kind == gameui12::ScreenSequence::Kind::Sequence)
    {
        const auto frame = source->second.FrameAt(m_screenContinualTime);
        if (frame.empty())
            return {};
        canonical.assign(frame);
    }

    // Кэшируем каждый DDS по имени кадра. Последовательности с общими кадрами
    // используют тот же descriptor, generation и fence уже существующей загрузки.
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

    ScreenTextureGpu12 texture;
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

gameui12::Image GameDx12StaticScene12::ScreenMovieTexture(const GameDx12NativeFrame12::Recording& recording,
    const char* name, const xrvideo::CpuFrame& frame)
{
    if (!name || !*name || !m_textureHeap || !m_screenDescriptorCount || m_gpuUnknown ||
        recording.slot >= m_screenTransfers.size() || recording.slot != m_screenUploadSlot ||
        !frame.stamp.provider || !frame.stamp.playback || !frame.stamp.frame ||
        !frame.width || !frame.height || frame.width > D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION ||
        frame.height > D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION ||
        !frame.visibleWidth || frame.visibleWidth > frame.width || !frame.visibleHeight || frame.visibleHeight > frame.height ||
        frame.rowPitch != size_t(frame.width) * 4 || frame.bytes.size() != frame.rowPitch * frame.height)
        return {};
    // Пространство ключей отделено от DDS. Индекс SRV закреплён за слотом.
    auto key = "\n\x01" + std::to_string(recording.slot) + ':';
    for (const char* c = name; *c; ++c)
        key += *c >= 'A' && *c <= 'Z' ? char(*c + ('a' - 'A')) : *c;
    const auto found = m_textureKeys.find(key);
    uint32_t index;
    if (found != m_textureKeys.end())
        index = found->second;
    else
    {
        if (m_screenTextures.size() >= m_screenDescriptorCount)
        {
            Msg("ph_dx12_ui: OGM texture rejected name='%s' reason=descriptor_pressure", name);
            return {};
        }
        index = static_cast<uint32_t>(m_screenTextures.size());
        m_screenTextures.emplace_back();
        ++m_screenTransfers[recording.slot].end;
        m_screenTextures.back().movieSlot = recording.slot;
        m_textureKeys.try_emplace(std::move(key), index);
    }

    auto& movie = m_screenTextures[index];
    const auto descriptor = m_screenDescriptorFirst + index;
    const auto image = [&] { return gameui12::Image{{descriptor, movie.particleVersion},
        static_cast<int32_t>(frame.width), static_cast<int32_t>(frame.height)}; };
    if (movie.moviePending.frame)
        return movie.moviePending == frame.stamp ? image() : gameui12::Image{};
    if (movie.movieResident == frame.stamp)
    {
        m_screenMoviePending.push_back(index);
        movie.moviePending = frame.stamp;
        return image();
    }
    if (m_nextParticleTextureVersion == UINT64_MAX)
        return {};

    auto& device = *recording.device;
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    desc.Width = frame.width;
    desc.Height = frame.height;
    desc.DepthOrArraySize = desc.MipLevels = 1;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = 1;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};
    UINT64 stagingBytes = 0;
    device.GetCopyableFootprints(&desc, 0, 1, 0, &footprint, nullptr, nullptr, &stagingBytes);
    if (stagingBytes == 0 || stagingBytes > SIZE_MAX || footprint.Footprint.RowPitch < frame.rowPitch ||
        footprint.Offset > stagingBytes || frame.rowPitch > stagingBytes - footprint.Offset ||
        frame.height - 1 > (stagingBytes - footprint.Offset - frame.rowPitch) / footprint.Footprint.RowPitch)
        return {};
    const auto current = movie.image ? movie.image->GetDesc() : D3D12_RESOURCE_DESC{};
    if (current.Width != desc.Width || current.Height != desc.Height)
    {
        D3D12_RESOURCE_DESC staging{};
        staging.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        staging.Width = stagingBytes;
        staging.Height = 1;
        staging.DepthOrArraySize = staging.MipLevels = 1;
        staging.SampleDesc.Count = 1;
        staging.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        const D3D12_HEAP_PROPERTIES gpu{D3D12_HEAP_TYPE_DEFAULT}, cpu{D3D12_HEAP_TYPE_UPLOAD};
        ComPtr<ID3D12Resource> texture, upload;
        auto hr = device.CreateCommittedResource(&gpu, D3D12_HEAP_FLAG_NONE, &desc,
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, nullptr, IID_PPV_ARGS(texture.GetAddressOf()));
        if (SUCCEEDED(hr))
            hr = device.CreateCommittedResource(&cpu, D3D12_HEAP_FLAG_NONE, &staging,
                D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(upload.GetAddressOf()));
        if (FAILED(hr))
        {
            Msg("ph_dx12_ui: OGM texture unavailable name='%s' upload_hr=0x%08X", name, static_cast<unsigned>(hr));
            return {};
        }
        // Предыдущий resource этого слота уже вышел за fence в Begin.
        movie.image = std::move(texture);
        movie.upload = std::move(upload);
        movie.movieResident = {};
        movie.movieResidentVersion = movie.particleVersion = 0;
        auto handle = m_textureHeap->GetCPUDescriptorHandleForHeapStart();
        handle.ptr += static_cast<SIZE_T>(descriptor) * m_textureDescriptorSize;
        const auto view = gametexture12::Srv(desc.Format, 1);
        device.CreateShaderResourceView(movie.image.Get(), &view, handle);
    }

    void* mapped = nullptr;
    const D3D12_RANGE noRead{};
    if (FAILED(movie.upload->Map(0, &noRead, &mapped)))
        return {};
    const size_t pitch = size_t(frame.width) * 4;
    for (uint32_t row = 0; row < frame.height; ++row)
        std::memcpy(static_cast<uint8_t*>(mapped) + footprint.Offset + size_t(row) * footprint.Footprint.RowPitch,
            frame.bytes.data() + size_t(row) * pitch, pitch);
    movie.upload->Unmap(0, nullptr);
    m_screenMoviePending.push_back(index);
    movie.moviePending = frame.stamp;
    movie.particleVersion = m_nextParticleTextureVersion++;

    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition = {movie.image.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
        D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_DEST};
    recording.list->ResourceBarrier(1, &barrier);
    D3D12_TEXTURE_COPY_LOCATION from{movie.upload.Get(), D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
    from.PlacedFootprint = footprint;
    D3D12_TEXTURE_COPY_LOCATION to{movie.image.Get(), D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
    recording.list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
    std::swap(barrier.Transition.StateBefore, barrier.Transition.StateAfter);
    recording.list->ResourceBarrier(1, &barrier);
    return image();
}

bool GameDx12StaticScene12::LiveScreenTexture(gameui12::Material handle) const noexcept
{
    if (m_gpuUnknown || !m_textureHeap || !handle.generation || handle.id < m_screenDescriptorFirst)
        return false;
    const auto slot = handle.id - m_screenDescriptorFirst;
    if (slot >= m_screenTextures.size())
        return false;
    const auto& source = m_screenTextures[slot];
    return source.image && source.particleVersion == handle.generation &&
        (source.movieSlot == UINT32_MAX || (source.movieSlot == m_screenUploadSlot && source.moviePending.frame));
}

void GameDx12StaticScene12::CompleteScreenUploads(GameDx12NativeFrame12::ParticleUploadOutcome outcome) noexcept
{
    using Outcome = GameDx12NativeFrame12::ParticleUploadOutcome;
    const auto slot = std::exchange(m_screenUploadSlot, UINT32_MAX);
    if (outcome == Outcome::Unknown)
    {
        m_gpuUnknown = true;
        m_screenMoviePending.clear();
        return;
    }
    if (slot >= m_screenTransfers.size())
    {
        m_gpuUnknown = true;
        return;
    }
    if (outcome == Outcome::Submitted)
    {
        // Эти OGM-ресурсы не читались в новом списке. Старый fence их
        // слота подтверждён BeginScreenTextures ещё до записи.
        for (const auto index : m_screenMovieActive[slot])
        {
            auto& movie = m_screenTextures[index];
            if (movie.moviePending.frame)
                continue;
            movie.image.Reset();
            movie.upload.Reset();
            movie.movieResident = {};
            movie.movieResidentVersion = movie.particleVersion = 0;
        }
    }
    for (const auto index : m_screenMoviePending)
    {
        auto& movie = m_screenTextures[index];
        if (outcome == Outcome::Submitted)
        {
            movie.movieResident = movie.moviePending;
            movie.movieResidentVersion = movie.particleVersion;
        }
        else
            movie.particleVersion = movie.movieResidentVersion;
        movie.moviePending = {};
    }
    if (outcome == Outcome::Submitted)
        m_screenMovieActive[slot].swap(m_screenMoviePending);
    m_screenMoviePending.clear();
    if (outcome != Outcome::Cancelled)
        return;
    auto& transfer = m_screenTransfers[slot];
    std::erase_if(m_textureKeys, [&](const auto& entry) {
        return entry.first.starts_with('\n') && entry.second >= transfer.first && entry.second < transfer.end;
    });
    m_screenTextures.resize(transfer.first);
    transfer = {};
}
#endif
