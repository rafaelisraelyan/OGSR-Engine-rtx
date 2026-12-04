std::vector<gamedistortion12::Renderer::Binding> GameDx12StaticScene12::ResolveDistortion(
    const gamedistortion12::Frame& frame, const gameaux12::Frame& extras, D3D12_GPU_VIRTUAL_ADDRESS poses) const
{
    std::unordered_map<uint32_t, const gameaux12::ObjectDraw*> objects;
    if (poses)
    {
        for (const auto& draw : frame.draws)
            if (draw.program != gamedistortion12::Program::Particle)
                objects.try_emplace(draw.identity.objectId, nullptr);
        std::unordered_set<uint32_t> duplicates;
        for (const auto& object : extras.objects)
        {
            auto found = objects.find(object.id);
            if (found == objects.end() || object.hud)
                continue;
            if (found->second)
                duplicates.insert(object.id);
            found->second = &object;
        }
        for (const auto id : duplicates)
            objects.erase(id);
    }
    const gameaux12::ObjectGeometryView<AuxMesh> geometry(extras.objectMeshes, m_auxMeshes, extras.poses.size());
    const auto heap = m_textureHeap->GetGPUDescriptorHandleForHeapStart();
    std::vector<gamedistortion12::Renderer::Binding> result;
    result.reserve(frame.draws.size());
    for (const auto& draw : frame.draws)
    {
        const auto found = m_textureKeys.find(draw.texture);
        if (found == m_textureKeys.end() || found->second >= m_textures.size())
            continue;
        const auto& image = m_textures[found->second];
        if (!image.image || image.sceneKey != draw.texture || image.image->GetDesc().DepthOrArraySize != 1)
            continue;
        const auto descriptor = image.hudRawDescriptor ? image.hudRawDescriptor : found->second + 1;
        gamedistortion12::Renderer::Binding binding{&draw,
            {heap.ptr + static_cast<UINT64>(descriptor) * m_textureDescriptorSize}, {}};
        if (draw.program != gamedistortion12::Program::Particle)
        {
            const auto owner = objects.find(draw.identity.objectId);
            if (owner == objects.end() || !owner->second)
                continue;
            const auto& object = *owner->second;
            if (object.generation != draw.identity.objectGeneration ||
                std::memcmp(&object.world, draw.placement.data(), sizeof(object.world)) != 0)
                continue;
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
            if (!mesh || !mesh->vb.StrideInBytes ||
                (mesh->surface != SurfaceMode::WorldDistortionOnly && mesh->surface != SurfaceMode::Translucent))
                continue;
            const gameorder12::NativeDynamicSurface native{draw.identity, mesh->indexWindows,
                mesh->ib.SizeInBytes / uint32_t{sizeof(uint16_t)}, mesh->vb.SizeInBytes / mesh->vb.StrideInBytes};
            if (!native.Matches(draw.window))
                continue;
            binding.mesh = {mesh->vb, mesh->ib, poses + uint64_t{object.poseOffset} * sizeof(DirectX::XMFLOAT4X4),
                draw.window.geometry.firstIndex, draw.window.geometry.indexCount};
        }
        else if (!draw.quadCount || draw.firstQuad > frame.particles.quads.size() ||
            draw.quadCount > frame.particles.quads.size() - draw.firstQuad)
            continue;
        result.push_back(binding);
    }
    return result;
}
