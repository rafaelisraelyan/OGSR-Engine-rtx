// World и HUD используют общий cache PSO. В World допускается только
// точная selected normal/E[4] пара с одним sample и тем же покрытием.
template <class BindColor>
HRESULT GameDx12StaticScene12::RecordWorldEmissive(
    const GameDx12NativeFrame12::Recording& recording, const SceneFrameView& scene,
    const BindColor& bindColor, uint32_t materialView, AuxStats& stats)
{
    using namespace gameaux12;
    const auto* frame = scene.worldEmissive;
    if (!frame || frame->selected == 0)
        return S_FALSE;
    const auto& identity = frame->identity;
    const auto& extras = scene.extras;
    if (identity.domain != gameorder12::Domain::World || identity.frame != scene.lighting.frame ||
        identity.session != LevelSession() || identity.epoch != LevelEpoch() || identity.scene != Generation() ||
        !std::isfinite(frame->pdaEffect) ||
        std::memcmp(identity.viewProjection.data(), &scene.viewProjection, sizeof(scene.viewProjection)) != 0 ||
        extras.session != identity.session || extras.epoch != identity.epoch ||
        extras.registryGeneration != identity.scene)
        return S_FALSE;

    struct Candidate
    {
        const ObjectDraw* object = nullptr;
        bool duplicate = false;
    };
    std::unordered_map<uint32_t, Candidate> objects;
    objects.reserve(frame->compatible.size());
    for (const auto& draw : frame->compatible)
        objects.try_emplace(draw.identity.objectId);
    for (const auto& object : extras.objects)
    {
        if (object.hud)
            continue;
        const auto it = objects.find(object.id);
        if (it != objects.end())
        {
            auto& candidate = it->second;
            candidate.duplicate |= candidate.object != nullptr;
            candidate.object = &object;
        }
    }

    auto& list = *recording.list;
    const auto heap = m_textureHeap->GetGPUDescriptorHandleForHeapStart();
    const ObjectGeometryView<AuxMesh> geometry(extras.objectMeshes, m_auxMeshes, extras.poses.size());
    ID3D12RootSignature* boundRoot = nullptr;
    ID3D12PipelineState* boundPipeline = nullptr;
    size_t recorded = 0;
    for (const auto& draw : frame->compatible)
    {
        const auto& candidate = objects.find(draw.identity.objectId)->second;
        if (candidate.duplicate || !candidate.object || candidate.object->generation != draw.identity.objectGeneration ||
            std::memcmp(&candidate.object->world, draw.placement.data(), sizeof(candidate.object->world)) != 0)
            continue;
        const auto& object = *candidate.object;
        const auto parts = geometry.Parts(object);
        if (!parts)
            continue;
        const AuxMesh* mesh = nullptr;
        for (const uint32_t handle : *parts)
        {
            const auto* current = geometry.Resolve(handle, object);
            if (!current || current->childOrdinal != draw.identity.part)
                continue;
            if (mesh)
            {
                mesh = nullptr;
                break;
            }
            mesh = current;
        }
        const bool lamp = draw.program == gameworldemissive12::Program::Lamp;
        if (!mesh || (lamp ? mesh->surface != SurfaceMode::WorldEmissiveOnly :
            mesh->surface != SurfaceMode::HudSelflightOnly) ||
            !mesh->vb.StrideInBytes || !mesh->descriptor || mesh->descriptor > m_textures.size())
            continue;
        const gameorder12::NativeDynamicSurface native{
            draw.identity, mesh->indexWindows, mesh->ib.SizeInBytes / uint32_t(sizeof(uint16_t)),
            mesh->vb.SizeInBytes / mesh->vb.StrideInBytes};
        if (!native.Matches(draw.window))
            continue;
        const auto& texture = m_textures[mesh->descriptor - 1];
        if (!texture.image || texture.sceneKey != draw.texture || texture.hudRawFormat == DXGI_FORMAT_UNKNOWN ||
            texture.hudRawDescriptor < HudSelflightRawFirst() || texture.hudRawDescriptor >= m_screenDescriptorFirst)
            continue;

        const auto pipeline = m_hudSelflight.Find(*recording.device, draw.key);
        if (!pipeline.root || !pipeline.pipeline)
        {
            const auto deviceStatus = recording.device->GetDeviceRemovedReason();
            if (FAILED(deviceStatus))
                return deviceStatus;
            continue;
        }
        if (pipeline.root != boundRoot)
        {
            bindColor(pipeline.root);
            boundRoot = pipeline.root;
            boundPipeline = nullptr;
        }
        if (pipeline.pipeline != boundPipeline)
        {
            list.SetPipelineState(pipeline.pipeline);
            boundPipeline = pipeline.pipeline;
        }

        const auto objectLighting = gamelight12::PackObjectLighting(object.poseOffset, false,
            object.skyHemi, object.hemiCube, object.hemiValidity);
        const uint32_t mode = kSampleBase | (lamp ? gameworldemissive12::kLampMaterial : gameworldemissive12::kSelflightMaterial) |
            (objectLighting.usesObjectHemi ? kObjectSkyHemi : 0u) | (object.skinned ? kSkinnedMaterial : 0u) |
            (m_solarProbePipeline ? kSolarProbeObjectMaterial : 0u);
        const uint32_t material[] = {mode, object.id, materialView, std::bit_cast<uint32_t>(frame->pdaEffect)};
        const uint32_t geometryConstants[] = {0, 0, 0, objectLighting.scalarBits};
        list.SetGraphicsRootDescriptorTable(1,
            {heap.ptr + static_cast<UINT64>(texture.hudRawDescriptor) * m_textureDescriptorSize});
        list.SetGraphicsRoot32BitConstants(2, 4, material, 0);
        list.SetGraphicsRoot32BitConstants(3, static_cast<UINT>(objectLighting.drawConstants.size()),
            objectLighting.drawConstants.data(), 0);
        list.SetGraphicsRoot32BitConstants(5, 4, geometryConstants, 0);
        list.IASetVertexBuffers(0, 1, &mesh->vb);
        list.IASetIndexBuffer(&mesh->ib);
        list.DrawIndexedInstanced(draw.window.geometry.indexCount, 1, draw.window.geometry.firstIndex, 0, 0);
        CountSurfaceDraw(stats.surfaces, SurfaceMode::Opaque);
        ++(object.skinned ? stats.animatedDraws : stats.rigidDraws);
        ++recorded;
    }

    if (boundRoot)
        bindColor(nullptr);
    if (identity.frame % 120 == 0)
        Msg("ph_dx12_world_emissive: frame=%llu selected=%zu compatible=%zu recorded=%zu",
            static_cast<unsigned long long>(identity.frame), frame->selected, frame->compatible.size(), recorded);
    return recorded ? S_OK : S_FALSE;
}
