# OGSR RTX — Gameplay Recovery rev. 3: Owner Acceptance & Open Issues

**Status:** `OWNER-TEST PARTIAL / PUBLISHED FOR INDEPENDENT REVIEW`  
**Date:** 2026-12-05  
**Repository:** `https://github.com/rafaelisraelyan/OGSR-Engine-rtx`  
**Branch:** `integration/dx12-unified-hud-world`  
**Reviewed Candidate (`HEAD`):** `b0324a654abb6e662bb90facdc1df7e6ec8a7bd3` (Tree `5c0d5a34c770dece0ba6b5f09d2bc4f87e5227ee`)  
**Production Commit:** `9f2d045f946994db2840a9fe8c449435fe618750` (Tree `b232a9db5b352470594b83c945eb1425408e7f76`, `ogsr_engine` subtree `87b398c1f7aa9bb4c292b4fd49d07ffb542fe9bd`)  
**Handover Base:** `ce14f8f7fdcc1e252e78224e92a25da593fb39ae`  
**Applicable ADRs:** [Modular Production ADR](dx12-modular-production-adr.md) · [DX12 Architecture ADR](dx12-architecture-adr.md) · [Native Frame / GR ADR](dx12-f3-5-architecture-adr.md) · [Unified Rendering Architecture](dx12-unified-rendering-architecture.md)

> [!IMPORTANT]
> **Gameplay Recovery rev. 3 is NOT fully accepted.** Visual parity, HUD weapon lighting/shadows, burner flame attachment (`FX-ATTACH-01`), glass mixed-route rejection (`FX-2`), and ~30 FPS frame pacing remain open for Tech Lead review and subsequent fixes.

---

## 1. Owner Test Verdicts (2026-12-05, Candidate `b0324a654`)

| Area | Owner Verdict |
|---|---|
| Водные волны (Water waves) | **PASS** |
| Отражения (Reflections) | **PARTIAL** |
| Водные всплески (Water splashes) | **PARTIAL** |
| Реакция на шаги и попадания (Step & impact ripples) | **PARTIAL** |
| Костры и горелки (Campfires & burners) | **PARTIAL** |
| Аномалии (Anomalies) | **PARTIAL** |
| Артефакты и лампы (Artefacts & lamps) | **PARTIAL** |
| Первое извлечение детектора (Detector cold equip) | **PARTIAL** |
| Руки и оружие (Hands & weapon) | **FAIL** |
| Фонарь (Flashlight) | **PASS** |
| Тени (Shadows) | **PARTIAL** |
| FPS и плавность (FPS & smoothness) | **PARTIAL** |

### Owner Visual Observations
- Square wave tiling pattern eliminated on visual inspection.
- Water reaction to footsteps is present, but unstable.
- Water refraction occasionally distorts objects incorrectly.
- Flame base is visually offset from the burner (`FX-ATTACH-01`).
- Weapon model is overexposed / over-brightened (`HUD-LIGHT`).
- Shadows on the weapon are unstable (`SHADOW-TEMP-01` / HUD shadows).

---

## 2. Independent Log Analysis (Two Native DX12 Runs)

Both live sessions ran **Native DX12** with **HUD Contact Shadows OFF**. A controlled Native vs. R4 A/B comparison run is not available in this checkpoint.

| Run ID | Log File | SHA-256 |
|---|---|---|
| `cc8a55536be841e69b502aa6a2b2eb2f` | `xray_gr_05-12-26_03-01-09.log` | `d9e2de9cce227ce7b1cadc447d289d5fba0d1ef82b55476292d26363944c6307` |
| `8604ac015ec14b689e1b968af447e8dd` | `xray_gr_05-12-26_03-20-06.log` | `62339f9861ccb6847bf6a1754e034adc4aa6ecad220a1fc3e7dcf51fab8130e4` |

### Frame Timing & Pacing Telemetry
- **Total successful gameplay Presents:** `44,041` combined across both runs
- **Mean frame attribution:** `33.895` ms / `34.146` ms
- **Gameplay P50:** `33.3343` ms / `33.34745` ms
- **Weighted GPU mean:** `7.075` ms / `7.700` ms
- **Present mean:** `8.684` ms / `7.743` ms
- **Capture mean:** `9.006` ms / `9.535` ms
- **TTAPI wait mean:** `8.120` ms / `7.867` ms
- **Gameplay max:** `859.343` ms / `766.752` ms
- **New symptom:** Frame rate stabilizes near ~30 FPS even with zero gameplay limiter and `sync_interval=0`. Root cause is not established.

### Diagnostic Sample Counters *(diagnostic sample windows only, not all frames)*
- **Particles:** `312` eligible samples (`171` with recorded draws, `141` without recorded draws). All `156` mixed-order rejects have `family=glass`, `texture=glas\glas_dirt`, `registry=registered_color_route_not_deferred_translucent`. Frame `21960`: `eligible=6517`, `emitters=1006`, `recorded=0`.
- **World Emissive:** `190` diagnostic samples; sum `selected=1365`, `compatible=1365`, `recorded=1365`.
- **Distortion:** sum `selected=5031`, `compatible=4565`, `recorded=4565`.

---

## 3. Code Changes Since Handover `ce14f8f7f`

- **Production fixes (`9f2d045f9`):**
  - `ogsr_engine/xr_3da/GameDx12RigidModel.cpp`: Classified `models_selflight_det` alongside `models_selflightl` as `SurfaceMode::HudSelflightOnly`.
  - `ogsr_engine/xr_3da/GameDx12Distortion.{h,cpp}`: Added `Slot::quadCapacity` and reusable `quadIndices_` buffer to avoid per-frame quad index rebuild/upload when capacity suffices (`Reset()`/`Quarantine()` safe).
  - `ogsr_engine/xr_3da/GameDx12ParticleRenderer.{h,cpp}`, `GameDx12StaticScene.{h,cpp}`, `GameDx12SceneParticleTextures.cpp`, `GameDx12Bridge.cpp`: Cached `D3D12_RESOURCE_BINDING_TIER` per `ID3D12Device*` and reused RAII-guarded / slot scratch buffers.
- **Test harnesses (`b0324a654`):**
  - `tools/dx12/test-f43-production-pso.{ps1,cpp}`, `test-f43-r3-water-warp.cpp`, `test-f45-world-order.h`, `test-f45-hud-contact.cpp`, `run-f45-hud-contact.ps1`, plus new `tools/dx12/test-f45-distortion-cache.cpp` and `tools/dx12/test-f45-detector-selflight-cpu.cpp`.
  - Standalone post-edit CPU/GPU/GR suites passed on RTX Hardware (`DebugLayer=1 GBV=1`) and WARP (`DebugLayer=1 GBV=0`; Distortion Cache also passed WARP `GBV=1`).

---

## 4. Consolidated Gate & Open Defect Matrix

Merged machine-readable matrix: [dx12-rev3-recovery-coverage.json](dx12-rev3-recovery-coverage.json).

| Gate / Defect ID | Status | Summary |
|---|---|---|
| `WATER-WAVE` | **PASS (scoped OWNER PASS)** | Square wave artifacts eliminated in visual owner check. |
| `WATER-REFLECT-REFRACT` | **PARTIAL** | Reflections partial; refraction occasionally distorts objects improperly. |
| `WATER-IMPACT` / `WATER-STEP` | **PARTIAL** | Splash/step ripples active, footsteps reaction unstable visually. |
| `FX-2` | **PARTIAL** | Glass material route blocker: `156` rejects (`family=glass`, `glas\glas_dirt`, `registered_color_route_not_deferred_translucent`). |
| `FX-ATTACH-01` | **FAIL** | Flame base visually offset from burner; exact transform/emitter attachment cause undetermined. |
| `MAT-SELF` / World Emissive | **PARTIAL** | Runtime recording confirmed (`1365/1365` in `190` samples); visual artefacts/lamps partial. |
| `FX-DISTORT` / World Distortion | **PARTIAL** | Runtime recording confirmed (`4565/5031` in samples); visual anomalies partial. |
| `HUD-LIGHT` | **FAIL** | Weapon over-brightened; weapon shadows unstable. |
| `HUD-DET` / Detector cold equip | **PARTIAL** | `models_selflight_det` classification + CPU/GPU tests pass; owner runtime check partial. |
| `TORCH-LIGHT` | **PASS (Owner)** | Owner flashlight verdict PASS (`TORCH-FX` legacy glow items preserved in coverage matrix). |
| `SHADOW-TEMP-01` | **OPEN / PARTIAL** | Shadow temporal instability (including weapon shadows) open. |
| `PERF-01`..`PERF-03` (Performance) | **PARTIAL** | Frame pacing investigation required: ~30 FPS plateau with zero limiter and `sync_interval=0`; no controlled R4 A/B yet. |
| `WARP` (Combined WARP GBV) | **FAIL / HOLD** | `SUSPECTED_EXTERNAL_RUNTIME_DEFECT` on `d3d10warp.dll` `10.0.26100.9818` (`GBV=1`); investigation HOLD. |
| `BODY-1` | **ASSET BLOCKED** | Unchanged architectural/asset block. |
| `ARCH-8` | **HOLD** | Architectural integration gate held pending full consumer/owner A/B acceptance. |
| `F4.4` / `F4.5` | **PARTIAL** | Standalone technical suites pass; live owner visual acceptance partial. |
