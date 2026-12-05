#include "stdafx.h"
#include "../../xr_3da/ps_instance.h"
#include "../../xr_3da/customhud.h"
#include "../xrRender/FBasicVisual.h"
#include "../../xr_3da/XR_IOConsole.h"
#include "../../xr_3da/xr_ioc_cmd.h"
#ifdef OGSR_ENABLE_EXPERIMENTAL_DX12_GAME_BRIDGE
#include "../../xr_3da/GameDx12ParticleCapture.h"
#include "../../xr_3da/GameDx12ParticleRenderer.h"
#include "../../xr_3da/GameDx12Surface.h"
#include "../../xr_3da/GameDx12WorldEmissive.h"
#include "../../xr_3da/GameDx12Distortion.h"
#include "../../xr_3da/xr_object.h"
#include "../xrRender/FSkinned.h"
#include "../xrRender/FVisual.h"
#include "../xrRender/FProgressive.h"
#include "../../xr_3da/x_ray.h"
#include "../xrRender/SkeletonCustom.h"
#include <cstdlib>
#include <cstring>
#endif

float g_fSCREEN;

extern float r_dtex_paralax_range;
extern float r_ssaDISCARD;
extern float r_ssaLOD_A;
extern float r_ssaLOD_B;
extern float r_ssaGLOD_start, r_ssaGLOD_end;

void render_main::init()
{
}

void render_main::calculate_static()
{
    static_calc_frame = Device.dwFrame;

    static_waiter = TTAPI->submit([] {
        ZoneScoped;

        RImplementation.HOM.DispatchRender();

        auto& dsgraph_main = RImplementation.get_imm_context();

        Device.Statistic->RenderCALC.Begin();
        dsgraph_main.r_pmask(true, true, true); // enable priority "0,1",+ capture wmarks

        dsgraph_main.main_pass = true;
        dsgraph_main.phase = CRender::PHASE_NORMAL;
        dsgraph_main.marker++;

        RImplementation.main_pass_static(dsgraph_main);
    });
}

void render_main::ensure_calculate_static()
{
    if (static_calc_frame != Device.dwFrame)
    {
        calculate_static();
    }
}

void render_main::calculate_dynamic()
{
    dynamic_waiter = TTAPI->submit([] {
        ZoneScoped;

        // ждем партиклы тут
        RImplementation.calculate_particles_wait();

        // ждем кости тут же
        RImplementation.calculate_bones_wait();

        auto& dsgraph_main = RImplementation.get_imm_context();

        RImplementation.main_pass_dynamic(dsgraph_main);

        Device.Statistic->RenderCALC.End();
    });
}

void render_main::wait_static() const
{
    if (static_waiter.valid())
        static_waiter.wait();
}

void render_main::wait_dynamic() const
{
    if (dynamic_waiter.valid())
        dynamic_waiter.wait();
}

void render_main::sync() const
{
    // just to be safe

    wait_static();

    wait_dynamic();
}


// IC bool pred_sp_sort(ISpatial* _1, ISpatial* _2)
//{
//     float d1 = _1->spatial.sphere.P.distance_to_sqr(Device.vCameraPosition);
//     float d2 = _2->spatial.sphere.P.distance_to_sqr(Device.vCameraPosition);
//     return d1 < d2;
// }

constexpr u32 batch_size = 5;

void CRender::calculate_particles_async(bool owner)
{
    if (!ps_r2_ls_flags_ext.test(R2FLAGEXT_DISABLE_PARTICLES))
    {
        CFrustum v{};
        v.CreateFromMatrix(Device.mFullTransform, FRUSTUM_P_LRTB + FRUSTUM_P_FAR);

        g_SpatialSpace->q_frustum(lstParticlesCalculation, 0, STYPE_RENDERABLE | STYPE_PARTICLE, v);

        if (owner)
        {
            for (auto* spatial : lstParticlesCalculation)
            {
                if (auto* instance = smart_cast<CPS_Instance*>(spatial); instance && !instance->Locked())
                    instance->PerformFrame();
            }
            lstParticlesCalculation.clear();
            return;
        }

        //Msg("Particles calculation: %d objects", lstParticlesCalculation.size());

        auto calculate_particles = [this] {
            ZoneScoped;

            CTimer t_total;

            t_total.Start();

            // (almost) Exact sorting order (front-to-back)
            // std::sort(lstParticlesCalculation.begin(), lstParticlesCalculation.end(), pred_sp_sort);

            xr_vector<CPS_Instance*> batch;

            // Traverse
            for (const auto& spatial : lstParticlesCalculation)
            {
                if (const auto ps = smart_cast<CPS_Instance*>(spatial))
                {
                    // is it correct ???

                    // vis_data& v_orig = ps->renderable.visual->getVisData();

                    // Fvector pos;
                    // ps->renderable.xform.transform_tiny(pos, v_orig.sphere.P);

                    // if (!ps->renderable.visual->ignore_optimization && !InFieldOfViewR(pos, ps_r__opt_dist, false))
                    //    continue;

                    batch.emplace_back(ps);

                    if (batch.size() > batch_size)
                    {
                        const xr_vector<CPS_Instance*> t = batch;

                        batch.clear();

                        particles_pool.submit_detach([](const xr_vector<CPS_Instance*>& l) {
                            for (CPS_Instance* instance : l)
                            {
                                instance->PerformFrame();   
                            }
                        }, t);
                    }
                }
            }

            if (!batch.empty())
            {
                const xr_vector<CPS_Instance*> t = batch;

                batch.clear();

                particles_pool.submit_detach(
                    [](const xr_vector<CPS_Instance*>& l) {
                        for (CPS_Instance* instance : l)
                        {
                            instance->PerformFrame();
                        }
                    },
                    t);
            }

            particles_pool.wait_for_tasks();

            if (t_total.GetElapsed_ms() > 5)
            {
                MsgDbg("Long PerformAllTheWork !!! duration [%d]ms. updated: %d objects!", t_total.GetElapsed_ms(), lstParticlesCalculation.size());
            }
        };

        if (ps_r2_ls_flags.test(R2FLAG_EXP_MT_PARTICLES))
        {
            particles_async_awaiter = TTAPI->submit(calculate_particles);
        }
        else
        {
            calculate_particles();
        }
    }
}

void CRender::calculate_particles_wait()
{
    if (particles_async_awaiter.valid())
    {
        particles_async_awaiter.wait();
    }
}

#include "../../Include/xrRender/Kinematics.h"

void CRender::calculate_bones_async(bool owner)
{
    if (ps_r2_ls_flags.test(R2FLAG_EXP_MT_BONES))
    {
        CFrustum v{};
        v.CreateFromMatrix(Device.mFullTransform, FRUSTUM_P_LRTB + FRUSTUM_P_FAR);

        g_SpatialSpace->q_frustum(lstBonesCalculation, 0, STYPE_RENDERABLE, v);

        auto calculate_bones = [this] {
            ZoneScoped;

            // (almost) Exact sorting order (front-to-back)
            // std::sort(lstBonesCalculation.begin(), lstBonesCalculation.end(), pred_sp_sort);
#pragma todo("Simp: Раскомментировать когда будет новый TTP")
            /*if (lstBonesCalculation.size() > 12)
            {
                 poolstl::for_each_chunk(poolstl::par.on(*TTAPI)
                    , lstBonesCalculation.begin()
                    , lstBonesCalculation.end(), [](auto spatial) 
                    {
                        if (IRenderable* renderable = spatial->dcast_Renderable())
                        {
                            if (renderable->renderable.visual && renderable->renderable.visual->dcast_PKinematics())
                                if (IKinematics* pKin = renderable->renderable.visual->dcast_PKinematics())
                                {
                                    pKin->CalculateBones(TRUE);
                                }
                        }
                    });
            }
            else*/
            {
                // Traverse frustums
                for (auto spatial : lstBonesCalculation)
                {
                    if (IRenderable* renderable = spatial->dcast_Renderable())
                    {
                        if (!renderable->renderable.visual)
                            continue;
                        if (!renderable->renderable.visual->dcast_PKinematics())
                            continue;

                        if (IKinematics* pKin = renderable->renderable.visual->dcast_PKinematics())
                        {
                            pKin->CalculateBones(TRUE);
                        }
                    }
                }
            }
        };

        if (owner)
        {
            calculate_bones();
            lstBonesCalculation.clear();
        }
        else
            bones_async_awaiter = TTAPI->submit(calculate_bones);
    }
}

void CRender::calculate_bones_wait()
{
    if (bones_async_awaiter.valid())
    {
        bones_async_awaiter.wait();
    }
}

bool CRender::ShouldSkipRender()
{
    IMainMenu* pMainMenu = g_pGamePersistent ? g_pGamePersistent->m_pMainMenu : nullptr;
    const bool bMenu = pMainMenu ? pMainMenu->CanSkipSceneRendering() : false;

    if (!(g_pGameLevel && g_hud) || bMenu /*|| (!ps_r2_ls_flags_ext.test(R2FLAGEXT_RENDER_ON_PREFETCH) && Device.dwPrecacheFrame > 0)*/)
    {
        return true;
    }
    return false;
}

void CRender::ExportLights()
{
    ZoneScoped;

    g_SpatialSpace->q_sphere(lstLights, 0, STYPE_LIGHTSOURCE, Device.vCameraPosition, EPS_L);

    for (const auto& spatial : lstLights)
    {
        update_sector(light_sectors_xrc, spatial);

        const auto& sector_id = spatial->spatial.sector_id;
        if (sector_id == IRender_Sector::INVALID_SECTOR_ID)
        {
            continue; // disassociated from S/P structure
        }

        VERIFY(spatial->spatial.type & STYPE_LIGHTSOURCE);

        // lightsource
        light* L = smart_cast<light*>(spatial->dcast_Light());
        R_ASSERT(L);

        //const float lod = L->get_LOD();
        //if (lod > EPS_L)
        {
            Lights.add_light(L);
        }
    }

    g_SpatialSpace->q_frustum(lstLights, 0, STYPE_LIGHTSOURCE, ViewBase);

    // Traverse frustums
    for (auto spatial : lstLights)
    {
        // lightsource
        light* L = smart_cast<light*>(spatial->dcast_Light());
        R_ASSERT(L);

        if (Device.dwFrame == L->frame_render)
            continue;

        update_sector(light_sectors_xrc, spatial);

        const auto& sector_id = spatial->spatial.sector_id;
        if (sector_id == IRender_Sector::INVALID_SECTOR_ID)
        {
            continue; // disassociated from S/P structure
        }

        const float lod = L->get_LOD();
        if (lod > EPS_L)
        {
            bool can_add = true;

            if (HOM.Allowed())
            {
                vis_data& vis = L->get_homdata();
                can_add = HOM.visible(vis);
            }

            if (can_add)
                Lights.add_light(L);
        }
    }
}

void CRender::UpdateSectors()
{
    ZoneScoped;

    static CFrustum v{};
    v.CreateFromMatrix(Device.mFullTransform, FRUSTUM_P_LRTB + FRUSTUM_P_FAR);

    g_SpatialSpace->q_frustum(lstUpdateSector, 0, STYPE_RENDERABLE, v);

    // (almost) Exact sorting order (front-to-back)
    // std::sort(lstParticlesCalculation.begin(), lstParticlesCalculation.end(), pred_sp_sort);

#pragma todo("Simp: Раскомментировать когда будет новый TTP")
    /*if (lstUpdateSector.size() > 16)
    {
        poolstl::for_each_chunk(poolstl::par.on(*TTAPI)
                    , lstUpdateSector.begin()
                    , lstUpdateSector.end(), [this](auto spatial) 
                    {
                        update_sector(renderable_sectors_xrc, spatial);
                    });
    }
    else*/
    {
        // Traverse frustums
        for (auto spatial : lstUpdateSector)
        {
            update_sector(renderable_sectors_xrc, spatial);
        }
    }
}

void CRender::CalculateViewThresholds(u32 width, u32 height)
{
    const float fov_factor = _sqr(90.f / Device.fFOV);
    g_fSCREEN = float(width * height) * fov_factor * (EPS_S + ps_r__LOD);

    r_ssaDISCARD = _sqr(ps_r__ssaDISCARD) / g_fSCREEN;

    r_ssaLOD_A = _sqr(ps_r2_ssaLOD_A / 3) / g_fSCREEN;
    r_ssaLOD_B = _sqr(ps_r2_ssaLOD_B / 3) / g_fSCREEN;

    r_ssaGLOD_start = _sqr(ps_r__GLOD_ssa_start / 3) / g_fSCREEN;
    r_ssaGLOD_end = _sqr(ps_r__GLOD_ssa_end / 3) / g_fSCREEN;

    r_dtex_paralax_range = ps_r2_df_parallax_range * g_fSCREEN / (1024.f * 768.f);
}

#ifdef OGSR_ENABLE_EXPERIMENTAL_DX12_GAME_BRIDGE
bool GameDx12UseR4ParticleSubmissions() noexcept
{
    static const bool enabled = [] {
        const auto* draw = std::getenv("OGSR_DX12_GAME_PARTICLES");
        const auto* source = std::getenv("OGSR_DX12_GAME_PARTICLE_SUBMISSIONS");
        return draw && source && std::strcmp(draw, "1") == 0 && std::strcmp(source, "1") == 0;
    }();
    return enabled;
}

gameparticle12::Admission GameDx12CaptureR4ParticleSubmissions(gameparticle12::Snapshot& snapshot,
    gameparticle12::WorldSubmissions& source, gameparticle12::HudCapture* hud,
    const gameparticle12::CaptureViewport& viewport, bool captureParticles)
{
    return RImplementation.CaptureParticleSubmissions(snapshot, source, hud, viewport, captureParticles);
}

namespace
{
std::optional<gameorder12::SelectedDynamicSurface> CaptureDynamicSurface(
    CObject& object, dxRender_Visual& visual, float lod)
{
    const auto generation = object.Dx12Generation();
    auto* skeleton = smart_cast<CKinematics*>(object.Visual());
    auto* child = smart_cast<CSkeletonX*>(&visual);
    if (!generation || !skeleton || !child ||
        std::ranges::count(skeleton->children, &visual) != 1)
        return std::nullopt;
    const auto ordinal = child->OriginalChildIndex();
    if (ordinal >= skeleton->children.size())
        return std::nullopt;

    gameorder12::SelectedWindow selection{};
    if (auto* mesh = smart_cast<CSkeletonX_PM*>(&visual))
    {
        if (!mesh->CaptureIndexWindow(lod, selection.ordinal, selection.geometry))
            return std::nullopt;
    }
    else if (auto* mesh = smart_cast<CSkeletonX_ST*>(&visual))
    {
        if (!mesh->CaptureIndexWindow(selection.geometry))
            return std::nullopt;
    }
    else
        return std::nullopt;
    return gameorder12::SelectedDynamicSurface{generation, ordinal, selection};
}

#include "GameDx12WorldEmissiveCapture.inl"
#include "GameDx12DistortionCapture.inl"

bool MatchesSurfaceVertexProgram(std::string_view name, std::string_view program, bool dynamic) noexcept
{
    // VS скининга R4 имеет суффикс _0.._4. У статики ожидается базовое имя.
    return name == program || (dynamic && name.size() == program.size() + 2 && name.starts_with(program) &&
        name[program.size()] == '_' && name.back() >= '0' && name.back() <= '4');
}
}

uint32_t CRender::FindDx12LevelVisualId(const dxRender_Visual* visual)
{
    if (m_dx12LevelVisualIds.empty())
    {
        // Построить целиком, чтобы после неудачной подготовки следующий кадр не увидел частичный индекс.
        decltype(m_dx12LevelVisualIds) ids;
        ids.reserve(Visuals.size());
        for (uint32_t index = 0; index < Visuals.size(); ++index)
        {
            if (!Visuals[index])
                continue;
            const auto [entry, inserted] = ids.try_emplace(Visuals[index], index);
            if (!inserted)
                entry->second = UINT32_MAX;
        }
        m_dx12LevelVisualIds.swap(ids);
    }
    const auto entry = m_dx12LevelVisualIds.find(visual);
    return entry == m_dx12LevelVisualIds.end() ? UINT32_MAX : entry->second;
}

gameparticle12::Admission CRender::CaptureParticleSubmissions(gameparticle12::Snapshot& snapshot,
    gameparticle12::WorldSubmissions& source, gameparticle12::HudCapture* hud,
    const gameparticle12::CaptureViewport& viewport, bool captureParticles)
{
    using gameparticle12::Admission;
    if (!Device.bNativeDx12Viewport || !Device.OnMainThread())
        return Admission::Renderer;
    if (!g_SpatialSpace)
        return Admission::Spatial;
    if (!g_pGameLevel || !g_pGameLevel->bReady)
        return Admission::Level;
    if (!g_pGamePersistent)
        return Admission::Persistent;
    if (snapshot.frame != Device.dwFrame || source.frame.frame != snapshot.frame)
        return Admission::Frame;
    if (!source.frame.scene || !snapshot.session || !snapshot.epoch ||
        source.frame.session != snapshot.session || source.frame.epoch != snapshot.epoch)
        return Admission::Identity;
    if (source.frame.domain != gameorder12::Domain::World)
        return Admission::Domain;
    if (!viewport.width || !viewport.height || !Device.dwWidth || !Device.dwHeight)
        return Admission::Viewport;
    if (ShouldSkipRender())
        return Admission::SceneSkipped;
    if (!viewport.Matches(Device.dwWidth, Device.dwHeight, Device.mFullTransform.m))
        return Admission::Camera;

    source.frame.viewProjection = viewport.worldViewProjection;
    const bool disabled = ps_r2_ls_flags_ext.test(R2FLAGEXT_DISABLE_PARTICLES);
    const bool drawParticles = captureParticles && !disabled;
    if (std::exchange(m_bFirstFrameAfterReset, false))
        return Admission::FirstFrameAfterReset;

    if (drawParticles && hud)
    {
        hud->snapshot.session = snapshot.session;
        hud->snapshot.epoch = snapshot.epoch;
        hud->snapshot.frame = snapshot.frame;
        hud->snapshot.mode = gameparticle12::CaptureMode::Submitted;
        auto& view = hud->submitted.view;
        view.identity = source.frame;
        view.identity.domain = gameorder12::Domain::Hud;
        std::memcpy(view.identity.viewProjection.data(), &Device.mFullTransform_hud2, sizeof(Fmatrix));
        for (size_t index = 0; index < view.identity.viewProjection.size(); index += 4)
            view.identity.viewProjection[index] *= viewport.horizontalScale;
        const auto& projection = Device.mProject_hud2;
        view.projectionDepth = {projection._33, projection._43, projection._34, projection._44};
    }

    // Камера готова, TTAPI этого кадра ещё не запущен.
    r_main.sync();
    calculate_particles_wait();
    calculate_bones_wait();
    if (update_sectors_awaiter.valid())
        update_sectors_awaiter.wait();

    // HOM, portals, SSA, CPU skin/particle selection и raster используют общий clip-space.
    // Адаптация действует только в синхронном owner-обходе. История и UI сохраняют свои матрицы.
    struct SceneCamera
    {
        CFrustum& frustum;
        CFrustum originalFrustum;
        Fmatrix projection, full, inverse;

        explicit SceneCamera(CFrustum& base, const gameparticle12::CaptureViewport& viewport)
            : frustum(base), originalFrustum(base), projection(Device.mProject),
              full(Device.mFullTransform), inverse(Device.mInvFullTransform)
        {
            if (viewport.horizontalScale == 1.0f)
                return;
            for (auto& row : Device.mProject.m)
                row[0] *= viewport.horizontalScale;
            std::memcpy(&Device.mFullTransform, viewport.worldViewProjection.data(), sizeof(Fmatrix));
            Device.mInvFullTransform.invert_44(Device.mFullTransform);
            frustum.CreateFromMatrix(Device.mFullTransform, FRUSTUM_P_LRTB + FRUSTUM_P_FAR);
        }

        ~SceneCamera()
        {
            Device.mProject = projection;
            Device.mFullTransform = full;
            Device.mInvFullTransform = inverse;
            frustum = originalFrustum;
        }
    } camera(ViewBase, viewport);

    struct BorrowedSpatials
    {
        CRender& owner;
        ~BorrowedSpatials()
        {
            owner.lstParticlesCalculation.clear();
            owner.lstBonesCalculation.clear();
            owner.lstRenderables.clear();
            owner.lstUpdateSector.clear();
        }
    } borrowed{*this};
    CalculateViewThresholds(viewport.width, viewport.height);
    if (drawParticles)
        calculate_particles_async(true);
    calculate_bones_async(true);
    UpdateSectors();

    auto& graph = get_imm_context();
    struct ResetGraph
    {
        R_dsgraph_structure& graph;
        ~ResetGraph() { graph.reset(); }
    } reset{graph};
    graph.r_pmask(true, true, true);
    graph.phase = PHASE_NORMAL;
    graph.main_pass = true;
    graph.captureWorldParticles = true;
    ++graph.marker;
    HOM.DispatchRender();
    main_pass_static(graph);
    main_pass_dynamic(graph, true);
    if (auto* emissive = gameworldemissive12::Capture::Current())
        CaptureWorldEmissive(*emissive, source.frame, graph.mapEmissive, [&](dxRender_Visual* visual, float distance)
        {
            return rimp_select_sh_dynamic(visual, distance, false, PHASE_NORMAL);
        });
    if (auto* distortion = gamedistortion12::Capture::Current(); distortion && o.distortion_enabled)
        CaptureWorldDistortion(*distortion, source.frame, graph.mapDistort, drawParticles,
            [&](float ssa) { return calcLOD(ssa); });
    if (!captureParticles)
        return disabled ? Admission::Disabled : Admission::Ready;
    if (drawParticles && graph.malformedParticleGroup)
        return Admission::MalformedGroup;

    const auto& environment = g_pGamePersistent->Environment();
    if (!environment.CurrentEnv)
        return Admission::Level;
    const auto& weather = *environment.CurrentEnv;
    auto& stockConstants = source.stockConstants;
    stockConstants.viewProjection = viewport.worldViewProjection;
    const auto& eye = Device.vCameraPosition;
    stockConstants.camera = {eye.x, eye.y, eye.z, 1};
    stockConstants.ambient = {weather.ambient.x, weather.ambient.y, weather.ambient.z, weather.weight};
    stockConstants.hemi = {weather.hemi_color.x, weather.hemi_color.y, weather.hemi_color.z, weather.hemi_color.w};
    stockConstants.sunColor = {weather.sun_color.x, weather.sun_color.y, weather.sun_color.z, 0};
    Fvector sunDirection = weather.sun_dir;
    sunDirection.normalize_safe();
    stockConstants.sunDirection = {sunDirection.x, sunDirection.y, sunDirection.z, 0};
    stockConstants.fogColor = {weather.fog_color.x, weather.fog_color.y, weather.fog_color.z, 0};
    const auto& vp = Device.mFullTransform;
    const float x = vp._14 + vp._13, y = vp._24 + vp._23, z = vp._34 + vp._33;
    const float fogScale = 1.0f / (std::hypot(x, y, z) * (weather.fog_far - weather.fog_near));
    stockConstants.fogPlane = {-x * fogScale, -y * fogScale, -z * fogScale,
        1.0f - (vp._44 + vp._43) * fogScale + weather.fog_near / (weather.fog_far - weather.fog_near)};
    stockConstants.options[0] = CApplication::CheckCsCopMode() ? 1u : 0u;
    stockConstants.options[1] = ps_r2_ls_flags.test(R2FLAG_SSFX_HEIGHT_FOG) ? 1u : 0u;

    struct BorrowedDraw
    {
        dxRender_Visual* visual;
        const char* texture;
        gameparticle12::SelectedDraw value;
    };
    std::vector<BorrowedDraw> leaves;
    std::unordered_map<const IRenderable*, uint32_t> instances;
    std::unordered_map<const dxRender_Visual*, uint32_t> parts;
    std::unordered_map<const SPass*, uint32_t> passes;
    uint64_t ordinal = 0;
    struct Unmatched
    {
        const char* reason;
        IRenderable* owner;
        dxRender_Visual* visual;
        const SPass* pass;
        gameorder12::Phase phase;
        uint8_t group, passIndex;
        uint64_t ordinal;
    };
    std::optional<Unmatched> firstUnmatched;
    const auto unmatched = [&](Unmatched entry, size_t count = 1)
    {
        source.unmatchedTransparency += count;
        if (!firstUnmatched)
            firstUnmatched = entry;
    };
    const auto token = [](auto& table, auto* key)
    {
        if (table.size() >= UINT32_MAX)
            throw std::length_error("R4 submission tokens exhausted");
        return table.try_emplace(key, static_cast<uint32_t>(table.size() + 1)).first->second;
    };
    const auto admit = [&](IRenderable* owner, dxRender_Visual* visual, const Fmatrix& placement, const SPass* pass,
        gameorder12::Phase phase, uint8_t group, uint8_t passIndex, float squaredDistance, float lodSsa = 0.0f)
    {
        const auto drawOrdinal = ++ordinal;
        if (!visual || !pass || !pass->state || !pass->state->state)
            return;
        if (!pass->state->state->HasNativeColorBlend())
        {
            if (visual->getType() == MT_PARTICLE_EFFECT)
                ++snapshot.counts.unsupported;
            return;
        }
        const auto makeOrder = [&]
        {
            gameorder12::Draw order;
            order.phase = phase;
            order.priorityGroup = group;
            order.passIndex = passIndex;
            order.squaredDistance = squaredDistance;
            order.ordinal = drawOrdinal;
            order.pass = token(passes, pass);
            order.instance = owner ? token(instances, owner) : 0;
            order.part = token(parts, visual);
            if (auto* object = smart_cast<CObject*>(owner))
                order.objectId = object->ID();
            std::memcpy(order.placement.data(), &placement, sizeof(Fmatrix));
            return order;
        };
        if (visual->getType() != MT_PARTICLE_EFFECT)
        {
            const auto reject = [&](const char* reason)
            {
                unmatched({reason, owner, visual, pass, phase, group, passIndex, drawOrdinal});
            };
            const std::string_view vs = pass->vs ? pass->vs->cName.c_str() : "";
            const std::string_view ps = pass->ps ? pass->ps->cName.c_str() : "";
            gamepass12::State state;
            // У штатного dumb/dumb с ZERO/ONE нет зависимости порядка ни в одной очереди.
            // Проверяем фактические color/depth/stencil и UAV до проверки фазы.
            if (ps == "dumb" && MatchesSurfaceVertexProgram(vs, ps, owner != nullptr) &&
                (!pass->gs || !pass->gs->sh) && (!pass->hs || !pass->hs->sh) && (!pass->ds || !pass->ds->sh) &&
                (!pass->constants || std::ranges::none_of(pass->constants->table,
                    [](const auto& binding) { return binding->type == RC_dx11UAV; })) &&
                pass->state->state->ReadNativePassState(state) && gamepass12::PreservesForwardTargets(state))
                return;
            if (phase == gameorder12::Phase::Opaque || passIndex || vs.empty() || ps.empty())
            {
                reject(phase == gameorder12::Phase::Opaque ? "opaque_queue" :
                    passIndex ? "extra_pass" : "missing_shader");
                return;
            }
            const bool matchingProgram = MatchesSurfaceVertexProgram(vs, ps, owner != nullptr);
            const auto transparency = gameaux12::ClassifySelectedTransparency(matchingProgram, ps);
            const bool water = transparency == gameaux12::TransparentMaterial::Water;
            const bool glass = transparency == gameaux12::TransparentMaterial::Glass;
            const auto stockFamily = glass ?
                (owner ? gamestockforward12::Family::DynamicGlass : gamestockforward12::Family::StaticGlass) :
                gamestockforward12::Classify(vs, ps);
            const bool stock = stockFamily != gamestockforward12::Family::None;
            const char* texture = nullptr;
            uint32_t blend = 0;
            if (!water && !glass && !stock)
            {
                reject("shader_family");
                return;
            }
            if (!gamepass12::Read(*pass, "smp_base", false, state, texture))
            {
                reject("base_binding_or_state");
                return;
            }
            gamestockforward12::Pass stockPass;
            if (stock)
            {
                if (gamestockforward12::IsDynamic(stockFamily) != (owner != nullptr) ||
                    (!owner && visual->getType() != MT_NORMAL && visual->getType() != MT_PROGRESSIVE) ||
                    !gamestockforward12::ReadPipelineKey(stockFamily, state, stockPass.pipeline))
                {
                    reject("stock_program_geometry_or_state");
                    return;
                }
                if (gamestockforward12::IsDistortionColor(stockFamily) &&
                    !gamedistortion12::ClassifyVertex(vs, stockPass.distortionVertex))
                {
                    reject("stock_distortion_color_vertex");
                    return;
                }
                if (!owner)
                {
                    const auto* mesh = smart_cast<Fvisual*>(visual);
                    if (!mesh || !mesh->rm_geom._get() || mesh->dwPrimitives > UINT32_MAX / 3)
                    {
                        reject("stock_static_index_window");
                        return;
                    }
                    stockPass.window = {mesh->vBase, mesh->vCount, mesh->iBase, mesh->dwPrimitives * 3,
                        mesh->rm_geom->vb_stride};
                    if (visual->getType() == MT_PROGRESSIVE)
                    {
                        const auto* progressive = smart_cast<FProgressive*>(visual);
                        uint32_t ordinal = 0;
                        const auto* window = progressive ? progressive->SelectWindow(calcLOD(lodSsa), ordinal) : nullptr;
                        if (!window || window->offset > UINT32_MAX - mesh->iBase)
                        {
                            reject("stock_progressive_index_window");
                            return;
                        }
                        stockPass.window = {mesh->vBase, window->num_verts, mesh->iBase + window->offset,
                            uint32_t{window->num_tris} * 3, mesh->rm_geom->vb_stride, ordinal};
                    }
                }
                if (glass)
                {
                    using gameworldemissive12::IsEmptyAuxiliaryStage;
                    if (!IsEmptyAuxiliaryStage(pass->gs) || !IsEmptyAuxiliaryStage(pass->hs) ||
                        !IsEmptyAuxiliaryStage(pass->ds) || !IsEmptyAuxiliaryStage(pass->cs) ||
                        (pass->constants && std::ranges::any_of(pass->constants->table,
                            [](const auto& binding) { return binding->type == RC_dx11UAV; })))
                    {
                        reject("glass_auxiliary_shader_stage");
                        return;
                    }
                    const char* bound = nullptr;
                    if (!gamepass12::Read(*pass, "smp_rtlinear", false, state, bound, nullptr, "s_env") ||
                        !gamepass12::ConvertSampler(state.sampler, stockPass.pipeline.lightmap))
                    {
                        reject("glass_environment_binding_or_sampler");
                        return;
                    }
                    auto cube = gameparticle12::ParticleTextureName(bound ? bound : "");
                    if (cube.empty() || cube.starts_with("$"))
                    {
                        reject("glass_environment_texture_name");
                        return;
                    }
                    stockPass.lightmapHemiEnv[2] = "@cube:" + std::move(cube);
                    if (owner)
                    {
                        if (auto* objectLighting = smart_cast<CROS_impl*>(owner->renderable_ROS()))
                        {
                            objectLighting->update_smooth(owner);
                            stockPass.glassLight = {0.75f * objectLighting->get_hemi(), 0.75f * objectLighting->get_sun()};
                        }
                        if (stockConstants.options[1])
                        {
                            Fmatrix inverse;
                            if (!inverse.invert_b(placement))
                            {
                                reject("glass_placement_inverse");
                                return;
                            }
                            stockPass.glassHeightPlane = {inverse._12, inverse._22, inverse._32, inverse._42};
                        }
                    }
                }
                else if (stockFamily == gamestockforward12::Family::LightmapEnvironment)
                {
                    constexpr const char* bindings[]{"s_lmap", "s_hemi", "s_env"};
                    for (size_t i = 0; i < std::size(bindings); ++i)
                    {
                        const char* bound = nullptr;
                        gamepass12::Sampler sampler;
                        if (!gamepass12::Read(*pass, "smp_rtlinear", false, state, bound, nullptr, bindings[i]) ||
                            !gamepass12::ConvertSampler(state.sampler, sampler))
                        {
                            reject("stock_lightmap_binding_or_sampler");
                            return;
                        }
                        if (i == 2 && std::string_view(bound) == "$user$env_s0")
                            bound = environment.Current[0] ? environment.Current[0]->sky_texture_env_name.c_str() : nullptr;
                        if (bound)
                            stockPass.lightmapHemiEnv[i] = gameparticle12::ParticleTextureName(bound);
                        if (stockPass.lightmapHemiEnv[i].empty())
                        {
                            reject("stock_lightmap_texture_name");
                            return;
                        }
                        if (i == 2)
                            stockPass.lightmapHemiEnv[i].insert(0, "@cube:");
                        stockPass.pipeline.lightmap = sampler;
                    }
                }
            }
            else if (!gameparticle12::ReadSelectedSoftBlend(state, blend) || blend != 1)
            {
                reject("blend_contract");
                return;
            }
            auto image = gameparticle12::ParticleTextureName(texture);
            if (image.empty())
            {
                reject("texture_name");
                return;
            }
            auto order = makeOrder();
            const auto surface = glass ? gameorder12::Surface::Glass :
                water ? gameorder12::Surface::Water : gameorder12::Surface::StockForward;
            if (owner)
            {
                auto* object = smart_cast<CObject*>(owner);
                const auto dynamic = object ? CaptureDynamicSurface(*object, *visual, calcLOD(lodSsa)) : std::nullopt;
                if (!dynamic)
                {
                    reject("dynamic_part_or_index_window");
                    return;
                }
                if (stock)
                    source.stockPasses.emplace(order.ordinal, std::move(stockPass));
                source.surfaces.push_back({order, surface, std::move(image), dynamic});
                return;
            }
            const auto visualId = FindDx12LevelVisualId(visual);
            if (visualId == UINT32_MAX)
            {
                reject("static_visual_identity");
                return;
            }
            order.levelVisualId = visualId;
            if (stock)
                source.stockPasses.emplace(order.ordinal, std::move(stockPass));
            source.surfaces.push_back({order, surface, std::move(image), {}});
            return;
        }
        if (!drawParticles)
            return;
        // Выход deffer_particle привязан к G-buffer. Переопределения
        // принимаются только при совпадении реально выбранных VS и PS.
        if (!pass || !pass->vs || !pass->ps ||
            std::strcmp(pass->vs->cName.c_str(), "particle") ||
            std::strcmp(pass->ps->cName.c_str(), "particle"))
        {
            ++snapshot.counts.unsupported;
            return;
        }
        const char* texture = nullptr;
        gamepass12::State state;
        gameparticle12::SelectedDraw draw{};
        if (!gamepass12::Read(*pass, "smp_base", false, state, texture) ||
            !gamepass12::ConvertSampler(state.sampler, draw.sampler) ||
            !gameparticle12::ReadSelectedSoftBlend(state, draw.material.blendId))
        {
            ++snapshot.counts.unsupported;
            return;
        }
        draw.material.priority = group;
        draw.material.strictSorting = phase == gameorder12::Phase::ForwardStrict;
        draw.material.clamp = draw.sampler.address[0] == D3D12_TEXTURE_ADDRESS_MODE_CLAMP &&
            draw.sampler.address[1] == D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        draw.order = makeOrder();
        if (!gameorder12::Valid(draw.order))
        {
            ++snapshot.counts.invalid;
            return;
        }
        leaves.push_back({visual, texture, draw});
    };
    // R4 вызывает static перед dynamic одного priority group. Static
    // упорядочивает группы pass и элементы по SSA прямо перед Render.
    for (uint8_t group = 0; group < 2; ++group)
    {
        for (uint8_t passIndex = 0; passIndex < SHADER_PASSES_MAX; ++passIndex)
        {
            auto& normal = graph.mapNormalPasses[group][passIndex];
            std::vector<R_dsgraph::mapNormal_T::const_iterator> sorted;
            sorted.reserve(normal.size());
            for (auto it = normal.cbegin(); it != normal.cend(); ++it)
                sorted.push_back(it);
            std::ranges::sort(sorted, [](const auto& a, const auto& b) { return a->second.ssa > b->second.ssa; });
            for (const auto& entry : sorted)
            {
                if (!entry->first->state || !entry->first->state->state || !entry->first->state->state->HasNativeColorBlend())
                    continue;
                if (!entry->second.trees->empty())
                    unmatched({"static_tree_batch", nullptr, entry->second.trees->begin()->second.pVisual,
                        entry->first, group ? gameorder12::Phase::ForwardStatic : gameorder12::Phase::Opaque,
                        group, passIndex, 0}, entry->second.trees->size());
                auto& items = *entry->second.items;
                std::ranges::sort(items, [](const auto& a, const auto& b) { return a.ssa > b.ssa; });
                for (const auto& item : items)
                    admit(nullptr, item.pVisual, Fidentity, entry->first,
                        group ? gameorder12::Phase::ForwardStatic : gameorder12::Phase::Opaque, group, passIndex, 0, item.ssa);
            }
        }
        for (uint8_t passIndex = 0; passIndex < SHADER_PASSES_MAX; ++passIndex)
            for (const auto& entry : graph.mapMatrixPasses[group][passIndex])
                for (const auto& item : *entry.second.items)
                    admit(item.pObject, item.pVisual, item.Matrix, entry.first,
                        group ? gameorder12::Phase::ForwardDynamic : gameorder12::Phase::Opaque,
                        group, passIndex, 0, item.ssa);
    }

    // Right-node-left сохраняет порядок равных ключей исходного R4 графа.
    using Node = R_dsgraph::mapSorted_T::value_type;
    std::vector<const Node*> path;
    const Node* node = graph.mapSorted.size() ? graph.mapSorted.begin() : nullptr;
    while (node || !path.empty())
    {
        while (node)
        {
            path.push_back(node);
            node = node->right;
        }
        node = path.back();
        path.pop_back();
        const auto& element = node->second.se;
        if (element && !element->passes.empty())
            admit(node->second.pObject, node->second.pVisual, node->second.Matrix, element->passes[0]._get(),
                gameorder12::Phase::ForwardStrict, static_cast<uint8_t>(element->flags.iPriority / 2),
                0, node->first, node->first);
        node = node->left;
    }
    static uint64_t loggedEpoch = 0;
    if (firstUnmatched && (loggedEpoch != snapshot.epoch || snapshot.frame % 120 == 0))
    {
        loggedEpoch = snapshot.epoch;
        const auto& leaf = *firstUnmatched;
        const auto* object = smart_cast<CObject*>(leaf.owner);
        const auto* skin = smart_cast<CSkeletonX*>(leaf.visual);
        constexpr const char* phases[] = {"opaque", "forward_static", "forward_dynamic", "forward_strict"};
        const auto visualId = [&]
        {
            if (leaf.owner || !leaf.visual)
                return UINT32_MAX;
            const auto found = std::ranges::find(Visuals, leaf.visual);
            return found == Visuals.end() ? UINT32_MAX : static_cast<uint32_t>(found - Visuals.begin());
        }();
        Msg("ph_dx12_particles: source=r4_submissions domain=world mixed_selected_reject=%s "
            "frame=%llu session=%llu epoch=%llu scene=%llu unmatched=%llu phase=%s group=%u ordinal=%llu "
            "object_id=%u object_generation=%llu level_visual=%u child=%u visual='%s' pass=%u vs='%s' ps='%s'",
            leaf.reason, static_cast<unsigned long long>(snapshot.frame),
            static_cast<unsigned long long>(snapshot.session), static_cast<unsigned long long>(snapshot.epoch),
            static_cast<unsigned long long>(source.frame.scene), static_cast<unsigned long long>(source.unmatchedTransparency),
            phases[static_cast<unsigned>(leaf.phase)], static_cast<unsigned>(leaf.group),
            static_cast<unsigned long long>(leaf.ordinal), object ? static_cast<unsigned>(object->ID()) : UINT32_MAX,
            object ? static_cast<unsigned long long>(object->Dx12Generation()) : 0ull, visualId,
            skin ? static_cast<unsigned>(skin->OriginalChildIndex()) : UINT32_MAX,
            leaf.visual ? leaf.visual->getDebugName().c_str() : "", static_cast<unsigned>(leaf.passIndex),
            leaf.pass->vs ? leaf.pass->vs->cName.c_str() : "", leaf.pass->ps ? leaf.pass->ps->cName.c_str() : "");
    }
    std::vector<PS::OwnerParticleDraw> draws;
    draws.reserve(leaves.size());
    for (const auto& leaf : leaves)
        draws.push_back({leaf.visual, leaf.texture, &leaf.value});
    if (drawParticles)
        PS::CaptureNativeParticleDraws(draws, snapshot, source, hud);
    return disabled ? Admission::Disabled : Admission::Ready;
}
#endif

void CRender::Calculate()
{
    if (!g_pGameLevel)
        return;

    ui_is_rendering = false;
    ZoneScopedN("r2_calculate");
    IRender_Target* T = getTarget();
    CalculateViewThresholds(T->get_width(RCache), T->get_height(RCache));
    o.distortion = o.distortion_enabled;

    if (m_bFirstFrameAfterReset)
        return;

    std::copy(std::begin(grass_shader_data.pos), std::end(grass_shader_data.pos), std::begin(grass_shader_data_old.pos));
    std::copy(std::begin(grass_shader_data.dir), std::end(grass_shader_data.dir), std::begin(grass_shader_data_old.dir));

    //
    Lights.UpdateSun();

    // Clear selection
    Lights.package.clear();

    if (ShouldSkipRender())
    {
        return;
    }

    calculate_particles_async();
    calculate_bones_async();

    update_sectors_awaiter = TTAPI->submit([this] { UpdateSectors(); });
    light_waiter = TTAPI->submit([this] { ExportLights(); });

    if (ps_r2_ls_flags.test(R2FLAG_EXP_MT_RAIN))
    {
        g_pGamePersistent->Environment().StartCalculateAsync();
    }

    r_sun.init();
    r_rain.init();

    r_rain.run();
    r_sun.run();
}


IRender_Sector::sector_id_t CRender::detect_sector(xrXRC& Sectors_xrc, const Fvector& P) const
{
    Fvector dir{0, -1, 0};
    auto sector = detect_sector(Sectors_xrc, P, dir);
    if (sector == IRender_Sector::INVALID_SECTOR_ID)
    {
        dir = {.x = 0, .y = 1, .z = 0};
        sector = detect_sector(Sectors_xrc, P, dir);
    }
    return sector;
}

IRender_Sector::sector_id_t CRender::detect_sector(xrXRC& Sectors_xrc, const Fvector& P, const Fvector& dir) const
{
    // Portals model
    int id1 = -1;
    float range1 = 500.f;
    if (RImplementation.rmPortals)
    {
        Sectors_xrc.ray_query(CDB::OPT_ONLYNEAREST, RImplementation.rmPortals, P, dir, range1);
        if (Sectors_xrc.r_count())
        {
            const CDB::RESULT* RP1 = Sectors_xrc.r_begin();
            id1 = RP1->id;
            range1 = RP1->range;
        }
    }

    // Geometry model
    int id2 = -1;
    float range2 = range1;
    Sectors_xrc.ray_query(CDB::OPT_ONLYNEAREST, g_pGameLevel->ObjectSpace.GetStaticModel(), P, dir, range2);
    if (Sectors_xrc.r_count())
    {
        const CDB::RESULT* RP2 = Sectors_xrc.r_begin();
        id2 = RP2->id;
        range2 = RP2->range;
    }

    // Select ID
    int ID;
    if (id1 >= 0)
    {
        if (id2 >= 0)
            ID = (range1 <= range2 + EPS_L) ? id1 : id2; // both was found
        else
            ID = id1; // only id1 found
    }
    else if (id2 >= 0)
        ID = id2; // only id2 found
    else
        return IRender_Sector::INVALID_SECTOR_ID;

    if (ID == id1)
    {
        __try
        {
            // Take sector, facing to our point from portal
            const CDB::TRI* pTri = RImplementation.rmPortals->get_tris() + ID;
            if (!pTri)
            {
                Msg("!![%s] nullptr pTri detected! tris ID: [%d]", __FUNCTION__, ID);
                return IRender_Sector::INVALID_SECTOR_ID;
            }

            const auto& Portals = sector_portals_structure.Portals;
            if (pTri->dummy >= Portals.size())
            {
                Msg("!![%s] out of range detected! tris ID: [%d], pTri->dummy: [%u], Portals.size(): [%u]", __FUNCTION__, ID, pTri->dummy, Portals.size());
                return IRender_Sector::INVALID_SECTOR_ID;
            }

            const CPortal* pPortal = Portals.at(pTri->dummy);
            if (!pPortal)
            {
                Msg("!![%s] nullptr pPortal detected! tris ID: [%d], pTri->dummy: [%u]", __FUNCTION__, ID, pTri->dummy);
                return IRender_Sector::INVALID_SECTOR_ID;
            }

            return pPortal->getSectorFacing(P)->unique_id;
        }
        __except (ExceptStackTrace("Exception catched in " __FUNCTION__))
        {
            Msg("!![%s] possible bad tris ID: [%d]", __FUNCTION__, ID);

            { // Отключаем сектора до перезапуска двига без сохранения этого отключения в юзере
                auto it = Console->Commands.find("r2_disable_sectors");
                if (it != Console->Commands.end())
                {
                    auto* cmd = it->second;
                    cmd->SetCanSave(false);
                    cmd->Execute("on");
                }
            }

            return IRender_Sector::INVALID_SECTOR_ID;
        }
    }

    // Take triangle at ID and use it's Sector
    const CDB::TRI* pTri = g_pGameLevel->ObjectSpace.GetStaticTris() + ID;
    return pTri->sector;
}

void CRender::update_sector(xrXRC& Sectors_xrc, ISpatial* S) const
{
    if (S->spatial.type & STYPEFLAG_INVALIDSECTOR)
    {
        const auto& entity_pos = S->spatial_sector_point();
        const auto sector_id = detect_sector(Sectors_xrc, entity_pos);
        S->spatial_updatesector(sector_id);
    }
}
