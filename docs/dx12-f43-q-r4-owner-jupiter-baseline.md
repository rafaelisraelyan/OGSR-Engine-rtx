# F4.3-Q-R4 — owner Jupiter baseline and visual defect ledger

Date: 2026-11-29. Tested source: [e4cb090cecd780a3a7132719db08a0af7f8a27d4](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/commit/e4cb090cecd780a3a7132719db08a0af7f8a27d4), branch gemini/f43-quality-r4. Exact remote ref verified. Supersedes the NVIDIA source-only HOLD at eeeaddfc6, **only for this newer candidate**. Codex reported MSVC Release x64 feature-on/off, targeted CPU/WARP/RTX parity and negative mutations PASS; these are prior technical evidence, not full gameplay parity. R3 remains the earlier comparison baseline. No merge into prypiat, no speedup claim versus R3.

## Evidence and reproducibility

Independent re-read of both owner-uploaded ZIPs: CRC OK. Raw files remain with owner / project attachments; no personal runtime profile, save, logs or videos committed. Recorded EXE hash is the same in both launch.json records and matches the build manifest: 7698FCA718951CB03E2B69C5C6E8FD2BC5EFFCAA9027493B2746D28132F3F8DE. EXE bytes not in these run archives. Embedded b23_jupiter.scop independently hashes to D1D913E9C8687BC29D1CACA8BB02A8B1A07EDD5AB499491A66A67B7C445FF1A2. Recorded source profile SHA256: 8A1D678D3EAB3BA2FCB39FB4D46C64B8EA1E84690FD008327F49C8531E4863D0. Six checked game-archive hashes match between launch records. Only Requested field differing is DETAIL_SUN_SHADOWS=0/1.

| Evidence SHA256 | Q-Balanced F-20261129-174055-4acc5949 | Q-Details F-20261129-174603-683cb413 |
|---|---|---|
| ZIP | e2a0b973fce43e6086847f839be7b5f4d328066de2d41d8085533d0b75a3f0ab | 6918332a093aa6a98e3a6d9d639f5c523240de2e4360784221218e94967e4794 |
| Entries (including dirs) | 566 | 568 |
| frame-telemetry.csv | f0312b1932da0e7bff9956f21a7f772bbfa01ceef93a93b48f5ce4df254afc44 | 202075dc09bc0d4791423dc49e8b6ee6729e2f2a21298e8240c6638981796ee0 |
| performance.csv | cd2377352ade1de599222787e1718dabbf7f609f9fd45c143982b91b41e34b3f | 70af35fcfeb6c2a00eab5ba55f7929bc7b3158b6524e576fc92bc0cb07355671 |
| launch.json | c4918cc5ada99cd029d208cace0aef0e0dd7739e0a1d6d27efca55bc95cdb79c | e389a71e0bd98c6ba3e27c600b4393179b03652c9d4ddcb75d3c1c041b805490 |
| actual-modes.log | b61a595aee11ef9cf105422fefbe57a7819350e0be6403026f924a832d1717c7 | 136c746d927d7be07ac0f8f6210866ff2432d02a871234004da2684bf96d4c1c |
| engine log | c772a1854de2b173044f4d182d2fbf198ad775612b29bbee48aa2547e08a581a | 239da23d92b5bc0f2de864505a3f28afb11774c407872b09d23aa68264f77b9f |

Both F/adaptive, cache+static cache+batching+caster preparation+clustered lighting, GR parallel 2 workers grain 256, parallel command lists, CSM3 2048 distance160, Subtexel5 sun (actual filter 10), local radius2, detail color enabled, GBV off. Actual 2560x1570, sync_interval=0, present_flags=512 (ALLOW_TEARING), fps_limit=240, nominal_refresh_hz=300 throughout accepted rows; no proof of VRR/display cadence. Metrics stride8, full CPU CSV limit120000. Actual adaptive mode for all 2242/2152 performance records. Same save/profile does not ensure identical gameplay: different camera routes, weather/time (sampled game seconds 35808.402–38473.402 / 35804.754–39932.781), cold/warm state and duration. **Observational baseline, not controlled A/B.** No direct hardware utilization counter in these logs.

## Measured baseline

Recompute: pandas read CSV, g = d[d.scene_present == 1], v = g[g.gpu_valid == 1]; mean, quantile([.5,.95,.99], interpolation="linear"), max on g.total_ms. FPS=1000/mean; GPU means from v only (unique delayed gpu_present IDs). Count strict total_ms > thresholds. All samples and gameplay window log complete=1; game Present IDs contiguous 1..N. Main CPU timer means are non-overlapping top-level attribution; nested/wall worker intervals must not be added again. Successful DXGI Present is not a measured displayed frame.

| Metric | Q-Balanced | Q-Details |
|---|---:|---:|
| All CSV rows | 17936 | 17217 |
| Successful scene presents | 17933 | 17214 |
| Valid GPU rows within gameplay | 17931 | 17212 |
| Sum gameplay frame intervals (s) | 266.584765 | 412.945442 |
| FPS from intervals | 67.269410 | 41.685894 |
| Mean total_ms | 14.865598 | 23.988930 |
| P50 | 14.439400 | 23.393450 |
| P95 | 19.482040 | 30.379510 |
| P99 | 23.711872 | 35.456415 |
| Max gameplay | 160.2866 | 151.2863 |
| Max all including non-game | 2489.1496 | 1812.7998 |
| >33.333333 ms | 37 | 328 |
| >50 ms | 13 | 25 |
| >100 ms | 3 | 7 |
| GPU total ms (valid) | 3.970137 | 3.240063 |
| GPU shadow ms (valid) | 1.060741 | 0.964300 |
| GPU scene ms (valid) | 2.858698 | 2.224353 |
| Exit / runtime.verdict | 0 / PASS | 0 / PASS |

| Mean CPU ms | Q-Balanced | Q-Details |
|---|---:|---:|
| FrameMove | 2.108612 | 1.762672 |
| Capture | 4.312862 | 11.455247 |
| Bridge render | 2.670403 | 4.897565 |
| TTAPI wait | 5.601476 | 5.716222 |
| GameVisuals total (within capture) | 4.227603 | 4.039085 |
| Capture minus GameVisuals | 0.085259 | 7.416162 |
| GV details collect (within GV) | 2.714897 | 2.806072 |
| GV pose | 0.175128 | 0.148079 |
| Record | 2.342776 | 4.526997 |
| Submit | 0.119191 | 0.145360 |
| Slot fence wait | 0.003209 | 0.003924 |
| Limiter | 0 | 0 |
| DXGI Present | 0.178661 | 0.221018 |
| R4 End | 0.053806 | 0.062735 |
| TTAPI exec (worker) | 3.823291 | 3.977940 |
| TTAPI Lua (worker) | 2.227966 | 2.195268 |
| Signed unattributed | 0.001753 | 0.002415 |
| Previous telemetry overhead | 0.005337 | 0.005987 |

Observed +9.123332 ms frame interval in Details; +7.142385 capture and +2.227162 bridge. Extra capture outside GameVisuals is the main investigation area, not proof of per-function cost. GPU timestamps ~27%/14% of interval, not GPU utilization. No pacing/fence bottleneck demonstrated in these sessions. TTAPI on critical path because safe serial owner frame precedes TTAPI submit; do not re-enable overlap without dependency proof.

Startup static-scene ready log 7963.058/6097.019 ms; first successful scene interval 147.2084/138.7654 ms, GV registration 55.2052/55.2715 ms. Owner perceived ~3–4 s loading; distinguish perception from logged phase. Examples of long gameplay frames (engine frame / present / total / dominant stage): Balanced 96/7/160.2866/FrameMove137.9297, 12375/12286/140.8824/FrameMove129.1782; Details 2585/2496/151.2863/FrameMove128.3030, 5478/5389/130.7080/FrameMove105.2312, 1794/1705/116.9686/TTAPIwait93.1398. Startup resource registration, gameplay spikes and streaming must be separated from steady-state detail CPU cost.

## Detail shadow evidence

Balanced: disabled in 150 samples. Details: 144 submit samples, 143 coverage_mask=0x7, one first scene mask=0x0. Mean instances across all 144=26027.9375, max37529 (sum across cascades; not unique casters); per-cascade median prepared counts 890 / 4527.5 / 18800 (144 samples each); denied_slots/missing_mesh sum=0 in sampled cascade logs. Initial pending slots, then ready. This proves recorded membership/submission, not correct depth, visibility or visual coverage of each bush. Logged near/mid/far splits approx 0.200–15.181 / 15.181–40.150 / 40.150–160 m and texel sizes 0.01656 / 0.0414 / 0.16756 m. Five-texel nominal filter footprint grows with cascade. Do not make higher resolution or reduced caster policy an assumed cure.

## Owner manual verdict and video evidence

- Q-Balanced: perceived ~60 FPS, resource usage ~23–24%, some stutter, initially detail shadows not visible (detail sun disabled). Large shadows and moving NPC lighting/shadows broadly acceptable, stable enough overall; sky flat blue, water unacceptable.
- Q-Details: observed ~30–32 FPS in areas, resource use not saturated, large shadows look better, initially vegetation shadows not apparent. Follow-up confirms vegetation shadows exist but are pixelated/blurred and shimmer. Large opaque caster edges also shimmer. Door light patches/flicker reproduced in SunVisibility (owner confirmed). This corrects earlier "vegetation shadows absent" characterization. Water reflection/refraction and large structure shadow present, water appearance unacceptable.
- Diagnostic video files (owner observations, hashes of actual uploaded bytes; not synchronized with the two performance traces, no exact matrix/caster identity inference from video alone):
  - 20261129-1550-42.1262564.mp4 — door light leaking/flicker, SunVisibility confirmed — 029fad8dc7e334fa2b7689667af04b404d9c2781b8a49a88ec4aac360bc1c6c3.
  - 20261129-1552-09.5523875.mp4 — pixelated/shimmering vegetation shadows — 87278ef9e32bfd40fd3a1c1c622423e20828d8cd9571c8c765f813972e2e9d06.
  - 20261129-1554-12.0398071.mp4 — further vegetation shadow example — fc8bea5280344ef497271b5dbbab0cc8e09f47a2260aadf49f9eafe37adb4cba.
  - 20261129-1556-12.4382677.mp4 — noisy edges of large-object shadows — 65818ba474dd53ed042b89c31c8107e4616467c987441ab27844f3bd72efc385.

**Verdict:** two scoped gameplay clean-exit PASS; evidence/attribution PASS with observational limitations; CSM temporal/vegetation quality FAIL, sky/water parity FAIL, Q-Details performance unacceptable, Q-Balanced optimization open. No full visual, performance, lifecycle or integration acceptance.

## Source-confirmed gaps and root-cause hypotheses (pinned to tested SHA)

### P0 CSM temporal stability (#25/#44/#46/#47)
Confirmed diagnostic defect: launcher offers NoSunNormalBias, NoSunConstantBias, NoSunRasterBias, NoSunSlopeBias and composes mask 0..15 at [run-f43f-jupiter.ps1:250–262](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/blob/e4cb090cecd780a3a7132719db08a0af7f8a27d4/tools/dx12/run-f43f-jupiter.ps1#L250-L262). CaptureSunFrame masks only receiver bits (&3) at [GameDx12StaticScene.cpp:4030–4042](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/blob/e4cb090cecd780a3a7132719db08a0af7f8a27d4/ogsr_engine/xr_3da/GameDx12StaticScene.cpp#L4030-L4042). Sun shadow PSO sets DepthBias=8, SlopeScaledDepthBias=0.85, DepthBiasClamp=0.00004 unconditionally at [GameDx12StaticScene.cpp:2711–2751](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/blob/e4cb090cecd780a3a7132719db08a0af7f8a27d4/ogsr_engine/xr_3da/GameDx12StaticScene.cpp#L2711-L2751); last two switch bits do not control this PSO. Correct diagnostic contract and log actual PSO settings before bias experiments. This is a real source defect, not proof that bias causes door flicker.
- [GameDx12SunCascades.h:44–155](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/blob/e4cb090cecd780a3a7132719db08a0af7f8a27d4/ogsr_engine/xr_3da/GameDx12SunCascades.h#L44-L155) already implements analytic cascade radius, snapped centers and 10% overlap. Do not reimplement snapping blindly. Potential grid changes with light basis, radius, FOV, changing sun direction, receiver selection; inspect exact per-frame matrices and caster identities under stationary camera/light and controlled camera motion.
- [GameDx12StaticScene.cpp:1110–1305](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/blob/e4cb090cecd780a3a7132719db08a0af7f8a27d4/ogsr_engine/xr_3da/GameDx12StaticScene.cpp#L1110-L1305) normal offset, receiver-plane gradient and depth bias; [GameDx12ShadowFilterHlsl.h:7–36](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/blob/e4cb090cecd780a3a7132719db08a0af7f8a27d4/ogsr_engine/xr_3da/GameDx12ShadowFilterHlsl.h#L7-L36) continuous weighted PCF. A wide world-space footprint in the far cascade may erase fine vegetation shadows; actual cause unproven. Opaque edge shimmer excludes alpha-test as sole explanation. Isolate raw depth/point compare, selected cascade, PCF and effective bias; then alpha and caster membership; preserve signed depth comparisons and real scene geometry. No global bias removal or TAA masking.
- [GameDx12StaticScene.cpp:1709–1727](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/blob/e4cb090cecd780a3a7132719db08a0af7f8a27d4/ogsr_engine/xr_3da/GameDx12StaticScene.cpp#L1709-L1727) and [GameDx12StaticScene.cpp:1917–1922](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/blob/e4cb090cecd780a3a7132719db08a0af7f8a27d4/ogsr_engine/xr_3da/GameDx12StaticScene.cpp#L1917-L1922) share alpha test helper, but different projection derivatives/mip and selected surface state can affect coverage. Detail draw at 5388–5397 unconditionally passes Cutout despite accepting Opaque and Cutout; verify original material class and coverage before changing. Door is dynamic/rigid candidate; verify generation, part mask, pose/hash and matching shadow/color inclusion. No exact video-linked per-frame depth/readback yet.

### P0 Detail CPU recovery (#46/#48/#39)
[GameDx12LevelDetails.cpp:579–860](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/blob/e4cb090cecd780a3a7132719db08a0af7f8a27d4/ogsr_engine/xr_3da/GameDx12LevelDetails.cpp#L579-L860) enumerates slot rectangles and sorts decode order of all requested slots, then repeats prefetch/cache/coverage passes, placement counts and transforms each frame. [GameDx12LevelDetails.cpp:268–298](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/blob/e4cb090cecd780a3a7132719db08a0af7f8a27d4/ogsr_engine/xr_3da/GameDx12LevelDetails.cpp#L268-L298) has ScaleDetailWorld for already-cached unitWorld (used by color at 1005), shadow at 854 reconstructs DetailWorld. [GameDx12DetailShadowMembership.h:34–69](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/blob/e4cb090cecd780a3a7132719db08a0af7f8a27d4/ogsr_engine/xr_3da/GameDx12DetailShadowMembership.h#L34-L69) recomputes plane lengths via double std::hypot inside per-placement loop and sorts output; [GameDx12DetailShadowDraws.h:66–133](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/blob/e4cb090cecd780a3a7132719db08a0af7f8a27d4/ogsr_engine/xr_3da/GameDx12DetailShadowDraws.h#L66-L133) builds membership/group transforms per cascade. Source-confirmed repeated work, exact costs not measured. Add narrow timers to CollectShadow required/prefetch/decode/coverage/placement and record membership/pack/upload; reuse exact transform basis and plane coefficients, sort only when needed, reuse scratch; maintain conservative membership, deterministic oracle, bounded memory and actual caster counts. Only introduce GR for measured independent pure work; no additional scheduler. Preserve original visual output; do not reduce density, fade, cascade count or drop casters to report a speedup.

### P0 Sky/environment (#15/#50)
[GameDx12NativeFrame.cpp:535–553](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/blob/e4cb090cecd780a3a7132719db08a0af7f8a27d4/ogsr_engine/xr_3da/GameDx12NativeFrame.cpp#L535-L553) explicitly clears to {0.42,0.50,0.62,1}; no native skybox in this path. [GameDx12Bridge.cpp:2361–2382](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/blob/e4cb090cecd780a3a7132719db08a0af7f8a27d4/ogsr_engine/xr_3da/GameDx12Bridge.cpp#L2361-L2382) CaptureWater snapshots only decoded sky_color/weather, not sky textures. [GameDx12WaterHlsl.h:55–64](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/blob/e4cb090cecd780a3a7132719db08a0af7f8a27d4/ogsr_engine/xr_3da/GameDx12WaterHlsl.h#L55-L64) fallback is RGB/direction approximation; no cubemap lookup. Original OGSR [dxEnvironmentRender.cpp:90–106](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/blob/e4cb090cecd780a3a7132719db08a0af7f8a27d4/ogsr_engine/Layers/xrRender/dxEnvironmentRender.cpp#L90-L106) mixes two sky/sky_env/cloud texture pairs; [dxEnvironmentRender.cpp:170–232](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/blob/e4cb090cecd780a3a7132719db08a0af7f8a27d4/ogsr_engine/Layers/xrRender/dxEnvironmentRender.cpp#L170-L232) binds current sky pair and draws with sky_rotation and CurrentEnv weight. [skybox.ps:27–48](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/blob/e4cb090cecd780a3a7132719db08a0af7f8a27d4/Game/Resources_CoP_1.6.02/gamedata/shaders/r3/skybox.ps#L27-L48) samples and blends cubes. Capture owning VFS names from existing CEnvironment::Current[2], interpolated weight/rotation/tint/fog; implement shared native cubemap resources with six faces/mips and TextureCube SRV under existing resource owner/fences (existing 2D upload at StaticScene.cpp:3311–3313,3390–3395). Preserve weather and sky sampling conventions; no new weather engine or D3D11 texture pointer sharing. First restore original weather skybox and appropriate reflection sampling. Do not integrate volumetric cloud branch yet.

### P1 Water parity (#29)
Original [water.ps:101–153](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/blob/e4cb090cecd780a3a7132719db08a0af7f8a27d4/Game/Resources_CoP_1.6.02/gamedata/shaders/r3/water.ps#L101-L153) SSR with actual sky fallback; [screenspace_common.h:210–225](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/blob/e4cb090cecd780a3a7132719db08a0af7f8a27d4/Game/Resources_CoP_1.6.02/gamedata/shaders/r3/screenspace_common.h#L210-L225) sky rotation/perspective/tint + blend; [screenspace_water.h:12–41](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/blob/e4cb090cecd780a3a7132719db08a0af7f8a27d4/Game/Resources_CoP_1.6.02/gamedata/shaders/r3/screenspace_water.h#L12-L41) default quality=1 uses 16 steps, nominal 150 m ray; [GameDx12WaterHlsl.h:55–151](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/blob/e4cb090cecd780a3a7132719db08a0af7f8a27d4/ogsr_engine/xr_3da/GameDx12WaterHlsl.h#L55-L151) uses 8 steps, max sample travel 14.08 m, RGB fallback. Compare TBN/normal texture/depth/turbidity/rain/caustics/fog/Fresnel/alpha/color space and material variants against actual runtime shaders. Preserve direct shadow separation from already-lit opaque/reflection. Correction to prior review: native vertex animation DOES exist at [GameDx12StaticScene.cpp:699–704](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/blob/e4cb090cecd780a3a7132719db08a0af7f8a27d4/ogsr_engine/xr_3da/GameDx12StaticScene.cpp#L699-L704), [GameDx12StaticScene.cpp:872–877](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/blob/e4cb090cecd780a3a7132719db08a0af7f8a27d4/ogsr_engine/xr_3da/GameDx12StaticScene.cpp#L872-L877) and [GameDx12StaticScene.cpp:995–1000](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/blob/e4cb090cecd780a3a7132719db08a0af7f8a27d4/ogsr_engine/xr_3da/GameDx12StaticScene.cpp#L995-L1000). Do not reimplement water displacement as missing. Fix environment first, then compare original R4 water at matched quarry camera angles. Existing readback probes do not prove visual parity.

### P1 Frame scheduling and spikes (#38/#48)
[device.cpp:292–312](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/blob/e4cb090cecd780a3a7132719db08a0af7f8a27d4/ogsr_engine/xr_3da/device.cpp#L292-L312) completes native frame before TTAPI; [device.cpp:431–454](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/blob/e4cb090cecd780a3a7132719db08a0af7f8a27d4/ogsr_engine/xr_3da/device.cpp#L431-L454) joins secondary tasks. Current serial safety baseline costs ~5.6–5.7 ms wait. Keep it; later profile exact worker dependencies and FrameMove spikes before any overlap. No disabling fences or quality to optimize. P0 first reproduce CSM, split detail CPU timings, implement sky. Small work packages, no repeated full repo audits or broad test matrix every edit. Owner manual visual A/B and short matched performance routes; focused automatic checks for changed code, full regression before acceptance. Keep raw run archives and owner binaries as baseline, no cleanup or merge without owner authorization.

## Acceptance gates
1. CSM: opaque edge and door fixed-camera/fixed-light oracle, then motion and weather; compare point depth vs filtered result; real bias toggles with actual values logged; no acne regression, stable membership and readback in affected production path.
2. Detail: same caster identities and placements on matched frame, no quality reduction; measure individual stages and compare same route/profile with full CSV; report P50/P95/P99 and spikes, no numerical acceptance target fabricated from uncontrolled runs.
3. Environment: exact weather A/B, six faces/orientation/mip/sRGB semantics, transition/night/fallback/resize/reload, correct GPU lifetime; visible sky and directional water fallback from shared data.
4. Water: R4 reference at same save/time/weather/camera, reflection hit/miss/refraction, surface shadow and shores, no regression of accepted large shadow/NPC behavior.
5. Owner manual validation (avoid repeated agent work); no issue closure, default switch or integration until scoped evidence accepted.

Limitations: no new Windows/GPU execution, no matched R3/R4 gameplay A/B, no exact diagnostic-video synchronization, no full CSM root cause proven. Source review is targeted; original runtime asset versions not independently verified. This documentation commit intentionally leaves tested code SHA unchanged.
