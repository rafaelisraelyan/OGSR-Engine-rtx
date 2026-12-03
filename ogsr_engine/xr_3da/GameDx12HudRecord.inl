// HUD потребляет опубликованные снимки owner thread на command list текущего слота.
void GameDx12StaticScene12::BindSceneFrameRoot(ID3D12GraphicsCommandList& list, ID3D12RootSignature& root,
    const SceneFrameRootBindings& bindings) const noexcept
{
    list.SetGraphicsRootSignature(&root);
    list.IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ID3D12DescriptorHeap* heaps[] = {m_textureHeap.Get()};
    list.SetDescriptorHeaps(1, heaps);
    list.SetGraphicsRootConstantBufferView(0, bindings.frame);
    list.SetGraphicsRootShaderResourceView(kLocalLightBufferRoot, bindings.lights);
    list.SetGraphicsRootShaderResourceView(kLocalProjectionBufferRoot, bindings.projections);
    if (m_shadowPageSampling)
        list.SetGraphicsRootShaderResourceView(kLocalPageShapesRoot, bindings.pageShapes);
    list.SetGraphicsRootShaderResourceView(kClusterGridRoot, bindings.clusterGrid);
    list.SetGraphicsRootShaderResourceView(kClusterIndicesRoot, bindings.clusterIndices);
    if (bindings.transforms)
        list.SetGraphicsRootShaderResourceView(4, bindings.transforms);
}

HRESULT GameDx12StaticScene12::RecordHudParts(const GameDx12NativeFrame12::Recording& recording,
    const gameaux12::Frame& extras, const gamehud12::EmissiveFrame* emissive, uint32_t deviceFrame,
    const HudDrawBindings& bindings, bool prepass, bool contact, AuxStats& stats, uint32_t& unresolved)
{
    using namespace gameaux12;
    auto* regular = (prepass ? m_hudContactPrepass : contact ? m_hudContactShaded : m_pipelineSkeletal).Get();
    if (!recording.list || !recording.device || !m_rootSignature || !m_textureHeap || !regular ||
        !bindings.frame.transforms || extras.session != LevelSession() || extras.epoch != LevelEpoch() ||
        extras.registryGeneration != Generation())
        return E_INVALIDARG;

    auto& list = *recording.list;
    const auto heap = m_textureHeap->GetGPUDescriptorHandleForHeapStart();
    const auto rawFirst = HudSelflightRawFirst();
    const auto heapCapacity = m_textureHeap->GetDesc().NumDescriptors;
    const bool emissiveCurrent = emissive && emissive->Matches(LevelSession(), LevelEpoch(), Generation(), deviceFrame) &&
        std::isfinite(emissive->inputs->selflightAccumulatorAlpha);
    const ObjectGeometryView<AuxMesh> geometry(extras.objectMeshes, m_auxMeshes, extras.poses.size());
    gamescene12::DetailBindings detailBindings(heap, bindings.terrain, m_textureDescriptorSize);
    ID3D12RootSignature* boundRoot = nullptr;
    ID3D12PipelineState* boundPipeline = nullptr;

    const auto bindRoot = [&](ID3D12RootSignature& root)
    {
        if (boundRoot == &root)
            return;
        BindSceneFrameRoot(list, root, bindings.frame);
        list.SetGraphicsRootDescriptorTable(6, bindings.shadows);
        list.SetGraphicsRootDescriptorTable(7, bindings.water);
        list.SetGraphicsRootDescriptorTable(kLocalShadowSrvRoot, bindings.localShadows);
        detailBindings.Reset(list);
        if (m_solarProbePipeline)
        {
            constexpr uint32_t disabledPixel[] = {UINT32_MAX, UINT32_MAX};
            list.SetGraphicsRootUnorderedAccessView(kSolarProbeBufferRoot, bindings.solarProbe);
            list.SetGraphicsRoot32BitConstants(kSolarProbePixelRoot, 2, disabledPixel, 0);
        }
        boundRoot = &root;
        boundPipeline = nullptr;
    };

    for (const auto& object : extras.hudObjects)
    {
        const auto parts = geometry.Parts(object);
        if (!object.hud || !parts)
        {
            if (!prepass)
                ++unresolved;
            continue;
        }
        const auto emissiveParts = emissiveCurrent ?
            emissive->Parts(object.firstHudEmissivePart, object.hudEmissivePartCount) :
            std::span<const gamehud12::EmissivePart>{};
        for (const auto handle : *parts)
        {
            const auto* mesh = geometry.Resolve(handle, object);
            if (!mesh || (mesh->surface != SurfaceMode::Opaque && !IsCutout(mesh->surface) &&
                          mesh->surface != SurfaceMode::HudSelflightOnly))
            {
                if (!prepass)
                    ++unresolved;
                continue;
            }

            auto* root = m_rootSignature.Get();
            auto* pipeline = !prepass && IsOverlay(mesh->surface) ?
                m_deferredPipelines[2].states[DeferredPipelines::Solid].Get() : regular;
            uint32_t descriptor = mesh->descriptor;
            float threshold = bindings.alphaThreshold;
            const bool selflight = mesh->surface == SurfaceMode::HudSelflightOnly;
            if (selflight)
            {
                const auto reject = [&]
                {
                    if (!prepass)
                    {
                        ++unresolved;
                        ++stats.hudSelflightRejected;
                    }
                };
                const auto selected = std::find_if(emissiveParts.begin(), emissiveParts.end(),
                    [&](const gamehud12::EmissivePart& part) { return part.mesh == handle; });
                gamehud12::SelflightPipelineKey key;
                if (selected == emissiveParts.end() || selected->ownerId != object.id ||
                    selected->ownerGeneration != object.generation || selected->ownerVisual != object.visual ||
                    std::find_if(selected + 1, emissiveParts.end(),
                        [&](const gamehud12::EmissivePart& part) { return part.mesh == handle; }) != emissiveParts.end() ||
                    mesh->childOrdinal >= 64 || selected->source.childOrdinal != mesh->childOrdinal ||
                    selected->source.normal.texture != selected->source.special.texture ||
                    !gamehud12::ResolveSelflightPipelineKey(selected->source, contact, key))
                {
                    reject();
                    continue;
                }

                const auto texture = m_textureKeys.find(selected->source.special.texture);
                if (texture == m_textureKeys.end() || texture->second >= m_textures.size() ||
                    mesh->descriptor != texture->second + 1)
                {
                    reject();
                    continue;
                }
                const auto& resident = m_textures[texture->second];
                if (!resident.image || resident.hudRawFormat == DXGI_FORMAT_UNKNOWN ||
                    resident.hudRawDescriptor != rawFirst + texture->second ||
                    resident.hudRawDescriptor >= m_screenDescriptorFirst || resident.hudRawDescriptor >= heapCapacity)
                {
                    reject();
                    continue;
                }

                key.coverage = prepass;
                const auto binding = m_hudSelflight.Find(*recording.device, key);
                if (!binding.root || !binding.pipeline)
                {
                    bindRoot(*m_rootSignature.Get());
                    const auto deviceStatus = recording.device->GetDeviceRemovedReason();
                    return FAILED(deviceStatus) ? deviceStatus : E_FAIL;
                }
                root = binding.root;
                pipeline = binding.pipeline;
                descriptor = resident.hudRawDescriptor;
                threshold = emissive->inputs->selflightAccumulatorAlpha;
            }

            if (!pipeline)
                return E_FAIL;
            bindRoot(*root);
            if (pipeline != boundPipeline)
            {
                list.SetPipelineState(pipeline);
                boundPipeline = pipeline;
            }
            const auto objectLighting = gamelight12::PackObjectLighting(object.poseOffset, false,
                object.skyHemi, object.hemiCube, object.hemiValidity);
            const uint32_t mode = (descriptor != kNullDescriptor ? kSampleBase : 0u) |
                (descriptor != kNullDescriptor && IsCutout(mesh->surface) && bindings.clipAlpha ? kClipAlpha : 0u) |
                (IsBlended(mesh->surface) ? kOutputAlpha : 0u) |
                (IsOverlay(mesh->surface) && !SceneLitDecalsEnabled() ? kUnlit : 0u) |
                (mesh->wallmarkClamp ? kWallmarkClamp : 0u) |
                (mesh->transparency == TransparentMaterial::Water ? kWaterAlpha : 0u) |
                (objectLighting.usesObjectHemi ? kObjectSkyHemi : 0u) |
                (object.skinned ? kSkinnedMaterial : 0u) |
                (m_solarProbePipeline ? kSolarProbeObjectMaterial : 0u) |
                (selflight ? gamehud12::kSelflightMaterial : 0u);
            const uint32_t material[] = {mode, object.id, bindings.materialView, std::bit_cast<uint32_t>(threshold)};
            const uint32_t drawGeometry[] = {0u,
                std::bit_cast<uint32_t>(IsOverlay(mesh->surface) ? kWallmarkClipShift : 0.0f),
                0u, objectLighting.scalarBits};
            list.SetGraphicsRootDescriptorTable(1, {heap.ptr + static_cast<UINT64>(descriptor) * m_textureDescriptorSize});
            list.SetGraphicsRoot32BitConstants(2, 4, material, 0);
            list.SetGraphicsRoot32BitConstants(3, static_cast<UINT>(objectLighting.drawConstants.size()),
                objectLighting.drawConstants.data(), 0);
            list.SetGraphicsRoot32BitConstants(5, 4, drawGeometry, 0);
            list.IASetVertexBuffers(0, 1, &mesh->vb);
            list.IASetIndexBuffer(&mesh->ib);
            list.DrawIndexedInstanced(mesh->indices, 1, mesh->DefaultStartIndex(), 0, 0);
            if (!prepass)
            {
                CountSurfaceDraw(stats.surfaces, mesh->surface);
                ++stats.hudDraws;
                stats.hudSelflightDraws += selflight ? 1u : 0u;
            }
        }
    }

    bindRoot(*m_rootSignature.Get());
    return S_OK;
}
