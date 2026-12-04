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
    const bool sample = identity.frame % 120 == 0;
    enum class Reject : size_t { Object, Parts, Mesh, Window, Texture, Pipeline, Count };
    std::array<size_t, static_cast<size_t>(Reject::Count)> rejected{};
    for (const auto& draw : frame->compatible)
    {
        const auto reject = [&](Reject category, const char* reason)
        {
            if (!sample || ++rejected[static_cast<size_t>(category)] != 1)
                return;
            Msg("ph_dx12_world_emissive_reject: stage=record frame=%llu reason=%s object=%u generation=%llu "
                "child=%u lod=%u first_index=%u indices=%u texture='%s'",
                static_cast<unsigned long long>(identity.frame), reason, draw.identity.objectId,
                static_cast<unsigned long long>(draw.identity.objectGeneration), draw.identity.part,
                draw.window.ordinal, draw.window.geometry.firstIndex, draw.window.geometry.indexCount, draw.texture.c_str());
        };
        const auto& candidate = objects.find(draw.identity.objectId)->second;
        if (candidate.duplicate || !candidate.object || candidate.object->generation != draw.identity.objectGeneration ||
            std::memcmp(&candidate.object->world, draw.placement.data(), sizeof(candidate.object->world)) != 0)
        {
            reject(Reject::Object, "object_generation_or_placement");
            continue;
        }
        const auto& object = *candidate.object;
        const auto parts = geometry.Parts(object);
        if (!parts)
        {
            reject(Reject::Parts, "pose_or_mesh_range");
            continue;
        }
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
        {
            reject(Reject::Mesh, "child_mesh_material_or_descriptor");
            continue;
        }
        const gameorder12::NativeDynamicSurface native{
            draw.identity, mesh->indexWindows, mesh->ib.SizeInBytes / uint32_t(sizeof(uint16_t)),
            mesh->vb.SizeInBytes / mesh->vb.StrideInBytes};
        if (!native.Matches(draw.window))
        {
            reject(Reject::Window, "native_index_window");
            continue;
        }
        const auto& texture = m_textures[mesh->descriptor - 1];
        if (!texture.image || texture.sceneKey != draw.texture || texture.hudRawFormat == DXGI_FORMAT_UNKNOWN ||
            texture.hudRawDescriptor < HudSelflightRawFirst() || texture.hudRawDescriptor >= m_screenDescriptorFirst)
        {
            reject(Reject::Texture, "raw_texture_residency_or_binding");
            continue;
        }

        const auto pipeline = m_hudSelflight.Find(*recording.device, draw.key);
        if (!pipeline.root || !pipeline.pipeline)
        {
            const auto deviceStatus = recording.device->GetDeviceRemovedReason();
            if (FAILED(deviceStatus))
                return deviceStatus;
            reject(Reject::Pipeline, "pipeline_pending_or_unavailable");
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
    if (sample)
        Msg("ph_dx12_world_emissive: frame=%llu selected=%zu compatible=%zu recorded=%zu "
            "object=%zu parts=%zu mesh=%zu window=%zu texture=%zu pipeline=%zu",
            static_cast<unsigned long long>(identity.frame), frame->selected, frame->compatible.size(), recorded,
            rejected[0], rejected[1], rejected[2], rejected[3], rejected[4], rejected[5]);
    return recorded ? S_OK : S_FALSE;
}
