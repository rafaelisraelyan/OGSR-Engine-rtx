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
    const auto descriptorHandle = [heap, stride = m_textureDescriptorSize](uint32_t index)
    {
        return D3D12_GPU_DESCRIPTOR_HANDLE{heap.ptr + static_cast<UINT64>(index) * stride};
    };
    const auto& environment = extras.hudEnvironment;
    std::array<uint32_t, 2> cubes{};
    const bool environmentReady = !prepass && !extras.hudMaterials.empty() &&
        !BindStockTexture(environment.cubes[0], true, cubes[0]) &&
        !BindStockTexture(environment.cubes[1], true, cubes[1]);
    if (!environmentReady)
        cubes.fill(kNullWaterCubeDescriptor);
    // b9 используется с одним layout из четырёх DWORD. HUD и вода
    // записываются отдельными проходами и задают все свои root arguments.
    const std::array<uint32_t, 4> environmentConstants = {
        std::bit_cast<uint32_t>(environment.roughnessPower),
        std::bit_cast<uint32_t>(environment.parallaxHeight),
        std::bit_cast<uint32_t>(environment.blend), environmentReady ? 1u : 0u};
    uint32_t materialDraws = 0, bumpDraws = 0, parallaxDraws = 0, fallbackDraws = 0;
    bool boundMaterialTables = false;
    const char* emissiveRejection = nullptr;
    if (!emissive)
        emissiveRejection = "emissive_frame_missing";
    else if (!emissive->Matches(LevelSession(), LevelEpoch(), Generation(), deviceFrame))
        emissiveRejection = "emissive_identity";
    else if (!std::isfinite(emissive->inputs->selflightAccumulatorAlpha))
        emissiveRejection = "emissive_brightness";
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
        boundMaterialTables = false;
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
        const auto emissiveParts = !emissiveRejection ?
            emissive->Parts(object.firstHudEmissivePart, object.hudEmissivePartCount) :
            std::span<const gamehud12::EmissivePart>{};
        std::span<const gamehud12::MaterialPart> materials(extras.hudMaterials);
        materials = object.firstHudMaterialPart <= materials.size() &&
            object.hudMaterialPartCount <= materials.size() - object.firstHudMaterialPart ?
            materials.subspan(object.firstHudMaterialPart, object.hudMaterialPartCount) :
            std::span<const gamehud12::MaterialPart>{};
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
            const gamehud12::MaterialSource* hudMaterial = nullptr;
            uint32_t bump = kNullDescriptor, bumpX = kNullDescriptor;
            bool materialClip = IsCutout(mesh->surface);
            bool parallax = false;
            if (selflight)
            {
                const auto reject = [&](const char* reason, bool skipped = true)
                {
                    if (prepass)
                        return;
                    if (skipped)
                    {
                        ++unresolved;
                        ++stats.hudSelflightRejected;
                    }
                    if (deviceFrame % 120 == 0)
                        Msg("ph_dx12_hud_selflight: frame=%u session=%llu epoch=%llu registry=%llu "
                            "source_frame=%u source_session=%llu source_epoch=%llu source_registry=%llu "
                            "owner=%u owner_generation=%llu visual=%u child=%u mesh=%u reason=%s",
                            deviceFrame, static_cast<unsigned long long>(extras.session),
                            static_cast<unsigned long long>(extras.epoch),
                            static_cast<unsigned long long>(extras.registryGeneration),
                            emissive && emissive->inputs ? emissive->inputs->deviceFrame : UINT32_MAX,
                            emissive ? static_cast<unsigned long long>(emissive->session) : 0ull,
                            emissive ? static_cast<unsigned long long>(emissive->epoch) : 0ull,
                            emissive ? static_cast<unsigned long long>(emissive->registryGeneration) : 0ull,
                            static_cast<unsigned>(object.id), static_cast<unsigned long long>(object.generation),
                            object.visual, mesh->childOrdinal, handle, reason);
                };
                const auto selected = std::find_if(emissiveParts.begin(), emissiveParts.end(),
                    [&](const gamehud12::EmissivePart& part) { return part.mesh == handle; });
                gamehud12::SelflightPipelineKey key;
                const char* reason = emissiveRejection;
                if (!reason)
                {
                    if (selected == emissiveParts.end())
                        reason = "selected_part_missing";
                    else if (selected->ownerId != object.id || selected->ownerGeneration != object.generation ||
                        selected->ownerVisual != object.visual)
                        reason = "selected_owner_identity";
                    else if (std::find_if(selected + 1, emissiveParts.end(),
                        [&](const gamehud12::EmissivePart& part) { return part.mesh == handle; }) != emissiveParts.end())
                        reason = "selected_part_duplicate";
                    else if (mesh->childOrdinal >= 64 || selected->source.childOrdinal != mesh->childOrdinal)
                        reason = "selected_child";
                    else if (selected->source.normal.texture != selected->source.special.texture)
                        reason = "selected_textures_differ";
                    else
                        gamehud12::ResolveSelflightPipelineKey(selected->source, contact, key, &reason);
                }
                if (reason)
                {
                    reject(reason);
                    continue;
                }

                const auto texture = m_textureKeys.find(selected->source.special.texture);
                if (texture == m_textureKeys.end() || texture->second >= m_textures.size())
                {
                    reject("texture_registry");
                    continue;
                }
                if (mesh->descriptor != texture->second + 1)
                {
                    reject("texture_descriptor");
                    continue;
                }
                const auto& resident = m_textures[texture->second];
                if (!resident.image || resident.hudRawFormat == DXGI_FORMAT_UNKNOWN)
                {
                    reject(resident.image ? "texture_raw_format" : "texture_not_resident");
                    continue;
                }
                if (resident.hudRawDescriptor != rawFirst + texture->second ||
                    resident.hudRawDescriptor >= m_screenDescriptorFirst || resident.hudRawDescriptor >= heapCapacity)
                {
                    reject("texture_raw_descriptor");
                    continue;
                }

                key.coverage = prepass;
                const auto binding = m_hudSelflight.Find(*recording.device, key);
                if (!binding.root || !binding.pipeline)
                {
                    reject("pipeline_creation", false);
                    bindRoot(*m_rootSignature.Get());
                    const auto deviceStatus = recording.device->GetDeviceRemovedReason();
                    return FAILED(deviceStatus) ? deviceStatus : E_FAIL;
                }
                root = binding.root;
                pipeline = binding.pipeline;
                descriptor = resident.hudRawDescriptor;
                threshold = emissive->inputs->selflightAccumulatorAlpha;
            }
            else if (!IsOverlay(mesh->surface))
            {
                const auto selected = std::find_if(materials.begin(), materials.end(),
                    [&](const gamehud12::MaterialPart& part)
                    {
                        return part.mesh == handle && part.source.childOrdinal == mesh->childOrdinal;
                    });
                if (selected != materials.end())
                {
                    const auto& source = selected->source;
                    const size_t cull = source.cull == D3D11_CULL_NONE ? 1u : 0u;
                    auto* selectedPipeline = (prepass ? m_hudMaterialCoveragePsos[cull] :
                        m_hudMaterialPsos[contact ? 1u : 0u][cull]).Get();
                    const auto base = m_textureKeys.find(source.base);
                    if (selectedPipeline && base != m_textureKeys.end() && base->second < m_textures.size() &&
                        mesh->descriptor == base->second + 1)
                    {
                        const auto& resident = m_textures[base->second];
                        if (resident.image && resident.hudRawDescriptor == rawFirst + base->second &&
                            resident.hudRawDescriptor < m_screenDescriptorFirst &&
                            resident.hudRawDescriptor < heapCapacity &&
                            (!gamehud12::IsBump(source.variant) || !BindStockTexture(source.bump, false, bump)))
                        {
                            hudMaterial = &source;
                            descriptor = resident.hudRawDescriptor;
                            pipeline = selectedPipeline;
                            threshold = source.alphaThreshold;
                            materialClip = gamehud12::IsAlphaTested(source.variant);
                            parallax = source.simpleParallax && !BindStockTexture(source.bumpX, false, bumpX);
                        }
                    }
                    if (!prepass && !hudMaterial)
                        ++fallbackDraws;
                }
            }

            if (!pipeline)
                return E_FAIL;
            bindRoot(*root);
            if (pipeline != boundPipeline)
            {
                list.SetPipelineState(pipeline);
                boundPipeline = pipeline;
            }
            if (hudMaterial)
            {
                if (!boundMaterialTables)
                {
                    list.SetGraphicsRootDescriptorTable(gamewater12::SceneEnvironmentTable, descriptorHandle(cubes[0]));
                    list.SetGraphicsRootDescriptorTable(gamewater12::SceneEnvironmentTable + 1, descriptorHandle(cubes[1]));
                    list.SetGraphicsRoot32BitConstants(gamewater12::SceneEnvironmentConstants,
                        static_cast<UINT>(environmentConstants.size()), environmentConstants.data(), 0);
                    boundMaterialTables = true;
                }
                list.SetGraphicsRootDescriptorTable(kHemiSrvRoot, descriptorHandle(bumpX));
                list.SetGraphicsRootDescriptorTable(gamewater12::SceneRainTable, descriptorHandle(bump));
            }
            else if (boundMaterialTables && root == m_rootSignature.Get())
            {
                detailBindings.Reset(list);
                boundMaterialTables = false;
            }
            const auto objectLighting = gamelight12::PackObjectLighting(object.poseOffset, false,
                object.skyHemi, object.hemiCube, object.hemiValidity);
            const uint32_t mode = (descriptor != kNullDescriptor ? kSampleBase : 0u) |
                (descriptor != kNullDescriptor && materialClip && bindings.clipAlpha ? kClipAlpha : 0u) |
                (hudMaterial && gamehud12::IsBump(hudMaterial->variant) ? gamehud12::kPackedHudBump : 0u) |
                (parallax ? gamehud12::kHudParallax : 0u) |
                (hudMaterial && hudMaterial->variant == gamehud12::MaterialVariant::FlatAlpha ? gamehud12::kHudFlatAlpha : 0u) |
                (IsBlended(mesh->surface) ? kOutputAlpha : 0u) |
                (IsOverlay(mesh->surface) && !SceneLitDecalsEnabled() ? kUnlit : 0u) |
                (mesh->wallmarkClamp ? kWallmarkClamp : 0u) |
                (mesh->transparency == TransparentMaterial::Water ? kWaterAlpha : 0u) |
                (objectLighting.usesObjectHemi ? kObjectSkyHemi : 0u) |
                (object.skinned ? kSkinnedMaterial : 0u) |
                (m_solarProbePipeline ? kSolarProbeObjectMaterial : 0u) |
                (selflight ? gamehud12::kSelflightMaterial : 0u) |
                (!selflight && !IsOverlay(mesh->surface) ? gamehud12::kStockHudLighting : 0u);
            const uint32_t material[] = {mode, object.id, bindings.materialView, std::bit_cast<uint32_t>(threshold)};
            const uint32_t drawGeometry[] = {0u,
                std::bit_cast<uint32_t>(IsOverlay(mesh->surface) ? kWallmarkClipShift : 0.0f),
                0u, objectLighting.scalarBits};
            list.SetGraphicsRootDescriptorTable(1, {heap.ptr + static_cast<UINT64>(descriptor) * m_textureDescriptorSize});
            list.SetGraphicsRoot32BitConstants(2, 4, material, 0);
            list.SetGraphicsRoot32BitConstants(3, static_cast<UINT>(objectLighting.drawConstants.size()),
                objectLighting.drawConstants.data(), 0);
            if (hudMaterial)
            {
                const float materialParameters[] = {hudMaterial->material, hudMaterial->mipBias};
                list.SetGraphicsRoot32BitConstants(3, 2, materialParameters, 8);
            }
            list.SetGraphicsRoot32BitConstants(5, 4, drawGeometry, 0);
            list.IASetVertexBuffers(0, 1, &mesh->vb);
            list.IASetIndexBuffer(&mesh->ib);
            list.DrawIndexedInstanced(mesh->indices, 1, mesh->DefaultStartIndex(), 0, 0);
            if (!prepass)
            {
                CountSurfaceDraw(stats.surfaces, mesh->surface);
                ++stats.hudDraws;
                stats.hudSelflightDraws += selflight ? 1u : 0u;
                materialDraws += hudMaterial ? 1u : 0u;
                bumpDraws += hudMaterial && gamehud12::IsBump(hudMaterial->variant) ? 1u : 0u;
                parallaxDraws += parallax ? 1u : 0u;
            }
        }
    }

    bindRoot(*m_rootSignature.Get());
    if (boundMaterialTables)
        detailBindings.Reset(list);
    if (!prepass && !extras.hudMaterials.empty() && deviceFrame % 120 == 0)
        Msg("ph_dx12_hud_material: frame=%u selected=%zu draws=%u bump=%u parallax=%u incomplete=%u env_pair=%u",
            deviceFrame, extras.hudMaterials.size(), materialDraws, bumpDraws, parallaxDraws,
            fallbackDraws, environmentReady ? 1u : 0u);
    return S_OK;
}
