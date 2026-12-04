template <class ReadNormal>
void CaptureWorldEmissive(gameworldemissive12::Frame& frame, const gameorder12::Frame& identity,
    R_dsgraph::mapSorted_T& selected, const ReadNormal& readNormal)
{
    frame.identity = identity;
    frame.pdaEffect = shader_exports.get_pda_params().x;
    frame.selected = selected.size();
    if (!std::isfinite(frame.pdaEffect))
        return;
    const bool sample = identity.frame % 120 == 0;
    enum class Reject : size_t { Owner, Emissive, Normal, Stages, Programs, Binding, State, Texture, Geometry, Count };
    std::array<size_t, static_cast<size_t>(Reject::Count)> rejected{};

    // Как mapEmissive.traverse_left_right в штатной записи R4.
    using Node = R_dsgraph::mapSorted_T::value_type;
    std::vector<const Node*> path;
    const Node* node = selected.size() ? selected.begin() : nullptr;
    while (node || !path.empty())
    {
        while (node)
        {
            path.push_back(node);
            node = node->left;
        }
        node = path.back();
        path.pop_back();
        const auto* entry = node;
        node = node->right;

        const auto& item = entry->second;
        auto* object = smart_cast<CObject*>(item.pObject);
        const auto* emissive = item.se && item.se->passes.size() == 1 ? item.se->passes[0]._get() : nullptr;
        const SPass* base = nullptr;
        const char* baseName = nullptr;
        const char* emissiveName = nullptr;
        const auto reject = [&](Reject category, const char* reason)
        {
            if (!sample || ++rejected[static_cast<size_t>(category)] != 1)
                return;
            Msg("ph_dx12_world_emissive_reject: stage=capture frame=%llu reason=%s "
                "object=%u generation=%llu visual='%s' base='%s/%s' special='%s/%s' textures='%s/%s'",
                static_cast<unsigned long long>(identity.frame), reason,
                object ? static_cast<unsigned>(object->ID()) : UINT32_MAX,
                object ? static_cast<unsigned long long>(object->Dx12Generation()) : 0ull,
                item.pVisual ? item.pVisual->getDebugName().c_str() : "",
                base && base->vs ? base->vs->cName.c_str() : "",
                base && base->ps ? base->ps->cName.c_str() : "",
                emissive && emissive->vs ? emissive->vs->cName.c_str() : "",
                emissive && emissive->ps ? emissive->ps->cName.c_str() : "",
                baseName ? baseName : "", emissiveName ? emissiveName : "");
        };
        if (!object || !item.pVisual)
        {
            reject(Reject::Owner, item.pObject ? "object_or_visual" : "static_geometry");
            continue;
        }
        if (!emissive)
        {
            reject(Reject::Emissive, "emissive_pass_count");
            continue;
        }
        const auto* normal = readNormal(item.pVisual, entry->first);
        if (!normal || !normal->flags.bEmissive || normal->flags.bStrictB2F ||
            normal->flags.iPriority / 2 != 0 || normal->passes.size() != 1)
        {
            reject(Reject::Normal, "normal_pass");
            continue;
        }
        base = normal->passes[0]._get();
        const auto simple = [](const SPass* pass)
        {
            using gameworldemissive12::IsEmptyAuxiliaryStage;
            return pass && pass->vs && pass->ps && IsEmptyAuxiliaryStage(pass->gs) &&
                IsEmptyAuxiliaryStage(pass->hs) && IsEmptyAuxiliaryStage(pass->ds) &&
                IsEmptyAuxiliaryStage(pass->cs) &&
                (!pass->constants || std::ranges::none_of(pass->constants->table,
                    [](const auto& binding) { return binding->type == RC_dx11UAV; }));
        };
        if (!simple(base) || !simple(emissive) || (base->constants && base->constants->get("s_detail")))
        {
            reject(Reject::Stages, "active_stage_uav_or_detail");
            continue;
        }
        const auto program = gameworldemissive12::SelectedProgram(base->vs->cName.c_str(),
            base->ps->cName.c_str(), emissive->vs->cName.c_str(), emissive->ps->cName.c_str());
        if (program == gameworldemissive12::Program::None)
        {
            reject(Reject::Programs, "program_pair");
            continue;
        }

        gamepass12::State baseState, emissiveState;
        gamehud12::SelflightPipelineKey key;
        if (!gamepass12::Read(*base, "smp_base", false, baseState, baseName) ||
            !gamepass12::Read(*emissive, "smp_base", false, emissiveState, emissiveName))
        {
            reject(Reject::Binding, "base_sampler_or_binding");
            continue;
        }
        const char* stateReason = nullptr;
        if (!gamehud12::ResolveEmissivePipelineKey(baseState, emissiveState, false, key, &stateReason))
        {
            reject(Reject::State, stateReason);
            continue;
        }
        auto texture = gameaux12::CanonicalBaseTextureName(baseName);
        if (texture.empty() || texture != gameaux12::CanonicalBaseTextureName(emissiveName))
        {
            reject(Reject::Texture, "texture_pair");
            continue;
        }
        const auto dynamic = CaptureDynamicSurface(*object, *item.pVisual, calcLOD(entry->first));
        if (!dynamic || !dynamic->window.geometry.indexCount)
        {
            reject(Reject::Geometry, "dynamic_part_or_index_window");
            continue;
        }
        auto& draw = frame.compatible.emplace_back(gameworldemissive12::Draw{
            {object->ID(), dynamic->objectGeneration, dynamic->childOrdinal}, dynamic->window,
            {}, key, std::move(texture), program});
        static_assert(sizeof(item.Matrix) == sizeof(draw.placement));
        std::memcpy(draw.placement.data(), &item.Matrix, sizeof(item.Matrix));
    }
    if (sample && frame.selected)
        Msg("ph_dx12_world_emissive_capture: frame=%llu selected=%zu compatible=%zu "
            "owner_or_static=%zu emissive=%zu normal=%zu stages=%zu program=%zu binding=%zu state=%zu texture=%zu geometry=%zu",
            static_cast<unsigned long long>(identity.frame), frame.selected, frame.compatible.size(),
            rejected[0], rejected[1], rejected[2], rejected[3], rejected[4], rejected[5], rejected[6], rejected[7], rejected[8]);
}
