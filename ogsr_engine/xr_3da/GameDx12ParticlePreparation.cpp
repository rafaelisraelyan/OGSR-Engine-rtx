#include "stdafx.h"
#include "GameDx12ParticlePreparation.h"
#include "GameDx12ParticleCapture.h"
#include "GameDx12Hud.h"
#include "GameDx12J2ABatch.h"
#include "GameDx12J2APreparation.h"
#include "IGame_Persistent.h"
#include "PS_instance.h"
#include "../Include/xrRender/RenderVisual.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <new>
#include <stdexcept>
#include "Environment.h"

namespace
{
using namespace gameparticle12;

void LogAdmission(Admission result, const CaptureViewport& viewport,
    const Snapshot& snapshot, const WorldSubmissions& source, const HudCapture& hud)
{
    struct SessionLog
    {
        uint64_t session = 0, epoch = 0, lastReportFrame = 0;
        uint32_t lastWidth = 0, lastHeight = 0, lastSourceWidth = 0, lastSourceHeight = 0;
        Admission last = Admission::Count;
        std::array<uint64_t, static_cast<size_t>(Admission::Count)> counts{};
    };
    static SessionLog log;
    if (log.session != snapshot.session || log.epoch != snapshot.epoch)
        log = {.session = snapshot.session, .epoch = snapshot.epoch};

    const bool changed = result != log.last || viewport.width != log.lastWidth ||
        viewport.height != log.lastHeight || Device.dwWidth != log.lastSourceWidth || Device.dwHeight != log.lastSourceHeight;
    const auto index = static_cast<size_t>(result);
    const uint64_t count = ++log.counts[index];
    if (count != 1 && (snapshot.frame - log.lastReportFrame < 120 || (!changed && snapshot.frame % 600 != 0)))
        return;

    constexpr std::array names{
        "ready", "empty", "particles_disabled", "first_frame_after_reset", "renderer_or_thread", "spatial",
        "level", "persistent", "frame", "session_epoch_scene", "domain", "dimensions", "should_skip_render",
        "camera_mismatch", "malformed_particle_group", "selected_emitter_mismatch"
    };
    static_assert(names.size() == static_cast<size_t>(Admission::Count));
    const auto hash = [](const void* input)
    {
        uint64_t value = 14695981039346656037ull;
        for (const auto byte : std::span(static_cast<const uint8_t*>(input), sizeof(Fmatrix)))
            value = (value ^ byte) * 1099511628211ull;
        return static_cast<unsigned long long>(value);
    };
    log.last = result;
    log.lastReportFrame = snapshot.frame;
    log.lastWidth = viewport.width;
    log.lastHeight = viewport.height;
    log.lastSourceWidth = Device.dwWidth;
    log.lastSourceHeight = Device.dwHeight;
    Msg("ph_dx12_particles: source=r4_submissions admission=%s total=%llu "
        "frame=%llu device_frame=%u session=%llu epoch=%llu scene=%llu domain=%u "
        "capture=%ux%u record=%ux%u device=%ux%u scale_x=%.9g "
        "view_hash=%016llX projection_hash=%016llX r4_vp_hash=%016llX native_vp_hash=%016llX "
        "menu=%d paused=%d precache=%u selected=%zu emitters=%zu hud_selected=%zu hud_emitters=%zu "
        "empty=%u unsupported=%u invalid=%u mixed_unmatched=%llu",
        names[index], static_cast<unsigned long long>(count), static_cast<unsigned long long>(snapshot.frame),
        Device.dwFrame, static_cast<unsigned long long>(snapshot.session), static_cast<unsigned long long>(snapshot.epoch),
        static_cast<unsigned long long>(source.frame.scene), static_cast<unsigned>(source.frame.domain),
        viewport.width, viewport.height, viewport.width, viewport.height, Device.dwWidth, Device.dwHeight,
        viewport.horizontalScale, hash(&Device.mView), hash(&Device.mProject),
        hash(&Device.mFullTransform), hash(viewport.worldViewProjection.data()),
        IsMainMenuActive(), Device.Paused() != FALSE, Device.dwPrecacheFrame, source.particles.size(),
        snapshot.emitters.size(), hud.submitted.particles.size(), hud.snapshot.emitters.size(),
        snapshot.counts.empty, snapshot.counts.unsupported, snapshot.counts.invalid,
        static_cast<unsigned long long>(source.unmatchedTransparency));
}

const char* PrepareGeometry(const Snapshot& source, bool parallel, bool verify,
    Prepared& prepared, GameDx12GRRangeStats12& gr, std::string& detail)
{
    if (!ValidLayout(source))
        return "invalid_snapshot";
    std::vector<uint8_t> valid(source.quads.size(), 255u);
    const uint32_t count = static_cast<uint32_t>(valid.size());
    const auto classify = [&](uint32_t first, uint32_t last, uint32_t)
    {
        ClassifyRange(source.quads, valid, first, last);
    };
    if (parallel && count)
    {
        if (!GameDx12GR_RunRanges(count, 256, classify, gr, detail))
            return "gr_failure";
    }
    else
        classify(0, count, 0);
    if (!BuildPackets(source, source.session, source.epoch, valid, prepared))
        return "packet_validation";
    if (verify)
    {
        std::vector<uint8_t> serial(count);
        ClassifyRange(source.quads, serial, 0, count);
        Prepared reference;
        if (serial != valid || !BuildPackets(source, source.session, source.epoch, serial, reference) ||
            !(reference == prepared))
            return "gr_verify_mismatch";
    }
    return nullptr;
}

std::vector<MaterialKey> BuildKeys(const Snapshot& snapshot, const MaterialInventory& inventory,
    std::span<const SelectedDraw> selected)
{
    std::vector<MaterialKey> keys(snapshot.emitters.size());
    for (size_t i = 0; i < snapshot.emitters.size(); ++i)
    {
        const auto& binding = inventory.bindings[i];
        if (binding.texture == UINT32_MAX)
            continue;
        keys[i] = {snapshot.emitters[i].shader, inventory.names[binding.texture],
            binding.source.blendId, binding.source.priority, snapshot.emitters[i].cull,
            binding.source.clamp, binding.source.strictSorting};
        if (!selected.empty())
            keys[i].selectedSampler = selected[i].sampler;
    }
    return keys;
}

std::optional<HudRenderInput> PrepareHud(HudCapture& capture, const gameorder12::Frame& world, bool parallel, bool verify)
{
    const auto& snapshot = capture.snapshot;
    const auto& selected = capture.submitted.particles;
    if (selected.size() != snapshot.emitters.size())
    {
        Msg("ph_dx12_particles: domain=hud state=rejected reason=emitter_count");
        return std::nullopt;
    }
    if (selected.empty())
        return std::nullopt;
    if (!MatchesHudParticleView(capture.submitted.view, snapshot, world) ||
        !std::ranges::all_of(selected, gameorder12::Valid, &SelectedDraw::order) ||
        std::adjacent_find(selected.begin(), selected.end(), [](const SelectedDraw& a, const SelectedDraw& b)
        {
            return !gameorder12::Precedes(a.order, b.order);
        }) != selected.end())
    {
        Msg("ph_dx12_particles: domain=hud state=rejected reason=view_or_selected_order");
        return std::nullopt;
    }

    HudRenderInput input;
    GameDx12GRRangeStats12 gr{};
    std::string detail;
    if (const char* failure = PrepareGeometry(snapshot, parallel, verify, input.geometry, gr, detail))
    {
        Msg("ph_dx12_particles: domain=hud state=rejected reason=%s detail='%s'", failure, detail.c_str());
        return std::nullopt;
    }
    if (!BuildIndexedMaterialInventory(snapshot,
        [&](size_t index, const std::string&, ClassicMaterialSource& out)
        {
            out = selected[index].material;
            return true;
        }, input.inventory))
    {
        Msg("ph_dx12_particles: domain=hud state=rejected reason=material_inventory");
        return std::nullopt;
    }
    input.keys = BuildKeys(snapshot, input.inventory, selected);
    input.submitted = std::move(capture.submitted);
    if (snapshot.frame % 120 == 0)
        Msg("ph_dx12_particles: domain=hud state=cpu_ready frame=%llu emitters=%zu quads=%zu",
            static_cast<unsigned long long>(snapshot.frame), input.keys.size(), input.geometry.indices.size() / 6);
    return input;
}
}

std::optional<gameparticle12::RenderInput> CaptureNativeParticles(uint64_t session, uint64_t epoch,
    uint64_t frame, uint64_t sceneGeneration, bool render, bool diagnostics, bool captureWorld,
    const gameparticle12::CaptureViewport& viewport)
{
    if (!render && !diagnostics && !captureWorld)
        return std::nullopt;
    try
    {
        using namespace gameparticle12;
        const auto captureStart = std::chrono::steady_clock::now();
        Snapshot snapshot;
        snapshot.session = session;
        snapshot.epoch = epoch;
        snapshot.frame = frame;
        const bool submitted = render && GameDx12UseR4ParticleSubmissions();
        snapshot.mode = submitted ? CaptureMode::Submitted : render ? CaptureMode::Native : CaptureMode::Diagnostic;
        std::optional<WorldSubmissions> captured;
        HudCapture hudCapture;
        auto* hud = submitted && gamehud12::Enabled() ? &hudCapture : nullptr;
        if (submitted || captureWorld)
        {
            captured.emplace().frame = {session, epoch, frame, sceneGeneration};
            auto result = GameDx12CaptureR4ParticleSubmissions(snapshot, *captured, hud, viewport, submitted);
            if (submitted && result == Admission::Ready)
            {
                if (captured->particles.size() != snapshot.emitters.size())
                    result = Admission::SelectedCount;
                else if (snapshot.emitters.empty() && hudCapture.snapshot.emitters.empty())
                    result = Admission::Empty;
            }
            LogAdmission(result, viewport, snapshot, *captured, hudCapture);
            if (!submitted)
            {
                if ((result != Admission::Ready && result != Admission::Disabled) || captured->surfaces.empty())
                    captured.reset();
            }
            else if (result != Admission::Ready && result != Admission::Empty &&
                result != Admission::Disabled && result != Admission::FirstFrameAfterReset)
                return std::nullopt;
            if (submitted && diagnostics)
                CaptureNativeParticles(session, epoch, frame, sceneGeneration, false, true, false, viewport);
        }
        const auto surfacesOnly = [&]() -> std::optional<RenderInput>
        {
            if (!captured)
                return std::nullopt;
            RenderInput output;
            output.inventory.session = output.geometry.session = session;
            output.inventory.epoch = output.geometry.epoch = epoch;
            output.inventory.frame = output.geometry.frame = frame;
            output.submitted = std::move(captured);
            return output;
        };
        if (!render && !diagnostics)
            return surfacesOnly();
        if (!submitted)
        {
            if (!g_pGamePersistent)
                return std::nullopt;
            std::vector<IRenderVisual*> roots;
            if (!render)
                roots.reserve((std::min)(static_cast<size_t>(DiagnosticMaxVisuals), g_pGamePersistent->ps_active.size()));
            for (auto* instance : g_pGamePersistent->ps_active)
            {
                if (!render && roots.size() >= DiagnosticMaxVisuals) { ++snapshot.counts.budget; break; }
                if (!instance || instance->Locked() || !instance->renderable.visual ||
                    instance->renderable_Invisible() || instance->renderable_HUD() ||
                    g_pGamePersistent->ps_destroy.find(instance) != g_pGamePersistent->ps_destroy.end())
                    continue;
                roots.push_back(instance->renderable.visual);
            }
            PS::CaptureNativeParticleRoots(roots, snapshot);
        }
        const auto prepareStart = std::chrono::steady_clock::now();
        const uint32_t count = static_cast<uint32_t>(snapshot.quads.size());
        const char* requested = std::getenv("OGSR_DX12_GAME_GR");
        const bool verify = requested && std::strcmp(requested, "verify") == 0;
        const bool parallel = verify || (requested && std::strcmp(requested, "parallel") == 0);
        GameDx12GRRangeStats12 gr{};
        std::string reason;
        Prepared prepared;
        if (const char* failure = PrepareGeometry(snapshot, parallel, verify, prepared, gr, reason))
        {
            Msg("ph_dx12_particles: state=rejected reason=%s detail='%s'", failure, reason.c_str());
            return std::nullopt;
        }
        const auto& c = snapshot.counts;
        if (diagnostics) Msg("ph_dx12_particles: state=captured_only source=%s session=%llu epoch=%llu frame=%llu active=%u "
            "roots=%u visited=%u duplicate=%u hud=%u empty=%u unsupported=%u invalid=%u budget=%u "
            "source_quads=%llu truncated_quads=%llu copied_quads=%u invalid_quads=%u emitters=%u "
            "packets=%u vertices=%u indices=%u gr=%s gr_submitted=%llu gr_completed=%llu",
            submitted ? "r4_submissions" : "ps_active", static_cast<unsigned long long>(session), static_cast<unsigned long long>(epoch),
            static_cast<unsigned long long>(snapshot.frame), static_cast<unsigned>(g_pGamePersistent->ps_active.size()),
            c.roots, c.visited, c.duplicate, c.hud, c.empty, c.unsupported, c.invalid, c.budget,
            static_cast<unsigned long long>(c.sourceQuads), static_cast<unsigned long long>(c.truncatedQuads),
            count, prepared.invalidQuads, static_cast<unsigned>(snapshot.emitters.size()),
            static_cast<unsigned>(prepared.packets.size()), static_cast<unsigned>(prepared.vertices.size()),
            static_cast<unsigned>(prepared.indices.size()), verify ? "verify" : parallel && count ? "parallel" : "serial",
            static_cast<unsigned long long>(gr.submitted), static_cast<unsigned long long>(gr.completed));
        // Diagnostic only: source states plus real DDS bytes, not GPU residency.
        MaterialInventory inventory;
        const auto resolve = [&](size_t index, const std::string& shader, ClassicMaterialSource& source)
        {
            if (submitted)
            {
                source = captured->particles[index].material;
                return true;
            }
            return GameDx12ReadR4ClassicParticleSource(shader.c_str(), source.blendId,
                source.priority, source.clamp, source.strictSorting);
        };
        if (!BuildIndexedMaterialInventory(snapshot, resolve, inventory))
        {
            Msg("ph_dx12_particles: state=rejected reason=material_inventory");
            return std::nullopt;
        }
        RenderInput output;
        if (render)
        {
            if (submitted)
            {
                const auto* mixed = g_pGamePersistent->Environment().CurrentEnv;
                const auto& v = Device.mFullTransform;
                const auto& p = Device.mProject;
                const float x = v._14 + v._13, y = v._24 + v._23, z = v._34 + v._33;
                const float norm = std::hypot(x, y, z);
                const float fogRange = mixed ? mixed->fog_far - mixed->fog_near : 0.0f;
                if (!mixed || norm <= 0 || fogRange <= 0 || p._34 == 0 ||
                    !std::isfinite(fogRange) || !std::isfinite(norm))
                {
                    Msg("ph_dx12_particles: state=rejected source=r4_submissions reason=projection_or_fog");
                    return std::nullopt;
                }
                const float scale = 1 / (norm * fogRange);
                WorldSoftSurface surface{{p._33, p._43, p._34, p._44},
                    {-x * scale, -y * scale, -z * scale,
                        1 - (v._44 + v._43) * scale + mixed->fog_near / fogRange}};
                const auto finite = [](float value) { return std::isfinite(value); };
                if (!std::all_of(surface.projectionDepth.begin(), surface.projectionDepth.end(), finite) ||
                    !std::all_of(surface.fogPlane.begin(), surface.fogPlane.end(), finite))
                    return std::nullopt;
                output.worldSoft = surface;
            }
            output.keys = BuildKeys(snapshot, inventory,
                submitted ? std::span<const SelectedDraw>(captured->particles) : std::span<const SelectedDraw>());
            if (hud)
                output.hud = PrepareHud(*hud, captured->frame, parallel, verify);
            output.counts = c;
            using Milliseconds = std::chrono::duration<double, std::milli>;
            output.captureMs = Milliseconds(prepareStart - captureStart).count();
            output.prepareMs = Milliseconds(std::chrono::steady_clock::now() - prepareStart).count();
        }
        if (render)
        {
            output.geometry = std::move(prepared);
            output.inventory = std::move(inventory);
            output.submitted = std::move(captured);
            return output;
        }
        // Probe each unique DDS independently: no arbitrary aggregate texture
        // count/byte cutoff, and no accumulation of all decoded CPU payloads.
        // The shared VFS reader still enforces its per-file safety limit.
        // This is a sampled diagnostic, NOT the production texture cache.
        GameDx12TextureReadStats12 textureStats{};
        std::vector<uint8_t> decoded(inventory.names.size(), 0);
        for (size_t i = 0; i < inventory.names.size(); ++i)
        {
            std::vector<GameDx12SceneTexture12> textures;
            GameDx12TextureReadStats12 single{};
            GameDx12J2ABatch_ReadTextureNames({inventory.names[i]}, textures, single,
                (std::numeric_limits<uint64_t>::max)());
            textureStats.missing += single.missing;
            textureStats.unsupported += single.unsupported;
            if (single.bytes > (std::numeric_limits<uint64_t>::max)() - textureStats.bytes)
            {
                Msg("ph_dx12_particles: state=rejected reason=texture_byte_overflow");
                return std::nullopt;
            }
            textureStats.bytes += single.bytes;
            if (textures.size() == 1 && textures[0].name == inventory.names[i] &&
                !textures[0].dds.data.empty())
                decoded[i] = 1;
        }
        DrawPlan drawPlan;
        if (!BuildDecodedDrawPlan(prepared, inventory, decoded, drawPlan))
        {
            Msg("ph_dx12_particles: state=rejected reason=decoded_draw_plan");
            return std::nullopt;
        }
        uint32_t eligibleQuads = 0;
        for (const auto& batch : drawPlan.batches)
            eligibleQuads += batch.indexCount / 6;
        Msg("ph_dx12_particles: state=material_cpu_only session=%llu epoch=%llu frame=%llu "
            "texture_names=%u decoded=%u missing=%u unsupported=%u bytes=%llu "
            "eligible_quads=%u unresolved_quads=%u batches=%u gpu_draws=0",
            static_cast<unsigned long long>(session), static_cast<unsigned long long>(epoch),
            static_cast<unsigned long long>(snapshot.frame), static_cast<unsigned>(inventory.names.size()),
            static_cast<unsigned>(std::count(decoded.begin(), decoded.end(), uint8_t{1})),
            textureStats.missing, textureStats.unsupported, static_cast<unsigned long long>(textureStats.bytes),
            eligibleQuads, drawPlan.unresolvedQuads, static_cast<unsigned>(drawPlan.batches.size()));
        // Bounded diagnostic of original metadata; no promise of visual parity.
        for (size_t i = 0; i < (std::min)(snapshot.emitters.size(), size_t{12}); ++i)
        {
            const auto& e = snapshot.emitters[i];
            const auto& binding = inventory.bindings[i];
            const bool ddsReady = binding.texture < decoded.size() && decoded[binding.texture];
            Msg("ph_dx12_particles: material_source effect='%s' shader='%s' texture='%s' flags=0x%x cull=%u quads=%u "
                "blend_id=%u priority=%u clamp=%u strict=%u dds_ready=%u",
                e.effect.c_str(), e.shader.c_str(), e.texture.c_str(), e.flags, static_cast<unsigned>(e.cull), e.count,
                binding.source.blendId, binding.source.priority, binding.source.clamp ? 1u : 0u,
                binding.source.strictSorting ? 1u : 0u, ddsReady ? 1u : 0u);
        }
        return surfacesOnly();
    }
    catch (const std::bad_alloc&)
    {
        Msg("ph_dx12_particles: state=rejected reason=cpu_memory_pressure");
    }
    catch (const std::length_error& e)
    {
        Msg("ph_dx12_particles: state=rejected reason=address_limit detail='%s'", e.what());
    }
    catch (const std::exception& e)
    {
        Msg("ph_dx12_particles: state=rejected reason=exception detail='%s'", e.what());
    }
    catch (...)
    {
        Msg("ph_dx12_particles: state=rejected reason=unknown_exception");
    }
    return std::nullopt;
}
