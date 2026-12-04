template <class ReadLod>
void CaptureWorldDistortion(gamedistortion12::Frame& output, const gameorder12::Frame& identity,
    const R_dsgraph::mapSortedLarge_T& graph, bool particles, const ReadLod& readLod)
{
    using namespace gamedistortion12;
    output.identity = identity;
    output.particles.mode = gameparticle12::CaptureMode::Submitted;
    const auto* weather = g_pGamePersistent->Environment().CurrentEnv;
    if (!weather)
        return;
    const auto& v = Device.mFullTransform;
    const auto& p = Device.mProject;
    const auto& camera = Device.vCameraPosition;
    const float x = v._14 + v._13, y = v._24 + v._23, z = v._34 + v._33;
    const float norm = std::hypot(x, y, z);
    const float fogRange = weather->fog_far - weather->fog_near;
    if (!(norm > 0) || !(fogRange > 0) || !std::isfinite(norm) || !std::isfinite(fogRange))
        return;
    const float scale = 1.0f / (norm * fogRange);
    output.fogPlane = {-x * scale, -y * scale, -z * scale, 1 - (v._44 + v._43) * scale + weather->fog_near / fogRange};
    output.projectionDepth = {p._33, p._43, p._34, p._44};
    output.camera = {camera.x, camera.y, camera.z, 1};
    const auto finite = [](float value) { return std::isfinite(value); };
    if (!std::ranges::all_of(output.fogPlane, finite) ||
        !std::ranges::all_of(output.projectionDepth, finite) || p._34 == 0)
        return;

    for (const auto& [pass, bucket] : graph)
    {
        if (bucket.items->empty())
            continue;
        output.selected += bucket.items->size();
        using gameworldemissive12::IsEmptyAuxiliaryStage;
        Program program;
        gamepass12::State selected;
        State state;
        const char* name = nullptr;
        if (!pass || !pass->vs || !pass->ps || !IsEmptyAuxiliaryStage(pass->gs) ||
            !IsEmptyAuxiliaryStage(pass->hs) || !IsEmptyAuxiliaryStage(pass->ds) ||
            !IsEmptyAuxiliaryStage(pass->cs) ||
            !Classify(pass->vs->cName.c_str(), pass->ps->cName.c_str(), program) ||
            (pass->constants && std::ranges::any_of(pass->constants->table,
                [](const auto& binding) { return binding->type == RC_dx11UAV; })) ||
            !gamepass12::Read(*pass, "smp_linear", false, selected, name, nullptr, "s_distort") ||
            !ReadState(selected, state))
        {
            output.unsupported += bucket.items->size();
            continue;
        }
        const auto texture = gameparticle12::ParticleTextureName(name);
        for (const auto& item : *bucket.items)
        {
            Draw draw;
            draw.program = program;
            draw.state = state;
            draw.texture = texture;
            if (!item.pVisual || texture.empty())
            {
                ++output.unsupported;
                continue;
            }
            if (program == Program::Particle)
            {
                if (!particles)
                {
                    ++output.empty;
                    continue;
                }
                const auto first = output.particles.quads.size();
                auto cull = gameparticle12::Cull::None;
                const auto result = PS::CaptureNativeDistortionParticle(
                    *item.pVisual, output.particles, name, cull);
                if (result != PS::DistortionParticle::Ready)
                {
                    if (result == PS::DistortionParticle::Hud) ++output.hud;
                    else if (result == PS::DistortionParticle::Empty) ++output.empty;
                    else ++output.unsupported;
                    continue;
                }
                draw.firstQuad = static_cast<uint32_t>(first);
                draw.quadCount = static_cast<uint32_t>(output.particles.quads.size() - first);
                draw.state.cull = cull == gameparticle12::Cull::None ? D3D12_CULL_MODE_NONE :
                    cull == gameparticle12::Cull::CCW ? D3D12_CULL_MODE_BACK : D3D12_CULL_MODE_FRONT;
            }
            else
            {
                auto* object = smart_cast<CObject*>(item.pObject);
                if (item.pObject && item.pObject->renderable_HUD())
                {
                    ++output.hud;
                    continue;
                }
                const auto geometry = object ? CaptureDynamicSurface(*object, *item.pVisual, readLod(item.ssa)) :
                    std::nullopt;
                if (!geometry || !geometry->window.geometry.indexCount)
                {
                    ++output.unsupported;
                    continue;
                }
                draw.identity = {object->ID(), geometry->objectGeneration, geometry->childOrdinal};
                draw.window = geometry->window;
                std::memcpy(draw.placement.data(), &item.Matrix, sizeof(item.Matrix));
            }
            output.draws.push_back(std::move(draw));
        }
    }
}
