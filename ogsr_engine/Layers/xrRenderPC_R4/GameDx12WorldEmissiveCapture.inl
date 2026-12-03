template <class ReadNormal>
void CaptureWorldEmissive(gameworldemissive12::Frame& frame, const gameorder12::Frame& identity,
    R_dsgraph::mapSorted_T& selected, const ReadNormal& readNormal)
{
    frame.identity = identity;
    frame.pdaEffect = shader_exports.get_pda_params().x;
    frame.selected = selected.size();
    if (!std::isfinite(frame.pdaEffect))
        return;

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
        if (!object || !item.pVisual || !item.se || item.se->passes.size() != 1)
            continue;
        const auto* normal = readNormal(item.pVisual, entry->first);
        if (!normal || !normal->flags.bEmissive || normal->flags.bStrictB2F ||
            normal->flags.iPriority / 2 != 0 || normal->passes.size() != 1)
            continue;

        const auto* base = normal->passes[0]._get();
        const auto* emissive = item.se->passes[0]._get();
        const auto simple = [](const SPass* pass)
        {
            return pass && pass->vs && pass->ps && !pass->gs && !pass->hs && !pass->ds &&
                (!pass->constants || std::ranges::none_of(pass->constants->table,
                    [](const auto& binding) { return binding->type == RC_dx11UAV; }));
        };
        if (!simple(base) || !simple(emissive) || (base->constants && base->constants->get("s_detail")))
            continue;
        const auto program = gameworldemissive12::SelectedProgram(base->vs->cName.c_str(),
            base->ps->cName.c_str(), emissive->vs->cName.c_str(), emissive->ps->cName.c_str());
        if (program == gameworldemissive12::Program::None)
            continue;

        const char* baseName = nullptr;
        const char* emissiveName = nullptr;
        gamepass12::State baseState, emissiveState;
        gamehud12::SelflightPipelineKey key;
        if (!gamepass12::Read(*base, "smp_base", false, baseState, baseName) ||
            !gamepass12::Read(*emissive, "smp_base", false, emissiveState, emissiveName) ||
            !gamehud12::ResolveEmissivePipelineKey(baseState, emissiveState, false, key))
            continue;

        auto texture = gameaux12::CanonicalBaseTextureName(baseName);
        if (texture.empty() || texture != gameaux12::CanonicalBaseTextureName(emissiveName))
            continue;
        const auto dynamic = CaptureDynamicSurface(*object, *item.pVisual, calcLOD(entry->first));
        if (!dynamic || !dynamic->window.geometry.indexCount)
            continue;
        auto& draw = frame.compatible.emplace_back(gameworldemissive12::Draw{
            {object->ID(), dynamic->objectGeneration, dynamic->childOrdinal}, dynamic->window,
            {}, key, std::move(texture), program});
        static_assert(sizeof(item.Matrix) == sizeof(draw.placement));
        std::memcpy(draw.placement.data(), &item.Matrix, sizeof(item.Matrix));
    }
}
