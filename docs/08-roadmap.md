# 08 — План работ

> **Актуальная рабочая ветка DX12:** `experiment/f43-csm-r2-c`.
> **Историческая сверка:** 2026-11-27 (текущая координация и SHA — в новых checkpoint ниже). Проверенный HEAD перед docs-only обновлением: `58d921785e631c9676c3367f8cb717d19fceb224`. Jupiter loading recovered; adaptive hardware GBV observed-window PASS and non-validation Banked/Adaptive A/B PASS WITH NOTES. Banked remains default; performance optimization active.
> **Область сверки:** экспериментальная ветка DX12, не текущий production `prypiat`. На момент сверки ветки имеют 126/72 уникальных коммита соответственно (merge-base `01bcc0b7ad4ec858b5f72987248e747309c9beda`). Не выполнять автоматический merge/rebase. Это не разрешение на интеграцию в prypiat.
> **Приоритет источника:** текущая сводка ниже и актуальная матрица F имеют приоритет над датированными историческими статусами и гейтами в этом файле. История сохраняется, но не используется как задание на повторную реализацию. Source-only, CPU PASS, WARP, hardware runtime и независимая приёмка — разные статусы.
> **Параллельные треки:** V (clouds), P (PhysX), DX11 и другие направления сохранены с их последними документированными статусами; их отдельные рабочие ветки в этой сверке не проверялись. Не считать их состояния актуальными на 2026-11-27 без отдельной сверки.

## Owner decision — 2026-12-01: PBR-first modernization after native HUD/UI, coordinated with V-ENV

**Статус: OWNER APPROVED — стратегический порядок развития.** Решение владельца от 01.12.2026: сначала завершить базовый перенос оригинального игрового рендерера, затем приоритетно развивать физически обоснованные материалы и освещение (F4-PBR) совместно с атмосферой V-ENV. Большая модернизация локальных эффектов среды (объёмный дым, огонь, пар, туман, марево, вода и аномалии) следует после формирования этой основы. Это изменение приоритетов, не новый implementation PASS и не разрешение начать очередную задачу, изменить shipping defaults, бюджет или выполнить merge.

### Согласованный порядок основных работ

| Приоритет | Направление | Целевой результат / условие перехода |
|---|---|---|
| 1 | **F4.4 — Native Particles** | Завершить текущие технические коррекции и базовый оригинальный particle path с доказанными material/blend/depth/lifetime контрактами; сохранить открытые гейты capture, ordering, soft particles, fog, MRT и gameplay parity. Не заменять симуляцию и не начинать объёмный solver ради завершения F4.4. |
| 2 | **F4.5 — Native HUD/UI** | Базовый функциональный игровой HUD/UI: оригинальные producers, startup/menu, inventory/PDA, оружие/руки/HUD3D и соответствующие depth/composition contracts. Разделять screen UI и world/HUD geometry. Продолжать существующие scoped этапы, не считать будущие расширения автоматически готовыми. |
| 3 | **Shared HDR & Lighting Foundation (в рамках существующих F4/F4-PBR/F5/ARCH)** | Проверяемый linear scene radiance, RT/depth formats and reconstruction, single exposure/tone/display transform, stable material identity, normal/depth and lighting contracts; сохранить Classic fallback, проверить совместимость воды, прозрачности, частиц и HUD. Не создавать отдельный renderer или новый всеобъемлющий milestone и не требовать полного F5/F6 заранее. |
| 4 | **F4-PBR + V-ENV — согласованное развитие** | F4-PBR становится следующим крупным направлением модернизации после базового HUD/UI. F4-PBR.0 read-only audit допустим параллельно уже сейчас в рамках отдельного согласованного scope; F4-PBR.1–3 реализовать по мере готовности shared foundation. V-ENV-06/07 и V-ENV-08 продолжают собственную последовательность и гейты. Согласовать atmospheric/sky irradiance, IBL, direct lights, cloud transmission и surface BRDF. |
| 5 | **F5/F6 — Temporal & Performance** | Motion vectors, jitter/history, DLSS/FSR и temporal stability, profiling, GPU memory/residency, реальные regression/frametime gates. Не откладывать необходимые HDR/depth/temporal интерфейсы до этого рубежа, если они уже требуются согласованным feature slices. |
| 6 | **G — Hybrid DXR** | Общие acceleration structures/material lookup, контактные тени и дальнейшая интеграция RT-отражений; RTGI после соответствующего исследования и отдельного решения. F4-PBR.4 сохраняет обязательный material readiness gate для G4/G5. |
| 7 | **Advanced Environmental VFX** | POST-0–4 и существующий VFX/A-VFX backlog: локальные объёмные туман/дым/огонь/пар/пыль, марево, вода/лужи и модернизация аномалий на общей системе материалов, освещения и атмосферного транспорта. Развивать по отдельным задачам после принятой базовой интеграции; сначала родные эффекты, затем аномалии. |

### Обязательные уточнения зависимостей

- **Порядок — приоритет основных production работ, не искусственная последовательность всех исследований.** Standalone V-ENV развивается параллельно. Не задерживать ранний opt-in игровой cloud/sky proof до полного PBR или DXR, если доказаны его собственные camera/depth/color/resource/lifetime gates; V-ENV-08 HOLD сохраняется до выполнения утверждённых условий. Совместимость legacy sky и SKY-0/1 (#15), текущие визуальные/GBV/performance gates и независимая приёмка не отменяются.
- **PBR не является обязательным гейтом G0–G2 или первых G3 RT-теней.** Их отдельные исследования и разрешённые ранние срезы могут идти независимо. Полноценные RT-отражения/RTGI сохраняют требования к принятой PBR-модели и F4-PBR.4. Не превращать завершение всего Hybrid DXR в обязательное условие исследования локальных VFX или POST-STARS.
- **Asset Compatibility First.** Legacy Materials и оригинальные OGF/DDS/THM, normal/gloss, shader/alpha semantics и DX11/R4 fallback сохраняются; Enhanced PBR (base color/normal/roughness/metallic/AO/emissive, при необходимости SSS) — опционально. Не требовать массовой конвертации ассетов и не угадывать packing/color space. Один общий material/texture identity и fence-safe resource owner для raster и будущего ray-hit shading. IX-Ray — source reference, не готовый DX12 backend.
- **Общее освещение.** Одна CEnvironment-derived authority, согласованный immutable snapshot; прямой свет, атмосферное и облачное пропускание, геометрическая visibility и sky irradiance/IBL имеют разные роли. Не применять extinction, ambient/hemi или fog дважды. Shared finite-segment L/T и одна display-композиция; не считать encoded LDR физической radiance. Новые материалы и объёмные эффекты используют эти контракты и принятые NativeFrame/GR/Render Graph/resource ownership.
- **POST/VFX:** [V-ENV-POST](08-roadmap-post-integration-atmosphere.md) остаётся отдельным post-integration backlog после принятого V-ENV-08 и стабильного игрового baseline. POST-STARS сохраняет свой отдельный гейт и не зависит от Flow, PBR или завершения DXR. Flow/собственный compute, PhysX и vendor-neutral варианты — исследовательские кандидаты, не выбранные зависимости. Не вводить второй particle engine и не менять gameplay через визуальную симуляцию.
- **Никаких изменений статусов или действующих заданий.** ARCH-8 HOLD, #25/R6-D и #49 остаются открытыми, все текущие F4.4/F4.5/V-ENV/ARCH/EH и storage gates сохранены. Этот раздел уточняет стратегическую очередность после текущих работ и имеет приоритет над историческими общими списками порядка, но не заменяет конкретные acceptance criteria. Каждая реализация, новый бюджет и игровой запуск требуют применимого согласования.

Подробные этапы и критерии остаются в существующих разделах F4.4, F4.5, F4-PBR.0–4, F5/F6, G, V-ENV и VFX/A-VFX ниже. [Modular Production ADR](dx12-modular-production-adr.md) и [DX12/DXR Material Compatibility](dx12-dxr-material-compatibility.md) сохраняют силу.

## Latest checkpoint — 2026-12-01: F4.4-A2b.2 / A2b.2a scoped independent technical acceptance

**Status: SCOPED INDEPENDENT SOURCE / selected portable CPU / primary MSVC, GR and targeted WARP/RTX evidence / native LINK review PASS WITH NOTES.** Final reported local `feature/dx12-arch-foundation` candidate `fad063ee9dc8336650da874bf8a559f8698dbbf7` on accepted ARCH-MASTER II `b3bcc8997d2549fee8698fa8ad2a2b07ccc4cf74`. Local author commits e9492a43aa385b2b6a4abfdd22efd3d582bde0b8 (shared DDS), 61b7ed4572be56d1c3712574d1d48ac2e6814d65 (renderer), 76262270cd954524a6094a274d7742c83dfd9f7e (tests/contracts), fad063ee9 (corrective). Remote candidate lookup 422; full local commit/tree objects not independently retrieved. F4.4 overall PARTIAL, GAMEPLAY NOT RUN, ARCH-8 HOLD. This supersedes the earlier NEXT A2b.2 historical checkpoint; the owner-approved PBR/V-ENV priority above remains unchanged.

- Provenance: delta ZIP `f44-a2b2a-delta.zip` SHA256 `9c9e1167111a1db5bb6b9fe54226047e38c1318f08eca19632e8731a55b25517`, 47 entries CRC PASS, 46/46 manifest hashes; separate handoff/checkpoint/pending patch byte-identical. Original precommit ZIP SHA256 `6f4171183159b8d3ea445881583793ec8cbee898931e2ff5fbacd2c8741c6c0c` preserved and independently rehashed. All four staged patch hashes match checkpoint manifests. 17/20 cumulative paths reconstructed from archived exact baselines through sequential patches and independent cumulative apply, matching final Git blobs; remaining J2ABatch.cpp/.h exact R6 preimage blobs retrieved and corrective changes replayed, both final SHA256 match. Thus all 11 corrective source input hashes independently match; historical run-f43f-jupiter.ps1 exact baseline not available. Intermediate StaticScene blob after DDS `984085d512ab6fe566201e5456fa4ff0157015e1` verified. Corrective staged diff 11 files +396/-106. No complete checkout/commit object proof.
- A2b.2 prior independent scoped review accepted six classic GPU modes (SET, BLEND, ADD, MUL, MUL_2X, ALPHA-ADD), 40 RGBA readback cases per WARP/RTX adapter (UNORM and float32), five mutations per adapter; actual rain_splash.dds bytes through deterministic VFS boundary, both adapters RGBA115,48,231,255, warm cache no repeated DDS reads. Existing NativeFrame/GR/queue/fence/shared texture registry ownership retained. SET is alpha-tested/depth-writing before water copy, not full R4 deferred G-buffer parity; five transparent modes after water in A2a source order, not full original sorting. Prior CPU/GR/native link/feature-off targeted compile and scoped fault gates preserved, not rerun merely for corrective packaging.
- **M1 CLOSED:** exact new GameDx12SceneDetailBindings.h independently compiled with GCC and Clang C++20 using minimal recording stub, reset/apply/reuse PASS. Source: bindColorFrame restores root/heap/frame bindings and DetailBindings::Reset resets GPU defaults and CPU cache; deferred draws rebind, puddles write four geometry constants. Primary WARP/RTX diagnostic scene shader + production SET/helper readback control and restored125,123,64,255; SET middle85,68,34,255; omitted cache reset mutation0,0,0,255 fails on both. This is not full production terrain/puddle shader or game replay.
- **M2 CLOSED in tested scope:** retryable VFS status and default/upload heap E_OUTOFMEMORY remain Pending; Map E_OUTOFMEMORY handled in source, permanent missing/unsupported DDS cached. Both adapter primary logs show retry success and no reread of permanent failures. VFS stub at reader boundary, allocation faults injected into exact production texture source; no physical VRAM exhaustion/Map OOM or actual filesystem failure reproduced. Shared VFS source distinction VfsRead/VfsAllocation vs VfsOpen/size reviewed. Existing bounded work scheduling and DDS size/descriptor pressure limitations remain for production migration.
- **M3/L1 CLOSED:** Record checks live owner registry descriptor/version/format/state against captured binding, rejects cancelled descriptor1 reused at version4294967297 vs4294967296 with same logical frame/slot/VB/IB addresses. Skipping live check fails mutation on both adapters. eligible=3 recorded=2 submitted=2, production bridge reports submitted after fence advancement/Signal; not visible pixel count. All four mutation/injection sources and adapted NativeFrame independently reconcile with exact replacements (newline/trailing whitespace normalized). Twelve targeted runs reviewed: eight expected successful cases and four expected negative exits, Debug Layer+GBV enabled, no reported errors in successful checks. No fresh independent Windows/GPU execution.
- Native incremental XR_3DA Release x64 LINK exit0 primary MSBuild log, changed TUs present, MSVC14.44.35207/SDK10.0.26100.0, existing build root reused, /Z7 override and warnings retained. Nine native and eight overlapping GPU source inputs match delta proof. EXE SHA256 `2a086d421e4be980a8724c96b19fd1f2aa7ce0038a2126654f989d478bd01b6b`, PDB `3cb57434422cb40ef9df586a494a59fd432e2c6a2a5c3ce9259325c1bd6eeb97`, GUID73db256f-1a2a-4c79-bb62-907b1ef70b5b age3 AMD64 log/manifest agree. Previous age2 author EXE/PDB copy hashes match old primary identity report; binary bytes not supplied, no independent binary hashing or new feature-off full link. Final build used 76262270c + verified local corrections before commit; actual whole tree remains author-backed.
- Storage: owner-authorized separate 4GiB D: exception completed. Four archived samples plus run endpoints: min D129349218304 bytes (120.47GiB), C185775017984 bytes (173.02GiB); no sampled reserve violation; retained package bytes reported247254767. Sparse samples/net free-space change are not proof of exact allocated peak or whole workspace compliance. No rollover or cleanup approval.
- **NEXT:** bounded owner smoke on actual `-Particles` candidate and original particle producer/visibility/order reconciliation, then remaining F4.4 production-capture/parity slices as authorized. Reuse current verified native build where provenance matches; no repeat of prior complete test matrices. Test real campfire/smoke/anomaly/combat/rain where available, require nonzero recorded/submitted and actual visible effects, compare identical scene/camera/weather against R4 and check terrain/water after SET. Existing capture caps, non-ps_active/attached effects, simulation cadence, full material/soft-depth/fog/MRT/distortion/HUD, shadow variants and deferred parity remain open. F4.5 design can proceed read-only; do not begin advanced fluid/VFX, PBR implementation, new storage exceptions, game launch by agent, merge/push of production code or issue closure without applicable owner decision. #14, #25/R6-D, #49 and ARCH-8 remain open; V-ENV/EH unaffected.

Historical F4.4 matrix described A2b.2 as NEXT and GPU rendering as NOT RUN before this evidence; those two current-status entries are superseded below, not retroactively changed in historical checkpoints.

## Latest checkpoint — 2026-12-01: ARCH-MASTER II A–H scoped independent acceptance

**Native architecture candidate:** reported local `feature/dx12-arch-foundation` HEAD `b3bcc8997d2549fee8698fa8ad2a2b07ccc4cf74`, from `a1a229dddaa78817fbdce5765cebbfd8b07bb062` through A checkpoint `b756848dd3b6e3961751d7729f05ad9a65e11efc` (2 A + 11 B–H local commits). **SOURCE / selected independent CPU / primary MSVC, GR and scoped GPU evidence review: PASS WITH NOTES.** A–H accepted in the tested scope; ARCH-1–7 broader production coverage remains PARTIAL/incremental, ARCH-8 HOLD. Candidate commit lookup on GitHub returned 422; exact complete local tree/commit objects are not independently available. This checkpoint supersedes the older NEXT ARCH-1c/4b and ARCH-MASTER execution directions, not the independent V-ENV/EH tracks.

- Independent archive review: `ARCH-MASTER-II-independent-evidence.zip`, SHA256 `1a8236cd8c736a6fee5c62f198ce7627421c400321b4d5db899cdd9310b0b9`, 599 ZIP entries, CRC PASS, 598/598 manifest hashes. Recomputed 769 available source-provenance records; applied both A patches and all 11 B–H patches to supplied exact snapshots, 43/43 B–H post-change blob transitions and all 27 final changed files match. Independent A–H cumulative patch replay also matches. 193/193 indexed raw-log paths present; 25 run manifests match index (20 PASS/5 STOP). Two early temporary fixture inputs (arch-4e-warp-01 and arch-4f-cpu-01) log/hash only; accepted retries have exact sources. Binary bytes/full Git tree absent.
- CPU/GR: A 9 logs identical; 4c/1d/4f six logs each identical; 4d six same-mode logs match, Verify has five expected invalid-BVH negative controls. ARCH-7 65/65 archived generated-file hashes verified (provenance-only is not a CPU execution). Final exact PassGraph header/fixture compiled and ran independently with GCC and Clang C++20 using D3D12 enum shim; all 11 static assertions pass. Prior independent object-lighting and diagnostic tests retained. M1 CLOSED SOURCE PASS for current production producer: GameVisuals appends/compacts contiguous nonoverlapping ranges; sum(meshCount)=parts.size(), duplicates of handle values remain legal. Existing 1<<20 input cap and 131072 pose budget bound logical seed data on x64 to 8MiB packets + 2MiB offset pairs, not vector capacity or total projection allocation. Overlap fixture is not reachable through this producer; no new cap.
- ARCH-4c/d/e and ARCH-4f modularize caster/view preparation, fixed shadow recording and color geometry routing with existing resource owners; ARCH-1d borrowed scene view, ARCH-2b material pass policy, ARCH-3b owner-captured environment and object-lighting inputs, ARCH-6 sampled diagnostics, ARCH-7 provenance runner. Not complete material/visibility system, whole-frame graph, or interactive Render Inspector. Current scene view frame identity remains owner-supplied; future async producers must prove publication/coherence. Existing material/lighting/shadow visual gaps remain.
- ARCH-4e accepted fixed-shadow configuration only: banked continuous radius1/filter9 on WARP and RTX. Primary logs show identical 2884-word fixture digests per adapter across legacy/multi/parallel, and direct comparison of logged 88-row sampling groups matches baseline/candidate/fallback. Full 2884-word arrays are not separately archived. GR dispatch fault before submission confirms no color/submit/fence advance; 928 expected clear-value warnings per adapter. Preserve initial WARP filter1–4 sampling-oracle FAIL; do not infer full CSM parity or Execute/Signal failure proof.
- ARCH-5d final transition lifetime, full/partial/RMW writes, fail-closed dependency/state validation accepted within bounded direct-queue graph contract. ARCH-5e water depth expansion: same-adapter raw 8/8 waterMain rows per baseline/candidate (16 selected pixel values), WARP and RTX Debug Layer+GBV, single/multi/resize/wrong UNORM/depth-occluded control, four expected clear warnings per variant. Six common rows also equal archived ARCH-5c per adapter. NativeFrame retains physical resources/submission/fence ownership; no shadow graph ownership or UAV/async compute/DXR expansion authorization.
- Native XR_3DA Release x64 full link PASS in primary MSBuild log/manifest, exit0, MSVC14.44.35207 / SDK10.0.26100.0 /Z7. PE/PDB identity log and manifest agree: AMD64, GUID 975c0596-3614-4c97-934c-8c224b3eb8a9 age1; EXE SHA256 `99d5ce01f53ef8ac476141a04fbcf1c381c023344e98c5b297658425ff84e909`, PDB `aee5597aa5d66958731ed30351e750631525a566aea9f1ace8f88c196aa0e4af`. Bytes kept locally, not independently parsed/hashed. Actual MSBuild item maps: 105 feature-on / 76 feature-off; all four changed native TUs only on, device.cpp both, flags checked. Full feature-off link, final game EXE run and new full hardware matrix NOT RUN. No new Windows/GPU execution in independent review.
- Storage: recomputed 958 primary B–H samples, peak 11,762,645,455 bytes (~10.955GiB), minimum sampled free C185,881,518,080/D137,500,368,896 bytes, tracked cache growth0; sampled limits and projected threshold checks pass. Final retained snapshot 11,763,520,176 bytes. Scoped 48GiB allowance /44GiB stop completed; no rollover/cleanup authorization. Not proof of absolute peak or total workspace compliance.
- **NEXT: F4.4-A2b.2 particle GPU material/cache design and bounded implementation proposal**, using native frame/registry ownership and existing six R4 blend contracts; F4.5 native HUD/UI design can follow or be prepared read-only. No automatic particle/HUD implementation, game launch, storage exception, push of production code, merge/rebase or Issue closure. #25/R6-D visual FAIL and separate #49 WARP production PSO GBV failure remain open; full feature-off link, owner same-scene game regression and ARCH-8 integration acceptance pending. Shadow graph expansion requires explicit Execute/Signal, unknown completion, cache/descriptor retirement and quarantine gates. No changes to V-ENV or EH; retain their current authorized scope.

## Latest checkpoint — 2026-11-30: ARCH-1b targeted acceptance / next scene-pass boundary

**Current native architecture candidate:** reported local `feature/dx12-arch-foundation` commit `a1a229dddaa78817fbdce5765cebbfd8b07bb062` atop `5f0ea195b87c57ae26cd7d2266695f8526b3230f`. Remote branch lookup still 404; local commit/ancestry is evidence-backed, not independently fetched. **ARCH-1b SOURCE / CPU / targeted MSVC compilation evidence review PASS WITH NOTES; ARCH-1–5 as a whole PARTIAL, gameplay NOT RUN.** This checkpoint supersedes the historical NEXT ARCH-5b and SUN-01-WFX execution directions below; no rerun of accepted narrow water/solar tests by default.

- ARCH-5b/5c completed scoped production waterMain ViewMode46 consumer parity, WARP/RTX Debug Layer+GBV, single/multi, two sections, resize and UNORM negative control; 6 readback lines/12 selected pixel values per adapter matched the respective baseline. See [ARCH-5b/5c review](dx12-arch-5b-5c-independent-review-20261130.md) and [ARCH-5c acceptance](dx12-arch-5c-acceptance-arch-1b-20261130.md). Graph owns opaqueColor transitions; external backbuffer state and fences remain NativeFrame-owned. Not a whole-frame versioned graph, full water/PSO parity or gameplay acceptance.
- ARCH-1b: archive `ARCH-1b-primary-logs.zip` SHA256 `b3a048b31cbf271ca4b3a0e537a1f6bc2976810428709bbabee7c2b73bd9f43b`, 26 files CRC PASS; archived exact patch SHA256 `f55527f1dcfae0b50000fac14eadb7199757cb09993bae8372ff4e48869ad820` matches separate upload and [previous source review](dx12-arch-1b-source-review-20261130.md). Manifest and commit-verification source hashes match, baseline log hashes independently recomputed 3/3. All three poses logs exactly match included serial/parallel/verify reference lines after removing only the new range PASS line; ids1024,1025, bones256, hash61a26fbecad32325, center7.000, verify groups1024/2 both mismatches0. All nine recorded build/run/evaluation steps exit0; /showIncludes confirms same checkout AuxGeometry header in CPU/StaticScene/GameVisuals logs; native response files enable both DX12 flags, feature-off device response file lacks them. Three compilation units to .obj only, not whole engine link or runtime. Native logs each show C4244 from unchanged LocalShadowAllocator.h:62 try_emplace int->uint8_t (present in R6), no compiler errors; do not expand scope to warning fix. Fixture EXE/.obj bytes absent; output hashes and local commit equality manifest-backed. No new independent Windows/GPU execution. ObjectPartsRange preserves valid-empty vs invalid, borrowed ordered handles, previous renderer no-draw behavior and separate objectMesh validation.
- Storage: 46 samples across both attempts and process preflight, max Bytes40,088,993 (38.23MiB), max monitored CacheGrowth0, minimum sampled free C187,880,534,016/D138,875,731,968 bytes; below 52MiB soft stop and 64MiB one-off allowance. First wrapper failure before CL per report/log; corrected successful run, no evidence of compiler failure. Exception expired; overall storage >100GB condition not resolved. No cleanup or automatic extension.
- **Proposed NEXT ARCH-1c / ARCH-4b:** consolidate actual read-only object-to-mesh resolution boundary and bounded object draw/shadow packet preparation using existing SceneFrameView, ObjectPartsRange, AuxMesh compatibility rules and GR. Inspect current local callers and choose coherent behavior-preserving slices, separate commits. Preserve handle order/duplicates, generation/session/epoch, skin/requiredBones, visibility/LOD, material/caster admission, existing fast/legacy/verify paths and ownership. Do not count mere helper movement as completion of canonical Render Scene. Compare actual object/mesh packet membership and ordering, not pose hash alone; tests for invalid handle and incompatible mesh, valid empty range, serial/parallel/verify, static/rigid/skinned and affected compilation. No automatic full GPU matrix for pure CPU extraction; validate affected draw/PSO/lifetime paths when those change. Inventory storage read-only and establish permitted build budget before Windows jobs; preserve prior evidence. Batch coherent source changes and targeted gates where safe, keep rollback commits. No new particles/HUD/sky features, no automatic merge/push/closure or gameplay launch.
- Open gates unchanged: #25/R6-D visual FAIL, separate WARP PSO GBV crash, final NoPass-transition lifetime and partial-write semantics before graph expansion; shadow submission/cache/quarantine proof before expanding graph ownership. ARCH-6/7 incremental, ARCH-8 HOLD. V-ENV/EH independent work and all existing source/asset gates preserved. Roadmap history retained.

## Latest checkpoint — 2026-11-30: ARCH-MASTER initial slices / ARCH-5a graph copy scope

Received `tech-lead.md`, `arch-0-independent-20261130.md`, cumulative ARCH-0–4a and ARCH-0–5a patches. Reported local branch `feature/dx12-arch-foundation`, baseline SUN-01-WFX `16686ae3aabfec2336cd329ed5c4c099add42869`, candidate `6e260ab024e0a47b1dbf8287f3c1c4195ad6076f`; remote branch lookup 404 (not independently accessible/published at review). Patch SHA256 4a `4b3621e5643620d59eefea1866951b49cdde88d19e7446fd1e1d17584a404ea4`, 5a `f378a9d6b8df7deb714817f2d5b4205b96f88fcaf8f732ec76cab72fbfd8abd1`, independently match reports. 12 files +778/-76; six non-doc sections unchanged from 4a, all seven old non-new blob IDs reconcile with remote R6 and prior SUN/WFX patch IDs, all five new blobs reconstructed and SHA1 match patch. Full local commit/tree ancestry and modified output bytes not independently reconstructed. Raw ARCH logs/manifests/new binaries linked via local paths only, not uploaded; earlier WFX binaries are not ARCH evidence.

- **Architecture coverage:** ARCH-0 document reviewed PASS WITH NOTES; reported commits ed3ec461 audit, a9ef8346 SceneFrameView borrowed inputs to actual recorder (not owning canonical scene), 2da9f5ee shared SurfaceMode predicates (not complete material system), cc59d061 common borrowed CEnvironment/CurrentEnv input (not immutable V-ENV publication), 813ee519 stable deferred sorting extraction, 6e260ab0 constexpr graph-generated opaqueColor transitions. ARCH-1–5 PARTIAL outside these scopes; ARCH-6/7 incremental, ARCH-8 HOLD. No new rendering features. Existing owners/algorithms remain.
- **ARCH-5a source/portable CPU PASS WITH NOTES:** exact extracted GameDx12PassGraph.h and test-f43-pass-graph.cpp independently compiled with g++ C++20 and minimal D3D12 state enum shim, all fixture assertions PASS (not Windows/GPU replay). NativeFrame compiles Copy->Water for one subresource, consumes its two barriers in actual BeginWater; same grouped barrier order and CopyResource, original color/D32 ownership and active list. Source R6 resource creation is single mip/array/plane typeless color. Graph is static state/dependency plan, not general execution scheduler. Reported two distinct color readbacks ff0000ff/ff00ff00 match SUN-01-WFX for single/multi lists, 48x48/64x40, WARP/RTX Debug Layer+GBV, cancel/retry and separate lifecycle. Fixture transfers opaqueColor to COPY_SOURCE for CPU readback, does NOT execute water PS or validate t4 binding. Graph lifetime omits final NoPass transitions: independently reproduced Compile<1,0,1,1> with different initial/final state yielding one transition and no first/last use. Currently no ownership/retirement based on it; explicit gate before extending lifetime policy. Mode::Write requires complete definition; partial/blended raster writes need explicit contract before expanding coverage. Shadow batches require unknown-submit/cache/borrowed descriptor quarantine fault gate.
- **Author evidence only:** final native and feature-off XR_3DA Release x64 exit0, reported EXE SHA256 350EE3A290B52894C898492F1422063064FE147C57CEE9B864BA541349B0488E / 4654713BDBD8E53F18A44D1FB8A0A181D76D55DE2D9C56F79982AB7A1F1E3B3A, CodeView match; R4/GR 27 exits/21 oracles equal baseline. RTX seven PSO combos GBV1 and WARP GBV0 readback221,221,226,255; WARP PSO GBV1 FAIL 0xC0000005, not proven driver/architecture cause; distinct water fixture GBV1 reported PASS. No full game or R4 runtime acceptance, performance NOT RUN. Disk exception was one-off per report, do not assume renewed permission; preserve outputs and storage policy, no cleanup without owner authorization.
- **NEXT ARCH-5b bounded shader consumer gate:** reuse same existing candidate/fixture, production water HLSL and actual binding ABI (OpaqueColor t4, sRGB SRV, WallmarkSampler, existing ViewMode46 transmitted-color diagnostic where feasible), execute water draw per two sections with distinct non-endpoint colors, read back actual shader output after each, compare same-adapter SUN-01-WFX and ARCH-5a; stale/wrong binding mutation must fail. Distinguish minimal sampler smoke vs production PS proof, preserve baseline and no shader math/quality change. Use same fixture object/known artifacts and targeted WARP/RTX, no full rebuild for test-only changes, no repeated full PSO matrix. Keep graph scope unchanged until actual consumer gate; before adding resource coverage address relevant NoPass/partial write and fault gates. Then choose next behavior-preserving scene/material/pass slice; no automatic full ARCH PASS, particle/HUD feature work, merge, closure, or gameplay launch. #25 OPEN, R6-D FAIL, V-ENV/EH unchanged.

## Latest checkpoint — 2026-11-30: SUN-01-WFX scoped technical acceptance / ARCH-MASTER candidate

Remote R6 remains `8f30d651bab7c047600ff72d4d11d36d8faa9c34`; local SUN-01-WFX source not yet published. Actual WFX patch (7 files, 17095 bytes) SHA256 `5bdb6bfb407303fa00719a40effbbfe82a4dcda2bf1f3701db44ecc22c928aed`, manifest SHA256 `335d9aa19f46f664021cde14d85f77f1f01d23ae2d3abced7d5d2d993f00d685`. Independently hashed EXE `7ec38cbb6232a01ba624e67c312c93b222489ae1a9cd72ecaebfcd83803b32e5` and PDB `a9b69dd53a68c4240e2da8c591882ad3d732bd306569e26e11348d8b410635c0`, sizes 33232384/200486912 bytes, all match owner/manifest. Parsed PE AMD64 RSDS and MSF7 PDB info stream: GUID 6aa47d21-9081-4ae5-8cad-1b87b9324029 age1 match, 5/5 declared diagnostic strings present. Not runtime execution.

- Replayed saved SUN-01 and WFX patches for the three new source/test files plus Environment.cpp and thunderbolt.cpp/.h from archived matching base blobs. Six of seven WFX input/output SHA256 match manifest; full Bridge output and complete local tree not reconstructed. Reviewed actual Bridge delta and prior patch. Actual thunderbolt write marker includes final effect frame; snapshot preserves live normalized weather direction and associated color; no trajectory or fixed override while weather wins; phase continues and resumes. Fixed probe wait gate prevents capture/budget consumption during override. No CSM/NativeFrame/GR change in WFX delta.
- Portable independent C++20 test: exact reconstructed state/trajectory/test files with minimal R6 Vec3/normalization helper and unused command-line declaration; Dynamic, Hourly, Clock, WeatherDirectionOverride tests PASS under g++ -O2, six mode/rate combinations. Additional -ffast-math trajectory/override PASS, clock/nonfinite test excluded from that run; not MSVC equivalence. Windows /Z7 Release build and feature-off /Zs checks are manifest-reported, raw WFX build/test logs not supplied; full feature-off link, real weather/game and fresh GPU tests not run independently.
- **SUN-01-WFX SOURCE/CPU/BINARY PASS WITH NOTES, scoped baseline candidate for ARCH-MASTER.** Stop expanding solar features; no mandatory extra owner game cycle before read-only ARCH-0. #25 OPEN, R6-D FAIL, full SUN/game/weather parity NOT ACCEPTED. Owner requested single autonomous ARCH-0–5 assignment, incremental behavior-preserving commits, technical gates and stop conditions. First reconcile local source, preserve owner changes/artifacts, establish exact baseline SHA and required affected build/lifetime checks before dependent implementation. Independent design/code and eventual gameplay acceptance remain mandatory; stop dependent chain on critical blocker, continue safe audit/test preparation. No particles/HUD/sky implementation, no merge, automatic push, issue closure or cleanup. V-ENV/EH parallel scope unchanged; latest atmosphere/R4 composition checkpoint retained.

## Latest checkpoint — 2026-11-30: SUN-01 independent review / scoped daytime candidate / weather override correction required

Remote R6 `8f30d651bab7c047600ff72d4d11d36d8faa9c34` unchanged; SUN-01 is local cumulative R6-C Activation + SUN patch, not published as source SHA. Archive `F43-Q-R6-SUN-01-evidence.zip` SHA256 `2a7b2b5a9fecaf52acbcbff0a05a47dbd3a1a8359e7a9e5269d0ee56ee477bf4`, 31 files, CRC PASS; RUN.md and patch byte-identical to separate uploads. Patch SHA256 `2f939b0513003af90d4a61b7826d3f4ebfbbc3bce2d9f88c7393b026005a7a16`; 18 files +1239/-40, all 14 non-new old Git blob IDs match exact remote R6 tree; all four new files independently extracted and match source.json SHA256 and new Git blob IDs. Remaining modified output bytes/full local tree not reconstructed. Eight final blob IDs unchanged from prior activation patch (Bridge.h, NativeFrame cpp/h, StaticScene cpp/h, Xr_input.cpp, xr_ioc_cmd.cpp, ProbeControl.h); no new shadow filtering/CSM implementation. EXE 931C7162BA868C5CE7A6291A08BF17A13F6258EEE7E1EB62A7B1E5DED08931C7 / PDB 7FBF01392A60A4D2FEBAFA9F6E4A4390D1E1021CC20106E5FB303EA8AF311F6C match recorded manifest/EXE preflights; binary bytes absent, PE/PDB GUID+age report-backed. Final MSVC XR_3DA Release x64 output present in build-qualified.log; prior C1902, /Z7 workaround and rejected intermediate build(s) retained. Feature-off five /Zs translation-unit checks only, not full feature-off link/game. Old synthetic WARP probe replay passes per supplied log (includes Debug Layer/GBV; not fresh full native RTX/owner acceptance). Config audit reports Jupiter dynamic mode; actual config bytes not supplied; engine source default confirmed. CodeGraph 1.6.5 auto-sync reported, no manual rebuild.

- **Daytime trajectory/phase scoped CPU PASS WITH NOTES:** exact new trajectory and PhaseClock headers independently compiled on Linux C++20 with minimal R6 Vec3/NormalizeDirection helper and unused command-line declaration (not full MSVC fixture/engine). All 86400 one-second steps finite, max step 0.003991765deg, 20ms midnight step 0.000073306deg; all nine rate/FPS combinations and whole-day jump reanchor pass. Author MSVC fast/precise logs pass, max legacy direction delta 0.02833deg before 23:00 from shared-coefficient fixture, not bitwise equivalence or proof of astronomical accuracy. Rate1 intentionally recomputes direction and midnight closure, .5/.25 opt-in phase lag vs live weather/color. Current scoped day-only experiments, no shipping default change, no global gameplay time change. Shared CEnvironment API/layout/LegacyOrbit and level-time hooks now changed for all configurations; affected rebuild and R4/feature-off parity gate remain before full integration. Actual quickload/game test pending.
- **SUN-01-WFX compatibility correction required (source-confirmed, no game reproduction):** CEnvironment::OnFrame publishes trajectory clock before eff_Thunderbolt->OnFrame. Original [thunderbolt.cpp:299–312](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/blob/8f30d651bab7c047600ff72d4d11d36d8faa9c34/ogsr_engine/xr_3da/thunderbolt.cpp#L299-L312) modifies sky/sun/fog color and writes CurrentEnv->sun_dir=current_direction. SUN-01 CaptureLighting reads that post-effect color/direction, but new GameDx12SolarState.h CaptureState unconditionally replaces live direction when mode Dynamic/Hourly and finite phase, including rate1. Thus active flash direction may be lost while flash color is preserved. Independent synthetic test with live ray (0,-1,0) at phase12:00 shows replacement by computed ray ~36.35deg away at all three rates (illustrative, not actual bolt). Preserve authoritative directional override from exact writer/event on that frame, not angle threshold or post-state stWorking alone (last working frame can transition idle and still write). Keep trajectory phase running, choose consistent effective light direction/color in owner capture; define diagnostic Fixed interaction, resume solar phase after effect. No new lightning/weather system. Add focused override/no-override/end-of-effect test at rate1/.5/.25; no blanket rebuild matrix. Also ensure rate1 fallback preserves authored post-effect directions; log live/effective phase mismatch, keep slowed mode daytime-only until V integration. This is not claimed cause of historical door flicker.
- **Disposition:** SUN-01 daylight candidate usable for scoped owner rate comparison, not full weather parity or ARCH-1 accepted baseline. R6-D FAIL, #25 root cause OPEN. NEXT narrow compatibility correction on existing local source, then owner same-save short daytime rate1/.25 comparison (0.5 if needed) with actual solar state/plan, no broad manual matrix. Preserve current kit, verify exact final SHA/build/affected regression evidence and retain rate1 reference; normal push of approved checkpoint only after owner consent. ARCH-0 read-only may proceed in parallel; do not begin ARCH-1 implementation until stable baseline/design approval. Keep V-ENV-02A checkpoint from parent `f6f6e781a4ae505c4aa9e2a5e26fc70d045c3724`; no concurrent cloud source changes, merge, issue closure or cleanup.

## Current execution order — 2026-11-30: SUN-01 → architecture → particles → HUD

Owner proceeds with next bounded solar task after R6-C activation success. Owner explicitly confirms Moving Sun defect persists after Ctrl+F10: capture is not freeze. Previous Fixed Sun observation/reference remain; source of periodic false leakage not captured, #25 OPEN and R6-D FAIL. No further blind single-center game retests.

- **NEXT F4.3-Q-R6-SUN-01 — solar trajectory / rate / common direction.** Reconcile existing local activation candidate against exact remote R6 `8f30d651bab7c047600ff72d4d11d36d8faa9c34`; preserve its source/diff and binaries as immutable reference. Last reviewed cumulative activation patch SHA256 2f9a1983a121c3cdfb4ae8f81ca5a8652a23a5f20dc76963b39ce7309b3385ba; recorded activation EXE SHA256 4C8422A75C84A3BE8CD9B17848B4894233CC1CD84F50C8DA32B98493813B7F89; activation source not yet published. Verify existing descriptor/config/dynamic solar paths, axis/sign and angular/time wrap against actual CEnvironment/config and R4. Focused CPU-testable native solar policy, no duplicated V celestial implementation or global clock change. Keep rate1 original reference/default; opt-in .5/.25 temporary phase-rate tests, no frozen/quantized production sun. One effective direction captured before SunPlan for caster/receiver/direct lighting. Explicit phase anchor, clock source, wrap/jump/reset/reload policy; slow sun alone cannot remain synchronized with unchanged game time, constrain supported modes/daytime and log mismatch. Preserve authored weather/legacy color calibration, no double sun attenuation, no invented calendar/location. Fixed/Moving Solar Probe unchanged in scope. Test finite normalized directions, orientation/horizon, angular continuity, rate1 equivalence, proportional trajectory-phase speed, time wrap/jumps and common direction; affected build/feature-off/regression tests, one candidate and compact evidence. Owner manual visual comparison. No PCF/bias/coverage changes or full sky implementation.
- **ARCH-0 (#50)** read-only in parallel, coordinate EH-0. Reuse existing graph/registers: AS-IS owner/dependency/resource/pass matrix, R4 parity, root-cause/debt/regression registers, TO-BE interfaces and migration slices. Independent design review + owner decision before ARCH-1; select exact baseline with blocking correctness/lifetime defects fixed or explicitly isolated. No waiver of CSM issue. **Architecture-first feature integration:** ARCH-1–4 and minimal ARCH-5 contracts before full particle/HUD/UI additions, preserving existing F4.4 CPU capture/draw plan/material eligibility and F4.5 command core. Nonconflicting preparation may proceed in parallel; ARCH-6/7 grow with slices, ARCH-8 integrated acceptance; F5/F6 and G DXR original gates. No blanket rewrite, duplicate GR/NativeFrame/resource owner, speculative framework or automatic merge. EH and standalone V-MATH/V-ENV continue independently, game integration gates retained.
- **CodeGraph:** [upstream auto-sync](https://github.com/colbymchenry/codegraph/blob/e7a44dda2870dc545b8ec950d90ed32b19887142/README.md#L297-L320) documents default MCP file watcher and connect-time catch-up. At major task start check version, `git rev-parse --show-toplevel`, `git rev-parse HEAD`, `git status --short`, `codegraph status` in actual checkout. Verify worktree-local index, not borrowed parent graph ([upstream worktree detection](https://github.com/colbymchenry/codegraph/blob/e7a44dda2870dc545b8ec950d90ed32b19887142/src/sync/worktree.ts)); if missing/wrong, report or use narrow source reads, no automatic new index/worktree creation. Incremental `codegraph sync` only when watcher/catch-up unavailable or relevant pending data needs refresh. Full `codegraph index` only justified by version/integrity issue with owner agreement. No graph caches committed, no overwrite of owner AGENTS. Scoped explore/impact for unknown dependencies; exact source, C++ macros/embedded HLSL, ABI, build/runtime remain authoritative. Local installed version/watcher unverified remotely.

## Latest checkpoint — 2026-11-30: R6-C activation owner PASS / moving depth discontinuities / solar scope next

Archive `F-20261130-011502-b72da874.zip` SHA256 `60e9bea5556a47b71c1352889e6d4d1f6e6aaea7d417aa1ee46386ed35ec4fb2`, 563 entries, CRC PASS. Recorded activation EXE SHA256 `4C8422A75C84A3BE8CD9B17848B4894233CC1CD84F50C8DA32B98493813B7F89` (binary/new manifest not supplied), archived save/profile bytes independently match launch hashes and previous fixed reference. 35 sampled actual adaptive/fallback=none, exit0/runtime PASS. solar.log 11405 lines exactly matches filtered game log. Ready -> queued hotkey frame569 -> armed moving -> duplicate hotkey rejected already_capturing -> completed frame1168/present1079. 600/600 plans, receivers and primary depth records (secondary sentinel4); consecutive frame/present/fence IDs, exact CPU/GPU frame+slot/session/epoch/generation and scene-present telemetry join 600/600. All float32 delta recomputations and floor(UV*2048) match; max raw receiver projection residual 4.47e-8 from printed world/matrix. All fitted, recorded_mask7, aux valid, Point/2048/bias15. **Activation owner PASS in this scenario**, not proof of all keyboard/console/reset paths. Supersedes pending activation checkpoint below.

- Effective direction equals live in 600/600 samples, rotates 0.513417deg over 13.404s. One receiver kind=object id3063 and primary0 throughout; camera Y span0.275952m, world Y span0.275955m (X/Z nearly fixed). Primary delta +0.0995263457..+0.130794406, zero sign flips. Previous fixed reference stationary tail 546 frames, same numeric ID, nearest pair of world positions 0.314309m apart; previous EXE B458A09E...2712 differs from activation EXE, requested settings differ only SOLAR_FIXED. Not matched same-point/same-binary A/B, cannot claim captured periodic door leakage or compare delta amplitudes causally.
- **Additional sampled D32 discontinuities:** frames575->576, same texel(1005,939), same packet hash c4e7bd99a772f764 and static/rigid/skinned/details counts451/70/25/1144, world displacement0.151mm; D32 .785265 -> .813151 (delta +.027885378, ~5.463m equivalent light-depth using matrix depth span195.9075m); receiver depth changes 9.12e-6, sun angle changes .000861deg. Frames586->587 same texel/packet hash, world displacement .036mm, D32 jump .027805209 (~5.447m), sun angle .000823deg. Logged center and texel scale change slightly; dynamic pose hashes differ, same texel index is not same world ray. Both depth comparisons remain positive. Strong sampled evidence of depth discontinuities; consistent with changing rasterized occluder/edge under moving projection, not proof of incorrect caster, exact root cause or defective snapping. Stationary-ish tail875–1168, 294 frames/6.515s, world Y span9.10mm, four texels, delta all positive. Do not infer historical ~0.43s leak period from this capture.
- **Disposition:** diagnostic acquisition and activation scoped PASS; owner visual freeze/moving observation supports direction motion as trigger, R6-D FAIL and #25 root cause OPEN. No further blind repetition of same single-center owner probe. Proposed next bounded solar trajectory/rate implementation per owner scope below, preserving original rate1 reference, opt-in 0.5/0.25 candidates; validate trajectory, common effective direction, continuity and time-sync tradeoff without changing gameplay clock, PCF/bias/coverage or concurrent V. For permanent CSM fix use independent rotating-light static-geometry/thin-occluder oracle or targeted multi-pixel/texel-writer evidence, not another broad owner route. No new build/test/implementation PASS claimed here. Remote R6 remains8f30d651; preserve activation kit and original R6. No merge/cleanup/issue closure. Current V-ENV/V-MATH-03A checkpoint retained from parent `abf302dd127dc2bfe945eaf7281242e2232698e1`; no cloud source changes.

## Latest checkpoint — 2026-11-30: R6-C activation reliability candidate / owner Moving capture pending

Owner reported Ctrl+F10 Moving capture failed again (solar.log absent); no further blind repetition on old binary. Received cumulative `r6-c-activation.patch` 58,392 bytes SHA256 `2f9a1983a121c3cdfb4ae8f81ca5a8652a23a5f20dc76963b39ce7309b3385ba`, based on remote R6 `8f30d651bab7c047600ff72d4d11d36d8faa9c34` (remote HEAD unchanged, local activation candidate not published). Ten file sections, +675/-21 vs R6; relative to previous cumulative R6-C patch, NativeFrame.cpp/.h and StaticScene.cpp/.h sections byte-identical, SunPlan header not modified. Bridge/launcher activation changes, new Bridge.h, Xr_input.cpp, xr_ioc_cmd.cpp and GameDx12SolarProbeControl.h. No new PCF/bias/CSM math or GPU owner. Previous binaries retained per author report. New manifest-activation.json, binary bytes and raw Windows/test/preflight logs not supplied; author-reported Release x64 and preflight/queue/log export PASS not independently replayed on Windows.

- Source review: Ctrl+F10 edge through existing foreground buffered DirectInput KeyUpdate, feature guard, owner-thread Request; console command `dx12_solar_probe` alternative, closes console on accepted request, queue retained until valid gameplay/native sun plan and console closed. ready/queued/waiting(reason)/armed/completed/interrupted/rejected markers. ProbeControl budget consumed only when existing gameplay Present predicate accepts, not CPU capture; completed marks accepted Present budget, not proof of successful GPU receiver readback. Queue retained across level teardown/reset if not armed; active capture interrupted; one completed capture per process. Independent Linux g++ C++17 test extracted exact new header: queue persists for paused/console/sun-disabled/no-plan and zero budget; duplicate requests rejected; 600 accepted samples with interleaved rejected samples preserve count and complete once; interruption/rearm checks PASS. Not full DirectInput/console/Windows lifecycle proof.
- **NEXT:** one owner Moving Sun test only on updated EXE and matching launcher, same door pose/receiver as fixed reference. Ctrl+F10 once, use console `dx12_solar_probe` or existing `bind_console dx12_solar_probe kNUMPAD9` alternative if necessary; no persistent user config changes required. Stationary 20s+ after arm, exit normally. Launcher now exports solar.log even without capture (unavailable marker if no engine markers); Test-Path=True is not an acceptance criterion. Require mode=moving queued/armed/completed, actual 600 accepted joined plan/receiver samples, valid receiver/cascade IDs and evolving effective=live direction. If missing, use waiting/rejected/interrupted reason; no repeat without diagnosing. Fixed reference from previous kit remains valid for exploratory comparison (same math/readback, different activation binary); exact matched same-binary A/B only if needed after moving reproduction. Root cause #25 OPEN, R6-D FAIL, no claim of visual fix. Solar rate/trajectory owner scope below remains separate; no cloud checkout changes, merge, issue closure or artifact cleanup.

## Owner scope decision — 2026-11-30: solar trajectory and temporary rate control first; full sky in parallel V

Owner narrows immediate native DX12 environment work to **slower continuous solar movement and a correct solar trajectory**. Full atmosphere/sky, sun/moon disks, lunar phase, night stars and weather transition visuals are developed separately by owner in V/clouds; the complete Environment direction below remains the integration target, not an immediate implementation task for the R6 agent. No changes to concurrent cloud checkout. Share the CEnvironment-derived celestial/lighting contract later, do not implement a second sky/weather system.

- Explicit temporary exception to the previous "no slowed sun as cure" rule: a configurable solar motion rate is allowed as an interim mitigation/experiment, **not** a CSM root-cause fix or R6-D visual PASS. Suggested first controlled rates 1.0/0.5/0.25 (proposal, not approved shipping default); retain rate=1 original/reference and Fixed Sun diagnostic. No forced freezing, angle quantization, blind bias/PCF changes or coverage reduction.
- Verify existing CEnvironment configurable/dynamic trajectory (azimuth/elevation, orientation/ray sign, angular/time wrap, sunrise/sunset, finite normalized directions, geometric position versus legacy lighting proxy); correct only proven issues, preserve legacy R4/mod semantics. One effective native directional light state for caster/receiver/direct lighting and future sky/cloud consumers. No blanket CSM or atmosphere rewrite.
- Slower sun alone cannot remain exactly synchronized to the unchanged full-day clock. Do not silently change global game timeFactor, AI, quests, WeatherFX or wetness to slow the sun. If a temporary native-only rate override is used, explicitly document phase anchor, time source, continuity, day-boundary/save/load/reset behavior and possible mismatch with weather/sky; no independent production weather clock. Keep opt-in until owner accepts rate and synchronization policy; retire/reconcile override when shared V environment is integrated.
- R6-C activation reliability and numerical moving-sun diagnosis remain separate targeted work; #25 stays OPEN, R6-A/B scoped technical verdict retained, R6-D FAIL. No demand for further broad owner matrix before diagnostic activation works. One bounded candidate and evidence when implementation authorized; no duplicate celestial implementation, merge/cleanup/issue closure. ARCH/EH unchanged.

## Environment direction — 2026-11-30: complete dynamic sky / Sun / Moon / stars / weather

**Owner requirement:** native DX12 must deliver a coherent full day/night sky, continuously moving sun, moon and night stars, weather regime transitions and their effect on the world. This extends the already authorized [F4.2-SKY #15](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/issues/15), [V weather/surge contract](dx12-v-weather-surge-visual-contract.md), [R6 environment boundary](dx12-f43-q-r6-ixray-solar-environment-plan.md) and [ARCH-3 #50](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/issues/50); DESIGN/requirements, not implementation or visual PASS. No new independent weather system, no change of current R6-C diagnostic priority, no authorization to modify concurrent V checkout or merge.

**Source reconciliation at R6 `8f30d651bab7c047600ff72d4d11d36d8faa9c34`:** [Environment.h](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/blob/8f30d651bab7c047600ff72d4d11d36d8faa9c34/ogsr_engine/xr_3da/Environment.h#L137-L182) defines sky/env/cloud texture names, sky rotation, fog, wind, hemi, sun color/direction and flare/thunderbolt IDs; [Environment.cpp](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/blob/8f30d651bab7c047600ff72d4d11d36d8faa9c34/ogsr_engine/xr_3da/Environment.cpp#L480-L623) already owns interpolation, configurable/dynamic solar motion, rain and thunder; [Environment_misc.cpp](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/blob/8f30d651bab7c047600ff72d4d11d36d8faa9c34/ogsr_engine/xr_3da/Environment_misc.cpp#L583-L676) interpolates actual descriptor pairs and applies local modifiers, wetness and normalized sun direction. Legacy dynamic solar calculation clamps solar elevation to >=1 degree and fades sun_color over 1–3 degrees; this lighting proxy is not a true full below-horizon celestial position. [Bridge](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/blob/8f30d651bab7c047600ff72d4d11d36d8faa9c34/ogsr_engine/xr_3da/GameDx12Bridge.cpp#L2180-L2195) gates sun light/shadows by negative ray Y and positive color; separate CaptureLighting/CaptureWater read CurrentEnv. Do not blindly reuse the clamped legacy vector for night sky, invent lunar fields in existing descriptor, or change R4 behavior. Actual night cubemap/lens-flare/moon/star content and scripts in installed game assets not audited here.

### Required shared environment contract (F4.2-SKY / V / ARCH-3)

- **Authority and ownership:** capture one immutable frame Environment snapshot from existing CEnvironment after its update, with time/day and timeFactor (date/calendar if actually available), current WeatherCycles/WeatherFXs IDs, descriptor A/B/weight, sky/env/cloud assets and rotation, fog, local modifiers, wetness/rain, wind, source sun color/lighting direction, actual game events and frame/session/epoch. Capture lifetime-safe handles, no mutable live pointers on render workers. Extend this with explicitly derived celestial state where needed; all consumers use same frame state, NativeFrame/GR/device/queue/fences. No independent clock, weather RNG or gameplay transitions.
- **Sun:** separate geometric celestial position (above/below horizon) from legacy effective lighting direction/radiance and enable state; use explicitly documented ray convention. Preserve legacy mode/calibration and mod semantics, derive consistent enhanced sky/direct-light state from same game time/source, not arbitrary independent trajectories. Render sun disk, horizon extinction and continuous dawn/dusk; agree visible disk/cloud scattering/CSM direction for active directional light. No production freeze, slowed sun, quantized angle or blanket bias increase as cure for current flicker. Fix and validate moving-light CSM separately, including low sun, sunrise/sunset and direction changes; fixed direction remains diagnostic only.
- **Moon and stars:** target independent lunar position and phase from deterministic game-time celestial model (reference/config and calendar assumptions to be reviewed, not claim real astronomical ephemerides now). Night lighting/sky/cloud scattering/reflection and lunar visibility share that state; no forced always-opposite-sun moon, no always-on second bright light, no daytime star overlay. Star field uses camera orientation and continuous time-driven celestial rotation, no camera-translation parallax for distant stars; fade with atmospheric brightness, cloud extinction and horizon; avoid duplicates with baked celestial textures. Legacy sky assets remain fallback. Moon direct shadows are separately measured/gated, reuse directional shadow infrastructure rather than create a second renderer; support simultaneous visible lights without silently attributing lunar lighting to sun or forcing two expensive CSM sets.
- **Atmosphere and weather:** physically motivated linear radiance/transmittance, horizon/aerial perspective, day/twilight/night colors; preserve authored X-Ray sky colors, fog, environment modifiers and atmosphere of the Zone via documented calibration/legacy mode. Existing actual cycles drive transitions (semantic categories clear, partly cloudy, overcast, rain, storm/fog, special WeatherFX), no hardcoded guessed .ltx list or second weather mixer. Clouds share sun/moon/sky, wind and continuous weather state; retain V source/math/quality gates and Classic 2D fallback. Distinguish geometric visibility, atmospheric/cloud direct transmission, sky irradiance/hemi and local lights; avoid double weather attenuation/exposure, duplicate fog or sun/moon disks. Water/SSR fallback/other reflections use same directional environment. Preserve original rain/wetness/thunderbolt/WeatherFX/quest timing and avoid duplicate lightning energy.
- **Integration / acceptance gates:** (1) source/asset audit incl night cubemaps, flare descriptors, current time/transition semantics; (2) shared snapshot and native sky background/legacy asset parity (actual depth/occlusion, resource lifetime, no-level/fallback as relevant); (3) continuous sun/day-night and atmosphere with corrected moving CSM, separate geometric/legacy conventions; (4) moon/stars and nighttime lighting as scoped enhanced path; (5) validated V cloud composite and cloud-to-ground transmission independently, weather transitions, then integrated directional reflection/water parity. These are work packages, not new global milestones; sequence may overlap approved V/ARCH research, no blanket rewrite. Linear/HDR composition seam must be verified before treating encoded LDR as radiance; full F5 gate remains separate.
- **Owner test matrix:** matched real Jupiter/Zaton scenes including interior/roof occlusion, dawn -> noon -> sunset -> dusk -> midnight -> dawn (midnight wrap), clear -> overcast -> rain -> clear, actual WeatherFX entry/exit, save/load, time skip/teleport, resize/reload/exit. Check sky-disk-shadow agreement, below-horizon no unintended sun direct term, moon phase/rotation continuity, stars hidden by opaque clouds/geometry and bright sky, lighting/reflections consistent, no pop or duplicate attenuation, GPU lifetime/GBV and measured CPU/GPU budgets. Fast-time/forced weather allowed only controlled dev tests; shipping game uses normal CEnvironment. Exact assets and astronomical model TBD by source/data review; no new test or PASS claimed. R6-D still FAIL; R6-C activation reliability/real moving-sun numerical comparison remain immediate work. EH/ARCH/V existing priorities and no-merge/cleanup/closure policy unchanged.

## V track owner decision — 2026-11-30: Dynamic Sky & Atmosphere System

**Owner APPROVED roadmap scope and sequence:** V expands from standalone volumetric clouds into the complete OGSR RTX Dynamic Sky & Atmosphere System: continuous game-time day/night, sun, moon, stars, atmospheric scattering, clouds and weather, shared lighting and reflections. [Current V-MATH checkpoint and V-ENV-01–08](#v-env--dynamic-sky--atmosphere-system-2026-11-30) supersede historical V status rows dated 2026-11-01/11-11 for current planning; no historical evidence removed. The [previous V-MATH documentation checkpoint](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/commit/d2db479f3229909b837fd4b495005d7c2b559a6f) is reconciled here docs-only from divergent history, without branch merge or code promotion.

**NEXT: V-ENV-05A → 05B (owner-authorized autonomous Unified Atmosphere, Clouds & Dynamic Weather batch; standalone only).** V-ENV-03A–04B TARGETED SOURCE/CPU & SELECTED RAW GPU EVIDENCE REVIEW PASS WITH NOTES (30.11); [source checkpoint 9247612b](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/commit/9247612b6a8d483cc178c314b6a1423f4b830f4f), [lossless evidence a7e5c2ca](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/commit/a7e5c2ca6655d4a6dfb3ebac0ab8e2671983acd2), [independent follow-up below](#v-env-03a04b--targeted-raw-gpu-follow-up-2026-11-30). 05A fixed-medium reference/shared transport + measured bounded LUT readiness; 05B may begin within the same task only after successful documented 05A author gate including LUT readiness. Independent review after batch or blocker. No 05B on unresolved 05A math/lifetime/color/provenance/readiness failure, no relaxed tolerances or full synchronous ~160ms MS per-frame rebuild. 06–07 PLANNED; V-ENV-08/V-Q4/Volumetric 3D and production integration HOLD. [V-ENV-POST/POST-STARS](08-roadmap-post-integration-atmosphere.md) strictly after accepted game integration, not prerequisites. Full GPU matrix/GBV/native/visual/performance and FP64 fallback remain unqualified. No parallel SUN-01/ARCH/F4.4/F4.5 edits, automatic merge or issue closure.

**Owner requirement — R4 effects compatibility (2026-11-30):** V atmosphere must coexist with original fog/height fog, environment modifiers, particles, transparent materials, water/rain/wetness, volumetric lights/sun shafts, WeatherFX and postprocessing/HUD. [Source audit and composition gates](#v-env--r4-effects-compatibility-and-shared-atmospheric-composition-2026-11-30) mandatory before game integration; retain original DX11/R4 and Classic fallback. 02B.5–02B.6 accepted at targeted source/design scope WITH NOTES, not runtime parity; AP is a shared finite-segment transport service, not a second fullscreen fog overlay. Preserve actual runtime permutation/VFS audit and F4/ARCH gates. No production code or parallel SUN-01/ARCH/F4.4/F4.5 scope changes.

## Latest checkpoint — 2026-11-30: R6-C stationary Fixed Sun confirmed / moving capture missing

Owner explicitly reports shadow-pattern motion stops when Ctrl+F10 activates Fixed Sun; earlier moving-sun visual report remains unstable. New archive `F-20261130-004514-911a5dc2.zip` SHA256 `2cc477cfcf83557b623fdb0754fa76d224ddebe92cadf8fb7ef64438524e9288`, 1129 entries, CRC PASS. Two runs (004514-911a5dc2 fixed; 004755-e094b337 moving), both exit0/runtime PASS, sampled actual adaptive throughout. Same recorded R6-C EXE B458A09E...2712, save/profile bytes independently match manifest 4/4, requested settings differ only SOLAR_FIXED. Point, 3 CSM, 2048, bias15, Details. EXE bytes absent. Fixed `solar.log` 11401 lines exactly matches filtered game log; **moving has no solar.log and no solar_control/plan/receiver/sample lines in full game log**, so no numerical moving counterpart; activation failure reason unknown. Do not count this as matched numerical A/B.

- Fixed: armed frame2370, 600/600 accepted consecutive frames2370–2969/presents2281–2880/fences2289–2888, exact CPU/GPU frame/slot/session/epoch/generation metadata and telemetry join. 600/600 float32 delta and UV-to-texel checks pass. Effective sun direction constant, live rotates 0.513853deg over 13.417s. All primary slice0, secondary sentinel4, receiver kind=object id3063 throughout, zero negative delta samples; no sign flip.
- **Stationary tail frames2424–2969 (546 frames, 12.172317s):** receiver position axis spans 7.6/80.11/61.0 micrometers; camera spans 7.7/84.4/30.0 micrometers. One texel (1006,955), D32 0.914048016..0.914048195, delta +0.000287175179..+0.000287532806. Live sun rotates 0.466150deg; effective direction constant. Primary matrix maximum element span 1.9e-6, not bitwise constant; primary packet hash 2 values and tracked pose hash 546 values. Stable sampled shadow despite ongoing animation; cannot identify texel writer or prove receiver is exact problematic floor strip/door by numeric ID alone. Initial 54 samples include settling/movement and other texels.
- **NEXT:** preserve this fixed reference; only one moving-sun run on existing R6-C binary, same save/receiver/pose, stationary before Ctrl+F10, wait >=20s and exit normally; verify actual solar_control armed mode=moving and 600-frame solar.log before packaging. Use known existing SolarProbePixel option if targeting issue, not guessed coordinates. If moving log missing again, investigate hotkey/capture gating with Codex rather than repeat blind tests. If matching moving point shows no sign flip, do not equate it to observed strip; target capture/independent reproduction needed. Owner visual trigger evidence strengthened; numerical cause of false leakage still OPEN, R6-D FAIL. No new rebuild, bias/PCF tuning, publication, merge, issue closure or cleanup; EH/ARCH/V unchanged.

## Latest checkpoint — 2026-11-30: R6-C owner numerical evidence — capture PASS / target sign flip NOT CAPTURED

Archive `F-20261130-002839-915faa6d.zip` SHA256 `ab0864b339774b5d47996703dac3f8be46516c36cfb6e1f41632087a9839412e`, 2244 entries, CRC PASS. Four runs, all recorded EXE B458A09E...2712, same save/profile/archive hashes; independently hashed archived save/profile 8/8 match, EXE/archive bytes absent. Three exit0/runtime PASS receipts; fourth lacks receipts and solar log, not classified as clean exit. Fixed 002607 and moving 003417 have no armed solar_control in game log. Two complete solar logs match filtered original game logs line-for-line; fixed 002839 (frames510–1109, presents421–1020), moving 003222 (frames771–1370, presents682–1281). 600 plans/receivers each, all status ok, exact CPU frame/session/epoch/generation/slot/GPU frame+slot match and joined full telemetry accepted scene presents 1200/1200, consecutive fence/present/frame. All recorded masks7, fitted and aux valid1, Point/bias15/2048. 830+600 depth samples: all logged delta values reproduce float32 subtraction exactly after rounding parsed values to float32; all floor(UV*2048) match texels; logged CPU world*matrix raw receiver depth max residual <4.7e-8 (double evaluation of printed matrices). Not full lifecycle/production parity proof.

- **Control verified:** Fixed render direction one identical logged triple over 600 frames, live direction rotates 0.52818deg; Moving 600 changing triples exactly equal live, angle 0.52757deg. Captures 13.800/13.780s. Owner reports flicker stops on Ctrl+F10 only in Fixed, persists in Moving; pre-arm fixed-launch videos do NOT prove persistence under freeze. This is visual evidence of direction-motion trigger in tested scene, not numerical localization.
- **A/B target mismatch:** Fixed camera coordinate ranges X/Y/Z=9.464/0.365/4.892m; Moving=5.312/0.284/0.919m. 19 distinct numeric receiver IDs Fixed, 7 Moving (including object/detail), multiple surfaces/cascades. Nearest cross-arm sample of same kind+ID world distance 0.01215m, no pair within 1cm. Fixed primary delta negative 9/600, 14 sign transitions; all negative samples in moving-camera interval frames796–830, not reproduced stationary door pulses. Secondary 230/230 positive. Moving primary 600/600 positive, min +0.000102877617, no sign flip. Do not misinterpret negative samples as false leakage, or claim same point comparison. Probe missed demonstrated artifact.
- **Stationary subintervals:** Fixed frames965–1109 visual9985 primary0, 145 samples over3.2895s, camera span ~31um, receiver span ~15um, one texel(809,1264), delta +0.0125341415..+0.0125346184, D32 span7.75e-7, cascade matrix max element span1e-6 (not bitwise identical), packet hash one value while tracked pose changes. Moving frames1169–1293 visual4369 125 samples over2.8248s, world span2.34mm, four texels, delta +0.10562551..+0.105874717. Same-ID fixed frames510–553 samples different position; no matched causal A/B.
- **Useful actual depth discontinuity:** Moving frames771–823, object3064, camera span31um/receiver span61um, four texels, delta +0.100141406..+0.106487393. Frames802->803 same primary0 texel(966,907), same snapped center (194.074005,37.0863113,45.9108696), static/rigid/skinned/details=447/72/27/1160 and packet hash5fdb9a7a75bff538; D32 0.810487747->0.816819608 (change0.006331861, ~1.24m light-depth using measured span195.907m), receiver0.916974902->0.916982830, delta0.106472433->0.100148499. Indicates real sampled D32 variation even without integer texel or center change, consistent with rotating light ray/occluder raster boundary or dynamic geometry; packet hash does not establish primitive/pose equality, no actual texel-writer identity. Both deltas remain positive; this is NOT captured door leak. Do not infer defective snapping from matching historical periods.
- **Disposition:** R6-C numerical acquisition/controls PASS in captured scope, visual trigger supported by owner, exact root cause OPEN, R6-D FAIL. One focused repeat door pair on existing binary only: same save/opaque floor strip and camera, Ctrl+F10 after stationary, no movement or turning during entire 600-frame capture (~14s; stay 20s); use existing `-SolarProbePixel 'x,y'` if needed to target strip in native viewport (logged 2560x1570, default1280,785), not guessed video coordinates. Ensure moving arm shows actual sampled sign flip and fixed matches world receiver. If still missed, inspect captured receiver IDs/probe targeting before implementation; no blind PCF/bias changes or broad rebuild. Do not repeat whole route or facade matrix. Preserve R6/R6-C artifacts, local patch not published (remote R6 unchanged); no merge/closure, EH/ARCH/V unchanged.

## Latest checkpoint — 2026-11-30: R6-C diagnostic source review / owner A-B pending

Remote `gemini/f43-quality-r6` still at `8f30d651bab7c047600ff72d4d11d36d8faa9c34`; R6-C is uncommitted local candidate, not remotely published. Received `r6-c.patch` (44,769 bytes, SHA256 `fda49ce5e3607b3f42c65dd01fdeee784d60b65579d189d591f06cc85b954030`) and `manifest.json` (SHA256 `432c941df8635f4b92c6af2753a01815174bcc27964f34172e04adaa6617caab`). Patch hash matches manifest; six allowed paths, +471/-21; all six old Git blob prefixes match exact remote R6 sources. Reviewed patch and relevant base source, not reconstructed final source SHA256 or full local tree. Manifest records dirty initial/final tree incl owner AGENTS and untracked graph/other paths. EXE hash `B458A09EFACCEB40C6C9168E2BBB1BD092EFC7378EDDD27567D9789E0ECD2712`, PDB `9C5CC590635C0AE3529B1CBDB5F389F471519E4E888C778FA90B918FB036DCBA`; binaries and raw build/test/preflight logs absent, so no independent Windows/GPU or binary hash replay. Build PASS (reported after two failed attempts and path-alias workaround), artifacts 7,245,205,950 bytes. Preserve previous R6 and current kit.

- Source review: freeze only native lighting snapshot direction at Ctrl+F10, before CaptureSunFrame; live weather/time/color/sunEnabled remain live. SunFrame direction and plan feed both depth and scene constants, additional session/epoch/frame/slot checks. ROV one-pixel post-alpha-test nearest opaque/cutout LESS capture (128-byte ABI), primary/secondary UV, texel, sampled D32, raw/offset receiver depth, constant bias/delta, blend/fade; not a raw full depth-map dump or texel-writer identity. Probe-enabled PSO uses optional ROV/u1/b8; actual image and timing may be perturbed. Same probe-on binary/config in both arms, change fixed direction only. Per-slot default/upload/readback, implicit buffer promotion/decay and explicit COPY_DEST->UAV->COPY_SOURCE transitions, read after existing slot Wait or Drain, terminal quarantine retained. [Microsoft ROV](https://learn.microsoft.com/en-us/windows/win32/direct3d12/rasterizer-order-views), [resource states](https://learn.microsoft.com/en-us/windows/win32/direct3d12/using-resource-barriers-to-synchronize-resource-states-in-direct3d-12). No new owner/queue or per-frame explicit readback wait.
- Limits: capture budget decremented at eligible CPU capture, not successful Present; one arm per process, epoch interruption stops capture; require actual complete joined plan/receiver/sample records and report missing frames, no claim exactly 600 successful samples. GPU low32 frame+slot checked, session/epoch/generation CPU metadata. Default caster selection first matching submitted visual/object per cascade, not necessarily door; explicit SolarCasterVisual/Object IDs for focused follow-up, cannot identify actual D32-writing primitive. Packet hash not full transform/content hash. No proof of full-scene/lifecycle parity. Raw logs and test-source provenance pending; manifest reports legacy WARP PSO fixture with GBV aborted 0xC0000005, probe-on PSO creation only in that fixture (u1/b8 not bound), separate bound WARP/RTX probe readback PASS as reported. Do not label all GBV/production tests PASS.
- **Disposition: source-reviewed diagnostic candidate READY FOR SCOPED OWNER A/B WITH NOTES; R6-C root cause OPEN; R6-D visual FAIL retained.** First one door pair only, same save, same world receiver on opaque floor (not door edge), stationary camera, Point SunDepthDelta, Details, all bias, 600-frame Ctrl+F10 budget, FixedSunDirection vs moving. Verify logs direction constant while live changes; validate actual receiver identity/position, cascade, matrix, texel, D32 and delta, frame/present continuity; compare sign flips with both component changes and world-point phase. If moving arm does not reproduce, no causal conclusion; probe-off control only if needed. If fixed suppresses defect and moving reproduces, sun-direction motion supported as trigger, not proof of snapping or exact root cause. Facade pair only after informative door evidence. Request two run directories with solar.log, actual modes/launcher metadata, game log and optional full CSV. No performance A/B claim from ROV diagnostics. No new build, code commit/push/merge, issue closure or cleanup without separate decision; EH/ARCH/V unchanged.

## Latest checkpoint — 2026-11-29: R6 seven owner runs / outdoor DepthDelta / rotating-grid hypothesis

Archive F-20261129-232805-f38cd051.zip SHA256 `773c15e82d18c29502d6ed19130923d1c600296dd1748de8815fbe2a974985f8`, CRC PASS, 3934 entries; seven runs on recorded R6 EXE 0D69FE44...B4E, same launch save/profile/archive hashes; all 7 archived save and profile bytes independently match recorded hashes. EXE and game archive bytes absent. 39154 scene_present rows, 39140 gpu_valid within them, all seven runtime.verdict PASS/exit0 and sampled actual adaptive; bias mask15, 3 CSM at 2048/160m, default_cloudy. Recomputed FPS=1000/mean(total_ms), P95 linear, GPU mean valid only. Runs (suffix / filter-detail-view / FPS / P95 / GPU ms): 232552-e5a7328d Subtexel5-0-Default(requested) 70.894/19.091/3.653; 232805-f38cd051 Subtexel5-1-view19 42.312/28.492/2.686; 233029-548730dc IxRayPcf5-1-view19 40.950/29.904/2.869; 233424-bc1829ce Point-1-view19 41.850/28.472/2.344; 233614-ea2db0c7 Point-1-view28 41.081/29.079/2.565; 233837-ca10ffba Point-1-view28 41.083/29.004/2.408; 234448-dd17649d Point-1-view20 41.854/28.938/2.547. Not matched A/B or proof of speedup. Details runs capture ~10.84–11.88ms, TTAPI wait 5.76–5.96ms, slot wait ~0.004ms; do not add overlapping stage times as independent costs.

Outdoor DepthDelta recordings: 234705.mp4 SHA256 `4c470eb19e82db3639a293943631ce3c957b1b71e2a73cf349c1f142f1b0c3e3` 379 frames/30fps; 234744.mp4 SHA256 `05f95a0d5182e14d192c737bdfbb9f3ef63d735df529dbe246f0512f90831cf3` 211 frames/30fps. MP4 creation UTC +3 (23:46:52 and 23:47:37) aligns with last run view20 and fixed camera samples. Visible red/green ground patterns and facade contours; no proof that every red pixel is wrong (primary depth comparison, not final visibility). Downsample to width640, fixed screen ROI ground x[360,610), y[228,370), facade x[470,620), y[120,340), red/green dominance threshold12: median adjacent-frame class change 9.95%/3.05%, direct red↔green flips 2.36%/0.15%, respectively. No clear shared 12–14-frame autocorrelation peak in these ROIs; do not generalize interior pulse period to all outdoor flicker. Compression, wind and camera subpixel motion not excluded; no exact pixel-to-engine-frame synchronization.

- **Basis discontinuity not supported for observed runs:** sampled abs(sun.y) 0.578519–0.65045 across available performance and scene traces, far from 0.95; keep separately confirmed R6-C1 defect open. No invalid cascade plan fallback recorded. 328 sampled CSM frames (984 slice records); details nonzero in 264/270 sampled frames of details runs (first per run zero). Counts/ordered packet hashes vary even at logged fixed camera; hash mixes projection index, static indices/visual/descriptor/icount and aux mesh/first/count, not full matrix, actual D32, caster transform or proof door membership changes.
- **Quantified hypothesis, not root-cause proof:** during last run fixed door-view samples 23:45:39.844–23:46:21.975 camera/forward unchanged at logged precision, sun rotates 1.613 degrees (~0.0383 deg/s). Point door-run fixed interval 23:35:13.165–23:35:40.298 rotates 1.039 degrees. Near cascade texel=0.01656m; snapped light-space center X drift averaged 2.249 texels/s (period 0.445s, 10 samples) in Point run and 2.338 texels/s (0.428s, 15 samples) in DepthDelta door interval; comparable to prior door bursts ~0.45/0.433s. Outdoor first clip interval X drift 2.279 texels/s (0.439s, 5 samples). [MakeSunPlan](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/blob/8f30d651bab7c047600ff72d4d11d36d8faa9c34/ogsr_engine/xr_3da/GameDx12SunCascades.h#L91-L142) rotates basis with sun, snaps all center axes in world light coordinates. Integer-texel translation alone does not change subtexel phase; fixed world point phase depends on rotating basis dot world position/texel size. Camera-position proxy estimates ~2.52/2.62 texels/s in door intervals, not actual receiver/occluder phase. Do not claim measured snap events or timer cause; previous door videos were separate runs. Sun basis, receiver and caster sampling, bias, thin occluders, D32 precision and frame consistency remain candidates.
- **Evidence limitation:** performance.csv contains first 480 scene frames only (device frame90–569); CSM details logged every120 device frames (~2.7–3.2s in Details), scene trace about every3s; full telemetry has timing/slot but not per-frame sun matrices/UV/D32/receiver or door identity. These logs cannot resolve ~0.43s pulses or prove slot/caster/cache causality. Point uses different filter guard than wide modes; no exactly matched game shadow maps assumed. No additional broad visual matrix.
- **NEXT proposed R6-C diagnostic, pending focused execution:** graph-assisted read-only verify single authoritative SunPlan/actual shadow depth + receiver constants, source ownership and coverage. Add minimal opt-in render-only fixed sun-direction reference (same direction for all native sun consumers; do not freeze gameplay weather clock or modify R4), fixed-camera/fixed-sun vs moving-sun same door & facade. Bounded per-present exact sun/matrix/bias/slot/caster identity and selected primary/secondary receiver UV/texel/depth + actual D32 comparison readback for selected fixed world/screen probe, using existing NativeFrame/fences, no synchronous per-frame waits or new resource owner. First prove or reject rotating-grid/phase trigger; if persists with fixed sun, trace caster/dynamic pose and snapshot/frame consistency. Keep R6-A correction and diagnostic-only IxRayPcf5; no arbitrary bias/coverage/resolution changes, no wholesale CSM rewrite. R6-D FAIL; no production merge/issue closure, EH/ARCH/V unchanged. References: [Microsoft CSM](https://learn.microsoft.com/en-us/windows/win32/dxtecharts/cascaded-shadow-maps), [shadow depth techniques](https://learn.microsoft.com/en-us/windows/win32/dxtecharts/common-techniques-to-improve-shadow-depth-maps).

## Latest checkpoint — 2026-11-29: R6 SunDepthDelta periodic primary comparison instability

Owner door clip 20261129-2045-42.6532905.mp4, SHA256 9e7a80691699a8d795bc2960a7cc870604ba52fe51dc3d3836a13e6d96bbe8cb, 256 frames / 30 fps / 8.533 s. Independent frame analysis finds 19 brief green-dominant bursts in floor ROI, recurrence ~0.433 s (12–14 video frames, 1–3 frames per burst), consistent with earlier Point SunVisibility periodic leakage (~0.45 s). [DebugSun source](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/blob/8f30d651bab7c047600ff72d4d11d36d8faa9c34/ogsr_engine/xr_3da/GameDx12StaticScene.cpp#L1334-L1356) computes primary selected cascade's receiverDepth minus constant bias minus sampled stored depth before final blend/fade; green indicates negative delta. Evidence supports periodic primary comparison instability, not wide-PCF-only or final-blend-only explanation. Compressed screen-space video is not world-registered GPU readback; changing UV/slice/receiver position, stored D32, caster geometry, bias and sun/camera remain possible contributors; exact root cause and engine timer correlation unproven. R6-D remains FAIL, R6-A/B scoped technical PASS WITH NOTES retained. NEXT analyze existing matching logs/CSV (sun direction, actual frame/cascade state, caster hashes and slot/update cadence), then only if necessary bounded same-frame D32/receiver/identity instrumentation. No further broad filter/bias tuning, no new build or merge. Outdoor SunDepthDelta video not yet available for analysis; do not infer its result.

## Latest checkpoint — 2026-11-29: R6 SunStoredDepth video — stable visible grayscale, receiver-dependent exterior silhouettes

Owner clip 20261129-2040-11.3451372.mp4 independently read: SHA256 6fde3ae4a4bf3fab431b1aed0498759f7c7747e7f088a73bac24544dee6c861f, 1384 frames / 30 fps / 46.13 s, 2552x1496. First 18 s nearly stationary door view, all 540 frames decoded to grayscale 638x374: central ROI [160,470)x[80,330), mean luma 207.667–207.904/255; adjacent-frame MAE median 0.0106, P95 0.0275, max 0.0306/255. Lower ROI [40,600)x[290,365) mean 206.413–206.653; adjacent MAE max 0.0214. No large visible periodic depth-display pulses in those ROIs; quantized/compressed/resized video and different camera from Point prevent D32 stability proof or causal comparison. At ~22–46 s exterior foliage-like/stepped depth silhouettes appear on interior wall/floor, particularly 45 s. [DebugSun source](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/blob/8f30d651bab7c047600ff72d4d11d36d8faa9c34/ogsr_engine/xr_3da/GameDx12StaticScene.cpp#L1334-L1356) returns primary cascade's sampled stored depth, NOT final visibility or raw full shadow map; exterior occluder can legitimately be nearest light-space surface. No proof that tree shadows/light penetrate solid walls or that roof/wall casters are missing. NEXT one optional matched stationary door Point SunDepthDelta (red positive receiver-minus-bias-minus-stored, green negative; primary cascade only, amplification 1024; no blend/fade), compare actual SunVisibility and obtain existing run logs/CSV before implementation. If ambiguous, targeted same-frame numerical D32/receiver/primary+secondary cascade/caster identity instrumentation rather than more blind PCF/bias tuning. R6-D FAIL remains; R6-A/B technical PASS WITH NOTES unchanged. No new build, merge or closure.

## Latest checkpoint — 2026-11-29: R6 Point SunVisibility — periodic door/floor leakage without wide PCF

Owner reports Point flicker appears faster. Independently decoded 20261129-2035-02.9466388.mp4 (SHA256 54248cb0ef2bbc16475bb083b4a538e3e910a10075fc5be9a9bc2be94e19c14b, 162 frames at 30 fps, 2494x1582, 5.4 s). Nearly stationary interior view, bright thin door/floor stripe repeatedly appears/disappears. Fixed screen-space ROI on half-resolution grayscale frames x=[340,680), y=[500,775), threshold >128, first 115 frames: 19 active frames, 0–297 bright pixels; eight burst starts at frames 5,19,31,45,58,72,86,99 (12–14 frame intervals, ~0.43–0.47 s, actual observed range 0.40–0.47 s; median 14 frames, ~2.14 Hz), each 2–3 captured frames. Descriptive compressed video evidence, no motion registration, no claim exact engine update cadence or faster frequency than other filters without matched clips. Wide PCF is not necessary for observed interior artifact; Point still shares map generation, receiver projection/bias, selection/blend and sun/camera state. R6-D FAIL remains; R6-A/B technical verdict unchanged. NEXT same stationary door SunStoredDepth with unchanged settings; collect original Point/IX/Subtexel and new depth-run logs/CSV before implementation; inspect sun direction, per-cascade plan/identity and caster hashes, frame-slot/update cadence. Sampled depth is receiver-dependent and can hide small D32 changes in 8-bit output. No causal claim, no new build or broad PCF changes. No merge/closure; ARCH/EH/V unchanged.

## Latest checkpoint — 2026-11-29: R6 IxRayPcf5 owner video clarification — flickering / striped visibility

Owner clarifies IxRayPcf5 symptom is **rapid flickering, not floating**. Reviewed actual IX-Ray comparison clips 20261129-2031-29.1639711.mp4 (182 frames at 30 fps, ~6.07 s) and 20261129-2033-35.8784386.mp4 (118 frames, 30 fps, 2554x1386, ~3.93 s, SHA256 2cc6fb535c6a61db131b84d3ff19123e1a50062dee2b5aa4c9982395fbf57fad). Regular striped visibility on exposed ground between bushes, fine temporal variation even with nearly stationary view. In latest clip, fixed screen-space crop on half-resolution grayscale frame (x=[780,920), y=[460,550)), mean luma range 178.09–180.68/255, median adjacent-frame mean absolute difference 13.72/255, P95 19.07/255; descriptive video statistic only, not registered world-point or GPU readback. Consistent with common comparison-depth PCF self-shadowing on sloped receivers and changing subtexel phase (R6-B rasterized D32 counterexample), not proof of sole cause of in-game flicker. Distinguish this from Subtexel5 floating/unstable shadow pattern and intermittent indoor bright stripe. No matched causal A/B; exact run logs still required. R6-A/B scoped technical verdict unchanged, R6-D FAIL. Next same-view Point SunVisibility with identical bias/detail settings and matching scene logs, then sampled depth/cascade diagnostics if informative. No further PCF tuning, rebuild, merge, cleanup or issue closure.

## Latest checkpoint — 2026-11-29: R6 owner SunVisibility diagnostics — visual stability FAIL / root cause OPEN

Owner identifies two supplied Subtexel5 clips (20261129-2028-43.8235619.mp4, 156 frames / 5.2 s; 20261129-2029-39.8217991.mp4, 162 frames / 5.4 s). Sampled frames show intermittent bright floor stripe in nearly stationary interior view and changing outdoor shadow pattern. Owner reports IxRayPcf5 also unstable, but differently; separate IX-Ray video and matching run logs not yet supplied. Attribution to R6/filter is owner-reported, exact runtime provenance and fixed-sun/camera conditions not independently confirmed. No causal attribution to basis discontinuity, cache, projection, bias or missing casters yet; legitimate sun/wind motion not excluded by clips alone. R6-A/B scoped technical PASS WITH NOTES retained; R6-D visual stability FAIL in reported scenes, overall not accepted. NEXT: same-door/pose short Point SunVisibility diagnostic, then SunStoredDepth and/or CascadeIndex if useful, bias unchanged; collect corresponding scene logs/CSV, actual sun direction, cascade identity/coverage and caster membership. SunStoredDepth is sampled at projected receiver, not a raw shadow-map capture. Isolate common CSM path before further PCF tuning. No rebuild, merge, cleanup or issue closure; EH/ARCH/V unchanged.

## Latest checkpoint — 2026-11-29: R6 independent source/evidence review — scoped technical PASS WITH NOTES; owner visual gate open

R6 `8f30d651bab7c047600ff72d4d11d36d8faa9c34` verified remote on `gemini/f43-quality-r6`, exact R5 parent `230f5780fc066c6096fb1af724214d29f1d3abf1`; 8 files +461/-64. Uploaded F43-Q-R6-evidence.zip SHA256 `252e5e6b4331b56ade66c8473fb453e7331e39fa77433abdf25d3a091256296f`, 20 files, CRC PASS; external RUN.md matches archived bytes. Independently recalculated all eight remote source SHA256 from raw bytes: 8/8 match inputs-sha256.json. Build log shows XR_3DA Release x64 output (MSVC warnings present), manifest exit 0; EXE hash `0D69FE44F0B0D2754E5050DA46A52122FBD58B659623BBF40002D39ACF927B4E`, PDB hash `0A7C2DF2425D1AC9B4D6788D2917C919DFFCA63E052C6586E62BD7ED3CD88E51` report/manifest-backed, binary bytes absent. No independent Windows/GPU execution or owner gameplay in this review. Three preflight JSONs verify requested settings, not actual game rendering. Local modified AGENTS.md/untracked files retained per manifest; no all-tree provenance claim.

- **R6-A scoped PASS WITH NOTES (#25/#44):** rasterized D32 2048 plane, 32 subtexel phases; R5 and clamp mutation visibility 127–176/255, R6 WARP/RTX 255/255; thin blocker 0/255, removing blocker restores 255. Effective raster bias ~0.000040, gap 0.000140, constant receiver bias 0.0000057. [Production HLSL](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/blob/8f30d651bab7c047600ff72d4d11d36d8faa9c34/ogsr_engine/xr_3da/GameDx12ShadowFilterHlsl.h#L8-L30) removes slope clamp, saturates per-tap depth. Direct SunFilterVisibility probe uses identity projection, explicit normal and depth (not full game receiver projection/derivative/normal-bias pipeline); separate production SM5.1 PSO/draw readback logs pass on WARP and RTX 5070 Laptop. [Grazing fallback](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/blob/8f30d651bab7c047600ff72d4d11d36d8faa9c34/ogsr_engine/xr_3da/GameDx12StaticScene.cpp#L1183-L1200) near-tangent Point endpoint checked; smoothstep band 1/32–1/16, real skinned/zero-normal and general multi-axis surfaces not fully covered. Do not claim all door/vegetation acne/leaks fixed.
- **R6-B filter oracle PASS WITH NOTES, opt-in only:** IX-Ray MJP MIT notice retained; paired weights independently checked over 4097 phases (double max error <1e-15); fixture compares 3×32 pixels against actual stored D32 and 6×6 expanded weights, 2/255 tolerance. Same projection and receiver bias as Subtexel5 but shared comparison depth: illuminated plane 94–175/255, blocker row 74–153/255 on RTX. Keep corrected Subtexel5 primary test path; no default switch, no claim full IX-Ray shadow pipeline parity. Synthetic warmed 32×5 draw 18.432 vs 4.288 us (GBV on), not game speedup. Microsoft [SampleCmp](https://learn.microsoft.com/en-us/windows/win32/direct3dhlsl/dx-graphics-hlsl-to-samplecmp) and [CSM](https://learn.microsoft.com/en-us/windows/win32/dxtecharts/cascaded-shadow-maps).
- **R6-C partial/open:** 15/40/160 m fixed widths cannot cover tested full frustum (lower bounds 27.70/72.97/290.23 m at vertical sun, FOV 1.25 rad, 16:9). Preserve current sphere/coverage/blending; yaw-varying tighter AABB not accepted. New confirmed basis discontinuity in [MakeSunPlan](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/blob/8f30d651bab7c047600ff72d4d11d36d8faa9c34/ogsr_engine/xr_3da/GameDx12SunCascades.h#L91-L94): up Y -> Z at abs(direction.y)=0.95; test right_dot=0 for y .9499/.9501 with fixed azimuth/camera. Independent vector calculation sun angular delta ~0.03670 degrees, basis change 90 degrees for this path. Not proven cause of actual Jupiter flicker; actual weather crossing and GPU temporal impact unknown. Next narrow R6-C1 candidate after manual diagnostics: continuous deterministic light basis across supported sun domain, preserve handedness/snap/caster reach/guard and single shared SunPlan; CPU angle/coverage regression with old-axis mutation, focused GPU and owner check as needed. No broad CSM rewrite, no blind bias/coverage reduction or new state owner.
- **R6-D owner visual acceptance pending:** start same-save/pose Subtexel5 SunVisibility and normal Default, large opaque shadow edges/door closed-open, camera-only motion and sun-only motion (record actual direction/cascade selection, distinguish caster/receiver/cache). Compare IxRayPcf5/Point/StoredDepth only where informative; detail-on and ordinary live-weather route, actual mode/clean exit. Performance on matched Default CSV without attached Tracy, not synthetic draw. Local continuous regression (one specialized radius) and 624 detail casters/two-bone pose fixture report PASS; not complete native visual/lifecycle regression.
- **NEXT:** owner manual run with R6; do not run new full builds or broad matrices merely because R6-A/B evidence is accepted in scope. R6-C1 targeted fix after evidence/scope decision; CPU detail CollectShadow/cached unitWorld profiling separate (#46/#48/#38/#39). Preserve R4/R5 and R6 EXE/PDB/evidence per reported 7.273 GB budget; no cleanup without owner permission. EH, ARCH and V gates unchanged. #25/#44/#41 remain open, no merge.

## Latest coordination checkpoint — 2026-11-29: R6 / ARCH / Engine Hardening / H-PERF

**Docs-only reconciliation, base `c78c9465d08eb0da2df3b64799fdc5ce6ef37824`.** [Unified Rendering Architecture #50](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/issues/50) and [Engine Hardening #51](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/issues/51) remain strategic workstreams, not optional cleanup. GitHub inventory: 48 open Issues, 0 closed Issues (PRs excluded); open status includes partially corrected defects, historical validation gaps and planned architecture, not 48 newly confirmed bugs. Preserve [R4 parity #14](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/issues/14), quality #41/#32 and GR #40; no duplicate tickets or automatic closure. The following coordination supersedes ambiguous historical NEXT labels, not their evidence.

### Канонические обозначения для новых заданий

| Track | Обозначение в новых заданиях и roadmap | Совместимость со старыми ссылками / назначение |
|---|---|---|
| Engine Hardening | **EH-0–EH-6 (#51)** | Алиасы существующих H0–H6 в #51; сквозная корректность, provenance, интеграция, CI, lifetime. Исходные номера в Issue #51 и его evidence не изменяются. |
| Whole-engine performance | **H-PERF-0–H-PERF-3** | Исторический этап H0–H3 roadmap: ранние baseline-профили; затем аудит/оптимизация simulation, A-Life, AI, physics после G3 RT-теней и G5 RT-отражений. |
| Unified Rendering Architecture | **ARCH-0–ARCH-8 (#50)** | Независимый архитектурный план native DX12; реализовывать контролируемыми slices, без wholesale rewrite. |
| PhysX | **P / G5.0-H0 (all-human prep)** | Исторический H0 внутри PhysX G5.0 не относится ни к EH-0, ни к H-PERF-0. |
| Historical standalone audit | **F3.5 / H1 fence finding** | Исторический идентификатор дефекта, не новый этап работ. |

**Правило для Codex и review:** не использовать голые H0/H1/H2/H3 в новых заданиях. Писать, например, `EH-1 (#51 H1): Core/VFS correctness` либо `H-PERF-1 (historical roadmap H1): whole-engine threading audit`. Для прежних ссылок учитывать контекст и точный SHA; не менять исторические решения или начинать повторную реализацию из-за переименования.

### Текущая последовательность и гейты

- **F4.3-Q-R6 — ACTIVE, source candidate published:** `gemini/f43-quality-r6` HEAD [8f30d651bab7c047600ff72d4d11d36d8faa9c34](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/commit/8f30d651bab7c047600ff72d4d11d36d8faa9c34), [один коммит поверх R5](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/compare/230f5780fc066c6096fb1af724214d29f1d3abf1...8f30d651bab7c047600ff72d4d11d36d8faa9c34), 8 изменённых файлов (sun filter, StaticScene, launcher и целевые тесты). Это проверка remote SHA/diff inventory, **не** независимое ревью математики, build/GPU PASS или визуальная приёмка. NEXT: narrow R6 diff/evidence review, затем owner acceptance по существующему [R6 plan](dx12-f43-q-r6-ixray-solar-environment-plan.md). R5 остаётся контрольным диагностическим кандидатом; R6-C temporal/coverage и R6-D не считать завершёнными по названию коммита.
- **Параллельно EH-1 и V:** продолжать уже разрешённые адресные проверки Core/VFS и облачной математики. Общий immutable Environment contract готовить сейчас; sky, cloud composition, ground attenuation и water parity принимать отдельно. Не менять concurrent cloud branch, не смешивать с R6 CSM, не откладывать текущие fixes до ARCH-1–8.
- **После стабилизации критических дефектов — архитектурная миграция обязательна.** ARCH-0 read-only можно подготовить параллельно R6/EH-0, без повторного полного аудита и новых worktrees. До ARCH-1: выбрать точный контрольный SHA, получить доказательства корректности затронутых критических raster/CPU/GPU/lifetime путей, зафиксировать оставшиеся gaps/риски и regression baseline; завершить совместимый H0 inventory (#51, EH-0) и независимый design review ARCH-0, получить решение владельца о начале конкретного slice. Не требовать формального закрытия всех 48 Issues, но не обходить блокирующие дефекты и gates. Внедрять обязательный [Modular Production ADR](dx12-modular-production-adr.md) уже при текущих исправлениях; это не разрешение на большой рефакторинг.
- **Далее:** ARCH-1–8 согласовывать с F4.4/F4.5/F5/F6 и EH-2/4/6; сохранять исходные R4 semantic contracts, legacy fallback, текущие NativeFrame/GR/queue/fence, shadow cache/adaptive/clustered components по фактическому source state. F4.2-SKY (#15/#21) — ранее согласованное раннее исключение. Не блокировать разрешённые параллельные parity задачи и не начинать G production DXR до соответствующих gates; G0–G2 research остаётся отдельным решением.

### EH — Engine Hardening (#51)

| Milestone | Scope / current documented gate |
|---|---|
| EH-0 (#51 H0) | ACTIVE: remote reconciliation documented; local Git/worktree, dependency/build/evidence matrix and reviewed integration plan pending. Один AS-IS inventory совместно с ARCH-0. |
| EH-1 (#51 H1) | Core/VFS/AI graph. Verified remote HEAD [f896e08eac3354aa8fd6535568523046a4d47f91](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/commit/f896e08eac3354aa8fd6535568523046a4d47f91) on `feature/h1-core-vfs-hardening`; source corrections published; Windows/final evidence/compatibility acceptance HOLD. No merge. |
| EH-2 (#51 H2) | NativeFrame error states, fences, resize, device loss, bounded quarantine, restart/reload/exit (#19; #2/#3/#7 historical symptoms); full acceptance open. |
| EH-3 (#51 H3) | F4.3 hardware/visual acceptance (#49/#41/#32): production PSO fix history retained, R6 quality open; real gameplay and independent hardware/perf gates separate. |
| EH-4 (#51 H4) | Build/dependency provenance, CI, diagnostics, licensing, scheduler competition and modular enforcement; coordinate ARCH-0/7 and #38/#39/#40. |
| EH-5 (#51 H5) | PhysX/test integrity; retain ODE primary and opt-in ragdoll scope, no living-character backend replacement. |
| EH-6 (#51 H6) | Reviewed integration slices and continued parity/features with #14/#50; separate owner approval for merge and production acceptance. |

Detailed TD-01–17 / AUD-R3-01–09 mapping, evidence and acceptance remain in [#51](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/issues/51); aliases do not reset gates or change priorities.

### ARCH — Unified Rendering Architecture (#50)

Target data flow: X-Ray Game Runtime → X-Ray Render Adapter (owner capture) → canonical Render Scene (stable identity/generation, geometry/material/light registries, object lighting/environment/visibility) → modular feature passes → minimal pass/resource dependency tracker → existing NativeFrame + GR → DX12 backend (optional future DXR). Preserve working implementations; no second device, queue, registry, frame owner or scheduler.

| Milestone | Deliverable (planned; not formal acceptance) |
|---|---|
| ARCH-0 | Read-only AS-IS owner/dependency/resource/pass matrix; Known Issues, root-cause, R4 semantic parity, regression and technical-debt registers; TO-BE interfaces and incremental migration plan. Independent design review + owner decision required. |
| ARCH-1 | Canonical Render Scene; geometry/objects, immutable inputs, stable handles and visibility/bounds. |
| ARCH-2 | Unified Legacy-first material semantics and pass-specific depth/shadow/opaque/cutout/blend techniques, shader ABI. |
| ARCH-3 | Object/environment lighting contract: directional hemi, sun/CSM, local lights, sky/cloud transmission, water and other consumers; linear color and validity. |
| ARCH-4 | Feature-specific geometry/shadow passes and deterministic draw packets, reuse GR and existing owners. |
| ARCH-5 | Minimal Render Graph / pass-resource dependency tracker: explicit reads/writes, transitions, resource lifetime, validation and deterministic scheduling; async compute/aliasing only after profiling and separate approval. |
| ARCH-6 | OGSR Render Inspector (ImGui): passes, CPU/GPU timings, resources, draw/caster counts, rejection reasons and intermediate targets. |
| ARCH-7 | Shared CI/preflight and visual regression infrastructure with EH-4, including real hardware production PSO gate. |
| ARCH-8 | Integrated real-content acceptance: R4/DX11 fallback, Jupiter/Zaton, lifecycle, quality and measured performance. Tracker #50 closes only after ARCH-8 and owner agreement, not after writing design. |

ARCH-0–8 scope and checklists: [#50](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/issues/50). The 2026-11-27 [Modular Production ADR](dx12-modular-production-adr.md) remains normative; no arbitrary file-size limits, duplicate subsystems or bulk rewrite. Implementation steps must name existing owners, dependency direction, cancellation/fence/retirement policy and targeted test gates. Use the existing Code Knowledge Graph for bounded navigation and source impact analysis, not as a substitute for source review; no automatic issue closure, merge, game launch or code changes authorized by this checkpoint.

## Latest checkpoint — 2026-11-29: R5 owner diagnostic verdict / R6 IX-Ray reference and parallel environment

R5 `230f5780fc066c6096fb1af724214d29f1d3abf1` verified remote. Six owner-run CSVs re-read, ZIP CRC OK: Balanced 67.286 FPS, Details 40.128 FPS (observational, no matched improvement vs R4); Point/receiver-bias experiments expose moving acne and do not prove door root cause. R5 diagnostic switches and membership optimization retained; visual CSM quality FAIL/open. [Pinned comparison, evidence and R6 execution plan](dx12-f43-q-r6-ixray-solar-environment-plan.md). IX-Ray DX11 reference `790e9fa79e3422d87a4cc5728db4b7caa17cbc1d`.

- P0 R6-A: reproduce and fix legitimate receiver-plane gradient clamping counterexample (analytical far-cascade visibility 0.562–0.7618 vs ~1 exact, production HLSL/D32 still required).
- P0 R6-B/C: opt-in IX-Ray PCF5 on same depth map, then separately evaluate tighter/fixed cascade footprint and temporal stability with coverage oracle. No wholesale coefficient transplant; preserve NPC/door/vegetation correctness, local lights, NativeFrame lifetime, serial TTAPI. No assumed speedup.
- P1 Detail CPU follow-up: profile existing Tracy zones, reuse cached basis and immutable payload; 32-byte IX-Ray-style instances only after exact geometry/coverage and GPU lifetime verification.
- Parallel V: owner verifying cloud math separately. Agree shared Environment snapshot and radiance/transmittance contract now; native sky/ENV, depth-aware cloud composite and cloud-to-ground attenuation gated individually. Current weather sun is dynamic; missing actual sky/cloud attenuation/consistent composition may affect final contrast but cannot explain raw SunVisibility artifacts. Do not touch concurrent cloud branch or bypass V integration gates. Water parity after real directional environment.
- NEXT: local Codex, proposed R6 branch from exact R5, graph-assisted narrow implementation and targeted tests; owner manual acceptance. No merge, no issue closure. Docs-only checkpoint.

## Latest checkpoint — 2026-11-29: R4 owner Jupiter baseline / visual defects

Tested R4 `e4cb090cecd780a3a7132719db08a0af7f8a27d4`, branch gemini/f43-quality-r4; verified remote. [Independent baseline, source review and acceptance gates](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/blob/706d5fdf6da87cc817052b3ff63cee4d61282c53/docs/dx12-f43-q-r4-owner-jupiter-baseline.md). Both uploaded ZIPs CRC OK, exact SHA-256 provenance and full CSV stats retained in report. Two scoped gameplay exits PASS, actual adaptive mode, no visual/performance or integration acceptance. This supersedes source-only NVIDIA HOLD for the newer candidate, not production prypiat.

| Gameplay interval metric | Q-Balanced | Q-Details |
|---|---:|---:|
| Successful scene presents | 17933 | 17214 |
| FPS (from mean interval) | 67.27 | 41.69 |
| P50/P95/P99 ms | 14.439/19.482/23.712 | 23.393/30.380/35.456 |
| Capture / bridge ms | 4.313 / 2.670 | 11.455 / 4.898 |
| TTAPI wait / GPU valid mean ms | 5.601 / 3.970 | 5.716 / 3.240 |

Identical recorded EXE/save/profile/archive hashes and launch mode except detail sun flag. Different actual routes/time/weather; observational baseline only. No limiter/fence wait bottleneck indicated. 143/144 sampled detail submits cover all 3 cascades, mean 26028 instances summed across cascades; follow-up video confirms shadows exist but pixelated and shimmer. Door leaking in SunVisibility, large opaque edges noisy. Owner water/sky unacceptable.

- P0 CSM temporal stability (#25/#44/#46/#47): actual depth/cascade/membership and point/PCF diagnostic separation; fix source-confirmed ineffective raster/slope bias switches first. Exact visual root cause remains open. No global bias changes or TAA masking.
- P0 Detail CPU recovery (#46/#48/#39): capture outside GameVisuals 0.085 vs 7.416 ms. Instrument actual repeat work, preserve coverage and exact placement membership; no quality cuts.
- P0 Sky/environment (#15/#50): restore native R4 weather skybox and directional cubemap resources; current background is clear color, water fallback RGB. No new weather system or raymarch cloud integration yet.
- P1 Water parity (#29): compare source water and original R4 at matched view after sky. Native vertex displacement already exists; don't reimplement as absent.
- P1 scheduling/spikes (#38/#48): preserve serial TTAPI safety until dependency proof; FrameMove/TTAPI/startup spikes localized. No new integration, no cleanup without owner agreement. Small focused agent tasks; manual owner visual tests and matched short telemetry runs.

## Latest checkpoint — 2026-11-29: NVIDIA R4 closure candidate

**Source review HOLD:** R4 candidate `eeeaddfc64495a840df78f02b303049ee678d386` (parent `f15d063e02c8fb327be297ad3fe43f4ea7c28e19`), 12 files +372/-101 verified. [Independent follow-up review and narrow Codex handoff](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/blob/da40cab9457cdcd69ca209dc8a0b6aa7bb2f8561/docs/dx12-f43-q-r4-nvidia-followup-review.md). No Windows/GPU/runtime evidence for candidate. R3 baseline unchanged.

- R4-B correction checkpoint: AUD-02/05 source-fixed with notes; AUD-01/03/06/07/08/09 partial, AUD-04 remains unfixed, AUD-10 build gate fails source inspection. Multiple compile blockers in Bridge/StaticScene/GR, LuaJIT producer/consumer mismatch. New skeletal bounds publication regression and unsafe invalid-pose trace; detail shadows preparation must share exact SunPlan and be gated by actual modes.
- NEXT: build-capable Codex on existing Q:\\ checkout, current candidate, narrow compile and correctness closure first; no wholesale rewrite or repeated architecture audit. Then targeted production-path tests, feature-on/off provenance, run-wide telemetry, serial oracle/overlap opt-out, hardware validation and owner-controlled matched benchmark. No numerical speedup or runtime PASS, no merge/issue closure. H1 (EH-1, #51)/PhysX/clouds unchanged.

## Latest checkpoint — 2026-11-29: F4.3-Q-R4 Hydrogen recovery (source review)

**Scope:** quality-recovery feature branches, not prypiat. R3 `0dfdcdc7dabfdbd8dca43279c680cd37efab8e5a` owner-tested Jupiter (two clean exits, Q-Balanced; detail sun shadows off); full parity remains open. R4 WIP `f15d063e02c8fb327be297ad3fe43f4ea7c28e19` on `gemini/f43-quality-r4` preserved after quota interruption. **HOLD for runtime acceptance**. [Independent architecture review and execution handoff](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/blob/f20d1d83c3a5050c76ad64af0bce09baff9d3473/docs/dx12-f43-q-r4-hydrogen-wip-review.md). No final-WIP Windows/GPU validation or speedup evidence. R3 and R4 refs unchanged by this documentation review.

- R4-A: source review of 16 modified files completed; AUD-R4-01–10 documented. P0: post-TTAPI live dependency boundary (#38/#50), model string lifetime and first-frame publication (#35/#47), independent detail registration and conservative culling (#46), telemetry validity (#48/#39), dependency/build isolation (#51 H4 / EH-4).
- R4-B: close P0 with serial oracle/overlap opt-out; retain one native owner and one GR pool. No new H1 (EH-1, #51) integration, DXR, PhysX or cloud scope.
- R4-C: matched attribution and worker-scaling benchmark, then owner-controlled runtime validation (#38/#39/#49/#19). R3 previously measured ~15–18 ms frame / ~4 ms GPU; residual ~8–9 ms unassigned. Normal native path has no R4 swapchain; double Present hypothesis rejected. Measure remaining R4, TTAPI and full engine timeline. No numerical improvement claim.
- R4-D/E/F: measured startup/runtime stutter recovery, Q-Details actual caster/coverage and quality/performance A/B (#41/#46/#47/#48); preserve R4/DX11 parity and actual scene membership. No issue closure or automatic merge.

This checkpoint supersedes the older immediate-next status for the quality-recovery branch only. Historical matrix and parallel tracks retained. H1 (EH-1, #51), PhysX and clouds not re-reviewed here. Detailed acceptance gates are in the linked report.

## Текущий статус и ближайшая работа — 2026-11-27

**Цель:** полноценный игровой native DX12 renderer с сохранением оригинальной логики, ресурсов и модификаций, затем hybrid raster + DXR. Не отдельная техническая демонстрация.

**Точка продолжения:** Jupiter Loading Recovery PASS; Hardware Performance Baseline PASS WITH NOTES. Adaptive shadows work on RTX 5070 Laptop; 28/29 lights shadowed vs 3/29, median frame 14.569 vs 11.390 ms, local GPU 1.677 vs 0.207 ms. **NEXT — F4.3 Shadow Caching, conservative per-slot content reuse**, then measured command batching/caster optimization, then Clustered Lighting according to profiling. [Hardware A/B review](dx12-f43-hardware-performance-review.md). No default switch or full visual parity claim.

| Приоритет | Следующий результат | Зависимость |
|---|---|---|
| 1 | Windows baseline — PASS WITH NOTES | [Evidence review](dx12-f43-windows-baseline-review.md); повторять только затронутые проверки |
| 2 | F4.3-P0-B3c2 — PASS WITH NOTES; targeted closure PASS | [B3c2 review](dx12-f43-b3c2-review.md), [B3d review](dx12-f43-b3d-review.md): SM5.0/5.1 banked parity and gated real draws verified |
| 3 | F4.3-P0-B3d — PASS WITH NOTES | [Evidence review](dx12-f43-b3d-review.md): CPU 48 local views, WARP 12/42, dynamic lists/timestamps, page-local depth, rollback and reuse |
| 4 | F4.3 Adaptive Native Runtime — PASS WITH NOTES (technical) | [Review](dx12-f43-adaptive-runtime-review.md): unified CSM/local, 44 passes, 7 pages, 130 exact readback records per mode; production opt-in source integration |
| 5 | Hardware Preflight — PASS WITH NOTES | [Review](dx12-f43-hardware-preflight-review.md): targeted CPU/WARP, Release, launcher A/B/GBV preflight; configurable shared page-byte cap/reserve and priority-aware placement |
| 6 | Hardware / Gameplay Validation — PASS WITH NOTES, scoped | Recovery PASS; hardware GBV observed-window PASS, non-GBV A/B clean exit; [review](dx12-f43-hardware-performance-review.md). Prior missing-archive failure resolved; visual completeness, device loss and full lifecycle pending. |
| 7 | Shadow Caching — NEXT | Conservative per-slot content reuse, exact invalidation and submission transaction; cached-vs-full parity, no quality reduction. |
| 8 | Shadow command batching / caster preparation | Measure and optimize remaining CPU record/submit/culling work without loss of caster coverage. |
| 9 | Clustered Lighting: conservative overlap, variable-length lists, no silent truncation | Profile actual pixel-light work; preserve existing lighting/visibility and no arbitrary quotas. Research may start earlier. |
| Параллельно | F4.4-A2b.2 particles; F4.5-A IUIRender/fonts/menu/frame modes | Согласованные общие контракты ресурсов; без конкурирующих heap/queue/registry |
| Далее | F4.5-B/C/D, остальные raster/material/HDR/temporal/DLSS, F6, hybrid DXR | Гейты готовности соответствующих подсистем; G0–G2 research может идти отдельно |

Подробные статусы, ограничения и критерии: [актуальная матрица F](#актуальная-матрица-dx12-экспериментальная-ветка-2026-11-27). Обязательный [ADR модульности](dx12-modular-production-adr.md) и [AGENTS.md](../AGENTS.md) применяются ко всем новым DX12 изменениям.

### Архитектурные правила текущей разработки

- Production First: не переносить искусственные квоты прототипа в production; реальный аппаратный/OS бюджет, representability, проверка переполнений, backpressure и размер batch допустимы.
- Модульность: Bridge/StaticScene сохраняют orchestration и точки интеграции; существенные новые подсистемы выделять постепенно, без blanket rewrite и пустых абстракций.
- Единые frame/queue/fence owners, generation handles, immutable GR inputs, deterministic ordering, deferred release и quarantine при неизвестном завершении GPU.
- Legacy Materials по умолчанию, Enhanced PBR опционально; оригинальные XML/LTX/Lua/OGF/DDS и DX11/R4 не ломать.
- Microsoft DirectX documentation/specs, NVIDIA SDK docs и проверяемые исходники OGSR/IX-Ray — основа решений; не подменять проверку API предположениями.
- Код, тесты и evidence привязывать к точным SHA; отсутствие Windows/GPU проверки указывать явно.

### Историческая шапка (снимок 2026-11-11; не текущий план экспериментальной ветки)

> **Актуальная ветка документа:** `prypiat` (форк ветки CoP `main_cop_cs`).
> **Дата обновления планов:** 2026-11-11 (F4.0-J1 postmerge GPU ACCEPTED WITH NOTES; J2A R7 CPU-only production ACCEPTED WITH NOTES at `b484f8d795cfdbe37ea29e2282c1f4d18035e648`; J2B-M0 independent Codex PASS WITH NOTES and Tech Lead CPU compatibility ACCEPTED WITH NOTES; **project owner AUTHORIZED J2B-M1 CPU-only implementation with iterative Git commits and push to dedicated GitHub feature branch (2026-11-11)**, NOT direct unreviewed integration into `prypiat`; **J2B M2/M3 GPU implementation and J3 HOLD**, cloud/PhysX workstreams unchanged).
> **Облачный трек V на 2026-11-11:** статические режимы, погодный timeline и прерывания технически пройдены; 01C-A-R1 shipping-contract proxy PASS WITH NOTES; **01C-B NEXT**, V-Q4 игровой composite **BLOCKED** до game-owned native DX12 frame/HDR/depth. Подробнее — V-WEATHER.
> Исторические статусы A/B1/F/V и их даты оставлены как ранее зафиксированные
> отчёты, а не результат новой проверки GPU/CI. Изменение roadmap **не означает**
> реализации или тестирования добавленных этапов.

### Порядок сопровождения roadmap — решение 2026-11-10, уточнение владельца 2026-11-11

**Единственный ответственный за актуализацию `docs/08-roadmap.md` — ChatGPT в роли технического руководителя проекта (Tech Lead).** Владелец определяет приоритеты и отдельно разрешает production integration. По решению владельца 2026-11-27 **Codex — основной исполнитель дальнейшей разработки экспериментального DX12:** реализация, сборки MSVC/FXC/DXC по применимости, CPU/WARP/hardware tests, согласованные игровые прогоны, публикация коммитов и evidence. **ChatGPT — архитектура, технические задания, независимое ревью diff/тестов/логов и roadmap.** Codex может выполнять отдельные независимые READ-ONLY задания, но не утверждает собственную реализацию как независимый reviewer. DeepSeek и другие исполнители — только по отдельной задаче; исторические роли в старых отчётах сохранены. Не изменять roadmap в рамках обычного задания Codex без отдельного поручения.

**Обязательная периодичность: после КАЖДОГО выполненного задания и КАЖДОГО подтверждённого обновления проекта**, о котором стало известно техлиду в активном обсуждении. Включает завершённые этапы и подэтапы, новые commits/PR/merge, поставки тестовых результатов, независимые ревью, выявленные дефекты, BLOCKED/HOLD и изменения ранее принятых решений. Не ждать окончания большого направления: при получении очередного результата техлид самостоятельно проверяет и обновляет roadmap в той же рабочей сессии, не перекладывая ведение на DeepSeek, Codex или владельца.

**Порядок обновления:** сверить актуальный HEAD соответствующей рабочей ветки (для native DX12 — `origin/experiment/f43-csm-r2-c`; `origin/prypiat` отдельно при необходимости), точный source/tree pin, состав production и test-only изменений, статус сборок/проверок, реальные evidence и независимый verdict. Затем внести **отдельный docs-only коммит** в проверенной рабочей ветке; для экспериментального DX12 — `experiment/f43-csm-r2-c`, не `prypiat` и сообщить владельцу ссылку на коммит и краткое изменение статусов. Для каждого затронутого этапа фиксировать дату, ID, подтверждённый результат, источники/артефакты, ограничения, открытые риски, условия следующего гейта и ссылки на кодовые изменения; если доказательств недостаточно — честно указывать `IN PROGRESS`, `UNVERIFIED`, `NOT RUN`, `BLOCKED` или `HOLD` вместо объявления PASS.

**Правило приёмки неизменно:** нельзя повышать статус по одному заявлению агента, промежуточному PASS или без соответствующего review/evidence; явно различать READ-ONLY review, source/CPU pre-review, авторские Windows/GPU evidence, независимое подтверждение, production commit и post-merge acceptance. Исторические результаты сохраняются; documentation-only обновление не разрешает production merge и не закрывает HOLD. При конфликте Git HEAD/blob SHA обновление прекращается до повторной сверки, без перезаписи чужих правок. **Автоматического фонового мониторинга нет**: события вне активного обсуждения будут учтены при следующем обращении к техлиду.

**Исторический контроль prypiat / J2B на 2026-11-11 (не текущий гейт экспериментальной ветки):** J2B-M0 CPU compatibility accepted with notes: 9/105/106/107 supported by `ReadVisual`/debug-flat `BuildXrayLevelAsset12` per author real-asset logs, independently Codex-reviewed source/evidence; no independent game-payload replay. **J2B-M1 CPU-only IMPLEMENTATION AUTHORIZED in a published GitHub feature branch**, from fresh current `origin/prypiat` (at authorization HEAD `1ba4999dce60d12bab7c012ddb23e0a00bfda5b1`, recheck), with **incremental substantive commits and ordinary pushes**. Standalone worktree is optional, not a requirement to keep code uncommitted: protect other local WIP, never reset/force-push; branch stays available for review and history is preserved without squash. Scope: harden three test-only P3 (false determinism PASS/short read/BCrypt errors), immutable owner-thread snapshot and four-result all-or-nothing CPU batch, existing single GR pool with safe partial Submit/Wait/drain, OOM/exception/session invalidation and measured loading phase; no GPU handles/upload/Draw. **Direct merge/push of M1 changes to `prypiat` remains REVIEW HOLD** until reproducible Windows/CPU/game evidence, independent Codex READ-ONLY review and explicit owner + Tech Lead merge authorization. **M2 four-slot GPU registry, M3 four GPU Draw, J3 HOLD**. Roadmap changed by ChatGPT only; cloud and PhysX workstreams unchanged.

**Конечная техническая цель:** сохранить стабильный DX11/R4 и поэтапно получить
**нативный DirectX 12**, затем **аппаратный DXR** (сначала RT-тени, затем — при
успешных измерениях — отражения/глобальное освещение).

**Принятый архитектурный ориентир (решение 2026-10-22):**
**X-Ray DX12/DXR — Hybrid Rendering Architecture**. Изучать гибридную
реализацию RTX в *Control* (Remedy / Northlight) как эталон выборочных
RT-эффектов и их интеграции в raster pipeline, а *Metro Exodus PC Enhanced
Edition* (4A Games) — как исследовательский ориентир динамического RTGI для
открытых пространств. **Это проектное решение, а не реализованный RT backend.**
Приоритет F3.6/F4.0 и порядок F4 → G3/G4 → опциональный G5 не меняются;
никакого обязательного path tracing, DDGI или RT для запуска игры.

**Новый приоритет после F3.5.6A–C (решение 2026-10-21):** перейти к раннему
**F4.0 — первому реальному игровому кадру CoP/OGSR на DX12**, не дожидаясь
полного переноса освещения, прозрачности, HUD, постобработки и DXR.
Это **план**, а не утверждение о готовом игровом DX12-рендерере; точные
зависимости реальных ассетов и игрового frame loop сначала проверить аудитом.

**G-CLAS / PTLAS — принятое направление исследований (решение 2026-11-03):**
в будущей DXR-геометрии исследовать **CLAS → Cluster BLAS** и **Partitioned TLAS**
для больших уровней, LOD, растительности и изменяющихся инстансов. Обычные
**BLAS/TLAS остаются обязательным базовым и fallback-путём**; CLAS/PTLAS
не реализованы, их экономия VRAM и ускорение в OGSR не доказаны. Исследование
**не блокирует F4.0-J1.2B, первый игровой Draw и G1–G3**.

**F4-PBR — принятое направление (решение 2026-10-30):** после раннего
F4.0 развивать самостоятельный physically based material/lighting path
для DX12 raster: Legacy/Enhanced, THM/DDS и совместимая модель для будущего
DXR. IX-Ray 1.6 STCoP — референс для архитектуры (см. F4-PBR ниже),
но не готовый DX12 renderer; PBR не блокирует F4.0 и первые G3-тени.

**Исторический графический статус (2026-11-06; последующие результаты ниже):** G1B Game Bridge — source-only в Git (`bb62c00ac`); J1.1 — независимо принят standalone real-asset GPU Draw (`a1c751274`); J1.2A Round 2 — source/owner-lifetime (`c4a95c39`); J1.2B Round 2 — source-only RTV/depth/submit/readback (`3a9b7c926`). **F4.0-J1 Asset Recovery R3 — ACCEPTED как VFS/CPU compatibility gate:** после установки оригинальной CoP в новой проверке обнаружено 41 архивное хранилище, core files Jupiter/Zaton/Pripyat читаются через production VFS, `XRLC_version=14`, `CFORM=4`, реальные `fsL_VISUALS`/`fsL_SECTORS` и `ReadVisual` на drawable `MT_NORMAL` leaf проходят CPU-only checks. Оригинальный runtime не запускался; in-game OGSR DX12 Draw, GPU readback и R4 Present **NOT TESTED / BLOCKED до J1 runtime**. R2 фиксирует прежнее состояние неполного payload и не отменяется; R3 его supersedes. **F4.0-J1 R1 runtime attempt (2026-11-06) — BLOCKED:** изолированный OGSR x64 DX11/R4 достиг Zaton `LevelResources load completed`, но `g_pGameLevel->bReady` не достигнут из-за `bind_stalker.script:125` → `set_callback` (Lua/engine contract mismatch, `callback.actor_before_death` отсутствует в enum и Lua exporter). Caller откатан; DX12 game Draw/readback и R4 Present parity NOT TESTED. **J1 Runtime Compatibility R2 (2026-11-06) — DX11/R4 GAMEPLAY PASS:** уменьшенный compatible loose OGSR overlay (9 scripts/21 configs) и CoP archive fallback устранили R1 Lua fatal без изменения engine; пройдены Zaton New Game, Jupiter save load, level teardown/reload. Clean shutdown не подтверждён, feature-on runtime в R2 не запускался — это исторический статус R2. **F4.0-J1 First In-Game DX12 Readback R2 (2026-11-06): GPU EVIDENCE PASS** — реальный Jupiter sector 129 → root 17431 → leaf 9, игровой ViewProjection, один DX12 DrawIndexedInstanced(1314), fence 3, D32, 10 623 ненулевых пикселя PNG, GBV PASS, R4 Present и clean bridge shutdown; независимый пересчёт PNG и hashes PASS. **Исторически (на момент R2) production patch ещё не был закоммичен; принятый R2B source интегрирован позднее коммитом `656652be7` (2026-11-07).** **F4.0-J1 R2A diagnostic hardening (2026-11-07):** независимые hash/PNG/CPU-oracle и source-level проверки техлида **PASS WITH NOTES**: explicit level/session/epoch, zero-coverage image gate, readback buffer layout, long PNG-path fail-closed; реальный повторный Draw/Jupiter readback и GBV PASS по Windows evidence. **Codex review завершён: REQUEST CHANGES (P2)** — при reset до диагностического Draw `captureEpoch` и `geometry.LevelEpoch` обновляются, а `diagnosticLevelEpoch` остаётся старым, блокируя identity gate в той же сессии. GPU evidence R2/R2A не опровергнуто. **R2B fix и повторный review PENDING; production integration HOLD**; feature-off runtime и TDR в R2A NOT TESTED. F4.0 и GR game parallel recording J2/J3 впереди.

**Сверка PhysX на 2026-11-06 (параллельный трек P):** предыдущий независимый аудит **P3.3-G4.2-R1 — EXPERIMENTAL PASS WITH NOTES** по переданному review-пакету; **G5 Real Gameplay Readiness — PLANNED / NOT ACCEPTED**. В отличие от ранее принятого evidence, GitHub commit `a02eca549b05e057a9fe6c1542bd0d5d9918a7d8` не найден при отдельном запросе к репозиторию; интеграция именно этого SHA в удалённую ветку **UNVERIFIED**. Это не новая независимая проверка архивов, Windows runtime и push. Полная provenance и матрица G5 приведены в разделе P.

**Основные направления:**

- **DX11 — A–D:** DLSS, NIS, контроль качества апскейла, исследовательский SSGI/Hi-Z.
  Это полезно для текущей игры, но не является необходимым условием DX12.
- **DX12/DXR — F–G:** аудит зависимостей, вертикальный прототип нового backend,
  ранний каркас многопоточного CPU-side renderer в **F3.5 перед F4**,
  перенос игрового кадра и аппаратные лучи. Этап F0 можно начинать параллельно B2.
- **E:** технический долг и воспроизводимость сборки, без автоматического
  расширения объёма правок.
- **H-PERF (исторический H):** поздний аудит и адресная оптимизация **всего игрового движка** после
  RT-рубежей; не путать с архитектурным DX12 F3.5 или текущим EH (#51).
- **I–L (новые планы, не реализованы):** секционный world streaming,
  высотная видимость, растительность/тени, бесшовные миры и возможность
  повторного использования DX12/DXR командой IX-Ray Platform.
- **P — PhysX Ragdoll (самостоятельный параллельный трек):** первая игровая цель —
  **ragdoll одного NPC в OGSR DX11/R4**, затем укрепление реализации и перенос
  подтверждённого ядра в IX-Ray. ODE/движение NPC не заменять; DX12 F4.0 не блокировать.
- **V — Volumetric Clouds (самостоятельный параллельный трек):** изолированный
  DX12/compute-прототип процедурных 3D-облаков с ray marching; позже —
  необязательная интеграция в игровой DX12 с выбором Classic 2D / Volumetric 3D.
  **V0–V2 разрешено разрабатывать параллельно F4.0; V не является гейтом F4/G.**
  **Актуальный приоритет V-Q (2026-11-07):** стабилизировать и квалифицировать
  original V-SF Rain, а не запускать новые morphology experiments; подготовить
  ранний cloud proof сразу после пригодного игрового DX12 (см. раздел V-Q).

### Актуальная сверка — 2026-11-01: F4.0-B3-B2B Round 6 в `prypiat`

**Статус: ✅ `INTEGRATED — INDEPENDENT CODEX PASS` в пределах standalone
GPU consumer и evidence/verifier/harness.** Код опубликован отдельным коммитом
[`fc3b0617e2a38664c8f8670476eab8a96bfe9029`](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/commit/fc3b0617e2a38664c8f8670476eab8a96bfe9029)
поверх `8bbc9f0e0b7602ca5fb7610b7b08bfba79ad050c`. Это актуальный
кодовый HEAD перед данным документационным обновлением. Коммит добавляет
**ровно 14 test/evidence-файлов** исключительно в
`ogsr_engine/Layers/xrRenderDX12/tests/` (**7779 insertions, 0 deletions**).
Он не меняет shipping renderer, `xrGame`, `xr_3da`, DX11/R4,
production B1–B5, named-pipe protocol, PhysX, DXR, PBR и roadmap.
После публикации отдельно сверены remote HEAD, единственный commit,
parent, полный whitelist и 14 Git blobs; различия LF/CRLF между
отдельным ZIP-снимком и Windows worktrees были явно учтены.

**Основание независимой приёмки:** Codex `Round6-independent-review.md`
(2026-11-01), вердикт **`PASS — READY TO COMMIT`**, после чего DeepSeek
выполнил commit/push с post-push проверкой; локальный основной checkout
не менялся. Проверенный full patch:
`B3B2B-Round6-full.patch`, SHA-256
`9EBA72FFF288D3CE642D859AA2955356419F255DED581142204CB099EE0ED7E0`.
Codex независимо проверил **1248/1248** записей evidence manifest,
четыре цепочки применения на историческом `920a3f16`, прежнем `6e2d82dc`
и актуальном на момент review `8bbc9f0e`; **14/14 postimages**
совпали. Manifest и GPU-логи остаются внешними evidence-артефактами, а не
добавленными в Git файлами.

| Проверка / направление | Зафиксированное подтверждение | Граница результата |
|---|---|---|
| **R5-N1, real D3D12 InfoQueue** | Независимый before/after: Round 5 отвергал `INFO: No ERROR occurred`, Round 6 принимает; `ParseInfoQueue` использует structured severity, `ValidInfoQueue` применяет zero-policy к WARNING/ERROR/CORRUPTION | `pDescription` — произвольный текст; совпадения слов больше не подменяют severity; полный coherent rewrite всех mutable evidence без внешнего trust root не обнаруживается |
| **Evidence source/build/CPU** | Codex: четыре MSVC x64 targets exit 0; portable evidence CPU `128/0` (`/W4 /WX`), persistent CPU `97/0`; fault `33/33` | Это test targets и standalone consumer, **не** combined `Engine.sln` / игровой DX12 renderer |
| **Verifier и negative matrices** | Codex: full verifier 24 cases; runners `10/10` и `12/12`, self-tests `7/7` и `26/26`; R4 `21/21`, independent probes 20 negatives + control, extended 40 negatives + 6 controls | Проверены фактические baseline PASS, mutation/reject и fail-closed cases; не утверждать абсолютную защищённость evidence |
| **Jupiter offline GPU** | Codex самостоятельно: RTX 5070 Laptop, D3D12 Debug Layer + GBV `ID1016`, frames `3/3/3`, sampled 3, fences `4/4`, InfoQueue `81/81`, warning/error/corruption `0/0/0`, verifier `0/PASS/PASS`; `format=v2` | Это **standalone DX12**, не кадр внутри игрового CoP/OGSR runtime |
| **Named-pipe → GPU live** | Codex независимо: sample-every=1 `2/2/2/2`; sample-every=10 last `2/3/3/2` (третий `kind=last`); forced-final `2/2/2/2`; producer/consumer/verifier exit 0, protocol/CRC errors 0 | Источник — отдельный standalone producer, **не** реальный `xrGame` producer |
| **B1–B5 Round 2** | Ранее опубликованы и имеют отдельный Codex `CONDITIONAL PASS`; Round 6 их не изменял | Два игровых shutdown crash и незавершённые transport/build gates остаются отслеживаемыми |

**Открытые гейты F4.0:** `CMainMenu::Activate` (`MainMenu.cpp:147`)
и `CGamePersistent::OnFrame` / `Level().name()` до проверки
`g_pGameLevel` — оба **P2 / UNRESOLVED**, baseline A/B ещё нужен;
B3 reconnect/handle stress на финальном игровом binary **NOT TESTED**;
автоматический `-BuildRelease` bootstrap **не принят**.
Не проверены combined current-prypiat game build,
in-game `xrGame` producer, реальный игровой DX12 кадр и
DX12→DX11 fallback, другие GPU/драйверы, ASan, long stress и реальный TDR.
Ни аппаратный standalone PASS, ни принятый test harness не закрывают
**F4.0 native in-game renderer acceptance**.

**Следующие независимые задачи:** (1) отдельное baseline A/B и lifecycle
regression обоих shutdown crashes; (2) read-only аудит игрового frame loop,
встраивание реальной геометрии Jupiter в opt-in DX12 runtime при сохранении
R4 fallback; (3) отдельные reconnect/handles и build/bootstrap проверки.
Любые production исправления требуют собственного patch, тестов и Codex review.

Ниже сохранены **исторические** сверки на 2026-10-31 и 2026-10-30.
Указания в этих старых таблицах, что B3-B2B «не в Git» или ожидает re-review,
не являются текущим статусом после `fc3b0617`.

### Актуальная сверка — 2026-10-31: B1–B5 Round 2 в `prypiat`

**Состояние Git после финальной независимой приёмки:** production-only изменения
Claude B1–B5 Round 2 опубликованы поверх `9b46385540e19c4655c6c8637a0a8c6043faaadd`
двумя последовательными коммитами:

- `54c5ea039be2ccf20a9aa252681804c6667d4a28` —
  `fix(dx12): harden B1-B5 production camera and GPU lifecycle`;
- `c67a04cbed38c72ecb6f1b43482dfb88486361bf` —
  сохранение исходных CRLF в `GameCameraCaptureAdapter.cpp/.h`.
  Второй коммит только восстанавливает побайтовую идентичность принятого
  патча; итоговые **7/7 Git blob SHA совпадают** с независимым production-only
  Round 2 review (включая новый `GameCameraCaptureExportPath.h`).

**Основания приёмки:** Codex `Round2-independent-review.md`:
`CONDITIONAL PASS`; Windows `B1-B5-Round2-Integration-Report.md`:
`CONDITIONAL PASS`; Codex `Final-integration-review.md`
(2026-10-31): **`CONDITIONAL PASS — READY TO COMMIT WITH TRACKED RISKS`**.
Это разрешение на узкий production-коммит, **не** полное принятие игрового
DX12 renderer/F4.0 и **не** закрытие двух crashes.

| Направление | Состояние на 2026-10-31 | Доказательства / условия |
|---|---|---|
| **Claude B1–B5 Round 2 (production-only)** | ✅ **В Git (`prypiat`), Codex CONDITIONAL PASS** | 7 разрешённых файлов, включая новый header; B1 порядок `Execute → Signal → Present`, B2 `GetCommandLineW` и Unicode export, B3 first-instance, B4 throttling, B5 lifecycle; test hooks находятся за compile-time guards и **не включены** в проверенных shipping defines |
| **Build и обычный runtime** | ✅ **Feature-on сборка и игровые тесты по Windows evidence**, независимое delta-review | Ручные `Release|x64` и `ReleaseDX12|x64` MSVC exit 0, post-build 0; новый `xrEngine.exe`: две реальные Jupiter-сессии, epoch `1→2→3→4`, teardown=2, exit 0; game IPC 1201 кадров/0 protocol/CRC errors; Unicode export. Codex проверил compilation logs/артефакты, самостоятельно повторил standalone DX12 и Unicode export, **не** полный Jupiter/IPC runtime |
| **Standalone DX12 smoke** | ✅ **Независимый аппаратный повтор Codex** | Fence 49/0, geometry 245/0, visibility 1519476/0, GPU resize/GBV/InfoQueue/Shutdown; **не** игровой DX12 frame |
| **F4.0-B3-B2B persistent GPU evidence (P1–P4)** | 🔴 **Отдельный патч, НЕ в Git; Codex REQUEST CHANGES** | Исходные single repro и hardware GPU replay проверены, но extended audit нашёл 8 нарушений integrity (включая sampled-set false PASS, false FAIL hash, fence sentinel и Unicode relocation); Round 3 исправления требуют отдельной независимой приёмки |
| **Shutdown: `GamePersistent::OnFrame`** | 🔴 **P2, UNRESOLVED** | Возможный `Level().name()` при `g_pGameLevel==nullptr`; старый crash `0xC0000005` после teardown. Причина и статус pre-existing/regression не доказаны. Отдельный guard fix, baseline A/B и регрессия перед следующим F4.0 acceptance |
| **Shutdown: `CMainMenu::Activate`** | 🔴 **P2, UNRESOLVED** | Direct-start `-start ...` + `quit`: null `m_startDialog`, `MainMenu.cpp:147`, `0xC0000005`; PDB/minidump сопоставлены. Связь с B1–B5 **не подтверждена**, baseline A/B не выполнен; отдельный issue/fix/review |
| **B3 IPC reconnect / handles** | ◻ **NOT TESTED на новом integration binary** | Проверены single connection/1201 кадров и отдельные B3 Win32/transport тесты. Перед последующим transport acceptance: потеря receiver во время overlapped write, reconnect, порядок/CRC, handle counting и teardown |
| **Build bootstrap/automation** | 🟡 **P3, не закрыт** | `prepare-b1b5-integration.ps1 -BuildRelease` завершился exit 1 (нет gitignored vendored dependencies, нехватка места `D:`, ошибка создания корня `D:`); последующая ручная feature-on сборка exit 0. Исправить зависимости и явные feature properties в отдельной задаче, не объявлять script PASS |
| **F4.0 — игровой DX12 frame** | ⬜ **НЕ ПРИНЯТ** | Ещё нет принятой отрисовки реальной геометрии Jupiter внутри OGSR DX12 runtime; standalone consumer и корректная камера не заменяют in-game frame/renderer, DX12→DX11 fallback и full lifecycle acceptance |

**До следующего F4.0 milestone acceptance:** отдельно закрыть либо доказательно
классифицировать оба shutdown crashes (с сохранением GamePersistent cleanup),
протестировать нужные reconnect/handle и интеграционные lifecycle gates и
проверить итоговую игровую DX12-сборку. Реальный TDR, Engine ASan и полный
игровой DX12→DX11 fallback не были проверены в рамках данного B1–B5 review;
не записывать их как PASS. Исправления B3-B2B Round 3, PhysX и PBR **не**
входят в эти два производственных коммита.

Ниже сохранена **историческая сверка на 2026-10-30**: её предыдущие статусы
`B1–B5 Round 2 не в Git` больше не являются актуальными после данной записи.

### Актуальная сверка статусов проекта — 2026-10-30

**Источник истины и уровни доказательств:** ветка `prypiat` после
документального коммита `3e9fe8b7`; последний коммит **с исходным кодом
F4.0** — `920a3f168d8820ffbb065c1027b739eaaac27788` (B3-B2A).
Ниже **«в Git»** означает наличие кода в ветке, **«отчёт DeepSeek»** —
тесты Windows/GPU, заявленные и документированные исполнителем, а
**«ревью Codex»** — независимая проверка в указанном объёме. Эти уровни
не взаимозаменяемы. Необъединённые патчи, локальные worktree и отчёты
не повышают статус кода в `prypiat` автоматически.

| Направление | Состояние на 2026-10-30 | Доказательства / оставшийся гейт |
|---|---|---|
| **DX11/R4: A–C** | ✅ Исторически подтверждён рабочий baseline; нового полного ретеста нет | Старые результаты DLSS/NIS не считать свежей проверкой всех режимов |
| **D — DX11 SSGI/Hi-Z** | 🔎 Исследование, без подтверждённого игрового PASS | D0–D2, отдельное решение о продолжении; не гейт DX12 |
| **F0–F3.5.6A/B** | ✅ Standalone DX12 foundation и геометрия в Git | Исторические smoke/CPU/GPU результаты; **не игровой DX12 renderer**, не заявлять полного runtime/perf PASS |
| **F3.5.6C — material/PSO** | ◻ Отдельный независимый PASS не подтверждён | Проверить перед полным F4 либо формально принять документированный минимальный эквивалент |
| **F3.6A — X-Ray Asset Bridge** | ✅ Закоммичен `ccf0d22d` | Настоящий SoC OGF/DDS в standalone; не полноценная игровая сцена |
| **F4.0-B1 / B2 / B2.3** | ✅ Код в Git | Jupiter geometry reader `0ef5aaf2`; game camera snapshots `77e71e47`; opt-in capture `60f2030e` |
| **F4.0-B3A** | ✅ Код в Git | `4b120ca8`: standalone Jupiter DX12 offscreen validation, не игровой DX12 кадр |
| **F4.0-B3-B1** | ✅ Код в Git | `61a75650`: real-game camera capture → standalone DX12 offscreen replay/validation; не подмена R4 |
| **F4.0-B3-B2A** | ✅ Код в Git; Codex CONDITIONAL PASS в истории этапа | `920a3f16`: camera mailbox и Named Pipe → **standalone CPU receiver**; producer/consumer, не GPU renderer в игре; runE не закрыт |
| **F4.0-B3-B2B — persistent GPU consumer / evidence** | 🟡 **Изолированный patch, НЕ в Git; DeepSeek: `READY FOR CODEX RE-REVIEW`** | После исходного Codex `REQUEST CHANGES` исправлены P1–P4; Windows по отчёту: CPU 97/0, evidence CPU 38/0, fault 33/33, два P4 harness 10/10 и 11/11, offline DX12 3/3 с Debug Layer/GBV и 0 InfoQueue errors/corruption; **повторное независимое Codex review не получено** |
| **Claude B1–B5 Hardening (отдельный patch)** | 🔴 **Codex: `REQUEST CHANGES`; НЕ в Git** | B1 fence-ordering, B3 pipe, B4 logging, B5 duplicate teardown в основном подтверждены; B2 реальный Unicode CLI/quoted-tail не исправлен, B1 fault hooks не изолированы, full feature-on `xrGame` lifecycle не доказан, post-build `dbghelp.dll` завершался ошибкой |
| **Claude B1–B5 Round 2** | 📝 Задание DeepSeek подготовлено, выполнение НЕ подтверждено | Исправить B2/guards B1, пересобрать feature-on `xrGame`, проверить lifecycle, успешный post-build; затем Codex re-review |
| **runE / shutdown** | 🔴 `0xC0000005`, UNRESOLVED | Codex подтвердил null read после unload и опасный доступ к `Level().name()` до null-check в `GamePersistent.cpp:515`; **точный root cause и «pre-existing» не доказаны baseline A/B**. Отдельный worktree/fix |
| **F4.0 — полноценный игровой DX12 frame** | ⬜ **НЕ ПРИНЯТ** | Нужны draw/submit в CoP runtime, реальный уровень/материалы, управляемая камера, validation, resize/reload/shutdown и DX11 fallback; standalone GPU PASS недостаточно |
| **F4-PBR.0–4** | 📝 Архитектурный план в Git (`3e9fe8b7`), **код не реализован** | IX-Ray PBR проанализирован как референс; ещё нужны аудит OGSR THM/DDS, Material/PSO, G-buffer, GGX/IBL, игровой A/B и общий material lookup для DXR. Не гейт F4.0 или G3 |
| **F5/F6 и G0–G5 (DXR)** | ◻ Запланированы; рабочего игрового DXR PASS нет | F5 temporal/F6 perf после игровой базы; G0–G2 можно исследовать отдельно, G3 — RT-тени, G5 — отражения после принятого PBR raster/material path |
| **V — Volumetric Clouds** | 🔴 V2.3h-A03b-R02: независимый CPU audit **BLOCKED / STOP** (2026-11-01); V2 NOT ACCEPTED | HCS1/HCS2 не портировать в HLSL; следующий **R03A architecture review (PLANNED)**; GPU/игровой PASS отсутствуют. V независим от F4/G; см. датированный срез ниже |
| **P — PhysX ragdoll** | 🔎 ODE/скелетная архитектура исследованы; P0–P2 НЕ ПРИНЯТЫ | Один NPC ragdoll сначала в OGSR DX11/R4; ODE fallback; не блокировать F4 |
| **H-PERF (исторический H), I–L, VFX, AUDIO** | 📝 Запланировано или исследуется; новые runtime PASS не предъявлены | Гейты и зависимости указаны ниже; не считать roadmap-решения реализованными возможностями |

**Проверяемые артефакты, не опубликованные в `prypiat`:**

- **B3-B2B P1–P4:** DeepSeek Windows report
  `F4.0-B3B2B-P1P4-Verify`, patch `B3B2B-P1-P4-final.patch`,
  SHA-256 `C0F1982E854E6650117B75605D9AA4C9137ACD89A0A99F1C25315200CC8A4E6D`;
  fresh apply / 11 из 11 файлов заявлены и зафиксированы в evidence.
  **Недостаточно для ACCEPTED без повторного Codex review.**
- **Claude B1–B5:** `B1-B5-full.patch`,
  SHA-256 `A1C01996A1247AAF61A1BE9435A2C0D7BD5FA550CC422F8E2408F649003C10F9`,
  14 файлов; DeepSeek первоначально заявил `CONDITIONAL PASS`, но
  **последний независимый Codex verdict — `REQUEST CHANGES`**.
  Production-only patch тоже не принят целиком из-за B2.
- Факты тестирования всегда разделять на **independently executed**,
  **log/evidence-verified**, **author-reported** и **NOT TESTED**.
  Нет подтверждённых аппаратного TDR, полного current-format live
  Jupiter с финальным `last` sample и штатного feature-on lifecycle.

**Ближайший порядок (не означает разрешение на слияние патчей):**

1. **Codex re-review B3-B2B P1–P4:** независимо повторить исходные
   false-PASS мутации, проверить оба harness и валидный GPU run.
   Только после положительного вердикта планировать интеграцию.
2. **DeepSeek Claude B1–B5 Round 2:** исправить B2 Unicode/CLI, изолировать
   B1 fault hooks, доказать штатный B4/B5 feature-on lifecycle и post-build,
   затем отправить в Codex. Не смешивать с B3-B2B.
3. **runE:** отдельно воспроизвести baseline vs patched, подтвердить root
   cause и провести regression disconnect/reload/quit; не маркировать
   pre-existing без A/B.
4. Продолжить **F4.0** до реального игрового DX12 кадра; после этого
   реализовать **F4-PBR** для полноценного raster/material lighting.
   Сохранять DX11/R4 fallback. B3-B2C/DXR не объявлять начатыми
   лишь из-за наличия планов или подготовленных тестовых патчей.

**Фиксация статуса:** изменения roadmap не выполняют сборку, тесты,
интеграцию, перенос патчей или независимую приёмку сами по себе.
Всё ниже, датированное 2026-10-25 и раньше, — исторический срез,
который следует читать вместе с этой таблицей.

### Историческая сверка выполнения DX12 и смежных направлений — 2026-10-25

**Основание:** коммиты, доступные в `origin/prypiat` на момент сверки
(HEAD `4b120ca81`), отчёты этапов и независимого аудита. Ниже отдельно
различаются **наличие кода в Git**, **PASS по представленным тестам** и
**полноценная приёмка игрового runtime**. Эта сводка исправляет устаревшие
`NEXT / NOT STARTED` в исторических таблицах ниже, но не переписывает
историю прежних решений. Сама правка roadmap не выполняет GPU-тесты.

| Этап | Фактическое состояние на дату сверки | Основание / оставшийся гейт |
|---|---|---|
| **F0–F2** — аудит, ADR, bootstrap | ✅ Реализованы и зафиксированы; standalone DX12 bootstrap проверялся ранее | `b396cfb4`, `786e34f8`, `5520318e`; исторические GPU-тесты F2, не игровой renderer |
| **F3.0–F3.3** — GPU-основа, GR Job System, CPU preparation | ✅ Standalone реализация и тесты по отчётам | `7ae6958d`, `09ca02357`, `5b0e4bbcb`; общий GR pool, Serial/Parallel/Verify, CPU snapshot; не FPS игры |
| **F3.5.0–F3.5.2B** — ADR, representative snapshot, visibility/compaction, ordering | ✅ Код закоммичен, CPU/ASan и regression PASS по отчётам | `8b1c0525`, `84de634e`, `d6592f97`, `3ac497d3`; порядок opaque/transparent/HUD относится к representative CPU-пути |
| **F3.5.3A/B** — sequential multi-list и parallel D3D12 command recording | ✅ Реализовано и проверено в standalone Smoke | `b5232622`, `53b82c5`; исторический H1 fence был **FAIL** для старой ревизии и позднее исправлен `d38ea6d8` |
| **F3.5.4A/B** — scaling/telemetry | ✅ Инструменты и 1–8 draw lists закоммичены; ⚠️ полный performance acceptance не заявлен | `de162d81`, `98a1e0fc`; p99 дополнен в Audit Hardening; синтетические замеры не являются FPS или доказательством ускорения |
| **F3.5.5A/B/C** — packet-driven GPU recording, batch planning, parallel packets | ✅ Реализовано для standalone | `aeb6a674`, `d02e2a44`, `6daa0b44`; игровой traversal по-прежнему не подключён |
| **F3.5.6A/B + Audit Hardening** — object CB, indexed geometry registry, fault/timing fixes | ✅ Код и независимый delta-review PASS; **CONDITIONAL PASS** для всего проверенного standalone HEAD | `0659303f`, `5b025aaa`, `738d143c`; M1/L1 закрыты, H1 исправлен; не тестировались все реальные driver failures/TDR, race detector и полный игровой runtime |
| **F3.5.6C** — material/PSO milestone | ◻ Отдельный PASS не подтверждён в просмотренной истории | Не подменять возможными минимальными ресурсами F3.6A; проверить нужный контракт перед полноценным F4 |
| **F3.6A — X-Ray Asset Bridge** | ✅ Закоммичен реальный standalone X-Ray OGF/DDS path; **не** игровой CoP renderer | `ccf0d22d`, `docs/dx12-f3-6a-xray-asset-bridge.md`; SoC static mesh, external loose files, textured fallback, без публикации игровых ресурсов |
| **F4.0-B1** — Jupiter geometry reader | ✅ CPU-only исходники закоммичены | `0ef5aaf2`; это декодирование данных уровня, не GPU игровой кадр |
| **F4.0-B2 / B2.3** — game camera snapshots и opt-in capture | ✅ CPU-only camera и opt-in интеграционный код закоммичены | `77e71e47`, `60f2030e`; наличие кода не доказывает полноценный runtime DX12 capture |
| **F4.0-B3A** — offscreen Jupiter validation | 🛠 Код standalone offscreen validation добавлен в Git; независимый GPU PASS этой сверкой не подтверждён | `4b120ca81`; отделять test harness от кадра игрового процесса |
| **F4.0 целиком** — реальный игровой DX12-кадр | ⬜ **НЕ ПРИНЯТ** | Нужны CoP/OGSR runtime, управляемая камера, видимая реальная геометрия и текстуры через DX12, depth/GBV, визуальный контроль и DX11 fallback |
| **V — Volumetric Clouds** | 🔴 **2026-11-01:** V2.3h-A03b-R02 — BLOCKED на CPU geometry gate; V2 не принят | Исторически V0 audit PASS WITH NOTES, V2.1 checkpoint, V2.2 — этап отчётов до R02; R03A (READ-ONLY) — следующий предложенный гейт; не блокирует F4/G |
| **P — PhysX ragdoll** | 🔎 Архитектура и исследование ODE locomotion; **ragdoll P0–P2 не приняты** | Аудит ODE не равен интеграции PhysX; целевой первый NPC ragdoll в OGSR DX11/R4, ODE fallback |
| **G — Hybrid DXR** | ✅ Архитектурное направление принято, реализация DXR не подтверждена | `22875a0`; Control/Metro — ориентиры, не готовый RT pipeline |

**Границы:** работающий в Smoke DX12 путь, включая параллельную запись и
поддержку настоящего SoC mesh, **не тождественен** замене R4 в игре.
В F4.0 пока нельзя ставить PASS из-за наличия CPU readers, capture adapters
или standalone GPU harness. Не считать тестовые hashes и p50/p95/p99
доказательством стабильного игрового FPS. Legacy DX11/R4 должен сохраняться.

### Историческая сводка статусов (снимок 2026-10-14/19; актуальная сверка — 2026-10-30 выше)

| Этап | Статус | Следующее действие |
|---|---|---|
| A · DLSS 310.9.1 | ✅ Подтверждён: сборка и запуск CoP | Сохранить baseline и логи |
| B1 · NIS submodule | ✅ Подтверждён в исходном roadmap | Зафиксировать SHA и проверить CI на чистой машине |
| B2–B4 · NIS в движке | ⬜ Не реализован | Проверить compute-dispatch и ресурсы SDK |
| C · Тюнинг DLSS | ⬜ Не реализован | Качество и семантика флагов |
| D · DX11 SSGI / Hi-Z | ⬜ Исследование | D0 → D1 → D2, решение по результатам |
| E · Техдолг | 🔎 Диагностика | Отдельные согласованные изменения |
| F · Нативный DX12 | 🛠 Standalone F3.6A и частичные F4.0-B1/B2/B3A в Git; игровой F4.0 ещё не принят | Актуальная сверка 2026-10-25 выше; следующий гейт — реальный игровой DX12-кадр |
| F3.2 · GR Job System (DX12 only) | ✅ Коммиты и тесты standalone подтверждены по отчётам | Сохранить GR только для DX12; DX11/R4/physics не подключены |
| F3.5 · Multithreaded Renderer Foundation | ✅ F3.5.1–F3.5.6B в Git; standalone CONDITIONAL PASS по независимому аудиту | Не выдавать за игровой runtime; закрыть непроверенные hardware fault/race/perf гейты |
| F3.5.1 · Representative snapshot prototype | ✅ Закоммичен `84de634e` | Далее выполнены F3.5.2A/B: culling, compaction, draw ordering |
| G · DXR | 🆕 План, зависит от F | G0: проверка возможностей GPU/драйвера; архитектурный ориентир Control + Metro закреплён 2026-10-22, реализация не начата |
| H-PERF · Многопоточность (исторический H) | ⬜ План | H-PERF-0: базовые профили, H-PERF-1 после RT-теней и отражений |
| I · World Streaming | ⬜ Концепция | I0: аудит X-Ray ресурсов/уровней и ownership |
| J · Высота / LOD / растения / тени | ⬜ Концепция | J0: инвентаризация LOD/detail/CSM |
| K · Seamless World | ⬜ Возможность на базе I/J | K0: формат регионов и A-Life/AI constraints |
| L · DX12/DXR portability / IX-Ray | ⬜ Предложение | L0: лицензии, сравнение API и границ интеграции |
| P · PhysX ragdoll (OGSR DX11 → IX-Ray) | 🆕 Архитектура принята, реализация не начата | P0 → P1: аудит скелета и headless PhysX ragdoll; P2: один игровой NPC в OGSR DX11 |
| V · Volumetric Clouds (DX12, параллельно F4.0) | 🔴 V2.3h-A03b-R02 **STOP / NOT ACCEPTED** (CPU audit 2026-11-01) | R03A — следующий READ-ONLY архитектурный этап (не начат); без HLSL-порта HCS1/HCS2; V-L и V-S остаются отложенными, V не блокирует F4.0 |

### Обязательные правила работы

1. **Не ломать рабочий DX11:** каждый эксперимент из F/G изолирован веткой/
   конфигурацией; первоначально DX11 остаётся основным путём и способом отката.
2. **Сборка ≠ работающий рендер:** отдельно фиксировать compile/link, запуск,
   кадр, переключение режимов, визуальные регрессии и производительность.
3. **Никаких оценок FPS без измерений:** сохранять сопоставимые сцены, разрешение,
   настройки, логи, GPU timings и скриншоты (желательно RenderDoc/Tracy).
4. **Текущие записи о выполнении не переносить автоматически:** статус меняется
   только при предъявлении проверяемого результата и коммита.
5. **Путь CoP:** `Game/Resources_CoP_1.6.02/gamedata/`; точные регистры
   имён файлов проверять по реальному дереву, а не по старым описаниям.

---

## Этап A — Обновить DLSS SDK 310.7.0 → 310.9.1

**Приоритет:** высокий · **Риск:** низкий · **Сложность:** дни
**Статус:** ✅ **выполнено 2026-10-14** — правка внесена, совместимость проверена,
сборка подтверждена.

### Что сделано

`Update_Components.cmd:26`:
```diff
-git clone --branch v310.7.0 --depth 1 ... 3rd_party/Src/NVIDIA_DLSS/DLSS
+git clone --branch v310.9.1 --depth 1 ... 3rd_party/Src/NVIDIA_DLSS/DLSS
```

### Проверка совместимости (по исходникам SDK, не предположение)

| Проверка | Результат |
|---|---|
| 42 API-символа `NVSDK_NGX_*` / `NGX_*` из движка в 310.9.1 | 42/42, отсутствующих 0 |
| `nvsdk_ngx_helpers.h` тянет `nvsdk_ngx_helpers_d3d.h` | да, `:116` |
| 4 `.lib` из `AdditionalLibraryDirectories` | все на месте |
| `rel/` + `dev/` DLL для post-build | обе на месте |
| `NVSDK_NGX_DLSS_Hint_Render_Preset_*` | без перенумерации |
| `NVSDK_NGX_PerfQuality_Value` | идентичен побайтно |

Preset L/M включатся автоматически через `DlssDllVersionAtLeast(310,5,0)`
(`RenderTargetPhaseAA.cpp:248`).

### Результат сборки

```
bin_x64\xrEngine.exe     31 463 424 Б (CoP)   валидный PE
bin_x64\nvngx_dlss.dll   310,9,1,0   NVIDIA Deep Learning SuperSampling
bin_x64\OpenAL32.dll
23 проекта, 1315+ объектов, ошибок компиляции — 0
```

### Рантайм-проверка CoP (подтверждено)

Билд установлен в `D:\Games\S.T.A.L.K.E.R. Call of Pripyat`; оригинальные
`xrEngine.exe` и `OpenAL32.dll` сохранены рядом как `.bak`.

| Проверка | Результат |
|---|---|
| `r_aa_dlss_version` | 310.9.1 |
| Апскейлинг Balanced | 1485x928 -> 2560x1600 |
| Пресеты DLSS | переключаются и применяются |
| FSR3 / TAA / SMAA | работают без падения |

### Что осталось

Косметическая ошибка A1 (`XR_3DA.vcxproj:395-397`, post-build `dbghelp.dll`).
EXE линкуется; падает только шаг копирования. Либо поставить
«Debugging Tools for Windows», либо пропатчить в форке (этап E).

### Откат

Вернуть одну строку и перезапустить `Update_Components.cmd`.

---

## Этап B — NVIDIA Image Scaling

**Приоритет (DX11-направление):** высокий · **Риск:** средний до первой
успешной проверки compute-шейдера · **Сложность:** недели
**Статус:** B1 ✅; B2–B4 ⬜.

### Зачем

NIS — официально поддерживаемый NVIDIA пространственный апскейлинг + шарпинг,
идущий **одним шейдером на DX11**. Для движка, у которого DLSS доступен
только на NVIDIA, это логичный fallback для AMD/Intel и старых карт.

`README.md` самого SDK: *«It contains compute shaders that can be integrated
with **DX11**, DX12, and Vulkan.»* — цитата проверена локально.

На момент диагностики submodule `NVIDIAImageScaling` (SHA
`35e13ba3…`) не инициализировался из-за отсутствия
`--recurse-submodules` в `Update_Components.cmd`.

**Статус B1:** ✅ **выполнено 2026-10-14 по исходному roadmap** — скрипт
поправлен, `NVIDIAImageScaling v1.0.3` активирован в рабочем дереве
(333 файла). **Осталось проверить воспроизводимость клона в чистом CI**;
локальная инициализация не доказывает её автоматически.

### B1. Починить скрипт — ✅ СДЕЛАНО

```diff
-  git clone --branch v310.9.1 --depth 1 https://github.com/NVIDIA/DLSS.git 3rd_party/Src/NVIDIA_DLSS/DLSS
+  git clone --branch v310.9.1 --depth 1 --recurse-submodules https://github.com/NVIDIA/DLSS.git 3rd_party/Src/NVIDIA_DLSS/DLSS
```

Активация сабмодуля в существующем дереве (без перекачки 2 ГБ):
```cmd
git -C 3rd_party\Src\NVIDIA_DLSS\DLSS submodule update --init --recursive
```

### B2. Compute-гейт и загрузка NIS HLSL

Текущее состояние: `.cs`-файлов в `gamedata` **ноль**, хотя
`ShaderTypeTraits<SCS>` (`ShaderResourceTraits.h:47-63`) умеет `cs_5_0`,
и `CResourceManager` имеет пул `m_cs` (`ResourceManager.h:39-49`).

1. **B2.0 — короткий тест:** создать минимальный compute-шейдер, реально
   выполнить `Dispatch`, записать предсказуемый результат в UAV и прочитать/
   показать его в ImGui/RenderDoc. Пройти путь компиляции и дискового кэша
   (`r4.cpp:823-869`) до конца. Без этого NIS не начинать.
2. Изучить `NIS_Main.hlsl`, `NIS_Scaler.h`, `NIS_Config.h` **ровно версии
   подключённого submodule**. Определить необходимые `NIS_*` defines,
   thread-group layout и поддерживаемые форматы.
3. Выбрать способ интеграции: исходный HLSL + рантайм-компиляция через
   действующий `CRender::shader_compile()` либо отдельно управляемый DXBC.
   **Не считать `.cs` в `gamedata` готовым исполняемым шейдером само по себе.**
4. Подключить shader-resource создание (`ShaderResourceTraits.h:137-144`),
   проверить путь `getShaderPath()` и очистку/инвалидацию shader cache.

> Это первый реально используемый compute-проход на данном пути рендера.
> Конкретный вызов создания (`s_nis.create` или отдельный compute handle)
> выбирать по фактическому API ResourceManager после B2.0.

### B3. Обёртка и ресурсы

По месту вызова ориентироваться на `PhaseAA()` и `Fsr3Wrapper`
(`RenderTargetPhaseAA.cpp:685-851`), **но не копировать temporal-контракт FSR3**:

```
Вход:  rt_Generic_0 (render-res, SRV)
NIS:   config/constants + коэффициенты фильтра (SRV) + sampler
Выход: rt_Generic_combine (display-res, UAV)
Далее: BeginPostprocess(..., temporalOutput=true) / проверенный путь resolve
```

- Подать корректные коэффициенты scaler/USM и constant buffer по
  `NIS_Config.h`; задать `NIS_HDR_MODE` в соответствии с фактическим
  цветовым пространством `rt_Generic_0`.
- Проверить формат текстур, bind flags, SRV/UAV, sampler, размер dispatch,
  выход за границы viewport, отсутствие конфликтов одновременных RTV/UAV/SRV.
- NIS пространственный: история, jitter и `RequestHistoryReset` для самого
  NIS не требуются. CAS/другой sharpen не применять дважды.
- **Не изменять автоматически текущую цепочку отказа DLSS → FSR3 → TAA/SMAA.**
  Сначала ввести NIS как явный режим и сравнить качество/скорость. Порядок
  fallback менять только отдельным решением после тестов.
- При смене render-res обеспечить пересоздание зависимых RT или штатный
  `vid_restart`; просто вызов `u_setrt` проблему resize не решает.

### B4. Интерфейс

Добавить в `pp_aa_mode_token` (`xrRender_console.cpp:37-47`) и `enum`
(`xrRender_console.h:264-272`) значение `NIS`.

**Обязательно синхронизировать Lua-UI** —
`Game/Resources_CoP_1.6.02/gamedata/scripts/ui_mm_opt_video_adv.script`:
строки `:27-29` объявляют `dlss_quality` / `dlss_preset` / `fsr3_quality`;
строка `:174` читает `r_aa_mode`. Это **реальный путь в GitHub**
(нижний регистр `scripts`), старое написание `Scripts/` было ошибкой документации.
Новый режим нужно поддержать как в C++ токенах, так и в Lua-UI.

### Критерии приёмки

- B2.0: минимальный `Dispatch` корректно пишет в UAV; RenderDoc/ImGui показывает ожидаемые пиксели.
- `r_aa_mode <зарегистрированный токен NIS>` даёт корректный полный кадр
  на native и на пониженном render-res; CPU/GPU validation не сообщает ошибок.
- Работает без DLSS на совместимой DX11-видеокарте; NIS не должен требовать RT cores.
- Переключение DLSS/FSR3/TAA/SMAA/NIS и resize не приводят к падениям,
  чёрным кадрам, использованию устаревших ресурсов или неправильному aspect ratio.
  `vid_restart` допустим, **если это осознанный контракт UI**; без рестарта
  применять режим только после явной реализации пересоздания ресурсов.
- В Lua-меню правильные доступность/подсказка/качество; сохранённые настройки
  не меняют смысл. Нет двойного CAS/sharpen; HDR-яркость и альфа не ломаются.
- Сравнение NIS/FSR3/DLSS в одинаковых сценах: скриншоты, резкость,
  мерцание травы, задержки GPU (Tracy/RenderDoc), обоснованный выбор fallback.

### Риски

| Риск | Оценка | Митигация |
|---|---|---|
| Тег NIS/повторяемость CI | Средняя | Закрепить проверенный submodule SHA и выполнить clean checkout |
| Первый `.cs` в проекте — неисследованный путь | Средняя | B2.0: отдельный тест `Dispatch` + UAV + RenderDoc |
| HDR/linear/PQ и коэффициенты NIS | Средняя | Следовать версии `NIS_Config.h`, визуальный тест |
| Двойной sharpen с CAS | Средняя | Не включать CAS поверх NIS без явного выбора |
| Смена render/display размеров | Средняя | Рестарт/пересоздание RT по контракту |
| Меню опций рассинхронизируется | Низкая | Правка `ui_mm_opt_video_adv.script` в том же коммите |

---

## Этап C — Тюнинг текущего DLSS

**Приоритет:** средний · **Риск:** низкий · **Сложность:** дни

### C1. `AlphaUpscaling`

`RenderTargetPhaseAA.cpp:341`. Проверить, поддерживается ли флаг выбранной
версией DLSS и соответствует ли он реальной семантике alpha на входе.
**Не включать вслепую:** сравнить траву, дым, дождь и UI до/после.

### C2. `MVJittered`

`:337`. Наличие camera jitter (`:418-419`) само по себе **не доказывает**,
что motion vectors передаются jittered. Сначала сверить генерацию `rt_Velocity`,
знаки `InMVScale*` и контракт NGX, затем решить вопрос с флагом.

### C3. `DoSharpening` — требует решения

`:332`. Без него `InSharpness` игнорируется (`:316-317`), но движок
имеет собственный CAS (`ProcessCAS`, `:611`), вызываемый в `PhaseAA()`
для всех режимов кроме SMAA (`:966-967`).

Варианты: оставить внешний CAS; использовать DLSS sharpening, если режим
поддерживается активной версией SDK; либо предоставить явный выбор
в настройках. **Критерий:** одна активная стадия sharpening, а не
предположение, что включённый флаг обязательно улучшает картинку.

### C4. Задокументировать DLAA как дефолт

`xrRender_console.cpp:58`. Пользователь может не понимать, почему
при «DLSS» нет апскейлинга. Отражено в `ui_mm_opt_video_adv.script`.

### Критерии приёмки C

Флаги проверены по контракту соответствующего SDK; видимые различия
сохранены скриншотами в статике и движении, артефакты не усилились,
производительность не ухудшилась непредсказуемо. Изменения независимы
и могут быть откатаны по одному.

---

## Этап D — SSGI / Hi-Z на compute-шейдерах

**Приоритет:** высокий по ценности, **высокий** по сложности · **Месяцы**

**Это один из путей получить приближение к трассируемому освещению
в DirectX 11.** Hi-Z/DDA — **screen-space ray marching** с ограничениями
вне экрана и за заслоняющими поверхностями; это **не DXR** и не замена
аппаратным acceleration structures. Hardware RT в выбранной D3D-архитектуре
требует перехода на DX12/DXR (направление F–G).

### Что уже есть

| Актив | Где |
|---|---|
| Компиляция `cs_5_0` | `ShaderResourceTraits.h:47-63` (`:54`) |
| Пул CS-шейдеров | `ResourceManager.h:39-49` |
| UAV-таргеты | `r4_rendertarget.cpp:287-292` |
| **Нормали** | `rt_Position.xy` — закодированы, см. `common_iostructs.h:287-293` |
| **Gloss → roughness** | `rt_Color.a` |
| **Material ID** | `rt_Position.w` (закодирован с hemi) |
| Отладка в движке | `r4_imgui.cpp:75-81` — `DrawTexture` показывает `rt_Color`, `rt_Position`, `rt_heat`, `rt_Generic_1/2`, `rt_Bloom_1` |
| Тайминг-инструменты | Tracy с `PIX_EVENT` |

### Чего ещё нет

- Ни одного `.cs`-файла (блокер; снимается этапом B).
- Metallic/emissive в 4 MRT.
- Hi-Z пирамиды.
- Равномерного доступа к треугольникам.
- Денойзера.

### Подэтапы

| # | Подэтап | Содержание | Видимый результат |
|---|---|---|---|
| D0 | Compute-гейт | Минимальный `.cs` + UAV (можно использовать результат B2.0) | Работающий `Dispatch` и запись результата |
| D1 | Hi-Z | Построить и визуализировать mip-пирамиду глубины; выбрать доступный для compute формат и преобразование depth | Корректные mip-уровни в ImGui |
| D2 | Screen-space tracing | Проверить декодирование normal/depth, reconstruction позиции, DDA/Hi-Z и критерии hit/miss | Отладочная маска попаданий, предсказуемые экранные ограничения |
| D3 | SSGI lighting | Применить screen-space hit к освещению, учитывать emissive отдельным входом при необходимости | Измеримый непрямой свет без явных GPU-ошибок |
| D4 | Temporal/filter | Reprojection по motion vectors, rejection, spatial denoise, camera-cut reset | Стабильность в движении, контролируемый ghosting |
| D5 | Интеграция | Добавить независимый runtime-флаг, debug modes, профилирование и возврат к исходному освещению | Toggle в консоли без порчи baseline |
| D6 (опц.) | Off-screen geometry | Отдельно оценить программную структуру геометрии (BVH/SDF/voxel) | **Отдельное решение:** это уже не обычная Hi-Z SSGI, не делать без замеров |

**Первый шаг:** найти используемые шейдерами функции распаковки G-buffer,
переиспользовать их в compute-проходе, сверить преобразования координат
и `rt_Position.xy/.z/.w`. Наличие закодированной normal **не означает**,
что весь вход для GI уже подготовлен.

### Критерий приёмки

Для D0–D2: воспроизводимая маска попаданий на нескольких сценах,
сопоставление с depth и нормалями, известные ограничения на краях экрана.
Для D3–D5: видимое улучшение непрямого освещения без заметного ghosting,
управляемая стоимость в GPU ms и без регрессии исходного DX11 при выключенном
эффекте. Любой шаг может завершиться решением **не продолжать**.

### Риски

| Риск | Оценка |
|---|---|
| Hi-Z требует корректного доступа к глубине и форматов compute/UAV | Средняя |
| Screen-space не видит невидимую геометрию | Высокая, алгоритмический предел |
| Off-screen BVH/гриды (D6) — отдельный большой проект | Высокая |
| Temporal/reprojection, leakage/ghosting | Высокая |
| Reconstruction позиции/нормали и coordinate spaces | Средняя |

### Рекомендация

Начинать только с D0–D2. Если Hi-Z + DDA не покажут полезного качества и
приемлемого GPU time — остановиться. Для достижения DXR **не требуется**
завершать D3–D6. Часть screen-space наработок пригодится позднее, но
программный BVH не является обязательной ступенью перед BLAS/TLAS.

---

## Этап E — Гигиена репозитория

**По договорённости — только диагностика, без правок.**

| Пункт | Файл | Что предложить |
|---|---|---|
| Закрепить коммиты | `Update_Components.cmd` | Заменить 12 веток на SHA |
| Проверить `--recurse-submodules` на чистом CI | `Update_Components.cmd:26` | **B1 уже выполнен локально**; проверить воспроизводимость |
| Условный `dbghelp.dll` | `XR_3DA.vcxproj:395-397` | `IgnoreExitCode="true"` или `Condition` на `Exists(...)` |
| `ReleaseTracyProfiler` как настоящая конфигурация | `Engine.sln` | Добавить в SolutionConfigurationPlatforms |
| Поправить устаревший комментарий | `build_config_defines.h:63-64` | Сказать 128, а не 768 |
| Убрать мёртвый код | `xrRender/*`, `xrPhysics.cpp`, `lua_studio.cpp`, `PHSynchronize.cpp` | см. §B |
| Защитить `Game/` | `.gitignore` | Добавить `Game/Resources_CoP_1.6.02/bin_x64/` |
| Проверить DirectPlay 8 на поддерживаемых Windows | `xrNetServer` / запуск CoP | Документировать runtime-требования; **не копировать системные DLL вслепую** |
| dependabot на зависимости | `.github/dependabot.yml` | изучить ограничения для сторонних git clone |
| Исправить пути `Configs/`/`Scripts/` в документации | `docs/*`, `Game/` | сверить с реальным деревом: `gamedata/scripts` |

---

## Этап F — Нативный DX12 (игровой raster-путь реализован частично; полный F не принят)

**Цель:** запустить CoP с настоящим D3D12-backend и сохранить рабочий DX11.
**Приоритет:** стратегический для DXR · **Риск:** высокий · **Оценка срока:**
только после F0–F2, без обещания «готово за N месяцев».

**Важное архитектурное наблюдение:** `xrRender_R4` собирает файлы из
`xrRenderPC_R4`, `xrRender` и `xrRenderDX10` **в одну статическую библиотеку**;
`RImplementation`, `HW`, `CBackend` и ресурсные классы сильно привязаны к D3D11.
`RenderFactory` — фабрика игровых/render-объектов, **не готовый RHI**.
Решение «новый `xrRender_R5`» принимать **после F0**, не заранее.

| Подэтап | Работа | Гейт / проверяемый результат |
|---|---|---|
| **F0 — аудит** | Карта зависимостей `CHW`, `CBackend`, `CResourceManager`, `CRT`, `CTexture`, `dx10StateManager`, `CRender`, `dxRenderDeviceRender`, оконного цикла и статической линковки. Инвентаризация HLSL, 64 RT, deferred/forward/HUD/particles, DX11 SDK-обёрток. | `docs/dx12-port-audit.md`: таблица классов, lifetime, владельцев и D3D11-вызовов; предлагаемая граница backend; сравнение альтернатив по риску. **Никаких переписываний.** |
| **F1 — проектирование** | Выбрать: отдельная build-конфигурация / временный DX12 harness / поэтапный API separation. Описать интерфейсы device, swapchain, command recording, shader & resources и правила совместного сосуществования. | ADR с явными правилами ABI, ownership, переключения/отката, статической линковки. DX11 baseline собирается без изменений поведения. |
| **F2 — DX12 bootstrap** | D3D12 device, DXGI swapchain, graphics queue, allocators/command list, frames-in-flight, fences, RTV/DSV/SRV/UAV descriptor heaps, resize, debug layer, DRED. | Независимый DX12-путь стабильно выполняет `Clear → Present`, корректно переживает resize/minimize, без validation errors. **Это ещё не игровой рендер.** |
| **F3 — ресурсы и геометрия** | Upload/default heaps, constant/vertex/index buffers, PSO, root signatures, descriptors, resource transitions/barriers, простые текстуры. Раздельно исследовать D3D11-legacy shader state и `D3DVERTEXELEMENT9`. | Текстурированный mesh из реального формата OGSR, depth test, camera movement, без leaks и GPU faults. |
| **F3.5 — multithreaded renderer foundation** | До массового переноса кадра: минимальные immutable render snapshots/draw packets, дизайн frame scheduling, per-worker/per-frame allocators и lifetime; небольшой тестовый parallel command recording path с последовательным fallback. Детали и гейты ниже. | Повторяемые тесты корректности на 1/2/4/8 workers, CPU/GPU timeline, p95/p99, sync overhead; нет data races, GPU errors, регрессий DX11. Сложную job system не внедрять без измерений. |
| **F4.0 — первый игровой DX12 кадр (ранний vertical slice)** | После F3.5.6A–C — ограниченная интеграция реальных ассетов и камеры CoP в игровой DX12-путь, без ожидания полного F4. Сначала геометрия и depth, затем базовые текстуры/материалы и навигация. | Открывается реальная локация OGSR (целевая — Кордон, допустимая альтернатива — Припять) именно через DX12; есть видимые объекты, управляемая камера, depth и базовые текстуры; runtime/debug/GPU validation и DX11 fallback проверены. Не объявлять весь F4 завершённым. |
| **F4 — игровой кадр** | Перенос/de-risk основных проходов: sky, G-buffer, CSM/sun, dynamic lights, прозрачность, HUD/оружие, particles, postprocessing. Сохранение нормалей `rt_Position.xy`, gloss `rt_Color.a`, motion vectors, view depth/material ID. | Одинаковая тестовая локация реально загружается и рендерится на DX12 и DX11. Скриншоты ключевых буферов и визуальный diff. |
| **F5 — temporal и совместимость** | DX12-обёртки для выбранных DLSS/FSR, jitter, history reset, upscale input/output, прицел 3DSS, ImGui, Tracy/PIX/RenderDoc, HDR/ReShade там, где поддерживается. | DLSS/FSR fallback без device loss, нет ошибок resize/async lifetime и серьёзного ghosting. |
| **F6 — стабилизация** | Измеренная настройка/расширение прототипа parallel command recording из F3.5, memory budgeting/residency, CPU/GPU profiling, regression suite. | Без известных GPU validation errors, сравнение GPU ms/CPU ms/VRAM на нескольких сценах, контролируемый rollback DX11. |

### Актуальная матрица DX12 — экспериментальная ветка 2026-11-27

Основание: reviewed hardware A/B HEAD `58d921785e631c9676c3367f8cb717d19fceb224`, loading fix `97b5194397e375e0b61ccce9a306df69127c814c`, [hardware performance review](dx12-f43-hardware-performance-review.md), [initial failure review](dx12-f43-first-hardware-failure.md) and [preflight review](dx12-f43-hardware-preflight-review.md). Scoped technical/hardware PASS WITH NOTES. No independent Windows execution.

| Этап | Состояние | Доказательства и оставшиеся гейты |
|---|---|---|
| F0/F1 | ACCEPTED (исторически) | [Аудит](dx12-port-audit.md), [ADR](dx12-architecture-adr.md), актуальное [правило модульности](dx12-modular-production-adr.md). |
| F2/F3 | Standalone foundation implemented / historical PASS | [Bootstrap](dx12-f2-bootstrap.md), [first frame](dx12-f2-first-frame.md), [real asset](dx12-f3-6a-xray-asset-bridge.md). Не полный игровой backend. |
| F3.5 / native GR | Source integrated; historical CPU/WARP/runtime evidence | [GR architecture](dx12-f3-5-architecture-adr.md), [MT validation](dx12-f43-mt-native-validation.md), [CSM GR runtime](dx12-f43-csm-gr-runtime.md). Owner capture + immutable snapshots, serial/parallel/verify, ordered legacy/multi/parallel recording. Полный scene scaling, MT6 и актуальные тесты открыты. |
| F4.0 | Game vertical slice implemented; historical runtime evidence | [Vertical slice](dx12-f40-b-gameplay-vertical-slice.md), [M23 report](dx12-j2b-m23-four-visual.md). Старые J2B M2/M3/J3 HOLD относятся к историческому контролю prypiat, не к наличию GPU draw/GR в экспериментальной ветке. Не объявлять независимую production acceptance M2/M3/J3 без её отдельного evidence. |
| F4.1 | Static level rendering implemented; historical runtime PASS as reported | [F4.1 report](dx12-f41-implementation-report.md). Jupiter: 20 880 visual records, 10 514 drawable objects, 341 textures, historical Debug/GBV PASS. Не все material/LOD/vegetation families и уровни подтверждены. |
| F4.2 | Game rigid visuals/details implemented in part; historical runtime evidence | [F4.2 report](dx12-f42-game-owned-visuals-and-details.md). Jupiter/Zaton, rigid pose, details instancing, resize/reload and simulated RemoveDevice; weighted skinning, wind, blended/distortion, real TDR and full parity remain open. |
| F4.3 | IN PROGRESS | CSM/local lights, GR and shadow pages; details below. |
| F4.4 | IN PROGRESS | CPU capture, draw plan and DDS eligibility; no native particle draws yet. |
| F4.5 | IN PROGRESS | UI command core/overlay seam; native producers and HUD rendering not integrated. |
| F4-PBR | PLANNED / full implementation not verified | Legacy/Enhanced material contract; audit existing material shading before expanding. |
| F5/F6 | PLANNED / NOT ACCEPTED | HDR/temporal/motion vectors/upscaling, profiling, residency, lifecycle and runtime parity. |
| G0–G5 | PLANNED / NOT ACCEPTED | Hardware DXR capabilities → baseline BLAS/TLAS → ray pass → RT shadows → dynamic/material support → optional reflections/GI; no mandatory PBR conversion. Research G0–G2 may be independent of full F. |

### F4.3 — Lighting, CSM, Adaptive Local Shadows (current work)

| Work package | Status on reviewed source / evidence | Next gate |
|---|---|---|
| CSM/GR baseline | Historical WARP PASS and real Jupiter parallel recording on `1b2b545f30dafe6f3d774ed9d021dbd355c8be2a`; [runtime report](dx12-f43-csm-gr-runtime.md) | Historical game run: 14 lists/12 views/3 participants, forced close after 70s; no GPU timestamps/runtime GBV or clean shutdown confirmation. Checkerboard root-cause/visual fix not accepted. |
| R2-C sampling hardening | `6c4fe804`: CPU reference и шесть GPU mutations; Windows baseline подтвердил 6/6 targeted mutations на `db33bbee` | [Hardening](dx12-f43-csm-r2-sampling-hardening.md); [baseline evidence](dx12-f43-windows-baseline-review.md). Production pipeline/hardware visual acceptance отдельно. |
| Legacy local banked shadows | `a438fb2c`: source implemented, historical CPU allocator PASS | [Banked path](dx12-f43-lsa-banked-shadows.md); hardware/runtime validation after ABI changes. |
| P0-A paired box PCF | `cd8ee6a4`: CPU 240 000 checks PASS; WARP readback modes 1–8 присутствуют в финальном логе | GPU timing/hardware visual parity pending; mode 8 добавлен, preserve modes 1–7. |
| P0-B1 | `19e5d9b7`: logical policy, 2048 synthetic candidates CPU PASS | Real demand, global budget and physical allocation integration. |
| P0-B2a | `8137ef36`: CPU frame-slot placement PASS, MSVC regression PASS | Complete groups, stable ranges and actual whole-page accounting; native runtime pending. |
| P0-B2b | `ded6a3b7`: physical D3D12 page owner source implemented; WARP resource fixture PASS at `db33bbee` | Not wired to native frame; fixture verifies allocation/DSV readback/SRV copy/fenced reuse, not multi-page shader sampling. |
| P0-B3a | `71f14be5`: t13/t14 growable structured uploads, FrameCB stride 768; MSVC/FXC/WARP baseline PASS | Production game/hardware validation pending. |
| P0-B3b | `33b4a994`: remove top-16 / candidate mask for supported world point/spot lights; 8192 synthetic capture records CPU PASS | Native spatial capture/high-density scene pending; legacy shadow bank limits remain. |
| P0-B3c1 | `2b04d361`: 80-byte projection records; CPU address test and updated WARP baseline PASS | Current single bound physical page 0; multi-page descriptor sampling/runtime pending. |
| P0-B3c2 | `ab701796`: source integrated + targeted Windows/WARP PASS WITH NOTES; two closure checks PASS at `ac987a8b` | t15, SM5.1 nonuniform index, 3/3 prior mutations, native Signal/cancel. Banked SM5.0/5.1 parity and real gated draws across disjoint ranges verified; production hardware acceptance and descriptor capacity/budget policy remain open. |
| P0-B3d | `ac987a8b`: source integrated + CPU/WARP PASS WITH NOTES | 48 local views CPU; 12 legacy/multi/parallel and 42 serial multi/parallel WARP; dynamic per-slot list pool/timing IDs, actual depth, rollback/reuse. No mixed CSM+adaptive local frame or real game caster draw verified. |
| Adaptive native runtime | `f0ff2894` + `3cdad61f`: opt-in source/CPU/WARP and actual hardware path PASS WITH NOTES | Jupiter non-GBV 108 sampled adaptive presents, fallback none; initial 143 local views/26 pages, 28 shadowed lights. Scoped owner visual report, full visual/lifecycle/device loss pending. |
| Hardware Preflight / Gameplay | Loading recovered; GBV and A/B PASS WITH NOTES | [Hardware review](dx12-f43-hardware-performance-review.md): 420 matched frame samples each, 418 GPU; median 11.390/14.569 ms; local GPU 0.207/1.677 ms. Keep banked default. |
| Local shadow content cache | NEXT | Per-slot physical-resource generation, stable light/projection/face and exact caster input validity; dirty passes only, retain all valid sampling mappings; commit on Signal, cancel/quarantine and no extra waits. |
| Clustered Lighting | PLANNED | Conservative overlap, variable-length lists, no silent per-cluster truncation; compare against brute-force reference and measure dense scenes. |
| P1 / DXR shadows | PLANNED | Caster visibility/LOD/invalidation and safe caching; optional DXR visibility without double shadowing. |

Authoritative implementation details and Microsoft API references: [Hybrid Shadow Evolution](dx12-f43-hybrid-shadow-evolution.md). Current legacy physical caps: 3 banks / 24 local layers / 9 shadowed local sources / 28 total views, 32-bit timing mask; dynamic light capture does not remove these. Unmapped local shadows may leak by default; `-SuppressUnmappedLocalLights` is a diagnostic A/B, not the final pressure policy. Shading still loops over all admitted lights per pixel. Do not claim improved FPS or complete adaptive shadows before measurement.

### F4.4 — Native particles (current work)

| Work package | Status and next gate |
|---|---|
| A1 — original quad capture | `9ce6ab9f`: owned snapshot and GR CPU packet preparation, portable CPU PASS; actual R4 producer/Windows diagnostic runtime pending. Active-system inventory is not visible/submitted parity. [Capture](dx12-f44-a1-particle-capture.md). |
| A2a — draw plan | `790142d6`: original six blend contracts and batch planning, CPU PASS; no GPU rendering. [Draw plan](dx12-f44-a2a-particle-draw-plan.md). |
| A2b.1 — material inventory | `42e44166`, `36fd6a46`: source metadata and sequential DDS eligibility, remove 128-texture / aggregate 32 MiB quotas. Synthetic 1024 unique textures CPU PASS; not actual DDS readback or GPU cache. [Materials](dx12-f44-a2b1-particle-materials.md). |
| A2b.2 — GPU material/cache | **SCOPED TECHNICAL PASS WITH NOTES**, local e9492a43a / 61b7ed457 / 76262270c + A2b.2a fad063ee9, 01.12.2026. Six classic GPU blend contracts, shared DDS registry/upload, `-Particles`, SET depth-writing before water copy, transparent after water in A2a order. WARP/RTX selected readback/lifetime evidence accepted. Gameplay and full R4 pass parity remain NOT RUN. |
| A2b.2a — independent review corrections | **SCOPED INDEPENDENT PASS WITH NOTES:** M1 binding restoration, M2 retryable pressure, M3 live SRV version, L1 recorded/submitted telemetry; corrective source / targeted MSVC/GPU evidence / native link accepted. See latest checkpoint above. |
| Production capture / rendering | PLANNED: remove total scene caps through checked growable storage; audit non-ps_active/attached effects, simulation cadence, original ordering, visibility, soft particles, fog/HDR, distortion and HUD. Real campfire/smoke/anomaly/combat and R4 parity; zero eligible quads is not rendering PASS. |

Remaining caps: A1 32 768 quads, 1024 emitters, 4096 visuals and VFS 16 MiB per DDS; 4096 quads per batch is granularity, not a scene-wide limit. MSVC CPU regression for A1/A2 PASS; scoped GPU fixture rendering (including real DDS bytes through a deterministic VFS boundary) now accepted. Actual in-game capture/rendering, complete R4 sorting and visibility, deferred SET, soft depth/fog/MRT/distortion/HUD and particle shadow variants remain unqualified. No zero-eligible-quads gameplay PASS.

### F4.5 — Native HUD/UI (current work)

| Work package | Status and next gate |
|---|---|
| Architecture | `6ade4372`: three domains (screen UI, depth-aware item UI, HUD 3D), original XML/LTX/Lua/input, screen UI after upscale, future HUDless Color/UI alpha. [ADR](dx12-f45-hud-ui-architecture.md). |
| A — command core | `17aeb652`: ordered owned UI commands, material identity, overlay seam and extracted menu render-only section; CPU test 100 003 draws / 600 019 vertices PASS as reported. [Command core](dx12-f45-a-ui-command-core.md). Overlay seam not invoked by game runtime. |
| A — native producers/backend | NEXT for F4.5: original IUIRender/font producers, real material registry/PSOs/uploads and draw recording; no-level startup/loading/menu, HUD2D, inventory/PDA/console/dialogs/input/resize. Remove forced startup menu close only with replacement flow. |
| B — HUD3D | PLANNED: real hands/weapon/attachments, skinning, HUD FOV/depth/motion vectors, lighting, muzzle effects. `3d7b8041`: required IX-Ray-inspired HUD Contact Shadows, no dependency on DXR. |
| C — optics/detectors/video | PLANNED: scope depth, depth-aware item UI, dynamic textures and composition. |
| D — acceptance | PLANNED: interactive native UI in all application states, original asset compatibility, R4 parity, hardware/GBV, lifecycle/performance. |

MSVC UI command core CPU regression PASS in Windows baseline; native UI rendering, menu regression and GPU UI validation remain NOT RUN. Preserve separate screen and world/HUD depth domains; validate actual R4 order and future temporal/upscale contracts.

### Технический долг и архитектурные зависимости F

| Item | Current condition | Planned treatment |
|---|---|---|
| Bridge / StaticScene | 4444 / 5653 lines at source baseline; mixed responsibilities | Incremental feature-oriented extraction under [Modular ADR](dx12-modular-production-adr.md), start B3c2. No file-length quota or blanket rewrite. |
| Descriptor heap / texture registry | B3c2 shared material heap tail ranges grow within actual capacity; scene still attempts Tier-2 maximum heap and retains `kMaxTextures=16384` / 16 MiB DDS cap | Budget-aware capacity sizing/versioning, telemetry and shared CPU descriptor sources in future registry work; no competing heap. Do not confuse range growth with heap reallocation or full global budgeting. |
| Shadow views and timings | Adaptive path uses dynamic unified CSM/local schedule and per-slot shadow timestamp heap; banked retains fixed topology | Real scene/hardware timing, retained pool high-water memory, safe trimming and measured batching; no scene quotas. |
| Particle snapshots | Fixed diagnostic total counts | Dynamic checked allocation/backpressure; maintain original batch semantics. |
| HUD and no-level frames | Bridge requires loaded level, native path skips R4 render callbacks and forces startup menu closed | F4.5-A native frame modes and render-only producers; preserve game logic and DX11. |
| Geometry/materials | Partial skinning, vegetation, transparency and legacy material coverage | Feature-specific modules and evidence; retain legacy compatibility, optional PBR. |
| Memory and lifetime | Cross-slot coordinator with actual page cost, peak/final distinction, configurable shared page-byte cap and DXGI reserve; priority-aware packing | Validate actual hardware observations, retained banked resources, driver usage lag, equal-half slot policy and pressure transitions; high-water pools and whole-renderer memory ownership remain technical debt. Device-loss evidence pending. |

### Windows Baseline Validation — пройденный технический гейт (PASS WITH NOTES)

1. Sync the experimental branch with ordinary fast-forward and record exact tested SHA/tree, working-tree state, build properties and binary hashes; protect other worktrees and prypiat.
2. Clean Release x64 feature-on and feature-off with actual MSVC/SDK; verify native bridge/camera flags, shader compilation and R4 compatibility. Record compiler/SDK and commands.
3. Execute current [combined runner](../tools/dx12/test-f43-csm.ps1): CSM math/reference, local allocator/capture, paired PCF, adaptive policy/pages/addresses, particle packets/draw/materials, UI commands, physical page resource WARP and CSM WARP. Check actual runner options and all exit codes. Use Debug Layer/GBV and full InfoQueue with discarded/hidden counts; no false PASS via filtering.
4. Preserve exact current ABI reflection, all eight current filter modes where applicable, six real HLSL mutation cases (actual execution and intended mismatch), all readback pixels, legacy/multi/parallel parity, GR accepted/completed and observed error handling. Check current fixture expected counters rather than hard-code historical 7/7 or 8/8 without source audit.
5. If tests fail, fix minimal root cause, preserve assertions and independent oracle, rerun affected and regression tests. Publish logs and evidence; no new feature work on an unexplained build/GPU correctness failure. No game launch until separately agreed; hardware/game runtime remains a distinct gate.
6. After baseline: B3c2 → B3d → adaptive runtime → hardware and game A/B (Jupiter, dense lights, resize/reload/shutdown, Debug/GBV separately from profiling). Capture actual GPU timings, CPU frametimes, memory budget/usage and visual parity; no claim of performance from CPU fixture or theoretical sample count.

**Current verdict:** Technical baseline and hardware A/B PASS WITH NOTES; initial load failure resolved. [Hardware performance review](dx12-f43-hardware-performance-review.md). Next conservative shadow content caching and measured optimization. Full visual/lifecycle/device-loss acceptance and default switch remain separate.

### Исторические статусы F — снимок 2026-11-06 (prypiat)

Следующая таблица и ранние J1/J2/J3 гейты оставлены для provenance и истории. Для экспериментальной ветки действует текущая матрица выше, а не прежние HOLD/PLANNED. Решения о production merge остаются отдельными. 

**Исторический статус подэтапов F — 2026-11-06** (ветка `prypiat`; сверка по
исходникам, отдельным независимым review и Git-коммитам до `1c2b5752`;
VFS Readiness R2 — внешний evidence-пакет, а не production-изменение):

| Подэтап | Актуальный статус | Подтверждение и оставшиеся ограничения |
|---|---|---|
| **F0 — аудит** | ✅ PASS | `docs/dx12-port-audit.md`; исходный этап завершён. |
| **F1 — проектирование** | ✅ PASS | `docs/dx12-architecture-adr.md`; DX12 architecture ADR принят. |
| **F2 — bootstrap** | ✅ PASS для standalone | DX12 device/queue/fence, Debug Layer, GBV/DRED, resize/shutdown и smoke CI; исторические аппаратные результаты приведены в `docs/dx12-f2-first-frame.md`. Это **не** игровой renderer; реальный TDR NOT TESTED. |
| **F3 — GPU-ресурсы и геометрия** | ✅ Реализовано в standalone; **не** игровой renderer | DX12 GPU geometry/registry, CB, indexed draw, F3.6A OGF/DDS asset bridge и реальные X-Ray ресурсы; результаты standalone Smoke и J1.1. Массовый игровой traversal и текстурный кадр ещё не приняты. |
| **F3.5 — многопоточная основа** | ✅ Standalone foundation реализована | GR Job System на enkiTS, CPU preparation, immutable snapshots/packets, parallel D3D12 command-list recording и serial fallback. **В игровом GameDx12Bridge GR workers ещё не используются**; подключение запланировано на F4.0-J2/J3. Standalone perf ≠ игровой FPS. |
| **F3.5.6C — material/PSO** | ◻ Отдельный PASS не подтверждён | Перед полным F4 проверить исходный material/PSO contract либо формально принять достаточный минимальный эквивалент. |
| **F4.0-G1B — in-process bridge** | ✅ Source-only PASS, в Git | `bb62c00ac`: opt-in DX12 bridge, служебный single-list submit, без игрового Draw; full device lifetime diagnostics остаётся UNVERIFIED. |
| **F4.0-J1.1 — real-asset GPU Draw** | ✅ Независимый standalone GPU PASS, в Git | `a1c751274`: Visual 9 и 315 из настоящих `level` + `level.geom`, fence/readback/PNG и GBV; используется изолированный GPU adapter и тестовая камера, **не** игровой Draw. |
| **F4.0-J1.2A — игровой geometry adapter** | ✅ Source-only + owner-side lifetime PASS, в Git | `c4a95c39`: VFS/geometry, world constants, lifecycle/epoch и quarantine, feature-off/on Release x64 PASS. Использованы cached sibling libraries: clean `Engine.sln`/Debug x64 NOT TESTED; полноценный игровой runtime не запускался. |
| **F4.0-J1.2B — первый in-game Draw** | ✅ **Source-only PASS, в Git; in-game Draw BLOCKED** | `3a9b7c926`: реальный DX12 RTV RGBA8, D32 depth/DSV, barriers, clear, viewport, owner submit/fence/readback, WIC PNG; fence/device identity, COM lifetime и command-list recovery независимо приняты. На момент source-only milestone отсутствовал полный payload; Asset Recovery R3 (2026-11-06) подтвердил его VFS/CPU-совместимость. **IN-GAME DRAW всё ещё BLOCKED:** не проверены OGSR game-level boot, подтверждённый runtime caller/visual placement и GPU readback. R4 Present, G1-M parity и игровой level lifecycle NOT TESTED. |
| **F4.0-J1.2B — VFS Readiness R2** | ✅ **Evidence-only PASS (2026-11-06)** | Исправлен вызов `CLocatorAPI::exist` через alias/resolved path; в проверенной CoP-конфигурации положительный/отрицательный контроли и `file_list` согласуются, но полноценный игровой payload отсутствует. Нового in-game GPU Draw, production diff и тестов на других установках нет; см. детальный gate ниже. |
| **F4.0-J1 — Asset Recovery R3** | ✅ **PASS (VFS + CPU-only compatibility); runtime gate PENDING** | Новая проверка оригинальной CoP: 41 архив, `level`/`level.geom[x]`/`level.ltx`/`level.cform`/`level.ai`/`level.game`/`level.spawn`/`level.hom` доступны из VFS; `XRLC_version=14`, `CFORM=4`, sector-root linked hierarchy и `ReadVisual` прошли на Jupiter leaf 275, Zaton 405, Pripyat 1002. Настоящий OGSR level boot и GPU readback **NOT TESTED**; J1 Draw не принят. |
| **F4.0-J1 — First In-Game Draw R1 / runtime blocker** | 🔴 **BLOCKED (2026-11-06)** | Feature-off/on baseline Release x64 builds PASS по логам; изолированный Zaton runtime загрузил level resources, но скриптовое исключение в `bind_stalker.script:125`/`set_callback` остановило game boot до `bReady`. Отсутствующий в C++ enum/Lua export `callback.actor_before_death` подтверждён; полный источник/совместимость gamedata не подтверждены. Caller откатан, GPU Draw NOT TESTED; детальный гейт ниже. |
| **F4.0-J1 — Runtime Compatibility R2** | ✅ **DX11/R4 runtime PASS with notes** | Изолированный runtime Zaton UI New Game, Jupiter save load, level reload и реальный first-person HUD; Lua active callbacks 19/19 по evidence, 9 loose scripts/21 configs и оригинальные CoP archive scripts. feature-off clean baseline rebuild PASS; feature-on clean/runtime в R2 NOT TESTED; clean shutdown NOT CONFIRMED; DX12 first GPU Draw NOT TESTED. |
| **F4.0-J1 — First In-Game DX12 Readback R2** | ✅ **GPU evidence PASS / source review PENDING (2026-11-06)** | Внутри OGSR успешно выполнен настоящий GPU Draw статического visual 9 Jupiter (545 verts/1314 indices) с игровым VP, owner fence=3, RTV/DSV и PNG readback; 10 623 non-clear pixels независимо проверены. Код только локальный, 3 production files +282/-5; до Git нужны небольшие поправки и независимый Codex review. |
| **F4.0-J1 — Diagnostic Hardening R2A** | 🔴 **Codex REQUEST CHANGES (P2); GPU evidence PASS (2026-11-07)** | Техлид audit PASS WITH NOTES и ранее пройденные Jupiter Draw/readback, pixel oracle, GBV не аннулируются. Codex доказал source-баг: `OnDeviceReset()` увеличивает bridge и geometry epoch, но не обновляет `diagnosticLevelEpoch`; до первого Draw после reset identity mismatch сохраняется. R2A production patch HOLD, следующий R2B reset-recovery fix + повторный review. |
| **F4.0-J1 — Reset Recovery R2B / production integration** | ✅ **source integrated + post-merge GPU ACCEPTED WITH NOTES (2026-11-08)** | MSVC Release x64 feature-off/on Rebuild and d3d12 imports 0/1, Zaton R4, Jupiter visual 9 1 Draw/fence3/nonclear 10 623 px; reset-before harness 7 430 px, reset-after no repeat, GBV PASS, R4 Present, teardown/shutdown. Fresh zero-coverage postmerge NOT TESTED (carried R2B). |
| **F4.0-J2A — CPU hierarchy/GR packet candidate** | 🔴 **REQUEST CHANGES; J3 HOLD (2026-11-08)** | Positive evidence: Jupiter sector129/root17431, 5 instances / 4 visible packets, stable EC3EAADD55DFCD6C, Serial=Parallel=Verify and 17/17 oracle PASS independently rebuilt. P2 independently reproduced: accepted depth79 despite max64. P3: duplicate empty-first OGF_CHILDREN_L accepted. CPU-only prototype not committed. |
| **F4.0-J2A R2 — hierarchy parser hardening** | 🔴 **Codex REQUEST CHANGES (2026-11-08); J2A/J3 HOLD** | Targeted parser fixes depth DAG / seenChildren and CPU oracle 26/26 remain valid, but full cumulative patch contains 3 independent P2: exponential DAG traversal without visit budget, sectors misidentified when chunks reordered, silent global 100 000 instance truncation causing wrong sector selection; 3 P3: duplicate dx12packetplan.cpp MSBuild (MSB8027/LNK4042), false-positive compressed fixture, VFS reader exception leak. J2A R3 required; no production commit. |
| **F4.0-J2A R3 — traversal/provenance/resource safety** | 🔴 **Codex REQUEST CHANGES (2026-11-09); J2A/J3 HOLD** | Earlier 6 R2 findings addressed and targeted CPU oracle 55/55 PASS, but full R3 independent review found **P2 false sector lookup through terminal MT_NORMAL children**, **P2 default maxInstances=8 cannot collect Jupiter evidence requiring ≥20** (run used 24), and **P3 incomplete accounting for index build + reverse search initial node**. J2A R4 fix and new negative/default-env tests required; no J2A source integration. |
| **F4.0-J2A R4 — lookup semantics/default capacity/budget accounting** | 🔴 **Independent Codex REQUEST CHANGES (2026-11-09), J2A/J3 HOLD** | R3's 2 P2 + 1 P3 targeted fixes and 72/72 CPU oracle remain confirmed. Full R4 review found **P2**: target visual9 exists in `selected` but `ReadVisual(9)` failure or invalid geometry identity is skipped; with >=2 other valid objects J2A returns PASS and snapshot lacks visual9. Codex reproduced both with unchanged R4 function using injected VFS/ReadVisual. Valid visual9 culled by frustum remains legitimate PASS. Narrow R5 fix + independent review required; no J2A source commit. |
| **F4.0-J2A R5 — Validated Target Survival** | 🔴 **Full independent Codex REQUEST CHANGES (2026-11-10), J2A/J3 HOLD** | Prior R4 target-survival P2 fixed, 72/72 hierarchy and 9/9 target fault-injection PASS. But blocking P3: a late packetIds.reserve/insert allocation failure after success metadata and PASS log leaves false PASS in logs and nonzero hash/counters despite returned false; independently injected bad_alloc confirms. Nonblocking P3: ParseVisuals duplicate ID scan is O(N²), 65536 visual parser-only fixture ~2.31s owner-thread. J2A R6 transactional-result and parser-scaling corrective gate required; no production commit. |
| **F4.0-J2A R6 — transactional result and parser scaling** | 🔴 **Full independent Codex REQUEST CHANGES (2026-11-10); J2A/J3 HOLD** | Prior R5 false-PASS and O(N²) parser P3 fixed; independent MSVC 72/72 hierarchy, 9/9 target, 6/6 transaction and R5/R6 parser scaling PASS. New **blocking P2**: persistent OOM can make `result.reason = error.what()` or `Msg` throw inside RunJ2A catch, escaping GameDx12J2A_Run and bridge frame caller; CPU fault injected two variants (`escaped=1`, no final FAIL). P3 double terminal `result=FAIL` (wrapper+bridge); P3 one-entry transient over-limit in `seenIds` and reverse reachable. R7 fail-closed corrections + Codex review required, no source commit. |
| **F4.0-J2A R7 — no-throw failure boundary / strict budgets** | 🟢 **PRODUCTION ACCEPTED WITH NOTES (2026-11-10), `prypiat` commit `b484f8d79`, opt-in CPU-only one-shot. J2B GPU/J3 HOLD** | G6 published exact 24 files (22 added/2 modified), GitHub SHA/tree/parent and 24 Git blob postimages independently verified. G7 post-push author 3 x64 Release Rebuilds (feature-off has no d3d12.dll import), hierarchy74/74, target9/9, transaction6/6, no-throw12/12, VFS5/5, guard5/5, GR10/10, ASan74/74, Jupiter default/limits/repeat and Zaton R4 PASS WITH NOTES; Tech Lead verified package SHA/CRC/130/130 manifest, binary SHA/imports, log invariants and both-on J1+J2A evidence (J1 one Draw, fence3/GBV PASS, readback PNG 10623 nonclear). **No independent Windows runtime replay by Tech Lead**; VFS OOM/live GR failure/pending reset/J1 pre-draw reset remain notes. **J2B-M0 design/source compatibility NEXT; GPU implementation & J3 HOLD.** |
| **F4.0-J2B-M0 — 4-real-Jupiter-asset CPU compatibility audit** | 🟢 **Codex PASS WITH NOTES / Tech Lead M0 CPU ACCEPTED WITH NOTES (2026-11-11), M1 feature-branch implementation authorized, mainline merge HOLD** | Author real Jupiter evidence 9 (545v/1314i), 105 (99v/312i), 106 (120v/192i), 107 (385v/876i), stride32 and bounds; Codex independently checked package 53/53 and code provenance, did not replay proprietary source assets. 3 test harness P3 must be fixed and fault-tested before trusting M1 gates. Owner approved iterative commits/push in dedicated feature branch; no unreviewed source push to `prypiat`. M2/M3 GPU and J3 HOLD. |
| **F4.0-J2B-M1 — immutable 4-visual CPU batch / loading-phase handoff** | 🟠 **IMPLEMENTATION AUTHORIZED ON GITHUB FEATURE BRANCH; incremental commits/push YES; `prypiat` merge HOLD (2026-11-11)** | Read latest `AGENTS.md`, source/GR contracts, create `feature/j2b-m1-cpu-asset-batch` from actual `origin/prypiat` with separate WIP protection. First close 3 M0 test harness P3 with negative exit/short-read/crypto-fail injection, then implement owner VFS immutable snapshot + transactionally publish exactly four CPU-only assets; source vs instance identity, bounded memory, correct GR accepted-job partial Submit/Wait drain, worker exception/late OOM/stale session/epoch tests. Full source/hash/build/real Jupiter evidence and independent Codex READ-ONLY review before separately approved non-squash merge. **No M2 GPU registry/resources/upload, no Draw, no J3.** |
| **F4.0-J2B PREP — Jupiter serial 4-visual offscreen architecture** | 📐 **Design ACCEPTED WITH NOTES (historical 2026-11-09); M0 CPU compatibility accepted 2026-11-11; GPU implementation NOT STARTED** | Original R5 prerequisite superseded by J2A R7 CPU-only source + postmerge production acceptance. M0 four actual visuals source/conversion author PASS, independent Codex PASS WITH NOTES (no live asset rerun). NEXT conditional M1 immutable owner snapshot + all-four transactional CPU batch with single GR pool; then separately reviewed bounded four-slot owner GPU registry/upload/fence (M2), four GPU Draw + per-visual contribution/occlusion oracle (M3), lifecycle hardening (M4). Each production milestone requires distinct owner authorization. DX11/R4 Present retained, J3 separate HOLD. |
| **F4 — полный игровой renderer** | ⬜ **НЕ ПРИНЯТ** | F4.0 не завершён: нужны настоящий игровой DX12 кадр, управляемая камера, depth/текстуры, затем основные raster-проходы и обязательные runtime/rollback проверки. |
| **F5 — temporal / upscaling DX12** | ◻ Не принят / впереди | Игровой DX12 temporal history, jitter, DLSS/FSR integration и history reset не подтверждены. |
| **F6 — стабилизация** | ◻ Не принят / впереди | Измерение реального игрового CPU/GPU frametime, memory residency и FPS; standalone profiling не является F6 PASS. |

**Историческая ближайшая работа после Asset Recovery R3 PASS (не текущая задача):** создать отдельный тестовый OGSR runtime без модификации оригинальной CoP, подтвердить штатную загрузку Jupiter и DX11/R4 baseline, затем выполнить строго opt-in **F4.0-J1 serial in-game DX12 Draw** для provenance `sector 0 → root 16926 → MT_NORMAL leaf 275` с настоящей игровой камерой, identity world, depth, owner submit/fence/readback и R4 Present. Это отдельный GPU gate, не следствие CPU PASS. Затем F4.0-J2/J3 — подключить существующий GR Job System к игровой CPU-подготовке и параллельной записи command lists. R4/DX11 сохраняется; ни F4.0, ни полный F4 пока не приняты.

### F3.2 — GR Job System: сначала только DX12 (решение 2026-10-18)

**Архитектурный статус:** GR Job System — самостоятельная библиотека уровня Engine Core
(`ogsr_engine/Layers/JobSystem/`), а не часть `xrRender_R5_DX12`. Backend — закреплённый
форк enkiTS (SHA `404a3bf8f855039dfff2052184d6308655286c07`); публичный
`gr/jobs/` API не зависит от enkiTS, DX11, DX12 и Win32. Принцип — один общий
планировщик CPU-задач и Work Stealing; размещение потоков оставлено Windows
(**OS Default**, без hard/soft CPU affinity в runtime). Количество workers
конфигурируется, а последовательный путь сохраняется для отката и измерений.

**Решение об области работ:** на текущем этапе **только собственный DX12 renderer /
standalone `xrDX12Smoke.exe`** становится потребителем GR Job System.
Физика, AI, анимация, streaming и фоновые задачи аудио **не интегрируются сейчас**:
позднее, после измерений DX12 и отдельного аудита зависимостей, в направлении H-PERF.
Специализированные realtime-потоки (особенно audio callback) не обязаны
использовать общий пул; запрещено блокировать realtime audio callback ожиданием job.

| Подэтап | Статус на 2026-10-18 по локальным отчётам, без независимого GPU runtime PASS | Следующий гейт |
|---|---|---|
| **F3.2A / A.1 — enkiTS bench + OS scheduler** | Отчёт: 10 раундов, 480 конфигураций; принято **OS Default**, хотя hard affinity дала локальный выигрыш в синтетике | Хранить raw timings; не выдавать синтетический speedup за FPS |
| **F3.2B / B.1 — GR Job System Foundation + Safety Review** | По отчёту агента: автономная библиотека и исправления noexcept destructor, move-assignment, lifetime; требуются проверки интегрируемой версии | Убедиться в корректном ownership, исключениях, shutdown и регрессионных тестах |
| **F3.2C Stage 1 — VS integration** | По отчёту Codex: `xrDX12Smoke → gr_job_system → enkiTS`, ReleaseDX12/x64 без ошибок/предупреждений; окно не запускалось; изменения локальные, не закоммичены | Воспроизводимая сборка из репозитория; не подключать `xrRender_R5_DX12` и другие игровые targets раньше отдельного этапа |
| **F3.2C.1 — ownership/lifecycle hardening** | Требует отдельной проверки: потенциальное освобождение опубликованной задачи при исключении из `tasks.push_back`, а также hook/drain/shutdown | Устранить подтверждённые дефекты, fault-injection и регрессионные тесты |
| **F3.2C.2 — DX12 Smoke CPU scene pipeline** | **PASS**, коммит `09ca02357`: 32/32 runtime, 857 CPU checks, depth readback, resize и GPU validation; ручной визуальный осмотр и race detector не выполнены | Выполнить ручную проверку окна перед полной визуальной приёмкой |
| **F3.3 — DX12 CPU render preparation** | **PASS**, коммиты `09ca02357` + `5b0e4bbcb` (F3.3.0 и F3.3.0a): immutable snapshot, prepared packets, Serial/Parallel/Verify, WM_TIMER fault handling; merge с `origin/prypiat` — `99c9d1a10` | F3.5.0 ADR принят → F3.5.1 |
| **F3.4 — DX12 parallel command recording** | Запланировано; согласовать с существующим разделом F3.5.3, не дублировать работу | Per-worker command lists/allocators, GPU fence lifetime, barriers, validation, profiling |
| **F3.5 — DX11 vs DX12 comparison / решение** | Запланировано; согласовать с существующим F3.5.4 (не переименовывать старый этап) | Одинаковые сцены и настройки, CPU/GPU timings, p50/p95/p99, frametime, 1% low; отделить различия backend от различий качества |

**F3.2C.2 — измерения в standalone Smoke (4 background workers + main, grain=64):**

| CPU-объектов | Serial, мс | Parallel, мс | Serial / Parallel |
|---:|---:|---:|---:|
| 256 | 0.024141 | 0.037532 | 0.64× (parallel медленнее) |
| 1024 | 0.114042 | 0.059029 | 1.93× |
| 4096 | 0.383540 | 0.136484 | 2.81× |
| 16384 | 1.301304 | 0.421946 | 3.08× |

Источник — локальный `docs/dx12-f3-2c2-runtime.md` (30 прогревочных и
200 измеряемых кадров; Serial/Parallel verification, 32 automated runs).
Числа измеряют **только CPU scene preparation** на RTX 5070 Laptop GPU,
не FPS и не реальный игровой scene renderer. Serial остаётся default.
F3.2C.2: runtime и автоматическая корректность по отчёту PASS; ручной осмотр
окна, интерактивный minimize/restore и специализированный race detector
остаются открытыми. Не заявлять завершения этих проверок.

**Следующий этап F3.3:** сначала аудит фактических CPU scene/render preparation
и их владельцев в `xrRender_R5_DX12`, анализ frame lifetime и точек
синхронизации; затем отдельный минимальный serial/parallel path с проверкой
эквивалентности. Не переносить синтетические объекты в игру как «готовый
рендерер», не менять DX11 и другие подсистемы; GPU command list recording
оставить на более поздний гейт F3.5.3.

**Последовательность:** закрыть корректность и lifecycle → подключить GR к
standalone DX12 Smoke → подготовка CPU сцены → реальные CPU-задачи DX12 →
параллельная запись D3D12 command lists только после отдельных GPU lifetime
инвариантов → сравнение с сохранённым DX11 baseline. DX11, gameplay, physics,
AI и audio сейчас не менять. Сборка **не равна** запуску или GPU validation PASS.

**Важно о нумерации:** существующий ниже F3.5 — общий архитектурный рубеж
Multithreaded Renderer Foundation до F4. Ссылки F3.3/F3.4/F3.5 в таблице выше
описывают предложенные рабочие итерации GR/DX12 внутри этого рубежа; они **не
отменяют и не перенумеровывают** F3.5.0–F3.5.4 и требуют синхронизации перед
обновлением основных milestones.

---

### F3.5 — Multithreaded Renderer Foundation: архитектура ДО массового переноса F4

**Мотивация:** D3D12 позволяет записывать независимые command lists с нескольких CPU threads, но это не делает устаревший frame loop X-Ray автоматически многопоточным. После F3 достаточно рабочего 3D-пути, чтобы проверить модель владения состоянием; откладывание этих границ до H-PERF создаёт риск переписывать F4. **F3.5 — архитектурный минимальный прототип, не обещание прироста FPS и не переписывание simulation scheduler.**

| Подэтап | Работа | Обязательный гейт |
|---|---|---|
| **F3.5.0 — architecture ADR + trace** | Карта main/render threads, кадра, точек синхронизации, потоков GPU и владельцев данных; выбрать границы immutable frame snapshot, draw packets, PSO/material handles, queue submission и fallback. Без предположения, что готовый X-Ray renderer thread-safe. | ✅ ADR принят: `docs/dx12-f3-5-architecture-adr.md` (frame N/N+1, потоковая модель, fencing/lifetime invariants, список опасных mutable pointers, синхронизация с TTAPI, render-owned `(id, generation)`). Реализация не начата. |
| **F3.5.1 — immutable snapshot** | На согласованной границе кадра после update собрать компактный read-only RenderSceneSnapshot (transform/bounds/material/resource references); без записи игровых сущностей из render workers. Owner и lifetime сохраняются до последнего потребителя, ограничить frames-in-flight и backpressure. | Snapshot непротиворечив; проверены изменения/удаления объектов и быстрое движение камеры без dangling references/data races. |
| **F3.5.2 — work decomposition** | Минимальная независимая подготовка visibility/culling, sort/draw packets из snapshot; фиксированный порядок там, где нужна прозрачность или зависимости; исключить global mutex per draw. Мелкие сцены допускают последовательный путь. | Детерминированная либо визуально эквивалентная сборка тестовой сцены в serial и worker режимах, без нарушения порядка проходов. |
| **F3.5.3 — D3D12 multi-list prototype** | Per-thread/per-frame command allocators & lists, per-frame descriptor/upload allocation и synchronization; reuse/reset лишь после завершения fence; command list ownership на одном worker во время записи, упорядоченный submission на direct queue. Ввести явные правила ресурсов/barriers (межлистовые зависимости согласуются при merge/submission). | Тестовые сцены без GPU validation, race, lifetime и barrier errors на 1/2/4/8 workers; resize/shutdown и быстрая смена сцены безопасны. |
| **F3.5.4 — profiling & decision** | Одинаковые сцены/разрешения/сборки; CPU frame time отдельно от GPU time, render-thread time, p50/p95/p99 frametime, количество draw calls, lock/contention, worker overhead и scaling 1/2/4/8. Проверить CPU-bound и GPU-bound сцены. | Таблица результатов, reproducible capture/коммит, выбор разумного default (включая serial), чёткое решение: какой parallel path переносить в F4, что оставить F6/H-PERF. |

**Обязательные инварианты:**

- Драйвер/GPU **не гарантируют** ускорения из-за большего числа workers: важны профиль CPU bottleneck и overhead. Переключатель на 1 worker / последовательный путь обязателен для сравнений и диагностики.
- В каждом записывающем потоке — собственный command allocator/list, независимое CPU-владение; GPU fence защищает **повторное использование allocators**, transient upload/descriptor и уничтожение объектов после завершения GPU. Graphics queue submit может оставаться сериализованным.
- Snapshot и draw packets **не являются** самостоятельной копией всего игрового мира; simulation/A-Life/physics не переносятся на workers в F3.5. Разделить lifetime игровых сущностей и стабильных render handles.
- Алгоритмы ресурсных переходов не должны допускать недетерминированные barriers при параллельной записи. Минимальный central pass/resource dependency tracker достаточен; полноценный render graph возможен лишь при подтверждённой необходимости.
- Гарантировать безопасную обработку отказов, остановку worker pool и shutdown, когда кадры ещё in-flight; минимизировать блокировки, но не заменять корректную синхронизацию lock-free оптимизациями по инерции.
- Сохранить существующий DX11 путь неизменным. Новая реализация не может объявляться PASS, пока не пройдены code-review, build, runtime/debug layer, GPU и performance гейты.
- Интеграция с World Streaming I/J в будущем должна передавать worker задачам подготовленные **resource/scene handles**, а не сырой mutable game state; F3.5 не включает реализацию I/J.

**Порядок:** F3 минимальная 3D геометрия/depth/materials → F3.5.0–F3.5.4 → перенос игрового кадра F4 с уже определёнными безопасными границами. При необходимости F4 может стартовать с serial recording поверх подготовленного интерфейса и включать рабочий parallel path постепенно. G0/G1 лабораторные исследования не обязаны ждать полного performance tuning F3.5; полноценная интеграция DXR в игру — после F4.

**Исторический статус на 2026-10-19 (заменён актуальной сверкой 2026-10-25 выше):** ✅ **F3.5.0 — ADR ПРИНЯТ** (`docs/dx12-f3-5-architecture-adr.md`), реализация не начата. ⏭ **F3.5.1 — NEXT / NOT STARTED**: это **representative snapshot prototype** (раздел 9 ADR), а не интеграция реальных игровых объектов — реальный обход сцены остаётся за F4. Пункт не подтверждает реализацию snapshot или multi-list renderer.

**Ограничения, сохраняемые без изменений:** ручной визуальный осмотр окна, интерактивный minimize/restore и специализированный race detector (TSan) **не выполнены**; отсутствие гонок не доказано. Синтетические замеры F3.2C.2 — не FPS и не игровой рендер.

### F4.0 — ранний вертикальный срез: первый игровой кадр на DX12 (исторический план)

**Новая приоритетная цель после принятия F3.5.6A–C:** как можно раньше
увидеть реальную локацию **S.T.A.L.K.E.R.: Call of Pripyat / OGSR**
в нашем нативном DX12-рендерере. F4.0 — промежуточный, строго ограниченный
гейт **до полного F4**, а не обещание завершённого движка или FPS-прироста.

**Порядок работ и проверяемые результаты:**

1. **F4.0-A — integration audit (READ-ONLY).** Проследить путь от игрового
   level loader, renderable/visual и камеры до R4 traversal и frame submit;
   составить карту форматов реальной геометрии/текстур, ownership, shader
   contracts и точек включения DX12. Решить, как подключить экспериментальный
   путь без подмены DX11 или копирования mutable игрового состояния в workers.
2. **F4.0-B — first real geometry frame.** В контексте запущенной игры
   загрузить и нарисовать на DX12 реальную статическую геометрию выбранного
   уровня OGSR, согласовать игровую камеру, World/View/Projection,
   depth test и базовый raster pass. На этом промежуточном гейте временный
   плоский цвет допустим, **но синтетическая сцена в xrDX12Smoke не считается
   игровым кадром**.
3. **F4.0-C — textured navigable preview.** Добавить минимально необходимый
   путь существующих OGSR текстур и материалов (включая документированную
   цветовую/sRGB-политику), базовый sampler/descriptor binding и управление
   камерой в уровне. Без обязательной конвертации всего набора игровых ассетов.
   Unsupported материалы временно показывать диагностически, а не выдавать
   за корректно отрендеренные.
4. **F4.0-D — evidence and rollback gate.** Проверить DX12 draw/dispatch
   действительно в игровом процессе (command captures / GPU markers),
   корректность геометрии, depth и текстур; записать скриншоты/контрольные
   точки, ошибки Debug Layer/GBV, resize/reload/shutdown, используемые
   ресурсы и список неподдерживаемых проходов. Сохранить рабочий DX11/R4
   и проверяемый переключатель/откат экспериментального DX12.

**Критерий F4.0 PASS:** игра загружает реальную локацию через существующий
игровой data path, камера движется, реальные mesh и базовые текстуры
отрисовываются **через D3D12**, depth работает, нет известных GPU
validation errors, DX11 baseline не сломан. Первый геометрический кадр
F4.0-B можно принимать как частичный milestone, но **не как весь F4.0**.

**Зависимости:** завершить и принять F3.5.6A (object transforms),
F3.5.6B (geometry handles/VB/IB), F3.5.6C (material/PSO state) либо
документировать минимальный эквивалент и причину отклонения. Не блокировать
F4.0 ожиданием полного F3.5.7/F3.5.8: нужный для preview минимальный
texture/SRV/sampler path входит в F4.0-C; развитую texture/material
совместимость вести отдельными этапами. Реальный integration audit может
выявить дополнительные обязательные зависимости, которые нужно явно
согласовать до кодирования.

**Вне F4.0:** sky/полное освещение/CSM, прозрачность, HUD/оружие,
particles, сложный postprocess, temporal upscalers, RT-тени/отражения/GI,
streaming, оптимизация FPS. Их перенос остаётся в полном F4/F5/F6/G.
До прохождения полноценных гейтов F4–F5 DX12 не выдавать пользователям
как штатный завершённый игровой режим.

**Состояние на 2026-10-30:** в `prypiat` после B3A закоммичены также
`F4.0-B3-B1` (offscreen replay игровой камеры) и `F4.0-B3-B2A`
(IPC/CPU receiver). Изолированный B3-B2B GPU consumer ожидает повторного
Codex review после P1–P4; отдельный Claude B1–B5 patch получил
`REQUEST CHANGES`. Ничего из этого не подтверждает завершение F4.0.

### F4.0-G1B / J1.1 — принятые промежуточные результаты

- **F4.0-G1B Round 2.4 (source-only): принят.** Коммит
  `bb62c00ac3109464ff1304d3cfa46c014b10bf63`,
  `feat(dx12): add experimental in-process game bridge`: 10
  production/build-файлов, 2254 insertions. Это source-only milestone:
  in-process bridge не является игровым DX12 renderer.
- **F4.0-J1.1 (standalone real-asset GPU Draw): принят независимым review.**
  Source-only коммит `a1c75127427bc05597adba0711f8092cad5de256` добавляет
  `dx12xraylevelasset.h/.cpp`. Visual 9 (545/1314/438) и Visual 315
  (90/333/111) отрисованы из strict `level` + `level.geom` через
  существующий GPU registry. Подтверждены fence 2, readback/PNG SHA-256,
  Debug Layer/GBV без ERROR/CORRUPTION и
  `GetDeviceRemovedReason() == S_OK`. Это isolated adapter с тестовой
  камерой, **не** игровой кадр.
- **F4.0-J1.2B (исторический статус на 2026-11-03): BLOCKED.** На тот момент полный совместимый Jupiter payload отсутствовал в проверяемой установке; требования к `level.graph`/`level.gct` ещё не были уточнены. **Asset Recovery R3 от 2026-11-06 заменяет этот результат:** core CoP level files обнаружены, `level.ai`/`level.game` доступны, совместимый sector leaf найден. Но реальный игровой `DrawIndexedInstanced` всё ещё не выполнен и J1 runtime остаётся BLOCKED.
- **R4 Present / G1-M parity: NOT TESTED.** F4.0 renderer не завершён;
  standalone GPU evidence не заменяет игровой runtime.

### F4.0-J1.2A Round 2 — статус 2026-11-03

- **F4.0-J1.2A Round 2 (source-only): принят.** Коммит
  `c4a95c39e3e994e21b6768985b1005612ae5ec71`,
  `feat(dx12): integrate Jupiter geometry with game bridge`: 6
  production/build-файлов. Закрыты P1 unknown completion/quarantine,
  visual ID 0, небезопасное Draw confirmation и epoch/generation reset.
  Независимый owner-side GPU lifetime/quarantine — PASS в проверенных
  сценариях, без аппаратного TDR. Feature-off / feature-on Release x64
  project builds — PASS (без / с импортом `d3d12.dll`); CPU adapter 17/17,
  strict reader 114/114, visual ID 0 — 14/14, lifecycle 27/27, bridge
  failure modes — 6/6. Использованы cached sibling libraries с
  неподтверждённой полной ABI/commit-совместимостью: clean `Engine.sln`
  и Debug x64 — NOT TESTED. Это source-only milestone, **не** игровой
  DX12 renderer.
- **F4.0-J1.2B Round 2 (source-only): принят.** Коммит
  `3a9b7c926be4a19e0a3ec579488e1a2d19ed7439`,
  `feat(dx12): add experimental in-game offscreen render pass`: 8
  production/build-файлов. Реализованы offscreen RTV `R8G8B8A8_UNORM`,
  D32 depth/DSV, barriers, clear, viewport, owner command submission,
  fence, readback и WIC PNG под feature guard. Независимо приняты fence/device
  identity, COM lifetime `SavePng`, command-list recovery и owner-side
  GPU quarantine; offscreen GPU clear/readback — PASS, feature-off/on
  Release x64 project builds — PASS. **IN-GAME DRAW остаётся BLOCKED:**
  на момент J1.2B source-only проверки отсутствовали полный Jupiter payload и подтверждённый visual placement/caller; R3 (2026-11-06) доказал доступность payload и CPU drawable leaf, но runtime caller/placement и реальный игровой readback ещё не проверены. R4 Present, G1-M parity
  и полный game level lifecycle — NOT TESTED. Это source-only milestone,
  **не** игровой DX12 renderer. Использованы cached sibling libraries:
  clean `Engine.sln` и Debug x64 — NOT TESTED.
- **J1.2B P3 ownership boundary.** При неизвестном GPU completion текущий
  Bridge обязан удерживать owner fence/device через process-lifetime
  quarantine. Захваченные внутри `GameDx12LevelGeometry` `ComPtr` сами по
  себе не гарантируют сохранение ресурсов после уничтожения geometry; для
  текущего Bridge это не production use-after-free, поскольку geometry
  находится в function-static `BridgeStateData`, а `QuarantineObjects()`
  отдельно удерживает fence/device. Любой новый caller обязан сохранять
  fence/device до подтверждённого completion либо до process exit; его
  ownership contract проверяется отдельно.
- **F4.0-J1.2B runtime — BLOCKED.** Следующий рубеж — полный совместимый
  игровой payload, реальный visual/sector ownership, игровая камера и первый
  настоящий indexed Draw с readback. Без этих компонентов in-game GPU PASS
  не заявляется.

### F4.0-J1.2B VFS Readiness R2 — evidence gate (2026-11-06; ACCEPTED)

- **Причина R2:** первоначальный диагностический probe ошибочно вызывал одноаргументный `CLocatorAPI::exist("$level$/level")`, не разрешая алиас. Старые результаты `MISS` были **TEST INVALID**. R2 применяет `FS.update_path(resolved, "$level$", name)`, `FS.exist("$level$", name)` и `FS.exist(resolved)` с проверкой согласованности.
- **Проверенный runtime:** production `CLocatorAPI` и реальный `fsgame.ltx` проверенной установки CoP, уровни `jupiter`, `zaton`, `pripyat`. Положительный контроль `level.puddles`: **HIT** (4038 / 3591 / 6680 байт соответственно, loose file); отрицательный контроль: **MISS**; `FS.file_list($level$)` — **ровно один файл на уровень**. Обязательные `level`, `level.ltx`, `level.geom[x]`, `level.cform`, graph/AI/HOM и игровые spawn/game/gct — **FILE NOT FOUND IN VFS**.
- **Архивы:** `ARCHIVE_COUNT 0` для проверенного корня установки (`gamedata.db*`/`.xdb`); проверка **не рекурсивная**. Другие установки, внешние архивы и восстановленный полный level payload — **NOT TESTED**; нельзя обобщать отсутствие архивов за пределы проверенной конфигурации. SoC `gamedata.db0..dbd` не использовать как замену CoP.
- **Независимая приёмка evidence:** `F4.0-First-InGame-Draw-Readiness-R2-All-Files.zip`: ZIP CRC 14 файлов PASS; `MANIFEST.sha256` 13/13 PASS; `SHA256SUMS.txt` 10/10 PASS; JSON-manifest 9/9 PASS. SHA-256 R2-отчёта `4C5D7A42057FA8C7A2CFAD7672AEA65E6AC872B2A8C18CF25EB2E6BFE0DF8039`, объединённого VFS-лога `81E74377ABD771F32492568F4D5242ED914B4613C1E4EDBBE420CBA1183B742C`. Отчёты — **evidence-only**; независимый повторный запуск Windows probe и игровой GPU test этим milestone не подтверждаются.
- **Подтверждено только исходниками:** `sector.root_id` может ссылаться на hierarchy, `FHierrarhyVisual::Load` поддерживает `OGF_CHILDREN_L` и `OGF_CHILDREN`, а `xraylevel12::ReadVisual` принимает только `MT_NORMAL`; static sector geometry использует authored world-space placement и identity world. `Device.mFullTransform` — игровой row-vector View × Projection с transpose на границе HLSL. Реальные root/leaf ID, положение во фрустуме и визуальная корректность **NOT TESTED** без уровня.
- **Следующий блокирующий gate (asset recovery):** восстановить/проверить официальные данные **Call of Pripyat** в используемой установке, повторить R2 VFS probe до **HIT** для всех обязательных level components; проверить совместимость `XRLC_version` и штатную загрузку уровня OGSR. Не создавать фиктивные файлы, не подмешивать SoC, не считать обнаружение файла успешным декодированием/загрузкой.
- **Промежуточное состояние (сообщение пользователя, 2026-11-06; UNVERIFIED):** оригинальная Call of Pripyat установлена отдельно от разрабатываемого OGSR-движка; экспериментальный engine в игровую папку не переносился. Предыдущий R2 probe уже использовал путь этой установки, поэтому его старый лог **не может** подтвердить состояние **после** новой установки. Следующий шаг — новый read-only запуск корректного VFS-probe из корня CoP, новые логи с отдельными SHA-256, контроль реальных архивов (не ограничиваться нерекурсивным `ARCHIVE_COUNT`), штатный запуск оригинальной игры и подтверждение совместимости payload перед любой интеграцией. До полученных новых доказательств asset gate — **PENDING / IN-GAME DRAW BLOCKED**. Путь локальной установки и игровые архивы в Git не публиковать.
- **После asset gate — J1 serial-first:** взять **реальный** `fsL_SECTORS → root_id → drawable MT_NORMAL leaf` (с проверкой формата children, границ, geometry container и provenance), игровую камеру и identity world, сделать **один opt-in owner-thread** `GameDx12Bridge_RenderOffscreenDiagnostic` с подтверждённым fence, depth, readback PNG, ненулевым покрытием пикселей и сохранённым R4 Present; отдельно проверить P3 quarantine/lifetime, Debug Layer/GBV и негативные сценарии. Только фактический in-game GPU readback допускает J1 PASS.
- **Текущий вердикт:** **VFS R2 PASS, F4.0-J1 IN-GAME DRAW BLOCKED.** Никаких новых production runtime изменений и доказанного игрового кадра. J2/J3 (GR game parallel prep/recording) остаются после J1, CLAS/PTLAS/PBR/DXR не задерживают J1.

### F4.0-J1 Asset Recovery R3 — восстановление CoP level payload (2026-11-06; ACCEPTED)

- **Вердикт:** **ASSET GATE PASS** для доступности CoP-ресурсов через production `CLocatorAPI` и ограниченной CPU-совместимости с `xraylevel12::ReadVisual`. Это **не** PASS игрового OGSR runtime, DX12 renderer или реального GPU Draw.
- **Проверенная оригинальная установка:** отдельная CoP 1.6.02; экспериментальный OGSR туда не копировался. Рекурсивно обнаружено **41 архивное хранилище**, в том числе `levels/levels.db0` и `levels/levels.db1`; core assets реально возвращаются VFS как архивные. Интерактивный запуск оригинальной игры **NOT TESTED**.
- **VFS контроллер:** правильные `FS.exist("$level$", name)`, `FS.update_path` и `FS.exist(resolved)`; положительный `level.puddles` HIT, отрицательный контроль MISS на всех трёх локациях. `FS.file_list($level$)`: Jupiter **114**, Zaton **75**, Pripyat **87** файлов. `level`, `level.ltx`, `level.geom`, `level.geomx`, `level.cform`, `level.ai`, `level.game`, `level.spawn`, `level.hom` — HIT. `level.graph` и `level.gct` — MISS, но не являются обязательными файлами проверенного CoP loader path; не считать это asset blocker.
- **CPU compatibility:** `XRLC_version=14` (expected 14), `CFORM=4` (expected 4), `fsL_VISUALS` и `fsL_SECTORS` присутствуют. Совместимый visual: **Jupiter sector 0 → root 16926 → linked hierarchy → MT_NORMAL leaf 275 (38 vertices, 111 indices, stride 32)**; Zaton sector 0 → root 16564 → leaf 405 (1132/2400/32); Pripyat sector 1 → root 15895 → leaf 1002 (16/42/32). Это реальные ID из level payload, а не синтетические тестовые mesh. Некоторые другие leaf отвергаются как `unsupported vertex declaration`: ограничения reader остаются.
- **Независимая проверка evidence ZIP:** `F4.0-J1-Asset-Recovery-R3-All-Files.zip`, **22 файла**, CRC PASS, `MANIFEST.sha256` **21/21 PASS**, `SHA256SUMS.txt` **19/19 PASS**, JSON manifest **18/18** совпадают по размеру и SHA-256. R3 report SHA-256 `9CA1FBAA0D66F184640C593214750F67D702C33BFE9F9E75C1614CA85F76BF9C`; VFS all log `AD1F66F3A3F124B6CAA627062BE8C362EC93F4557E8FB27FA904F11BDEFE47DF`; compatibility all log `B8A58D2F4F27A3387029B6867296F78274AFB0B86D5AF2D8322077380D5251B5`. Успех отражён в Windows logs и исходниках CPU probes; независимый повторный запуск Windows executable на другой машине **NOT TESTED**, build использовал cached sibling libraries (clean game build **NOT TESTED**).
- **Обязательный следующий runtime gate:** создать изолированную тестовую OGSR среду с легальными CoP ассетами/путями, без замены оригинальных файлов; подтвердить `fsgame.ltx`, обычную загрузку Jupiter в **OGSR R4/DX11**, `g_pGameLevel->bReady`, camera snapshot и совместимость native gameplay. Затем подготовить минимальный opt-in J1 serial-first caller: только **реальная игровая камера**, identity world для статической geometry, предварительно проверенная принадлежность `sector → root → leaf`; owner-thread, один draw, GPU fence, offscreen readback/PNG и ненулевое pixel coverage, проверка depth/GBV/device removal, R4 Present сохранён. Отдельный patch и независимый review до любых production commits.
- **Не менять статус преждевременно:** in-game `DrawIndexedInstanced`, full level lifecycle, GPU capture, R4 Present parity, resize/reload/shutdown, camera frustum и G1-M parity — **NOT TESTED**. F4.0-J1 `DRAW = BLOCKED/PENDING` до настоящего игрового GPU evidence. GR J2/J3, DXR/CLAS/PTLAS/PBR не являются условиями первого игрового Draw.

### F4.0-J1 First In-Game Draw R1 — engine/gamedata runtime blocker (2026-11-06; BLOCKED)

- **Вердикт evidence review:** корректный **BLOCKED**, **не J1 PASS**. `F4.0-J1-First-InGame-Draw-R1-All-Files.zip` — 24 ZIP entries, CRC PASS; `MANIFEST.sha256` 23/23 PASS, `SHA256SUMS.txt` 20/20 PASS. R1 report SHA-256 `46F1AD55459327FF1C9CEE84F6D6615DB46CBEEB66991F998C2AE404F476DCB9`, blocker report `6409F17B8E21B9C197643AE7453D790A5B3222EF07152F3D3CA8F8C845A17F98`, финальный runtime log `503FD614B186994E1446B591228EC8AD29BB01772449A29840D526CCD116E182`. Windows повторный запуск третьей стороной **NOT TESTED**.
- **Сборка:** feature-off и feature-on baseline Release x64 project build PASS по отчёту/логам, import `d3d12.dll` соответственно 0/1. Локально подготовленный one-shot DX12 runtime caller скомпилирован, но **откатан**; production source diff не заявлен и в удалённый `prypiat` не вошёл. Patch — отдельное evidence, не принятый runtime код. Clean solution/полная ABI-проверка не подтверждены этими журналами.
- **Данные/runtime:** отдельная тестовая среда OGSR x64 использует копии конфигурации и `bin`, оригинальные CoP level/resource архивы подключены через NTFS junction; **junction не обеспечивает режим read-only**, поэтому исходные архивы не должны подвергаться записи при дальнейших прогонах (для надёжной изоляции использовать отдельные копии или контролируемый доступ). Оригинальная игра не изменялась по отчёту. Для x64 заменён `OpenAL32.dll` только в тестовой среде; два несовместимых loose `fonts.ltx`/`actor_menu_16.xml` отключены там же. `server(all/single/alife/new)` начал **Zaton**, 6464 spawn points загрузились, `LevelResources load completed` зафиксирован, но `bReady` **не подтверждён**.
- **Непосредственный стоп:** `gamedata\\scripts\\bind_stalker.script:125` → Lua `set_callback` → unhandled luabind exception → `CScriptEngine::lua_pcall_failed` FATAL. Проверка актуальных engine files `ogsr_engine/xrGame/game_object_space.h` и `script_game_object_script.cpp` подтверждает отсутствие `actor_before_death` в `GameObject::ECallbackType` и в Lua `callback_types`. Это **подтверждённая API-несовместимость**, но не доказательство отсутствия других; в логе присутствует также `Player state not created - incorect message sequence!` и ранее возникали отдельные UI/config ошибки.
- **Jupiter:** `-start server(jupiter/single/alife/new)` требует не обнаруженный сценарный `jupiter.spawn` (не равен обязательному `level.spawn` в assets). Не создавать его искусственно и не считать прямой start Jupiter доказанным. Использовать штатную игровую последовательность после исправления DX11/R4 baseline.
- **Следующий обязательный gate — F4.0-J1 Runtime Compatibility Audit R2:** установить provenance/версию `gamedata` overlay и всех активных Lua/config/UI override, сопоставить с engine baseline и штатной CoP; для `bind_stalker.script` показать фактический строковый контекст 110–130 и `set_callback` ABI, перечислить недостающие enum/bindings и связанные engine event dispatch. Найти согласованный пакет данных предпочтительнее случайного C++ callback stub или скрытия Lua ошибок; любые compatibility patches — **отдельный минимальный diff + independent review**, без изменения DX12. Доказательства: обычный OGSR DX11/R4 launch, достижение `g_pGameLevel->bReady`, стабильный игровой кадр, camera snapshots, контролируемые level transitions к Jupiter, reload/shutdown, отсутствие новых callback/UI ошибок.
- **Статус J1:** фактический in-game DX12 `DrawIndexedInstanced`, GPU fence/readback/PNG, depth, GBV, R4 Present parity и полный level lifecycle — **NOT TESTED**. Не объявлять J1 разблокированным до DX11/R4 game boot и отдельной приёмки. R3 ASSET GATE PASS сохраняется; GR J2/J3 и DXR не ускоряют этот блокер.

### F4.0-J1 Runtime Compatibility R2 — DX11/R4 gameplay (2026-11-06; ACCEPTED WITH NOTES)

- **Принят runtime gate, не J1 GPU:** основной R1 blocker `bind_stalker.script:125` устранён подбором совместимого VFS overlay без engine/script modifications. В отдельном тестовом OGSR используются **9 loose OGSR scripts + 21 loose configs**, остальные scripts/configs из **оригинальных архивов CoP 1.6.02**; активный archive `bind_stalker.script` не вызывает отсутствующий `callback.actor_before_death`. По приложенной callback matrix, 19/19 используемых callback имён имеются в C++ enum и Lua export; это не общий compatibility PASS для всего полного OGSR overlay.
- **Подтверждающая трасса:** clean feature-off x64 build `xrEngine_r2_clean_off.exe`, SHA-256 `8259d36bd06643c62fd0d0f5dfae5f81977c19498d884d8c3c7df996c24db8e5`, `d3d12.dll` imports=0, engine libs пересобраны из baseline с build-time junction deps и disabled LTCG/WPO, третьесторонние vendor libs reused. UI New Game Zaton → `LevelResources load completed` → `End of synchronization` → first-person gameplay с HUD; clean-off Jupiter сохранение → `End of synchronization`, 11827 objects; level teardown/reload → `Destroying level` + `LevelResources unload completed` + второй `End of synchronization`. В исходниках `IGame_Level::Load` устанавливает `bReady` до успешного завершения игровой загрузки. Независимый интерактивный повторный запуск Windows **NOT TESTED**.
- **Проверка evidence:** загруженный `F4.0-J1-Runtime-Compatibility-R2-All-Files.zip`: **39 entries, ZIP CRC PASS, `MANIFEST.sha256` 38/38 PASS, `SHA256SUMS.txt` 32/32 PASS, JSON manifest 32/32 PASS**. Фактические size **38 069 092 bytes** и SHA-256 `465c55c8744042bae58a32ee3195f280239d1693d0bc107290e28c064832d502`, report SHA-256 `d52ce0c79fc5c4399cdfe1281bec69035430d91da19e26517c25711f780ef331`; это **другая ревизия упаковки** относительно SHA-256 и 12 044 614 bytes в accompanying message. Внутренние хеши сходятся, но внешнюю опись пересинхронизировать до финального архивирования. В evidence ZIP включены два `.exe` — не коммитить бинарники или игры в Git.
- **Сохраняемые ограничения:** `Player state not created - incorect message sequence!` остаётся nonfatal warning в успешных runs, анализировался отдельно, engine patch не принимался. Clean shutdown через `quit`/WM_CLOSE **NOT CONFIRMED**, процесс завершён test kill; ресурсный shutdown и P3 для DX12 не приняты. Feature-on baseline в R2 не пересобирался и не запускался (R1 exe SHA-256 `aa4c7b89629d966f9ff7246e3f1d8d68d8a81e617b6f640bd414fd39a1aa1359` только reference); B2.3 camera explicit log — другой diagnostic binary, clean-off `bReady` следует из source path и синхронизации.
- **Следующий gate — J1 opt-in real game DX12 GPU:** сначала clean feature-on build + проверка обычного UI/game startup с тем же gamedata, затем один owner-thread диагностический DX12 `DrawIndexedInstanced` при валидных `bReady`/session/camera/frustum. Для Jupiter CPU-доказан `sector 0 → root 16926 → MT_NORMAL leaf 275`; **видимость 275 в игровом frustum ещё не проверена** — не выдавать пустой readback за PASS. Использовать существующий J1.2B RTV/depth/fence/readback/PNG, Debug Layer/GBV, P3 quarantine, сохранение DX11/R4 Present; проверять teardown/shutdown в feature-on отдельно. Самый ранний GPU gate завершается реальным изображением с отличающимися от clear пикселями, без замены игровой камеры тестовой. Только затем J1 PASS и J2/J3 GR.

### F4.0-J1 First In-Game DX12 GPU Readback R2 — 2026-11-06 (EVIDENCE PASS / SOURCE REVIEW PENDING)

- **Главное достижение:** первый настоящий GPU raster `DrawIndexedInstanced` статической геометрии Jupiter внутри игрового процесса OGSR, с игровой камерой через существующий J1.2B offscreen renderer, не standalone smoke. Это **технический in-game single-visual GPU evidence PASS**, а не завершённый F4.0 renderer, не DX12 Present и не текстурная сцена.
- **Верификация:** архив `F4.0-J1-First-InGame-DX12-Readback-R2-All-Files.zip`: 20 782 087 bytes, SHA-256 `5CBAEFD8F57BB016E70AAFDC8B34C44C13BE7DA8988486C7A3C83B8D9092AFAC`, 25 файлов, ZIP CRC PASS, internal `SHA256SUMS.txt` 24/24 PASS. PNG `j1_readback_visual9.png`: SHA-256 `0CB64B6E3D69A29591D5A3C49BE11AE8F6C0BEC5B075CC43B85ADA8720580398`, 2560×1600; независимо рассчитано **10 623** пикселя rgba(255,128,32,255) на clear rgba(8,13,23,255), **0,2594 %**, bbox (1129,1099)–(2108,1599).
- **Real level provenance:** визуал Jupiter leaf 275 загружен, но вне игрового frustum (`visible=0`, ≈823 м); Draw правильно пропущен. Read-only probe установил **sector 129 → root 17431 → linked hierarchy → MT_NORMAL leaf 9**, **545 verts / 1314 indices / stride 32**, 10,383 м от настоящей игровой камеры, `visible=1`. В successful log: `load b23_jupiter`, `recorded DrawIndexedInstanced visual=9`, `fence=3`, `D32_FLOAT`, `GetDeviceRemovedReason()==S_OK`, readback, GBV/InfoQueue `verdict=PASS` warning/error/corruption=0. DX11/R4 Present screenshot и `shutdown complete` после Draw; отдельный негативный SavePng failure — без GPU ошибок, clean bridge shutdown. Feature-off/on Release x64 builds PASS, imports d3d12=0/1; весь Engine.sln/Debug x64 и аппаратный TDR NOT TESTED.
- **Production integration HOLD:** три C++ файла `GameDx12Bridge.cpp`, `GameDx12LevelGeometry.cpp/.h`, diff **+282/-5**, пока не staged/committed/pushed. Исходные Git blob SHA совпадают с нынешним `prypiat`; **независимый Codex patch review НЕ проведён**. Замечания техлида: P2 — привязать one-shot к явно выбранному game level/session (визуал ID 9 также существует в Zaton); P2 — проверять положительный pixel coverage как gate, а не только логировать его при `J1 diagnostic draw completed`, и валидировать длину readback buffer; P3 — не игнорировать слишком длинный заданный PNG path. Отдельно проверить глубину реальным depth oracle в будущем, не считать наличие DSV доказательством окклюзии.
- **Следующий gate:** DeepSeek R2A минимальный diagnostic hardening (никаких новых render abstractions/GR workers), positive/negative game tests, затем Codex independent review и отдельная приёмка production патча. Только после этого production commit. **F4.0 preview с базовыми текстурами / GR game J2/J3 / DXR остаются впереди.**

### F4.0-J1 R2A — Diagnostic Hardening (2026-11-07; TECH-LEAD AUDIT PASS WITH NOTES / CODEX PENDING)

- **Вердикт:** исходное требование R2A выполнено; первый игровой in-process DX12 GPU Draw/readback R2 остаётся **GPU EVIDENCE PASS**, в R2A подтверждён повторным positive Jupiter visual 9 run. R2A **tech-lead source/evidence audit PASS WITH NOTES**, но это **не** независимое Codex review и **не** авторизация production commit. Полный F4.0 и GRJOB J2/J3 ещё не приняты.
- **Артефакт:** `F4.0-J1-First-InGame-DX12-Readback-R2A-All-Files.zip`, **4 037 645 bytes**, SHA-256 `28CAB5F3001087A2C9935B31F9D9FA62DBC9F8768E6608C8A6D994BBF7277C7D`; **20 entries, ZIP CRC PASS, SHA256SUMS.txt 19/19 PASS**. `r2a_readback_visual9.png` SHA-256 `0CB64B6E3D69A29591D5A3C49BE11AE8F6C0BEC5B075CC43B85ADA8720580398`, 2560×1600; независимый пересчёт **10 623 pixels**, bbox (1129,1099)-(2108,1599), clear vs orange. `r2a_r4_present_final.png` SHA-256 `DD3E5BD60B065AC7CE78FB2F92A804E12A86A02AD0776CFC1BA64BFDC456CB60`.
- **Source provenance:** полный patch от commit `1959b4535f7930591695e38a8644df1dfd89f8e1` изменяет **8 файлов, +525/-37**: `GameDx12Bridge.cpp/.h`, `GameDx12LevelGeometry.cpp/.h`, `GameDx12OffscreenPass.cpp/.h`, `XR_3DA.vcxproj`, новый `GameDx12ReadbackCoverage.h`. Все **7/7** исходных Git blob SHA в patch `index` совпадают с названным baseline. Это source review, не независимый локальный `git apply --check`; по Windows evidence `git apply --check --ignore-whitespace` PASS, CRLF в offscreen source. Patch и engine binaries **не** закоммичены.
- **Проверка 4 замечаний:** `OGSR_DX12_GAME_DIAGNOSTIC_LEVEL=jupiter` ограничивает VFS load и one-shot Draw + `levelSession`/`captureEpoch` повторно проверяются перед draw; Zaton `skip`, Jupiter после transition `session=2 epoch=3` + Draw. `GameDx12DiagnosticResult` отделяет `gpuCompleted` от `imageGatePass` и `pngSaved`; `nonclear=0` отказывает после подтверждённого fence без quarantine. `ValidateGameDx12ReadbackLayout` проверяет row pitch/size/vector до Map и WIC; слишком длинный requested PNG path даёт explicit abort до Draw. Отдельный `coverage_oracle.cpp` независимо собран/запущен здесь стандартным C++17 компилятором — **11/11 PASS**.
- **Windows evidence:** feature-off/on Release x64 build PASS и `d3d12.dll` imports off/on 0/1 по журналам; `r2a_positive_visual9.log` — ровно один `DrawIndexedInstanced(1314,1)`, fence=3, removed=S_OK, `debug_layer=1 gbv=1 verdict=PASS`, error/corruption 0 и `shutdown complete`; `r2a_negative_png.log` — GPU/image PASS, `png_saved=0` и корректный diagnostic FAIL без quarantine; `r2a_wrong_level_no_draw` и `r2a_visual275_outside` — Draw отсутствует; long path — explicit FAIL без Draw; R4 Present screenshot сохранён. Независимый повторный Windows runtime/GPU execution **NOT PERFORMED** в этой среде.
- **Замечания на независимый Codex review:** проверить корректность `SphereInFrustum` на не-finite asset bounds и альтернативных проекциях; подтвердить, что one-shot `diagnosticAttempted` с process-lifetime семантикой ожидаем при reload; решить контракт, разрешён ли `imageGatePass` при `pngPath=nullptr` (coverage PASS, `pngSaved=false`), и что для формального evidence gate требуется сохранённый PNG. `zero-coverage` протестирован CPU oracle, отдельный GPU zero-coverage fail-run **NOT TESTED**. Полный clean `Engine.sln`/Debug x64, feature-off R2A runtime и TDR/device loss **NOT TESTED**.
- **Codex independent review (2026-11-07):** **REQUEST CHANGES, P2**, P1/P3 confirmed findings **нет**. Проверено по R2A source patch: в `GameDx12Bridge_OnFrame` identity gate требует `captureEpoch == diagnosticLevelEpoch == geometry.LevelEpoch`. `GameDx12Bridge_OnDeviceReset` при активном уровне увеличивает `captureEpoch`, вызывает `geometry.OnDeviceReset(nextEpoch)` (обновляет epoch geometry), но сохранённый `diagnosticLevelEpoch` не синхронизирует. При reset до первого Draw и поздней видимости visual изначальный one-shot навсегда skip-ится до level lifecycle. Отдельного Windows runtime теста reset-before-draw **не было**. Codex source-only verdict подтверждён дополнительной проверкой R2A patch и baseline bridge; не считать GPU failure или P3 quarantine error.
- **Next:** **F4.0-J1 R2B — reset-before-draw recovery**, минимальный source diff. После `OnDeviceReset` повторно связывать диагностическую epoch **только** при `BridgeState::Ready`, том же active level name/session, загруженной geometry с подтверждёнными identity и GPU safety, без уже выполненной one-shot попытки и без unknown GPU completion. Не сбрасывать `diagnosticAttempted` после успешного Draw, не переиспользовать geometry между уровнями. Иначе fail-closed с явным логом, без silent mismatch. Проверить before-first-draw reset и resize, no-reset positive Draw, reset-after-draw no-repeat, wrong-level skip, Zaton→Jupiter, fence/GBV/R4 Present, teardown, negative PNG и GPU lifetime. При PASS повторить независимый **Codex review**, затем техлид acceptance; до этого **не staging/commit/push production patch**, не GRJOB J2/J3. Оригинальная CoP/DX11/R4 fallback без изменений.

### F4.0-J1 R2A Codex Review → R2B Reset Recovery (2026-11-07; REQUEST CHANGES)

- **Scope:** read-only independent Codex review полного R2A source patch; **P2 confirmed**, без подтверждённых P1/P3. `GameDx12Bridge.cpp` R2A `OnFrame` (около line 1404) проверяет `captureEpoch == diagnosticLevelEpoch == geometry.LevelEpoch()`; при `OnDeviceReset` (около line 1748) `captureEpoch` и epoch геометрии обновляются, сохранённая `diagnosticLevelEpoch` нет. После reset **перед первым Draw** видимый visual не отрисуется в той же level session даже с исправной geometry; GPU-specific reset run пока **NOT TESTED**.
- **Accepted evidence unaffected:** первый игровой Draw Jupiter static `MT_NORMAL` visual 9 (1314 indices), fence 3, 10 623 nonclear PNG pixels, Debug Layer/GBV logs PASS и R4 Present evidence; этот P2 — source-level recovery defect, не доказательство неверного предыдущего GPU результата.
- **R2B contract:** однократно переустановить diagnostic binding epoch **после** успешного вызова geometry reset и **только** когда тот же текущий уровень и session, `geometry.IsLoaded()`, geometry session/epoch совпадают с bridge, `!GpuCompletionUnknown()`, безопасен owner context, `!diagnosticAttempted` и нет submitted/in-flight draw. Отклонить с явным логом невалидный level/geometry state; не делать implicit reupload, не сбрасывать process-once attempt при reload/reset, не создавать вторую систему исполнения. При смене уровня соблюдать принятый quarantine и provenance contract.
- **R2B proof:** controlled reset/resize **до** visual в frustum → ровно один Draw с новым epoch; без reset → один Draw; reset **после** Draw → ноль повторов; wrong-level и teardown → ноль Draw; GBV/fence/readback PNG + R4 Present + clean shutdown; условные failure paths fail-closed. Source-level тесты не подменяют runtime reset-after/ before доказательства.
- **R2B camera-control test strategy (решение 2026-11-07):** использовать **вариант A**, отдельную temporary **test-only** консольную команду `j1_test_look_at` в harness-бинарнике. Она вправе менять только направление игровой камеры через обычный game camera path; не должна изменять frustum output, geometry bounds, diagnostic epochs, ready/attempted flags, reset/rebind, Draw/culling, GPU fences или readback. Сценарий: Jupiter visual за пределами camera frustum → реальный resize/device reset до первого Draw → подтверждённое rebinding текущей epoch → камера направлена на visual из harness → ровно один **production** DX12 indexed Draw, fence/readback/PNG, ненулевой coverage, GBV/InfoQueue PASS, R4 Present и shutdown. Приложить test-only diff, build provenance и SHA-256 harness exe, пометить результат **HARNESS-RUNTIME GPU EVIDENCE**, а не unmodified-production-camera result. Отдельный unmodified feature-on exe должен повторить no-reset positive Draw и остальные production regression tests; тестовый camera hook должен отсутствовать в финальном production cumulative patch и бинарнике. Вариант B (изменение gamedata Lua) не применять; вариант C (сразу видимый visual + reset-before-draw) допустим дополнительно, но не заменяет проверку invisible→visible. При отсутствии независимого доказательства безопасного reset/rebinding сохранять **BLOCKED**.
- **Status на момент решения R2A:** R2A production patch **HOLD**, R2B **PLANNED**. Этот исторический статус заменён ниже фактической поставкой R2B; независимый повторный Codex review + tech-lead acceptance всё ещё обязательны до production commit. F4.0 и игровая GRJOB J2/J3 — PENDING.

### F4.0-J1 R2B — Reset Recovery (2026-11-07; CODEX PASS WITH NOTES / TECH-LEAD ACCEPTED WITH NOTES)

- **Current status / scope:** независимый Codex review **PASS WITH NOTES**, финальная техлид приёмка **ACCEPTED WITH NOTES** по cumulative source и представленным игровым GPU evidence. Предыдущий P2 reset-before-first-Draw устранён; новых P1/P2/P3 findings в review нет. **Историческое HOLD по source integration снято владельцем проекта 2026-11-07, source интегрирован в GitHub (`656652be7`).** Даже с опубликованным source это не F4.0 PASS и не означает пройденный post-merge Windows GPU regression gate.
- **Integrity/source provenance:** архив `F4.0-J1-Reset-Recovery-R2B-All-Files.zip`: **4 982 200 bytes**, SHA-256 `1CBA30E880F03BA722CA606C7E9BF6D99C42E29AA99478AC49148445F7D4DECB`; ZIP 20 entries, CRC PASS, `SHA256SUMS.txt` **19/19 PASS**. Полный 8-file cumulative patch (37 541 bytes) SHA-256 `0E6B343117EAB8AD236CF065F77F8AD0329510939CDCDD4169E82BE816729E1C`, R2B-only incremental `GameDx12Bridge.cpp` patch (4 213 bytes) SHA-256 `28A29394AC1D406D52E7FE4DDF4A5D01BF7F582CA2FCD5FC0C7671587A4489FD`. Все 7/7 исходных Git blob SHA соответствуют `1959b4535f7930591695e38a8644df1dfd89f8e1` (по GitHub). Отдельный независимый запуск `git apply --check` в этой среде **NOT PERFORMED**; Windows evidence утверждает apply PASS (при необходимости `--ignore-whitespace` для CRLF).
- **P2 fix:** `RebindDiagnosticAfterDeviceReset("device_reset")` вызывается после `geometry.OnDeviceReset` и проверки quarantine. Проверяет bridge Ready, active level/name и одинаковую session, bound diagnostic, `geometry.IsLoaded()`, совпадение geometry session/epoch с bridge, отсутствие unknown/recorded/submitted GPU, отсутствие quarantine/released и `diagnosticAttempted==false`; при успехе обновляет **только** `diagnosticLevelEpoch`. При отказе явный лог и никакого Draw; process-once попытка не сбрасывается.
- **Главный controlled harness GPU run:** Zaton diagnostic skipped → Jupiter `session=2 epoch=3`, visual 9 `visible=0` → `vid_restart` и bridge `epoch=4` → `diagnostic rebound after device_reset ... previous_epoch=3` → harness меняет только направление camera → ровно один `DrawIndexedInstanced(1314,1)`, fence=3, `removed=S_OK`, `gpu_completed=1 image_gate=1 png_saved=1`, InfoQueue/GBV `verdict=PASS` warnings/error/corruption 0, shutdown complete без quarantine. GPU PNG `r2b_reset_before_draw.png`: **2560×1600**, SHA-256 `DE0775B0AF54E378AED04D1AF59F2AED1BF69D0AECE7FFF9E24C3EDB5306A214`, самостоятельно пересчитано **7430** non-clear pixels (bbox `703,454–1617,1599`). R4 Present screenshot проверен по SHA-256 `CD6F5821FF144BDB8B4D067BA095FCF9CE78744410B514D2B19169BBCE56F447`.
- **Regression evidence:** unmodified production R2B (без harness) no-reset: **1 Draw / 10623 pixels / fence=3**, clean shutdown. Reset-after-Draw: две reset epoch и два fail-closed refusal `one-shot diagnostic attempt was already consumed`, повторного Draw нет. Реальный GPU zero-coverage: **1 Draw / 0 pixels / gpu_completed=1 / image_gate=0 / png_saved=1**; независимый PNG pixel count 0. Negative PNG save: GPU/image PASS + `png_saved=0` → expected diagnostic FAIL, clean shutdown; wrong-level Zaton skip. Feature-on/off MSVC Release x64 build logs PASS, imports `d3d12.dll` on/off = 1/0.
- **Test-only isolation:** два camera harness binaries и `j1_test_look_at` source включены как evidence. Имена `j1_test_look_at` и `console_commands.cpp` **отсутствуют** в cumulative и incremental production diffs. Harness меняет camera для controllable invisible→reset→visible test, не production DX12 logic; этот прогон обозначать **harness-runtime GPU evidence**, а не неизменённую игру с обычным input.
- **Ограничения:** независимого запуска Windows exe/GPU здесь нет; feature-off runtime после R2B, полный clean `Engine.sln`, Debug x64, настоящий TDR/device loss и long soak **NOT TESTED**. Статический source review R2B incremental не равен независимому Codex аудиту полного R2A+R2B. На момент подготовки R2B patch был вне Git по отчёту автора; впоследствии он перенесён непосредственно в ветку `prypiat` через GitHub с проверкой каждого target blob SHA. Состояние внешней Windows рабочей папки независимо не проверялось.
- **Codex independent review (2026-11-07):** **PASS WITH NOTES**, новых подтверждённых P1/P2/P3 **нет**. Проверены полный cumulative R2B patch и baseline apply (включая CRLF), 17 CPU state tests для извлечённого `RebindDiagnosticAfterDeviceReset`, 29 106 frustum clip inequality samples, PNG 7430 nonclear pixels и GPU zero-coverage 0. Windows GPU/runtime логи — **внешнее evidence**, новый аппаратный запуск самим Codex **не выполнялся**. Бесконечная far plane не поддерживается; полноценный TDR/device-loss, fault-injection, feature-off R2B runtime, clean `Engine.sln`/Debug x64 остаются **NOT TESTED**. Для формального сохранённого PNG evidence требовать одновременно `imageGatePass==true` **и** `pngSaved==true` (без PNG-path image gate может быть true при pngSaved=false).
- **Source integration gate (2026-11-07): COMPLETED.** Владелец явно разрешил применение и коммит. Подтверждены неизменность всех 7 source blob SHA относительно patch baseline, корректное применение всех hunks, совпадение **8/8 target Git blob SHA**, отсутствие camera harness, новый tree из ровно 8 ожидаемых файлов; опубликован commit **`656652be776098ce0e1ef583a2d7745e171705fe`** в `prypiat`, parent `1f81b9984da893acc74b84bab9667e641662e67f`. GitHub compare подтвердил только эти 8 production files. Это **source integration**, не аппаратный post-merge test. Версия исходников, участвовавшая в Windows R2B GPU logs, побайтово идентична опубликованным blob hashes, но повторная сборка/запуск нового HEAD **NOT TESTED**.
- **Следующий обязательный gate — post-merge verification:** выполнить на Windows fresh feature-off и feature-on Release x64 builds **из текущего `prypiat`**, проверить imports d3d12 off=0/on=1, изолированный UI→Zaton/Jupiter runtime, opt-in J1 visual 9 no-reset Draw + PNG nonclear pixels, reset-before-Draw controlled harness (только в отдельном тестовом бинарнике), reset-after-Draw no repeat, negative zero coverage/PNG, DX11/R4 Present, Debug Layer/GBV/InfoQueue, fence/device/teardown/shutdown, `git status` и exact exe SHA-256. Показать evidence с commit SHA `656652be7` (или новее при неизменных production blobs). До фактического GPU/run подтверждения **post-merge verification PENDING**. После него начинать **F4.0-J2 — GR game-frame preparation**, а затем J3 parallel recording, без создания нового scheduler; F4.0 textured scene и DXR по-прежнему PLANNED.

### F4.0-J1 production source integration — 2026-11-07 (COMMITTED; POST-MERGE GPU ACCEPTED WITH NOTES 2026-11-08)

- **Latest post-merge gate (2026-11-08):** independently inspected delivered Windows evidence and SHA manifests; feature-on/off Rebuild + imports, Zaton/R4, Jupiter DX12 Draw 10 623 PNG pixels, reset-before harness 7 430 pixels, after reset no repeat, negative PNG, GBV and shutdown all PASS by logs. Independent PNG counts and nested manifest 18/18 PASS. **ACCEPTED WITH NOTES**, supersedes historical PENDING lines below. Fresh postmerge zero-coverage GPU NOT TESTED (carried R2B only); independent Windows execution, clean Engine.sln/Debug/TDR NOT TESTED.

- **GitHub commit:** `656652be776098ce0e1ef583a2d7745e171705fe` on `prypiat` (parent `1f81b9984da893acc74b84bab9667e641662e67f`), message `feat(dx12): integrate accepted J1 in-game diagnostic draw and reset recovery`. **8 production paths only:** `GameDx12Bridge.cpp/.h`, `GameDx12LevelGeometry.cpp/.h`, `GameDx12OffscreenPass.cpp/.h`, `GameDx12ReadbackCoverage.h` and `XR_3DA.vcxproj`. Указанные 8 Git blob SHA после применения source hunks совпали с полным R2B patch; CI Windows rebuild здесь не проводился. `console_commands.cpp` и `j1_test_look_at` не добавлялись.
- **Принятый technical evidence:** in-game Jupiter raster `DrawIndexedInstanced(1314,1)`, реальный gameplay camera, offscreen RTV/D32, fence=3, GPU PNG 10 623 pixels без reset; harness reset epoch 3→4 затем 7 430 pixels, GBV/InfoQueue PASS по Windows evidence. Это не DX12 swapchain Present и не полностью портированная геометрия уровня.
- **Post-merge gate:** повторить feature-off/on сборки и игровой runtime на опубликованном коде; проверить R4 parity, GPU debug/GBV, readback image+PNG, negative tests, reset and shutdown. Пока этих журналов нет — **POST-MERGE RUNTIME NOT TESTED**, несмотря на предыдущий PASS и идентичность исходников.
- **Дальше по roadmap:** после post-merge verification — F4.0-J2 immutable frame/geometry packets через существующий GR Job System, затем J3 parallel command lists. Не объявлять полный F4.0 PASS до сцены с базовыми текстурами/материалами и navigable camera, описанной в F4.0-C/D.

### F4.0-J2A geometry CPU prototype — independent review 2026-11-08 (REQUEST CHANGES)

- **Integrity:** combined delivery 14 909 547 bytes SHA256 3E59EA9B44963AAE84394A54E6E12E4B5B8907AB5C0F041BFAAAEC5819B0C20, 9 entries CRC PASS, 8/8 root manifest PASS. Nested J1 18/18 PASS; nested J2A 131 293 bytes SHA256 99635F25A48829DE9FF7A09F47392C7C46D14BEAEAAF731029C02D9EC5B8B008, 16/16 PASS. J2A 10-file patch 61 359 bytes SHA256 12AB8AF505D308AF5590BA052FE4A171EC64E01EAC73F68A0D1E4218930D25D5; baseline GameDx12Bridge.cpp and XR_3DA.vcxproj blob SHA match remote branch. No J2A production commit.
- **Positive CPU evidence:** Jupiter sector 129/root 17431, 5 real instances, four visible MT_NORMAL packets (9/105/106/107), one culled visual 415; deterministic hash EC3EAADD55DFCD6C across 3 runs; GR Serial/Parallel/Verify; hierarchy CPU oracle **17/17 independently rebuilt and executed** under Linux C++20. J2A does not GPU Draw/upload.
- **P2 confirmed:** dx12levelhierarchy.cpp ValidateGraph near 397–433 skips globally visited child before enforcing frame.depth + 1 > kMaxDepth. Independent synthetic 80-node leaf-first acyclic chain returns Parse=true and leaf depth **79** although kMaxDepth=64. Fix order-independent maximum depth over full DAG; regression tests 64 pass, 65/79 fail and shared-subgraph paths.
- **P3 confirmed:** ParseVisuals near 252–259 detects duplicate OGF_CHILDREN_L using nonempty children vector rather than presence flag. First chunk count=0 then second chunk nonempty is incorrectly accepted; independently reproduced. Add seenChildren boolean and negative tests.
- **Cautions:** first owner-side Jupiter VFS/parse/ReadVisual takes approximately **2.51 s**, requiring explicit amortization/preload before wider use; J3 parallel command recording alone will not fix that stall. material/pso and Resource12 handles currently use **synthetic CPU-only IDs**, not real GPU-resident handles; must resolve prior to J3 GPU drawing. Single GR pool ownership still needs review before multi-renderer use. MSVC rebuild and runtime GPU remain provided Windows evidence, not independent Windows execution.
- **Next gate:** narrow J2A R2 parser hardening (P2/P3), expanded CPU oracle, Jupiter same hash/GR Verify regression, x64 off/on build and teardown/reset evidence, independent Codex review and tech-lead reacceptance. **J2A production source HOLD, J3 NOT STARTED.**

### F4.0-J2A R2 parser hardening — independent pre-review (2026-11-08; P2/P3 TARGETED PASS / CODEX PENDING)

- **Status:** R1 P2/P3 findings independently reproduced before fix and **closed in targeted parser tests** for J2A R2. This is a **tech-lead pre-review PASS**, NOT full independent Codex acceptance, NOT a production commit authorization and NOT multi-object GPU rendering. Historic R1 REQUEST CHANGES section above remains a snapshot of the pre-fix state. J2A production/J3 still **HOLD**.
- **Evidence integrity:** delivery `F4.0-J2A-R2-Parser-Hardening-Delivery.zip` **11 401 466 bytes**, SHA-256 `B73C9E1A2B03E33DEB48AA53A8F348F4F57582CE963EA49238477C519D78A488`, 7 entries, CRC PASS, root manifest 6/6 PASS. Nested `F4.0-J2A-R2-Parser-Hardening-Evidence.zip` **11 373 059 bytes**, SHA-256 `44993BA424AAD0B0959C17400D42FB47A6FA39DF82B98B958639439A77B22D3A`, 28 entries, CRC PASS, 27/27 manifest PASS. Cumulative patch 68 161 bytes SHA-256 `9FE7EFFD97391BAB19D62EE5ADDD0461AC14F0CEF7A29B1D999D383401ADF354`; incremental patch 10 653 bytes SHA-256 `B546D620705659B301A00D11C776E29F4DC4CD0217BE415086548F84D6224695` (only `dx12levelhierarchy.cpp`).
- **Independent CPU compile/execution:** source `dx12levelhierarchy.cpp` reconstructed **directly from cumulative patch**, SHA-256 `A142422400315EC55BD761D1D38D4F09692C087CEB0C79821C5CEA04443245AC`, byte-identical to nested evidence source. Linux g++ C++20 build (parser + official oracle) **26/26 PASS**. Reproduction harness confirms depth 64 valid, leaf-first depth 65/79 and shared DAG overflow rejected; duplicate children empty→nonempty, nonempty→empty and empty→empty rejected. Additional independently authored seeded random DAG property fixture **800 cases / 0 mismatches** against separate longest-path calculation.
- **P2 closure:** `ValidateGraph` computes memoized maximum subtree height with cycle detection independently of visual storage order and rejects `height[sectorRoot] > kMaxDepth (64)`. No global visited-state path-length bypass in tests. **P3 closure:** dedicated local `seenChildren` independent of whether first `OGF_CHILDREN_L` has count zero.
- **Windows runtime evidence reviewed, not independently rerun:** Jupiter sector 129/root 17431, five real CPU instances, four visible ordered packets (visuals 9/105/106/107), one culled visual 415, stable hash `EC3EAADD55DFCD6C`, GR Serial==Parallel==Verify; after J2A, reset epoch 4 does not repeat, Jupiter→Zaton teardown and shutdown recorded. Feature-off/on MSVC Release x64 Rebuild/imports 0/1 and DX11/R4 Zaton New Game PASS according to submitted logs. Full clean Engine.sln/Debug/GPU multi-object Draw NOT TESTED.
- **Known limits:** first owner thread level VFS/parse/ReadVisual operation **3.17 s in R2** (2.51 s prior); J3 command parallelism will not fix this stall. `material`, `pso`, and `Resource12` remain CPU-only placeholder IDs (not verified GPU bindings). Before scene-scale rendering, introduce amortized loading and verified material/geometry residency, and review single GR worker pool ownership.
- **Required next gate:** **Codex READ-ONLY review** of cumulative J2A R2 patch and incremental parser fix, verifying lifetime, CPU safety, bounds/cycles/duplicates, map/packet identity, feature guards, test evidence and failure paths. Exact P1/P2/P3 findings and verdict PASS / PASS WITH NOTES / REQUEST CHANGES. Then separate tech-lead source acceptance before any staging/commit/push. J3 NOT STARTED.

### F4.0-J2A R2 — independent Codex audit (2026-11-08; REQUEST CHANGES / J2A R3 REQUIRED)

- **Verdict:** full cumulative J2A R2 production patch **REQUEST CHANGES**, **3 P2 + 3 P3**, not approved for staging/commit/push; J3 **NOT STARTED**. Targeted pre-review of earlier parser issues (DAG longest height and seenChildren) remains valid, but must NOT be conflated with acceptance of whole source patch. J1 post-merge remains ACCEPTED WITH NOTES.
- **P2 #1 / unbounded valid-DAG traversal:** `ogsr_engine/Layers/xrRenderDX12/dx12levelhierarchy.cpp` `CollectLeaves` around line 682, caller `ogsr_engine/xr_3da/GameDx12J2APreparation.cpp` around line 157. Only MT_NORMAL leaves count toward `maxInstances`; shared non-drawable subgraphs can be expanded exponentially. Codex reproduced 27-node, 2180-byte valid DAG with depth 24 taking ~0.30 s before first drawable; +3 depth ~8x cost. Fix **strict bounded node/edge traversal budget** checked before expansion, fail-closed with explicit reason. Preserve legitimate repeated drawable instances along distinct DAG paths; global visited dedupe is **not** correct.
- **P2 #2 / wrong sector provenance:** `dx12levelhierarchy.cpp` `ParseSectors` around line 295 sets `Sector.index = sectorIndex++` instead of chunk type/ID. In reordered chunks 1,0 parser swaps sector-root identity. R4 `r4_loader.cpp` reads `S->open_chunk(i)` by numeric sector ID. Validate sector chunk IDs (duplicates, zero-based continuity and bounds consistent with R4), preserve actual ID, then order sectors by ID before traversal. Required tests reorder, duplicate, missing ID, Jupiter 129→17431.
- **P2 #3 / silent truncation:** `CollectLeaves(hierarchy,100000u,...)` returns **success** on hitting cap without communicating incompleteness. Caller selects sector by visual 9 if found, else silent first-sector fallback, possibly against incomplete traversal. Repro 100 000 early instances + later visual 9 returned exactly cap and missed target. Fix explicit `Complete/LimitExceeded` status (or fail-closed) for global collection, and deterministic bounded targeted-sector discovery without requiring full arbitrary DAG materialization. Never call absence/provenance confirmed from incomplete search; no fallback on cap, no partial snapshot committed. Test exact boundary 100000 and 100001+, target after cap, target missing, controlled multi-sector ordering.
- **P3 #1 / duplicate MSBuild compilation:** `ogsr_engine/xr_3da/XR_3DA.vcxproj`, `dx12packetplan.cpp` ClCompile twice in `GAME_BRIDGE=true`, `GAME_CAMERA_CAPTURE=false`. Evidence log **MSB8027/LNK4042**. Make build ItemGroups mutually exclusive / single compile item; evaluate feature-off, bridge-on/camera-off, bridge-on/camera-on and build so no duplicate Compile/obj.
- **P3 #2 / false-positive compressed fixture:** `dx12levelhierarchy.cpp` around line 798 uses `compressed[0] |= 0x80`, incorrectly mutating low byte of chunk ID instead of 0x80000000 marker; passes with unrelated missing-mandatory-chunk failure. Test correct bit `compressed[3] |= 0x80` and **assert correct failure reason** for top-level chunk, visual and OGF subchunk.
- **P3 #3 / VFS exception safety:** `GameDx12J2APreparation.cpp` `ReadVfsFile` around line 51 opens reader then `bytes.resize(size)`; exception escapes before `FS.r_close(reader)`. Use RAII scope guard / custom deleter bound to `FS.r_close`; fault injection for allocation failure or equivalent scoped lifetime test, no leaks even when parsing fails.
- **Independent Codex evidence:** patch applies to isolated baseline; 26 MSVC oracle assertions PASS **with noted false-positive**, separate 2000 randomized shuffled DAG longest-path comparisons (1651 accept/349 depth reject) show no discrepancy for `ValidateGraph`; separate malformed/compression fixtures rejected; CPU 512-object Serial/Parallel/Verify equivalent; MSBuild evaluated and identified duplicate compile. **No independent Windows GPU/game runtime execution**. Jupiter 5 instances / 4 visible packets and teardown remain **provided Windows logs**, not source-only proof or multi-object GPU Draw.
- **Timing correction:** previously cited **3.17 s** from `level ready` to J2A PASS is **not** a direct measurement of `ReadVisual/Parse/PrepareOrdered` and includes level loading/synchronization. Adjacent pre-J2A camera log to PASS covers ~**178 ms**, but also is not an instrumented duration. R3 must measure timed scopes around VFS/read, hierarchy parse, `CollectLeaves`, `ReadVisual`, GR PrepareOrdered, and total owner critical section; record p50/p95 and budgets. Do not assume J3 fixes owner-side synchronous I/O.
- **Next:** narrow **F4.0-J2A R3 — Traversal Budget, Sector Provenance, Truncation Contract & Resource Safety** implementing all 6 findings with expanded adversarial CPU tests, deterministic Jupiter sector 129/root17431, stable hash `EC3EAADD55DFCD6C` (or explained change), GR Serial/Parallel/Verify and reset/teardown, feature-off/on MSVC builds and no duplicate warning, DX11/R4. Produce R3 incremental + cumulative patches, per-file SHAs and evidence archive. Independent Codex READ-ONLY review and tech-lead acceptance mandatory before any J2A source staging/commit/push. GPU material/PSO handles still placeholders, J3 HOLD.

### F4.0-J2A R3 — historical targeted tech-lead pre-review (2026-11-09; SUPERSEDED BY CODEX REQUEST CHANGES)

- **Status:** six preceding R2 Codex findings addressed in the supplied cumulative source patch and targeted CPU tests. **No new confirmed P1/P2/P3** found in this pre-review; this is **NOT independent Codex review or final J2A acceptance**. No J2A source staged/committed/merged/pushed. J3 **HOLD**; original successful J1 postmerge result unchanged.
- **Artifacts:** delivery `F4.0-J2A-R3-Delivery.zip` **17 126 477 bytes**, SHA256 `64FE0C32BD1370509B8EAB96D56C584BA3D47D6EE1FBF2BE7492FC2C186EF953`, 7 entries CRC PASS, manifest **6/6 PASS**. Evidence ZIP **17 082 434 bytes**, SHA256 `E9E0639E5511DA5734DD0E4B40A2E42A4DE3EF9ACDFEABBF891229786B4BBAB0`, 38 entries CRC PASS, manifest **37/37 PASS**. R3 cumulative patch **104 057 bytes**, SHA256 `3746944E3C72C1B1CBB4B59CFC394FE8466C4262E0D1B496548F1B32E28AAC71` (11 paths, 2 modified/9 new). R3 incremental **55 372 bytes**, SHA256 `967DBBF2BAEEC32BEC0BE39610505CD5CDF47BE5C68550849E50CE8C4724051A` (7 paths). Original existing base Git blobs in patch correspond to current `prypiat`; recent changes since R3 baseline `5886b6bf` docs-only.
- **Independent CPU execution:** evidence `dx12levelhierarchy.cpp` compiled under Linux g++ C++20 with shipped hierarchy tests: **55/55 PASS**. Independently recompiled and executed R3 repro: reordered sector chunks `1,0` yield canonical IDs/root `0→100,1→200`; full 100 000 reference collection returns **LimitExceeded**, not Complete; targeted visual 9 lookup returns sector 1 and its single instance; true compressed-bit rejects with exact reason. Additional independent hand-authored shared-DAG CPU test: two legitimate occurrences of same drawable visual survive with distinct ordinals, exact budget Complete, insufficient node/edge/instance budgets LimitExceeded, targeted reverse provenance and scopeguard exception release PASS.
- **Fix review:** `CollectLeaves` / `CollectSectorLeaves` charge visits before expanding paths and expose applied budgets; `FindSectorForVisual` performs bounded reverse reachability and no fallback to arbitrary first sector; `ParseSectors` uses real chunk IDs and rejects duplicate/gaps; MSVC duplicate `dx12packetplan.cpp` item removed under mutually exclusive camera/bridge conditions; compressed oracle uses correct `0x80000000` bit and expected reasons; `ReadVfsFile` uses `dx12scope::ScopeGuard` on all exits including allocation error.
- **Windows evidence only:** bridge-off / bridge-on-camera-off / bridge-on-camera-on MSVC Release x64 rebuild/imports (d3d12 0/1/1), no MSB8027/LNK4042 in supplied logs; unrelated C4756 physics warning still present. Jupiter sector **129/root17431** with five unique instances, **4 visible CPU packets**, one culled visual415, hash `EC3EAADD55DFCD6C`, GR Serial==Parallel==Verify, R4 Present and clean teardown/shutdown per logs. **Independent Windows runtime/GPU was NOT rerun here.**
- **Timing correction and limits:** instrumented J2A one-shot **total 161.010 ms warm / 307.611 ms cold**, with VFS 44.590 ms, hierarchy parse 110.492, target lookup 1.294, collect 0.276, ReadVisual 4.075, GR PrepareOrdered 0.055 (warm). Historical ~3.17 s level-ready-to-PASS interval is NOT the duration of J2A call. One-shot owner-thread stall remains nontrivial and requires preload/cache before scene scale. Material/PSO/Resource12 are **CPU-only placeholders**, not GPU resource handles; `g_j2aJobs` is a separate GR pool instance whose lifetime/ownership policy must be resolved before J3.
- **Next gate:** independent **Codex READ-ONLY full cumulative R3 source review**: budget exact exhaustion, failure output never published, sector continuity/provenance, parser malformed inputs, exceptions/RAII, MSBuild three feature combinations, GR thread pool ownership and timing. Codex verdict PASS/PASS WITH NOTES/REQUEST CHANGES, then separate final tech-lead source acceptance before any production staging/commit/push. **No J3, no multi-object DX12 GPU Draw claim.**

### F4.0-J2A R3 independent Codex review → R4 corrective gate (2026-11-09; REQUEST CHANGES)

- **Verdict:** full cumulative J2A R3 patch **REQUEST CHANGES** due to **2 P2 + 1 P3**. Earlier R2 six findings targeted fixes retained, source/CPU oracle 55/55 and actual Jupiter CPU evidence remain useful; they do **not** establish correctness of the full J2A patch. **J2A production staging/commit/push HOLD; J3 NOT STARTED; J1 post-merge acceptance unchanged.**
- **P2 #1 — reverse lookup vs terminal MT_NORMAL semantics:** `ogsr_engine/Layers/xrRenderDX12/dx12levelhierarchy.cpp`, `FindSectorForVisual` around line **1011** creates reverse parent edges for children of every visual type. `CollectSectorLeaves` at ~line **858** stops descent at `MT_NORMAL`. The parser admits `MT_NORMAL` with `OGF_CHILDREN_L`: independent Codex binary fixture has sector0 root reachable *only through a terminal MT_NORMAL* to target visual9, while sector1 truly emits visual9. Lookup incorrectly selects sector0; collect reports complete with drawable instances **without visual9**. Fix reverse edges to exactly mirror collector traversable node types (or parser reject incompatible MT_NORMAL children), and **after collecting confirm a target drawable instance for selected sector before snapshot publication**. Test decoy lower-index sector followed by true sector, same visual from shared DAG paths, invalid/deep/budget rejection, no arbitrary fallback and no false PASS.
- **P2 #2 — default J2A maxInstances too small:** `ogsr_engine/xr_3da/GameDx12J2APreparation.cpp` ~line **229** uses `EnvU32("OGSR_DX12_J2A_MAX_INSTANCES", 8, 1, 32)`; successful Jupiter logs explicitly set **24**, and sector emitted at least **20 leaves** (15 later rejected by ReadVisual plus 5 successful). Since collect charges before ReadVisual, default8 deterministically returns `LimitExceeded` without later retry in the level session. Set default at least to *verified fixture value 24*, preserve opt-in and the fail-closed bounded max, add **env-unset real Jupiter runtime test** plus explicit override low-budget negative. Do not silently discard unsupported visuals before proven traversal semantics.
- **P3 — partial budget accounting / contract mismatch:** `dx12levelhierarchy.cpp` `CollectLeaves` around line **818**, `FindSectorForVisual` around **993** indexes all visual nodes without charging those scans to node budget; lookup builds parents with budgeted node scans but enqueues the initial `visualId` into reverse BFS without charging that initial node. Codex CPU example with 64,000 visuals: collector maxNodeVisits1 can still build full index then report one visit; singleton reverse lookup maxNodeVisits1 can report Found despite additional initial work. R4 must **count initial reverse node and disclose/bound index work/memory**, either fully charge index and reverse work under named budgets or expose separately enforced pre-index limits. Carefully preserve exact boundary behavior, stats/reasons and consistent sector lookup/collector accounting. Add 1-node and 64k-node tests and memory-bound/adversarial fixtures.
- **Codex independently checked:** cumulative patch clean apply against baseline, 55 MSVC assertions, independent reverse-lookup false-positive fixture, instance cap 8/19 FAIL vs20 PASS, CPU benchmark and scope-guard test, compression / sector-ID / MSBuild evaluation; Windows Jupiter, teardown and feature-off logs were supplied evidence only; no independent full Windows game execution. Supplied measured one-shot J2A `total_ms=161.010` (another ~308ms) includes owner synchronous VFS/parse; no reason to restore earlier incorrect 3.17s interpretation. Synthetic `material/pso/Resource12` GPU IDs and separate `g_j2aJobs` ownership remain limitations before J3 scaling.
- **Next:** narrow **F4.0-J2A R4 — Lookup Semantics & Budget Accounting**, fixing both P2 and P3 with new CPU fixtures, original 55 tests, expected Jupiter sector129/root17431 / 5 processed / 4 visible / hash `EC3EAADD55DFCD6C`, **default-env unset runtime**, low-budget rejection, GR Serial/Parallel/Verify, reset/teardown, build three feature configurations, no loss of R4 Present. Produce incremental + cumulative patches and evidence manifests. Independent Codex READ-ONLY review and separate tech-lead acceptance required before **any production staging/commit/push**. **Do not begin J3.**

### F4.0-J2A R4 — historical targeted source/CPU pre-review (2026-11-09; SUPERSEDED BY CODEX REQUEST CHANGES)

- **Status:** all three R3 Codex findings are closed in independently executed **targeted CPU scenarios**; R4 cumulative patch **is not independently accepted**. During broader source review an additional **source-level P2 candidate** was found: post-collection target visual 9 can be rejected by `ReadVisual` but not rechecked prior to reporting J2A PASS. It has **not** been reproduced in actual Jupiter (visual9 present and valid in provided run); Codex must evaluate. J2A not staged/committed/pushed; J3 **HOLD**. J1 postmerge accepted status unchanged.
- **Artifact integrity:** `F4.0-J2A-R4-Delivery.zip` **10 750 568 bytes**, SHA256 `F5652851077D08F89304E21700A538FD75EF71A8071B2686A91D39A30C59762C`, 7 entries/CRC PASS/root SHA manifest **6/6 PASS**. `F4.0-J2A-R4-Evidence.zip` **10 713 727 bytes**, SHA256 `70F809AEDB39CE4A2594B2E430F742F39D0F6AF5880CE882052FEC2D83B82815`, 39 entries/CRC PASS/manifest **38/38 PASS**. Full cumulative 11-path patch **119 806 bytes**, SHA256 `4FF4D22520E0676635FC40DD6D46ED10C5CE4D5DACA8C903303F6D246773C7B7`; incremental 3-path patch **31 453 bytes**, SHA256 `E4464AA2876496B552575108BC13E420B2BBFF4ED32092CFD7BAC88FD01D8707`. 9/9 new-file Git blob IDs verified against evidence sources; two existing patch-base Git blob prefixes match current `prypiat` `GameDx12Bridge.cpp` and `XR_3DA.vcxproj` (remote docs-only since baseline).
- **Independent CPU execution:** evidence `dx12levelhierarchy.cpp` compiled with g++ C++20 and exact `j2a_hierarchy_cpu_main.cpp`: **72/72 PASS**. Independent build of evidence `r4_repro_main.cpp`: decoy sector 0 bypassed in favor of sector **1**, collector **two instances including visual9**; maxNodeVisits=1 initial reverse case **LimitExceeded**, 64k visual index with budget1 **LimitExceeded**. Lookup builds reverse edges only through collector-traversable nodes; index scans/edges and reverse initial node charged. No independent Windows GPU/runtime execution performed.
- **Provided Windows logs only:** Jupiter with env maxInstances unset (default **24**) and explicit20/24: sector129/root17431, `CollectSectorLeaves` **20 references** → `ReadVisual` validated **5 instances**, four visible packets (visual9/105/106/107), one culled visual415, stable packet hash `EC3EAADD55DFCD6C`, GR Serial=Parallel=Verify; explicit19/8 → `LimitExceeded`, **no ReadVisual/prepare**. Reset no-repeat, teardown/shutdown and Zaton R4 baseline by Windows logs. Instrumented warm total **182.636ms** (VFS50.090, Parse125.335, lookup1.987, collect0.566, ReadVisual4.196, PrepareOrdered0.111), excludes unrelated level-ready delay. Three feature configurations have no MSB8027/LNK4042 according to logs; no full independent Windows build.
- **P2 candidate for Codex (validated-target survival):** `ogsr_engine/xr_3da/GameDx12J2APreparation.cpp` checks visualId9 in **collected** instances at ~lines **321–344**, then `ReadVisual` failures for individual visuals **continue** at ~lines **351–383**, requiring only >=2 successful visuals and >=2 objects ~lines **386–429**, then sets `result.ok=true` ~line **501**. If visual9 validation fails but >=2 others succeed, a PASS snapshot can omit the claimed target. Source-level control-flow counterexample; not a demonstrated real game regression. Codex should demand fault-injection test and post-validation `visualInfo.find(9)` or equivalent check before snapshot, without requiring visual9 to be visible under frustum.
- **Next gate:** independent **Codex READ-ONLY review** of full R4 cumulative and incremental patches; look for P1/P2/P3, especially post-ReadVisual target guarantee, index/reverse exact budgets, fail-closed publication, 20-reference Jupiter fixture/default-unset, build feature guards, RAII and GR lifetime. If Codex confirms P2, narrow patch correction and rerun tests before final acceptance. Regardless of verdict, **no production J2A staging/commit/push or J3** without separate tech-lead acceptance/authorization. Materials: `F4.0-J2A-R4-TechLead-PreReview.md`.

### F4.0-J2A R4 Codex finding → R5 validated-target survival gate (2026-11-09; REQUEST CHANGES)

- **Verdict:** independent full cumulative R4 Codex review **REQUEST CHANGES, one confirmed P2** in `ogsr_engine/xr_3da/GameDx12J2APreparation.cpp` around lines **321/353/386**. No additional confirmed P1/P3 in reviewer findings. Targeted R4 source/CPU pre-review 72/72, sector lookup, capacity budgets, build configuration fixes and positive Jupiter CPU evidence remain valid in their tested scopes; **they do not imply acceptance of full J2A**. J1 source/GPU postmerge acceptance unchanged. **J2A production/J3 HOLD**.
- **P2 root cause — checked before `ReadVisual`, not after:** R4 `targetPresent` verifies visual 9 among `selected` (collected leaves), then loops over unique visuals using `xraylevel12::ReadVisual` and `continue` for error or `visual_id` mismatch/zero-size geometry. With at least two other valid visuals, `visualInfo.size()>=2` and `objects.size()>=2` can pass; snapshot and `result.ok=true` are published while mandatory visual9 is absent. **Fault-injection repro by Codex on unchanged R4 production function**: `ReadVisual(9)` failure => unexpected PASS with two objects/two packets; visual9 geometry identity mismatch => unexpected PASS with two objects; valid visual9 out of frustum => expected PASS with three objects and one culled; traversal `LimitExceeded` => expected FAIL before ReadVisual/snapshot. Real Jupiter positive run contains valid visual9; this is a *separate CPU injection defect*, not observed real-Jupiter GPU failure.
- **Required R5 correction:** immediately after completed `ReadVisual` loop and before allocating/building objects/immutable snapshot, require successfully validated `visualInfo.find(9) != visualInfo.end()` (or equivalent strongly typed target handle) with precise diagnostic fail-closed reason and **no successful snapshot publication/PrepareOrdered** when absent. Do not require target to survive frustum culling; valid-but-invisible target is allowed. Retain pre-collection target sector/instance identity check, caps and all feature/lifetime guards.
- **Required tests:** independent reproducer or equivalent in repo build on **unchanged R4** should show two false PASS cases then FAIL after R5; geometry read error, invalid visual9 identity / zero vertex or index count, good target culled by frustum => PASS, budget LimitExceeded => FAIL before read/prepare, target missing in collected sector => FAIL. Verify target survives **validated CPU Objects** (not merely selected leaves, and not necessarily visible packet). Retest all 72 existing hierarchy oracle assertions, GR Serial/Parallel/Verify, default environment unset/20 PASS and 19/8 FAIL, Jupiter sector 129/root17431 / 20 references / 5 valid objects / 4 visible / hash `EC3EAADD55DFCD6C`, reset/teardown, three MSVC feature combinations without MSB8027/LNK4042 and DX11/R4.
- **Independent Codex scope:** 72 MSVC parser assertions, 1500 lookup and 1500 collect randomized oracle cases, 524 exact-capacity cases +1029 insufficient-budget rejections, confirmed index/reverse accounting and default24 with env unset. Windows Jupiter/build/teardown evidence **only from supplied logs**, independent game execution not performed. Renderer GPU visual9 no-reset J1 is separate accepted gate; J2A CPU-only packets and GPU material/PSO handles remain placeholders. Owner-thread one-shot J2A ~182.636ms in R4 provided warm run; still requires caching/preload before scene scale. GR pool ownership remains future gate.
- **Next:** **F4.0-J2A R5 — Validated Target Survival**, narrow incremental correction and dedicated CPU fault injection tests plus cumulative patch / evidence SHA manifest, then independent Codex READ-ONLY review and final tech-lead acceptance. **No staging/commit/merge/push** of J2A until separate explicit user authorization. **J3 NOT STARTED.**

### F4.0-J2A R5 — validated-target survival targeted pre-review (2026-11-09; PASS WITH NOTES / CODEX PENDING)

- **Status:** previous R4 independent Codex P2 (false positive J2A PASS with target visual9 rejected by ReadVisual) is **fixed in R5 source** and supported by the submitted MSVC production-function fault-injection logs. Targeted source review **PASS WITH NOTES** and no new confirmed P1/P2/P3 on the targeted delta; this is **NOT** independent full cumulative Codex PASS, NOT J2A final acceptance and NOT permission to stage/commit/merge/push. J2A production/J3 **HOLD**, J1 post-merge acceptance unchanged.
- **Integrity and provenance:** delivery `F4.0-J2A-R5-Delivery.zip` **8,000,139 bytes**, SHA256 `F68C34A66BABD2AAD3B3CBFD07228783F5159B7E43CE6EDEB09200AD3DDC680E`, 7 ZIP members CRC PASS, root manifest **6/6 PASS** independently. Evidence ZIP **7,960,993 bytes**, SHA256 `4F7BF09E37B30D8C993233C33E0699BEBA35025F5F9527DA8E49774E91A9F0DA`, 42 ZIP members CRC PASS, manifest **41/41 PASS** independently. Cumulative patch 17 paths, **140,211 bytes**, SHA256 `82DD870F96B471F2A7C0FD3F6EE1A0E38D23282DB94D2D9D88593C2B2C09BEFE`; R5-only incremental seven paths (one production cpp + six test-only), **20,938 bytes**, SHA256 `904028839200F99C97F84775DE9C9361A94381D14DC6F47CC96B69B262EF5EAD`. R5 production `GameDx12J2APreparation.cpp` SHA256 `747F92EF560C8758D16B0994213D077B35925D7C010143326764890C40FF1962`, Git blob `a97e74a23d37eb3d0271a2f4503d9d45956a7409`, matches incremental patch. Existing baseline patch index Git blob prefixes for `GameDx12Bridge.cpp` (`46677b2e9`) and `XR_3DA.vcxproj` (`56108b14b`) match live `prypiat`; independent full `git apply --check` from fresh remote worktree **NOT PERFORMED** here (provided Windows evidence says PASS). Recent parallel changes concern docs/PhysX and not these two DX12 source files.
- **P2 source fix:** `ogsr_engine/xr_3da/GameDx12J2APreparation.cpp` after complete ReadVisual loop around lines 385-395, check `if (visualInfo.find(9) == visualInfo.end())` and fail with reason `target visual 9 was not validated`. `visualInfo` receives entries only after successful ReadVisual, matching geometry visual ID and nonzero vertex/index counts. Guard is before immutable object construction, GR PrepareOrdered and `result.ok=true`, and **does not require frustum visibility**. Diff versus supplied R4 prefix only adds ten lines to production function.
- **Independent CPU execution:** g++ C++20 built supplied `dx12levelhierarchy.cpp` + hierarchy main and actually ran **72 PASS / 0 FAIL** `J2A_HIERARCHY_RESULT PASS`. R5 target fault-injection logs examined (not re-run independently in this environment): unchanged R4 prefix yields 3 false PASS; R5 nine scenarios **9/9 PASS** including ReadVisual(9) error, invalid identity, zero counts all fail (ok=false, packets=0, hash=0, prepare_ms=0); valid target visible PASS, valid target culled PASS, exact capacity PASS, insufficient capacity FAIL before ReadVisual and absent sector target FAIL. Test harness links actual production `GameDx12J2A_Run` with MSVC C++20, GR, hierarchy and CPU renderer preparation, but injects synthetic VFS/ReadVisual; no unmodified independent Windows execution.
- **Provided runtime/build evidence:** Jupiter default instance cap 24 (env unset) `CollectSectorLeaves` 20 references, `ReadVisual` five valid objects, four visible packets (9/105/106/107) and culled 415, sector **129** / root **17431**, GR Serial=Parallel=Verify hash `EC3EAADD55DFCD6C`, one-shot/no-repeat reset epoch4, Jupiter→Zaton and shutdown. Explicit 20/24 PASS, 19/8 fail-closed LimitExceeded. Warm one-shot total **170.764ms** (VFS48.091, Parse114.420, lookup2.296, collect0.518, ReadVisual4.955, Prepare0.076), not historical 3.17 seconds. MSVC feature-off/on/camera-on Release x64 rebuild and d3d12 imports 0/1/1; no MSB8027/LNK4042 in logs; feature-off R4 Zaton. Executable hashes supplied, binaries themselves not archived/independently run.
- **Architectural constraints/next gate:** J2A is a **CPU-only** Jupiter prototype, NOT multi-object GPU Draw. `material/pso/Resource12` are synthetic placeholders; g_j2aJobs is a separate GR pool; owner-thread parse still synchronous. Independent **Codex READ-ONLY full cumulative 17-path R5 review** must check target fault-injection/valid culled case, failure-metadata publication in post-success exception/logging paths, test shim isolation, current remote patch applicability, ownership/lifetime and all previous corrected P2/P3. Then separate final tech-lead acceptance and explicit user approval before **any** J2A production staging/commit/push. **J3 NOT STARTED.**

### F4.0-J2A R5 — tech-lead full available source/CPU review (2026-11-09; PASS WITH NOTES, FORMAL ACCEPTANCE PENDING CODEX)

- **Evidence inspection:** R5 delivery 8 000 139 B SHA-256 `F68C34A66BABD2AAD3B3CBFD07228783F5159B7E43CE6EDEB09200AD3DDC680E` and evidence 7 960 993 B SHA-256 `4F7BF09E37B30D8C993233C33E0699BEBA35025F5F9527DA8E49774E91A9F0DA` — both CRC PASS, SHA manifests **6/6** and **41/41**. Full cumulative patch 140 211 B, SHA-256 `82DD870F96B471F2A7C0FD3F6EE1A0E38D23282DB94D2D9D88593C2B2C09BEFE`: 17 paths (2 modified + 15 new), 15/15 new Git blob SHA independently verified after isolated `git apply`, evidence `GameDx12J2APreparation.cpp` byte-identical. Base GitHub blobs `GameDx12Bridge.cpp=46677b2e9273a2169e1c0cb3632ac4053576efd1` and `XR_3DA.vcxproj=56108b14b9170abf7bf109c70061b72fb0d09196` match patch; parallel source changes from `5914debc1` to review HEAD do not touch DX12 patch paths. **Whole checkout git apply independently NOT TESTED**, Windows evidence reports PASS.
- **Independent CPU run:** restored parser/test sources directly from cumulative patch, compiled via Linux g++ C++20 -O2 -Wall -Wextra and executed **72/72 hierarchy assertions PASS**. Source review confirms `visualInfo.find(9)` after ReadVisual and before objects/snapshot/PrepareOrdered, so previous R4 false-PASS mechanism is closed; valid target outside frustum remains allowed. Full `GameDx12J2A_Run` fault injection (9/9 PASS R5, three false-PASS R4 prefix) is **provided MSVC log**, not independently executed here.
- **Windows evidence only:** Jupiter sector 129/root17431, 20 collected references → 5 validated instances, four visible CPU packets, hash EC3EAADD55DFCD6C, Serial=Parallel=Verify; 24/default/20 PASS, 19/8 fail before ReadVisual/prepare; one-shot reset/teardown/shutdown and feature-off R4 Present PASS by logs. J2A warm total 170.764ms, mainly VFS+hierarchy parse; not multi-object GPU rendering. Feature off/on/camera-on x64 rebuild and imports 0/1/1 reported in logs, not independently rerun.
- **P3 to be independently classified by Codex:** `GameDx12J2APreparation.cpp` publishes `result.ok=true` and success-only counters/hash around line 511 *before* fallible post-success diagnostic `packetIds.reserve` and logging (lines ~524–569). Allocation failure caught at ~572 sets `result.ok=false` and error reason but leaves prior packets/hash/counts nonzero. Return bool remains false, so no confirmed P2 false success, but contradictory diagnostic payload is possible. Recommend deferred success publication / clearing success-only metadata on failure and an allocation-fault injection test. **Risk from source control flow, not reproduced runtime fault.**
- **Gate verdict:** **TECH-LEAD SOURCE/CPU PASS WITH NOTES**, no new confirmed blocking P1/P2 in available reviewed paths. **FORMAL J2A R5 acceptance PENDING** until an actual independent full cumulative **Codex PASS/PASS WITH NOTES** is supplied and P3 is dispositioned. No J2A source integration, staging, push or J3; owner authorization and postmerge Windows regression required even after final source acceptance. Current J2B PREP remains design only.

### F4.0-J2A R5 independent Codex verdict → R6 corrective gate (2026-11-10; REQUEST CHANGES)

- **Verdict:** full cumulative R5 independent Codex review **REQUEST CHANGES: two P3, no confirmed P1/P2**. R5 fixed previously verified R4 target visual9 survival defect, and accepted targeted CPU evidence remains valid. No source staging/commit/merge/push; J2A production and J3 **HOLD**. J1 postmerge remains accepted; J2B PREP remains design only.
- **Blocking P3 — false PASS after late bad_alloc:** GameDx12J2APreparation.cpp **511–569** sets result.ok=true, success counters/hash, and prints result=PASS **before** allocating diagnostic packetIds via unordered_set.reserve and insert. Catch **572–585** resets ok/sets reason but leaves nonzero success-only metadata. Codex independently injected std::bad_alloc immediately before reserve in **test copy of unmodified R5**: log result=PASS then exception/FAIL; return=false, ok=false, instances=3, packets=3, hash=6B4BFF32CCAAE1DB. Bridge checks bool, so no independently confirmed GPU lifetime issue; however PASS-only log consumers can falsely accept the evidence. **R6 requirement:** complete all potentially throwing diagnostic construction before publishing success metadata and the **one final PASS line**; on any failure preserve a consistent, documented Result contract (zero success-only packet/hash counts, no PASS) without hiding error reason. Inject allocation failures at both reserve and insert, including after CPU prepare; assert return false, ok false, zero accepted packet/hash and no misleading PASS. Keep valid success hash/packets unchanged.
- **Nonblocking P3 — quadratic visual-ID duplicate detection:** dx12levelhierarchy.cpp ParseVisuals **201–208** loops over all preceding visual IDs for each new ID, O(N²) up to kMaxVisuals=65536 (~2.15bn comparisons) before traversal budgets. Codex own parser-only ~3,932,196-byte fixture with 65,536 distinct visuals parses in ~2.31s on its machine, **not actual Jupiter full level runtime**. Before scaling, correct now in narrow R6 with memory-bounded worst-case O(N log N) (e.g. std::set or bounded IDs copy/sort/adjacent check), or justified collision-resistant bounded O(N) strategy; retain duplicate rejection, error reasons, kMaxVisuals and allocation/parse fail-closed behavior. Include 1k/4k/16k/65,536 scaling plus duplicate first/middle/last fixtures and malformed data.
- **Evidence:** independent Codex MSVC 72/72 hierarchy and 9/9 target fault injection, 2000 DAG longest paths, 1500 lookup + 1500 collect shared-instance oracles, 524 exact-capacity + 1029 insufficient-budget cases, scopeguard and CPU benchmark PASS; delivery/evidence manifests 6/6 and 41/41, full 17-path R5 cumulative patch checked against baseline and matching current target Git blobs. Jupiter sector129/root17431, 20 collected/5 valid/4 visible, hash EC3EAADD55DFCD6C, reset/teardown, feature builds and DX11/R4 **are provided Windows logs, not Codex game runtime**. Full current HEAD checkout not independently built by reviewer.
- **Next gate:** F4.0-J2A R6 — Transactional Result & Parser Scaling. Supply minimal R6 incremental and full cumulative patch, own fault-injection and parser scaling tests, existing regression oracle, Jupiter runtime / three MSVC build configuration logs, SHA manifests and ZIP. Independent Codex READ-ONLY verdict then separate tech-lead acceptance; only explicit owner authorization permits any production integration. J2B-M0 and J3 remain future gated work.

### F4.0-J2A R6 — transactional result + parser scaling independent targeted pre-review (2026-11-10; PASS WITH NOTES / CODEX PENDING)

- **Status:** R6 candidate for full independent Codex READ-ONLY review, NOT final accepted J2A. Previous R5 Codex blocking P3 (late bad_alloc after false `result=PASS`/dirty counters) and nonblocking P3 (O(N²) duplicate visual-ID parser) are corrected in **source and targeted test evidence**. No new independently verified P1/P2/P3 blocking finding in the reviewed R6 delta. J1 postmerge acceptance remains unchanged; **production J2A/J2B GPU/J3 HOLD**, J2B PREP design-only.
- **Archive verification:** R6 Delivery ZIP **11,541,910 bytes**, SHA256 `D35108A7E5E3FD91CF16AC77E2EB5C0A993646ECF9BEF07C0357DEA4B27689C9`, ZIP CRC PASS/root SHA manifest **6/6 PASS**. Evidence ZIP **11,495,000 bytes**, SHA256 `D965513F4080C3964574039F48E6C34EC3C4F19BA42F6AD18DE9B07563E06579`, ZIP CRC PASS/manifest **55/55 PASS**. Full cumulative patch **170,824 bytes**, SHA256 `E0D4AAC3F3F03CFB7439E6D7C5F244FF20973155E0DB0F01F03A8236B563EEB4`, 22 paths (2 modified/20 added). Incremental R6 patch **39,475 bytes**, SHA256 `2FFD816E1266C0A532362CA2AC90EA76929154CBC5739D392CD4FA2FC5A9F6C7`, seven paths. Isolated full patch application for **20 new files** only: all **20/20** postimage Git blob prefixes verified; new R6 source files byte-match supplied evidence. Reverse incremental apply restores **both R5 prefix source files byte-identically**. GitHub current HEAD at review time `a5c53dbfad97b866c66b791ded5dfa5c85a631df` has expected old two blobs `GameDx12Bridge.cpp=46677b2e9273a2169e1c0cb3632ac4053576efd1`, `XR_3DA.vcxproj=56108b14b9170abf7bf109c70061b72fb0d09196`; later commits were PhysX documentation-only. **A full clean-current-HEAD 22-path git apply and Windows build were NOT independently executed**; author-supplied logs report both.
- **Source contract P3 #1:** `ogsr_engine/xr_3da/GameDx12J2APreparation.cpp` `ClearSuccessMetadata()` resets `ok/instances/uniqueVisuals/packets/visible/culled/batches/lists/hash/serialMs/parallelMs/verifyMs` while keeping useful stage timing/provenance. `packetIds.reserve/insert` and detailed diagnostics complete before scalar-only success commit; wrapper logs one `result=PASS/FAIL` after `RunJ2A` returns. Supplied MSVC real-function injection suite **6/6 PASS R6**: late reserve, insert and before-commit injected bad_alloc yield `return=false`, `result.ok=false`, zero successful metadata and **0 PASS lines**; R5 prefix reproduces old false PASS. **Not re-run independently** because Windows/GR test harness unavailable. Reviewer should additionally assess `prepared=1` pre-commit diagnostic semantics and exception/low-memory behavior of reporting `reason`, neither a confirmed new bug.
- **Source contract P3 #2:** `ogsr_engine/Layers/xrRenderDX12/dx12levelhierarchy.cpp` `ParseVisuals` uses `std::set<uint32_t> seenIds`, worst-case O(N log N) duplicate detection. Published authored order preserved; exact cap, over-cap, duplicates first/middle/last, malformed input and injected bad_alloc leave no published partial hierarchy in tests. **Independently built and executed:** g++14.2 C++20 `-O2 -Wall -Wextra -pedantic` original hierarchy CPU `RunTests` **72/72 PASS**, plus R6 parser scaling suite PASS; own Linux median ms: 1024 0.164; 4096 0.679; 16384 3.146; 65536 **15.562**. Benchmark suite emits test-only `-Wmismatched-new-delete` GCC warnings for custom global new/delete; not claim warning-free. R5 Linux max-N comparison timed out; author-supplied Windows R5 median 2328.174ms vs R6 29.772ms (~78x), **not independently measured by this reviewer**. R6 Jupiter parser timing improvement 114.420ms R5 → **7.221ms** R6 from author-supplied Windows logs.
- **Other supplied Windows-only evidence:** target suite **9/9**; Jupiter default cap24/unset, sector129/root17431, **20 collected references** → five validated instances / four visible CPU packets (9,105,106,107) / culled 415, hash `EC3EAADD55DFCD6C`, GR Serial=Parallel=Verify. Default total warm owner 86.872ms (VFS67.916, Parse7.221, lookup3.141, collect1.074, ReadVisual6.881, Prepare0.128), not historical level-ready delay. Explicit cap20/24 PASS; cap19/8 `LimitExceeded`, zero ReadVisual/Prepare, clean zero success stats and no PASS line. Three x64 feature combinations built in provided Windows logs without MSB8027/LNK4042 but existing unrelated C4756 warnings; reset/teardown/shutdown and feature-off DX11/R4 Zaton reported. GPU multi-object Draw not part of J2A.
- **Acceptance path:** independent full **R6 cumulative 22-path Codex READ-ONLY review** including transaction fault injection, parsers and malicious fixtures, memory/owner/worker lifetime, exclusion of test-only `OGSR_J2A_CPU_FAULT_INJECTION` from production builds, git applicability at fresh HEAD and return-vs-log success semantics. Only after a positive verdict with findings dispositioned: separate final tech-lead acceptance and explicit user authorization to stage/commit/push J2A production source; then postmerge Windows feature matrix/Jupiter/feature-off reset. No J2B GPU or J3 until their separate gates. Full audit file: `J2A-R6-Independent-TechLead-PreReview.md`.

### F4.0-J2A R6 full Codex verdict → R7 no-throw failure & strict budgets (2026-11-10; REQUEST CHANGES)

- **Independent full R6 Codex verdict: REQUEST CHANGES.** R5 blocking P3 false PASS after post-preparation error was **CLOSED** by transactional publication; R5 O(N²) duplicate visual ID was **CLOSED** by std::set. New **one P2 blocking + two P3**; **no confirmed other P1/P2**. J2A production J2B GPU and J3 **HOLD**; J1 and J2B PREP statuses unchanged.
- **P2 blocking — repeated exception during failure handling escapes game frame:** `ogsr_engine/xr_3da/GameDx12J2APreparation.cpp` ~625–637 internal catch clears scalar success metadata then does `result.reason = error.what()` and `Msg`, both potentially allocating. Caller wrapper `GameDx12J2A_Run` calls `RunJ2A` outside a try; `GameDx12Bridge.cpp` ~1498 also calls outside try and logs via allocating `Msg`. Codex injected persistent std::bad_alloc immediately before packetIds.reserve in a test copy of real Run+VFS+GR function. Two independent repro variants (long what causing reason allocation failure; short what followed by logging allocation failure) both **escaped=1**, `result.ok=0 packets=0 hash=0 final_fail_lines=0`. NOT a reproduced game crash, but source/runtime path independently proven. **Required R7:** no-allocation error clearing and durable fail code/fixed fallback without requiring std::string allocation; best-effort error text/logging wrapped in isolated no-throw guards; outermost `GameDx12J2A_Run` and bridge frame boundary prevent any exception propagation; no PASS on failed preparation, no silently assumed success. Under permanent OOM logs may be absent, so truthful requirement is **0 or 1 final FAIL and NEVER PASS**, while bool=false and fail-code always defined. Avoid claiming exact-one logged record when logger itself cannot allocate.
- **P3 double terminal FAIL:** `GameDx12J2APreparation.cpp` ~654 wrapper prints `result=FAIL`; `GameDx12Bridge.cpp` ~1502 prints second `result=FAIL` with reason. One actual explicit-cap19 Jupiter runtime log has duplicates. Preserve only one terminal `result=PASS/FAIL` emission per invocation, assign bridge secondary context `failure_detail` without terminal token, both best effort and with OOM-safe guard. Add integration-level log counting for normal/budget/OOM. Existing `prepared=1` is a nonterminal stage diagnostic; reviewer found no confirmed downstream parser issue.
- **P3 transient one-over-cap allocation:** `dx12levelhierarchy.cpp` ~205 `seenIds.insert(type)` before checking `output.visuals.size() >= kMaxVisuals`. At 65,537th distinct ID may allocate one node then fail; injected OOM changes intended `visual count exceeds limit` to `bad_alloc`, no partial published hierarchy. Reverse lookup ~1138 inserts parent into `reachable` before node budget check, similarly exceeds by one entry. **R7:** check duplicate membership first (preserve duplicate error priority), capacity/budget before introducing novel ID/parent, insert only once capacity available; retain actual counters, traversal semantics, error priority and allocation-fail rollback. Test 65,536 unique + 65,537th unique, duplicate at capacity, reachable exact node budget + next edge, and OOM before potential over-cap insertion.
- **Independent Codex CPU evidence:** MSVC hierarchy 72/72, target 9/9, transaction 6/6; scope-guard and GR prep benchmarks PASS; ASan CPU suite returned zero with 566,486 snapshot, 1,519,828 visibility, 4,892 ordering checks; duplicate visual9 instances preserved 5 packets/4 distinct ReadVisual calls. 2000 DAG and 1500+1500 lookup/collect from prior independent review. Own comparable parser scaling R5 65,536 median 2,385.976ms vs R6 29.692ms (parser-only; not game frame). All 4 package hashes and manifests 6/6,55/55 verified. R5 cumulative+R6 incremental byte equal cumulative R6; 22 paths (2 changed/20 new), isolated apply to old baseline and touched-path reconstruction from `8eb8f20755ad265e24be5d39883defb35c6cea45` PASS; **full current HEAD rebuild not independently demonstrated**.
- **Windows evidence limits:** provided Jupiter logs sector129/root17431, 20 refs, five validated, four visible, hash EC3EAADD55DFCD6C, 20/24 PASS, 19/8 FAIL, reset/teardown and feature-off R4. Independent full MSVC solution build blocked at third-party libvorbis C1902 (environment root unknown); two remaining configs and DX12 imports were NOT independently checked. Own source MSBuild evaluation excludes test injection macros and duplicate ClCompile. J2A remains CPU-only and J3 uses Smoke/GR later.
- **Next gate:** **F4.0-J2A R7 — No-Throw Failure Boundary & Strict Budgets** with minimal incremental + cumulative patches, isolated persistent OOM faults for reason and Msg, one final log integration test, over-cap parser/reverse fixture, all 72/9/6 previous assertions, GR/ASan safety evidence, honest Windows build and game logs, manifests+SHA. Then full independent Codex READ-ONLY and separate tech lead acceptance; separate explicit owner authorization is mandatory for any J2A production staging/commit/push. Do not start GPU J2B or J3.

### F4.0-J2A R7 — historical targeted independent source/CPU pre-review (2026-11-10; PASS WITH NOTES prior to full Codex)

- **Disposition:** no new confirmed blocking P1/P2 in targeted R7 source changes; prior R6 Codex P2 persistent OOM escape from error handler and two P3 (double terminal FAIL; transient allocation beyond parser/reverse lookup budgets) have source-level corrections and relevant supplied MSVC CPU fault regression evidence. **This is NOT an independent full cumulative Codex PASS or J2A acceptance.** J2A production, J2B GPU implementation and J3 **HOLD**. J2B PREP remains accepted design-only.
- **Package integrity / applicability:** `F4.0-J2A-R7-Delivery.zip` **11,422,632 B**, SHA256 `F1E107204DF7DDED692F24D3431EE8A0008060ED655B94988BD3E8736E55E0AB`; ZIP CRC and root manifest **6/6 PASS**. `F4.0-J2A-R7-Evidence.zip` **11,365,820 B**, SHA256 `D2B1EDB1205F1EB8AEF5B03A4C31A91CE7F361E31F6553222E847248067171F1`; CRC and evidence manifest **63/63 PASS**. Incremental seven paths/61,525 B SHA256 `8AFF729C7A09287675E0CA8C7AF6B8813CD1E183BC40FA0C65EACCDF529B85A5`. Full cumulative **24 paths** (2 modified/22 added)/208,742 B SHA256 `A3FA3104E4E265358A6160C0608389E89414B7927E92322CDFEFFAD34A645AD0`. Independently applied **23/23** of cumulative paths in isolated reconstruction, except `XR_3DA.vcxproj` due to lack of unmodified local project bytes; 23 Git blob postimages match patch index; separately live `prypiat` project old blob `56108b14b9170abf7bf109c70061b72fb0d09196` matches patch. Reversed and re-applied R7 incremental; **five R6 source/test files byte-identical** to supplied prefix. Independently built clean-current-HEAD 24-path tree and MSVC compilation **NOT TESTED**. Live HEAD checked `a8c4b2c465e5a113bd1cbb0a5fda00bde21705dc`; later changes relative to R7 documentation baseline are PhysX docs, not DX12 code.
- **Source P2 fix:** `GameDx12J2APreparation.h/.cpp` adds fixed `GameDx12J2AError12` and no-throw scalar `ClearSuccessMetadata`; `SetReasonBestEffort` traps `std::string` allocation failure; `LogBestEffort` formats in a fixed 2048-byte stack buffer and traps exceptions from actual engine `Msg`; both `GameDx12J2A_Run` and `GameDx12J2A_RunForBridge` declared `noexcept`; `GameDx12Bridge::OnFrame` additionally catches and protects its diagnostic `Msg`. Author MSVC R7 actual-production-function-with-VFS/ReadVisual/Msg-shims test **12/12 PASS** for persistent OOM/reason/Msg and bridge adapter; R6 prefix showed three escapes. **The 12/12 fault suite was not run independently here.** No final FAIL log is guaranteed under permanent OOM; correct contract is controlled false + non-None error, zero success metadata, **never a false PASS**.
- **Source P3 single terminal logging:** `GameDx12J2A_Run` owns final timing `result=PASS/FAIL`; bridge uses non-terminal `failure_detail`. Independently inspected supplied game logs: Jupiter default/24/20 each one terminal PASS, 19/8 one FAIL + one failure_detail, no double terminal lines; feature-off Zaton log **zero** `ph_dx12` messages. This is author runtime evidence review, not an independent game run.
- **Source P3 strict capacity + independent CPU:** `ParseVisuals` executes duplicate lookup → `kMaxVisuals` check → `seenIds.insert`; reverse lookup checks seen parent then node budget before insert and charges repeated edges appropriately. Independently GCC C++20 built `dx12levelhierarchy.cpp` + hierarchy oracle and executed **74/74 PASS**; independently GCC C++20 built and executed parser scaling/strict fixtures PASS (incl. 65536 capacity, 65537 fail without extra allocation, duplicate-at-capacity, rollback on bad_alloc, malformed input). Own parser-only Linux median ms 1024: 0.141; 4096: 0.589; 16384: 3.052; 65536: **14.979**. Instrumented allocation harness emits GCC `-Wmismatched-new-delete` warnings due to its custom global new/delete; do not claim warning-free. Supplied MSVC ASan hierarchy 74/74, target9/9, transaction6/6, GR guard/bench are not independently executed.
- **Windows evidence only:** Jupiter sector **129**, root **17431**, default cap24, 20 collected references, 5 validated instances, 4 visible CPU packets, culled visual415, stable hash `EC3EAADD55DFCD6C`, parse4.390ms/total55.933ms, repeat reset epoch4/Jupiter→Zaton teardown/shutdown. 20/24 PASS, 19/8 LimitExceeded with no success counters/hash and one FAIL. Three supplied Release x64 feature builds show output exe without MSB8027/LNK4042; some unrelated C4756/C4723 warnings present; no independent current-HEAD Windows full build or live gameplay.
- **Next gate:** complete independent Codex READ-ONLY **full 24-path R7 cumulative review**, repro resilient OOM and final-log failure semantics, cap boundary and lifetime, build/feature toggles; separately final tech-lead acceptance and explicit user authorization before production staging/commit/push; only afterward Windows postmerge regression and J2B-M0. `J2A-R7-Independent-TechLead-PreReview.md` is the available audit artifact.

### F4.0-J2A R7 — full independent Codex verdict (2026-11-10; BLOCKED — INSUFFICIENT EVIDENCE)

- **Verdict/authority:** independent Codex full cumulative READ-ONLY review reports **BLOCKED — INSUFFICIENT EVIDENCE**, **not REQUEST CHANGES**. No new confirmed Critical/P1/P2/P3/P4 defects with production reproduction in the reviewed scope. This supersedes the earlier `FULL CODEX PENDING` checkpoint, not the historical targeted PASS WITH NOTES. R7 is **NOT ACCEPTED**. J2A production staging/commit/push, J2B GPU implementation and J3 **HOLD**; J2B PREP stays design-only. Source review has not authorized GPU work or merge.
- **Provenance:** review report `F4.0-J2A-R7-Independent-Codex-Review.md` (2026-11-10), uploaded review copy SHA256 `C02E12A5C57CDAC7BB853741611C0476BF7A7E3C831E47A5BAF6FC0A5935DE10`. Author R7 Delivery/Evidence SHA256 and 6/6 + 63/63 manifests independently validated; `git apply --check` and cumulative 24/24 postimage Git blob identities checked in an isolated reconstruction. Reviewer's local remote-tracking ref was stale relative to GitHub; reviewer verified 4 subsequent documentation-only commits up to `fd0d4894`, with no engine-file diff. Later docs-only tech-lead ownership commit `63a006a` does not constitute J2A integration. Re-check actual GitHub HEAD immediately before integration.
- **Independently reproduced:** on Windows x64/MSVC, hierarchy **74/74**, target **9/9**, transaction **6/6**, no-throw **12/12**, parser scaling/strict-budget fixtures, GR scope/preparation, hierarchy ASan **74/74**, no reported ASan faults. Checked R7 no-throw under persistent OOM/reason/throwing logger in production functions with test shims; no escaped exception or false PASS in tested paths. Historical R1–R6 issues **CLOSED only in tested fixtures/scope**; full real-engine/VFS/GR contract not established. Independent `feature-off/on/camera-on` full engine builds and actual game runtime **NOT RUN**; their logs are **author evidence only**.
- **Open evidence gate E1 — real VFS cleanup:** audit all reachable `CLocatorAPI::r_close`/reader destructor implementations and `dx12scopeguard.h` destructor during exception unwind. Determine from production callers/contracts and/or isolated real-VFS fault test whether cleanup can throw and cause `std::terminate` inside noexcept cleanup. Do not invent a P2 absent a reachable failing case. Any confirmed defect requires a separate minimal corrective patch/review.
- **Open evidence gate E2 — GR and lifecycle:** verify actual owner-thread-only execution of `GameDx12J2A_Run`/`RunForBridge`, GR `Submit/Wait/Drain` and `g_j2aJobs` init/shutdown; trace `OnFrame`, level teardown, reset, session/epoch and repeated calls. Prove accepted jobs finish before destroying snapshots, job group, level or pool, including submission failure. Shim-only results are insufficient for final lifecycle claim; independent source/call-graph audit and focused real-backend tests required.
- **Open evidence gate E3 — full Windows game/build:** independently rebuild feature-off, feature-on and camera-on from exact R7 24-path postimages; record command, toolchain, build exit, output hashes, import/toggle boundaries, MSB8027/LNK4042 and test-only macro isolation. Independently check Jupiter default/20/19, reset-before/after, Jupiter→Zaton teardown/shutdown and feature-off DX11/R4 Zaton Present; if game access unavailable, an explicitly scoped equivalent instrumented trace must be reviewed and approved independently, with remaining limitations stated. Author-provided screenshots/logs are not independent execution evidence.
- **Open evidence gate E4 — production dependencies:** finish call-chain and exceptional-path review, malformed-input and budget checks relevant to production, and source/Git current-HEAD applicability. No requirement to prove all theoretical faults impossible; acceptance demands sufficient evidence for documented reachable engine behavior and failure contract.
- **Performance note:** author one-shot Jupiter CPU preparation `parse=4.390ms/total=55.933ms` is not GPU frametime or FPS. The synchronous VFS/parse work in `OnFrame` is a nonblocking J2A CPU-prototype risk and must be budgeted/removed from steady game frame path before J2B/J3 scaling.
- **Next decision:** request a narrow **R7 Evidence Closure** package, not a new feature or speculative R8 rewrite: VFS/GR/lifecycle trace + real-engine/build/runtime checks, exact logs, SHA manifests and no production edits unless a reachable confirmed defect is found. Then Codex independent READ-ONLY re-review of those gates and explicit final tech-lead acceptance. Only afterward ask project owner for separate permission to integrate; post-merge Windows regression precedes J2B-M0 and J3 stays HOLD.

### F4.0-J2A R7 — Evidence Closure delivery and Tech Lead artifact audit (2026-11-10; READY FOR CODEX RE-REVIEW / NOT ACCEPTED)

- **Disposition:** DeepSeek supplied `F4.0-J2A-R7-EvidenceClosure-Delivery.zip` plus `F4.0-J2A-R7-EvidenceClosure-RawEvidence.zip`, with recommendation **READY FOR INDEPENDENT CODEX RE-REVIEW**. Tech Lead independently checked delivery/raw ZIP SHA-256, ZIP CRC, combined `MANIFEST.sha256` **99/99 PASS, 0 missing, 0 mismatch**, and reviewed representative VFS/GR/build/runtime logs. These validate package integrity and internal evidence consistency; **Windows builds/game runs are author execution, not independently replayed by Tech Lead or Codex**. Previous full Codex **BLOCKED — INSUFFICIENT EVIDENCE** verdict stands until a new independent written verdict. No J2A code/PhysX/GR implementation was changed for this closure.
- **Artifacts:** Delivery **498,081 B**, SHA256 `F55496803AFAF32EB5748A02EBF753F3985180D3E2091349264B8D565C2CB4B4`; RawEvidence **65,734,876 B**, SHA256 `B50B517AC37E0E68A2B39FFF91F637A07B6B183581011DF4F3C6CF3537F79037`; combined manifest SHA256 `E3AEB7936F117FFF8D83B8F61BBC54E0183F85A293AD3B85E6AF19F379B8DDBE`, 99/99. R7 cumulative **24 paths** SHA256 `A3FA3104E4E265358A6160C0608389E89414B7927E92322CDFEFFAD34A645AD0`, author postimages 24/24, source snapshot `E29522404A21ADA0A3415DDE6E0733F2F4FA0FF611CD1F02B28621247418C1ED`. Worktree reconstruction was at `3be661d1a` before later docs-only changes; revalidate current HEAD before any integration. Main checkout `42b8124e5`, staged=0 per author unchanged status hash.
- **E1 — author PASS with explicit limits:** audited production `ReadVfsFile`/scope guard/`CLocatorAPI::r_close` and Release reader destructors; scope guard test PASS; production `GameDx12J2A_Run` with **VFS shim** tested missing `level`/`level.geom`, zero/oversize and allocation failure without false PASS; real engine `-file_activity` J2A success and no `level`/`level.geom` in open-file shutdown dump. Independent runtime logs reviewed but these observations alone do not prove all allocation failures in actual engine `r_open`. Standalone `xrCore.lib` `FS._initialize` probe failed outside engine bootstrap before reader open: **UNVERIFIED**, not a confirmed J2A bug. Potential engine `-file_activity` open-side allocation risk noted by author, not reproduced.
- **E2 — author PASS WITH LIMITATIONS:** owner-thread `OnFrame`→`RunForBridge`→`Run`/GR `Wait` and owner-thread Shutdown source graph; public GR backend probe **10/10**, `callback_threads=3`, worker exception rethrow, 24/24 accepted tasks drained on shutdown, re-initialize/reuse; actual runtime default/reset/repeated Jupiter sessions and teardown logs show 1/2 terminal PASS as expected, matching stable hash. **Live-engine GR Submit/Wait fault injection UNVERIFIED**, no safe hook; Codex must determine whether production call graph, public backend probe and runtime trace satisfy the contract.
- **E3 — author PASS, log/file spot-check:** three full Windows Release x64 MSVC Rebuilds (feature-off/feature-on/camera-on), reported exit 0 and `MSB8027=0`/`LNK4042=0`; actual three `xrEngine.exe` in raw evidence matched SHA256 respectively `E87F456B87C318C4F134440D829E6A0BEE98841612A552DCA2AB712327BB5694`, `2263683733E11725B80CF40B6CAB6C159AE7494938A89492B4B723B829AE1E20`, `3C1546CAD9E1F229EB306BFA2602EB0EEAE6462C40705735AF863D436B3D90DA`. Author Zaton feature-off R4 Present and `ph_dx12=0`, Jupiter default/24/20 PASS, cap19/8 LimitExceeded one terminal FAIL, reset/teardown, Jupiter→Zaton and repeat two-session same hash `EC3EAADD55DFCD6C`. Log spot-check confirms default/repeat terminal counts and cap19 failure detail. Isolated worktree used 12 read-only third-party junctions; verify reproducibility/environment and binary-source association in Codex re-review.
- **E4 — author PASS WITH NOTES:** CPU-only synthetic `Resource12{visualId,1}`, PSO/material placeholders `{1,1}`; no GPU resource/Draw/residency or postmerge native D3D12 acceptance claimed. Independently maintained DX11/R4 fallback evidence. No confirmed new reachable Critical/P1–P4 in author scope. CPU one-shot Jupiter preparation now ~59ms, with VFS ~48ms (~82%): **diagnostic frame stall risk** for future production; loading-phase immutable snapshot/caching remains future J2B design work, not an R7 change.
- **Independent next gate:** Codex **STRICT READ-ONLY focused E1–E4 evidence re-review**, examine the actual bundled source/GR probes and their representativeness, check `-file_activity` semantics, verify build snapshot and MSVC outputs, independently confirm runtime log assertions, and explicitly decide whether remaining UNVERIFIED live GR/standalone VFS coverage is acceptable for J2A one-shot or must remain BLOCKED. Demand focused reproducible evidence, not speculative defect reports or unwarranted new R8. Produce `PASS` / `PASS WITH NOTES` / `REQUEST CHANGES` / `BLOCKED — INSUFFICIENT EVIDENCE` with E1–E4 per-gate decisions and exact references. Until then J2A **NOT ACCEPTED**, production staging/commit/push **HOLD**, J2B GPU/J3 **HOLD**, J2B PREP design-only; separate final Tech Lead decision/owner authorization required after favorable verdict.

### F4.0-J2A R7 — independent Evidence Closure re-review + final Tech Lead pre-integration acceptance (2026-11-10; PASS WITH NOTES / ACCEPTED WITH NOTES; PRODUCTION HOLD)

- **Verdict and limits:** independent Codex `F4.0-J2A-R7-EvidenceClosure-Independent-ReReview.md` (SHA-256 `778A03C3AB18E063E812BDDDC2897A06FD5B963D79B7FED79D93C970320ED131`) returned **PASS WITH NOTES**, superseding its earlier `BLOCKED — INSUFFICIENT EVIDENCE` **only for the opt-in, owner-thread, synchronous CPU-only one-shot J2A R7 diagnostic**. After review of the full report, Tech Lead records **FINAL PRE-INTEGRATION ACCEPTED WITH NOTES** for this narrow scope. This is **not a production implementation acceptance, not a GPU acceptance, and not authorization to modify, stage, commit, merge, or push J2A production code**. There were no new confirmed Critical/P1/P2/P3 faults in the independently reviewed scope. Earlier R6 REQUEST CHANGES and R7 evidence BLOCKED remain historical records, with their successor decision stated here.
- **Independent evidence:** earlier cumulative-source/MSVC CPU tests hierarchy **74/74**, target **9/9**, transaction **6/6**, persistent no-throw **12/12**, parser scaling/capacity and GR prep **PASS**, hierarchy ASan **74/74**. Current re-review independently rebuilt and ran VFS failure probe **5/5**, scope-guard **5/5**, production **GR backend** lifecycle probe **10/10** with drain, callback/rethrow and reinit. Verified Evidence Closure Delivery SHA256 `F55496803AFAF32EB5748A02EBF753F3985180D3E2091349264B8D565C2CB4B4`, RawEvidence `B50B517AC37E0E68A2B39FFF91F637A07B6B183581011DF4F3C6CF3537F79037`, combined SHA manifest **99/99 PASS**, Git patch postimages **24/24**, three executable SHA256s and PE dependencies. Three full MSVC Release builds and live Zaton/Jupiter game runs were **performed by DeepSeek, not independently rerun by Codex**; Codex inspected original logs, binary bytes, imports, screenshots and source identities.
- **E1 — ACCEPTED WITH NOTES:** source audit of `ReadVfsFile`→`FS.r_open`→scope guard→`FS.r_close`, real reachable reader destructors and guard; VFS failure probe 5/5, guard 5/5. Real `-file_activity` shutdown registry lacks active Jupiter `level`/`level.geom` entries in the author success run, not proof against all failure-path leaks. **Unverified nonblocking risk:** `LocatorAPI::_register_open_file` may allocate after reader ownership is obtained but before `r_open` returns; hypothetical OOM at this engine-wide registration boundary could bypass J2A's post-open guard. No reachable confirmed leak established; to claim general engine-wide OOM safety, test registration-failure ownership separately. Standalone `xrCore` probe failed before VFS open due to missing engine bootstrap, not treated as J2A bug.
- **E2 — ACCEPTED WITH NOTES:** actual owner-thread OnFrame/Run/Shutdown routes and GR JobGroup Submit/Wait/Drain call graph reviewed; genuine GR backend probe 10/10 and author repeated session/epoch/reset/teardown logs align. **Not tested:** forced live-engine GR backend Submit/Wait failure and reset *while a Jupiter J2A attempt is pending*. The supplied `reset-before` actually reset Zaton before Jupiter level-ready and does **not** demonstrate pending Jupiter cancellation. This is an explicit future regression scenario before widening lifecycle contract; no confirmed data race in supported owner-thread one-shot.
- **E3 — ACCEPTED WITH NOTES:** DeepSeek's feature-off/feature-on/camera-on x64 Release Rebuild logs (MSBuild reported exit 0, no MSB8027 or LNK4042), binary hashes, PE imports independently verified by Codex, but full rebuilds and game runtime remain **author execution evidence**. Zaton feature-off DX11/R4, Jupiter default/24/20 PASS, 19/8 LimitExceeded with zero success metadata, repeated sessions (same hash `EC3EAADD55DFCD6C`) and teardown were inspected in supplied logs; no independently launched gameplay or full independent rebuild.
- **Evidence corrections:** `-file_activity` `----total count = [14550]` is `g_open_files` **registry vector size, not active open-reader count**; report notes **3,635 `fname:` lines** in the printed dump. Fixture `PARSER_SIZE 1024/65536` indicates **visual entry counts, not bytes/KiB**. The two-run same-process Jupiter times are **61.508/59.071 ms**; `59.279 ms` belongs to a different default run. Correct these metadata labels in subsequent evidence publications, without changing original historical logs.
- **E4 — ACCEPTED WITH NOTES:** J2A `Resource12`/material/PSO identities are synthetic CPU placeholders, not GPU VB/IB registry handles, residency or Draw. One-shot synchronous VFS/read/parse/GR on `OnFrame` is accepted only as an opt-in diagnostic with measured total wall time roughly **59 ms** and VFS portion roughly **48 ms** in author's default run; **not a gameplay frame-time budget** and not suitable as a recurring update path. Before J2B-M0 specify cold/warm/p95 budget and preloading outside the gameplay critical frame, resource/session/device-generation ownership, actual geometry/material/PSO identities, GPU upload/fence completion and reset/removal.
- **Next controlled gate:** (1) Tech Lead records this pre-integration verdict (this entry); (2) **explicit project-owner authorization** is required for a narrowly scoped integration of the exact 24-path cumulative R7 snapshot; do not auto-commit/push; (3) prepare and review isolated merge/apply diff against the *then-current* remote `prypiat` and PhysX changes, verify toggles/feature-off compatibility, production/test-only macro isolation and source hashes; (4) after approved staged integration, independently evaluate postmerge Windows full builds, Jupiter default/limit/repeat/reset/teardown and Zaton DX11/R4 GPU Present; (5) only then issue a separate **J2A production acceptance** decision and consider J2B-M0 compatibility gate. **J2B GPU implementation and J3 remain HOLD**.

### F4.0-J2A R7 — project-owner authorization to begin controlled production integration (2026-11-10; START AUTHORIZED / NOT INTEGRATED)

- **Authorization:** project owner explicitly approved starting controlled R7 integration into `prypiat` after the independent `PASS WITH NOTES` and final tech-lead pre-integration `ACCEPTED WITH NOTES`. This authorizes preparatory work and verification on the exact **24-path R7 cumulative patch** (SHA256 `A3FA3104E4E265358A6160C0608389E89414B7927E92322CDFEFFAD34A645AD0`) for the **opt-in, synchronous owner-thread CPU-only J2A one-shot diagnostic**. It is not an unconditional acceptance of a pushed revision, not an authorization to start J2B/J3, and not a claim that any production integration has already occurred.
- **Baseline:** GitHub `prypiat` HEAD at authorization checked as `64bec12b7dc7e54bb6741dcb240576b759e4e04b` (roadmap-only last update), but DeepSeek must fetch the actual remote HEAD immediately before isolated reconstruction and compare engine blobs/patch compatibility. Do not overwrite other existing local worktrees, PhysX changes, or WIP; preserve `AGENTS.md` scoped-read rule.
- **Integration gates:** (G0) clean isolated worktree/branch from real remote HEAD, patch SHA, exact 24 paths/postimages and cumulative diff audit; (G1) feature-off/on/camera-on x64 MSVC builds and test-only macro exclusion; (G2) independently rerun CPU hierarchy 74/74, target 9/9, transaction 6/6, no-throw 12/12, parser/strict-budget/GR and ASan; (G3) isolated real-game Jupiter default/24/20 and 19/8, repeat/reset/teardown/shutdown and Zaton feature-off DX11/R4 Present, error logs and session/epoch; (G4) independent Codex READ-ONLY integration-diff review and tech-lead decision; (G5) only after G0–G4 PASS/accepted notes, authorized controlled staged commit/push and verify remote SHA, with a separate post-push Windows/R4 regression and final **J2A production acceptance** review.
- **Hard stop:** on patch conflict, unaccounted engine changes, mismatch in source hashes, new reproducible Critical/P1/P2, failed builds or regressions, publish nothing; prepare minimal finding and evidence for tech-lead review. Do not silently rebase/drop PhysX changes; no unreviewed refactor, no second GR scheduler, no GPU J2B or J3 tasks, no roadmap edits by DeepSeek/Codex.
- **Status at time of this documentation commit:** **START AUTHORIZED, IMPLEMENTATION/INTEGRATION PENDING.** No J2A production files staged, committed or pushed as part of this document update. J2B PREP remains design-only; J2B GPU and J3 remain HOLD.

### F4.0-J2A R7 — Controlled Integration PrePublish G0–G4 delivery (2026-11-10; READY FOR INDEPENDENT G5 / G6 HOLD)

- **State and scope:** after project-owner permission, DeepSeek prepared `integration/f4-j2a-r7` in isolated `D:\OGSR_J2A_R7_Integration` from GitHub `prypiat` HEAD `72657ca539316a2080de047b8a1f70e76ec8b5e6`, applied exact R7 cumulative patch into working tree **without staging, committing or pushing any J2A code**. External local main checkout later switched to `02d2a003d` by a different process per author; original tracked/untracked status hash reportedly unchanged. Remote `prypiat` verified by Tech Lead at the time of this documentation update: `72657ca...`. All worktree and source Git claims for Windows environment are author evidence, not Tech Lead remote staging access. **G0–G4 author execution complete; G5 means pending independent Codex integration review, not completed G5 approval.** G6 remains HOLD.
- **Package integrity verified by Tech Lead:** Delivery ZIP **688,386 bytes**, SHA256 `23B0E6E54C741D37AF90BAEBA2DED27BEC179F8DD84786AC4E1B5A0FE78F629D`; RawEvidence ZIP **67,645,383 bytes**, SHA256 `572617A045513CA79100A3597CAD3EB4C758056A4FF745F7D598213B64B79E97`; ZIP CRC PASS and combined `MANIFEST.sha256` SHA256 `F02A7F10982EE1982B35747A20C2CC7C5E0C0A21E79D70D656794228BE4CEAF7`, **121/121 PASS**, 0 missing/mismatched. Both bundles contain the full prepublish report, source identity, patch/diff, build/test logs, 3 binaries, original J1 runtime evidence and preserved first harness error.
- **Source identity verification:** original `F4.0-J2A-R7-Cumulative.patch` SHA256 `A3FA3104E4E265358A6160C0608389E89414B7927E92322CDFEFFAD34A645AD0` and integrated `git/integration.diff` SHA256 `1DA90AA1727EB093D004C5D2BEB7E60D8A992A70FAE917EBE57A3DD0B73C7ECF`; 24 paths exactly identical across two patches, and **all 24 unified-diff hunk bodies identical** in independent archive audit, 22 new + 2 modified, `+5451/-4`. Integration diff is **UTF-16LE** because of the export method; decode/convert to UTF-8 before passing to Git or reviewing as text. Author confirms 24/24 Git blob postimages and per-file SHA matches; historical aggregate `E2952240...` cannot be reproduced by the documented method; recalculated aggregate `DD5DB4F8...`. This is a provenance metadata issue, NOT a confirmed source divergence.
- **Build/CPU author tests with validated supplied artifacts:** 3 complete x64 Release MSVC Rebuilds (feature-off/on/camera-on), author exit=0 and no `MSB8027`/`LNK4042`; Tech Lead recomputed PE EXE SHA256 and verified 64-bit PE headers, supplied build logs have no searched fatal errors. EXE SHA256: off `7A3F083200F9F67DB19C2009BD944E11D008E9B7D0CD14AF52C3EE357047D1FB`; on `567A7BA9423F58F8CC66AC7A66167DD43BBA4A7DA687CF73A1EEEF41CDFE0C53`; camera `A228007685D166FC71D48AE68327DAFA06F1CE7F12CC525241C2CC21FF76864D`. Feature-off supplied PE import report excludes `d3d12.dll`; CPU hierarchy **74/74**, target **9/9**, transaction **6/6**, no-throw **12/12**, parser/GR, GR backend **10/10**, VFS **5/5**, guard **5/5**, ASan hierarchy **74/74** author logs. Independent Windows rebuild and runtime execution by Codex **not yet performed for this integration snapshot**.
- **Game/runtime and J1 preservation in author logs:** feature-off Zaton DX11/R4 Present with no `ph_dx12`; Jupiter default cap24 collected20/validated5/visible4/culled1, packet hash `EC3EAADD55DFCD6C`, author total **71.744ms** in default sample (VFS57.859ms); cap24/20 PASS, cap19/8 LimitExceeded code6 and success metadata/hash zero, one terminal FAIL and one detail; two Jupiter sessions stable hash/session epoch, reset after J2A and level teardown; J1 camera capture visual9 actual `DrawIndexedInstanced(1314,1)` to offscreen target, fence3, `gpu_completed=1`, nonclear `10623/4096000`, Debug Layer/GBV InfoQueue error/corruption/lifetime=0, R4 Present, reset-after-Draw refused second draw. First J1 harness test prematurely matched Zaton `diagnostic skipped`, preserved as **test-only harness issue** with successful corrected rerun.
- **Still NOT verified and not in one-shot acceptance:** reset while Jupiter J2A pending; J1 reset-before-Draw camera harness; live-engine GR Submit/Wait fault injection; engine-wide VFS `_register_open_file` OOM. J2A is CPU-only with synthetic material/PSO/resource IDs; no 4-object native GPU draw or GPU residency. Synchronous diagnostic preparation ~50–72ms is not an acceptable recurring gameplay frame budget; requires separate loading-phase/budget design for J2B.
- **Next strict gate:** Codex independent **READ-ONLY G5 review** of the exact integration diff and build/runtime provenance from these archives, including UTF-16LE decoding, 24 source postimages, no dropped branch changes, feature-off and J1 preservation, source aggregate discrepancy, and documented unverifiables. Codex verdict `PASS` / `PASS WITH NOTES` / `REQUEST CHANGES` / `BLOCKED`, with precise findings; then Tech Lead GO/NO-GO. **Do not stage/commit/push automatically.** On positive GO, compare new remote HEAD, create exactly the approved 24-path commit, non-force push, then post-push Windows/CPU/GPU R4 regressions before separate J2A production acceptance. J2B GPU/J3 **HOLD**; roadmap maintenance by ChatGPT only.

### F4.0-J2A R7 — independent Codex G5 result and Tech Lead publication decision (2026-11-10; G5 ACCEPTED WITH NOTES / G6 CONDITIONAL GO, NOT AUTHORIZED TO PUSH)

- **Decision:** independent `F4.0-J2A-R7-Integration-Independent-Codex-G5-Review.md` full report, SHA256 `DB533484CB68D0A4D348B624F39839E818437DA892B2A689E68DE787CE51B0AD`, concludes **PASS WITH NOTES**, `YES WITH CONDITIONS` for G6. Tech Lead reviewed the report and **ACCEPTS G5 WITH NOTES**, issues a **technical CONDITIONAL GO** for preparing to publish the *same exact 24-path R7 source*, subject to all pre-push gates. **This is not the owner's separate authorization to commit/push.** No J2A code is staged, committed or pushed by this documentation update. G6 is currently **AWAITING OWNER APPROVAL**; J2B GPU/J3 remain HOLD.
- **G0/G1 — independently verified:** `integration/f4-j2a-r7` isolated branch at base `72657ca539316a2080de047b8a1f70e76ec8b5e6`, stage=0, engine changes 24 expected paths (22 added/2 modified), `git diff --check` PASS. Actual 24 Git blob postimages, 24 raw per-file SHA256, 24 decoded UTF-16LE diff hunks and original cumulative patch all MATCH. Historical `E295...` aggregate not reproducible because original aggregation algorithm not documented; deterministic verified alternative `DD5DB4F8AA856475492F05EC651AFA0713F1BC223EA57688E86F916BFF6FF44B`; no source bytes mismatch. Prepublish combined archive manifest 121/121, CRC/SHA verified. GitHub remote `prypiat` at decision `2254931932faf43bc3eebf14da9e6cc81c03a673` is one **docs/08-roadmap.md-only** commit ahead of integration base, no engine changes. DeepSeek must re-fetch HEAD immediately before any eventual commit/push and preserve all new documentation.
- **G2/G3 — evidence classification:** Codex read original author MSVC x64 Release feature-off/on/camera-on Rebuild evidence and independently verified three PE32+ hashes/imports (feature-off `d3d11/dxgi`, no `d3d12.dll`; feature-on/camera-on D3D12 imports). Builds/gameplay **NOT independently rerun by Codex at G5**. CPU hierarchy74/74, target9/9, transaction6/6, no-throw12/12, hierarchy ASan74/74, parser/budget/GR prep, VFS5/5, scope guard5/5, GR backend10/10 had been independently reproduced by Codex **previously on byte-identical 24 source files**; G5 confirmed matching bytes, did not rerun all suites in this worktree.
- **G4/J1:** Codex verified author Jupiter CPU packets visual 9/105/106/107, 20 collected, 5 validated, 4 visible, 1 culled, deterministic hash `EC3EAADD55DFCD6C`; cap24/20 PASS, cap19/8 LimitExceeded code6 and zero success hash; Zaton feature-off DX11/R4 evidence and repeated Jupiter sessions/reset-after/teardown. Codex independently decoded the supplied J1 readback PNG clear RGBA (8,13,23,255), 2560x1600, finding **10623/4096000** nonclear pixels, same as log; J1 Draw/fence3/Debug Layer GBV InfoQueue errors=0 came from **author GPU run**, not independent GPU execution. **Combined J1 + J2A in one session NOT TESTED:** J1 harness explicitly removes `OGSR_DX12_J2A_GEOMETRY` while running; do not claim joint compatibility from separate passes. Include combined opt-in regression in post-push acceptance before declaring coexistence.
- **Remaining accepted narrow-contract notes:** VFS `_register_open_file` open-time OOM ownership; live engine GR Submit/Wait forced failure; reset while Jupiter J2A is pending; camera J1 reset-before-Draw; full Codex MSVC/game independently not rerun; diagnostic one-shot 50–72ms CPU cost is not a steady-state game budget. No confirmed new Critical/P1/P2/P3/P4 defects blocking the **opt-in owner-thread synchronous CPU-only one-shot J2A** integration. Do not extend acceptance to async J2A, GPU residency, J2B GPU or J3.
- **Conditional G6 pre-push gate:** require the project owner's explicit **commit/push** approval and final actual remote HEAD check; preserve doc commits; inspect any intervening engine diffs, STOP if overlap/conflict; construct one clean reviewed 24-file source tree based on current remote, verify staged Git blob/per-file hashes 24/24 and `git diff --cached --check`, production flags and test-only macro isolation, no PhysX/clouds/generated/extra files. Reject force push or unexpected divergence; re-run affected tests/source review if source changed. Only when every gate remains satisfied may DeepSeek make one atomic non-force commit/push and verify remote SHA. If gates fail, STOP and report; Tech Lead must reconsider GO.
- **Post-push acceptance gate:** independently verify published commit/tree, full feature-off/on/camera-on MSVC rebuild, CPU hierarchy/target/transaction/no-throw/parser/budget/VFS/GR/ASan, Jupiter default/20/19 and repeat/reset/teardown, Zaton DX11/R4 Present without J2A, J1 visual9 GPU Draw/fence/readback PNG/InfoQueue GBV and R4 Present. Specifically exercise J1+J2A both opt-in in same session before claiming joint support, and maintain explicit status of untested pre-draw/pending resets. Archive hashes/logs/exit codes. **J2A production ACCEPTANCE requires a separate Tech Lead decision after post-push validation**. J2B GPU/J3 remain HOLD.

### F4.0-J2A R7 — project-owner G6 controlled commit/push approval (2026-11-10; APPROVED / IMPLEMENTATION PENDING)

- **Explicit permission:** after independent Codex G5 `PASS WITH NOTES` and Tech Lead conditional GO, the project owner approved executing **G6: exactly one atomic production commit and ordinary non-force push** to `prypiat` of the pre-reviewed J2A R7 **24-path cumulative patch** SHA256 `A3FA3104E4E265358A6160C0608389E89414B7927E92322CDFEFFAD34A645AD0` (22 additions, 2 modifications). This permission does **not** authorize unrelated source edits, force pushes, rewriting branch history, PhysX/cloud changes, J2B GPU, J3, or automatic production acceptance.
- **Mandatory pre-push stop gates:** verify actual remote `prypiat` HEAD after this docs-only approval commit, compare against isolated worktree base `72657ca539316a2080de047b8a1f70e76ec8b5e6`; retain all later docs and detect any intervening engine changes; if overlap, unknown diff, or stale remote semantics, STOP instead of auto merge/rebase; stage only exact 24 approved files; verify `git diff --cached --check`, 24 Git postimage identities, hashes and production macro gating; ensure no staged roadmap, PhysX or other files; check fast-forward branch and avoid `--force`; collect source identity and commit/tree SHA.
- **Publication and next gate:** if all gates stay PASS, DeepSeek may commit/push once, then independently query remote GitHub HEAD and ensure the published commit and exact 24-file source patch match approval. Immediately run post-push full Windows x64 Release feature-off/on/camera-on builds, CPU/ASan/VFS/GR, Jupiter default/cap limits/repeat/reset/teardown, DX11/R4 Zaton Present and existing J1 offscreen DX12 diagnostic. **J1-only and J2A-only tests are not equivalent to a J1+J2A both-on combined runtime test**; require joint test before claiming coexistence. DeepSeek must report post-push evidence and cannot declare J2A production accepted; Tech Lead records separate production acceptance and updates roadmap.
- **State at approval:** G6 not yet executed by the documentation change. Existing G5 source/evidence verified; **J2B GPU and J3 HOLD**, J2B PREP design-only.

### F4.0-J2A R7 — G6 publication + G7 post-push acceptance (2026-11-10; PRODUCTION ACCEPTED WITH NOTES — CPU-only owner-thread one-shot)

- **Final tech-lead decision:** F4.0-J2A R7 **PRODUCTION ACCEPTED WITH NOTES** **strictly for the opt-in synchronous owner-thread CPU-only one-shot diagnostic preparation**. Existing G5 independent Codex `PASS WITH NOTES` and Tech Lead pre-integration `ACCEPTED WITH NOTES` remain historical predecessors. DeepSeek performed G6 controlled ordinary non-force commit/push and G7 Windows regression. Tech Lead independently inspected the actual GitHub commit, all 24 postimage Git blobs, both delivered archives and original logs/executables/PNGs before recording this decision. This is **not** an acceptance of full native game DX12, J2B four real GPU draws, GPU J2A residency or J3 parallel command recording.
- **Publication independently confirmed:** current GitHub `prypiat` HEAD at audit `b484f8d795cfdbe37ea29e2282c1f4d18035e648`, exact parent `3f5e00d2306d14869988514ad59845ead4971650`, Git tree `d3bcf1bb4331e9bcf69c9d7d9a35c2f0c31364ef`. One integration commit changed **24 paths exactly (22 added, 2 modified)**, **+5451/-4**, no roadmap/PhysX/cloud files. All **24/24 published Git blob SHAs** fetched from GitHub and independently matched the R7 package source-identity table. Canonical cumulative patch SHA256 `A3FA3104E4E265358A6160C0608389E89414B7927E92322CDFEFFAD34A645AD0`, staged/commit diff SHA256 `1DA90AA1727EB093D004C5D2BEB7E60D8A992A70FAE917EBE57A3DD0B73C7ECF` (UTF-16LE export). Ordinary push exit 0 and no force per author log, GitHub remote HEAD confirmed independently. **This documentation update is a subsequent docs-only commit and does not change the accepted production source SHA.**
- **Evidence package integrity independently confirmed:** `F4.0-J2A-R7-G6G7-PostPush-Delivery.zip`, 689,612 B SHA256 `A35D9B93C1DD5806AC941071F3707F29091111213F877C11D91D4832F06B02EF`; `F4.0-J2A-R7-G6G7-PostPush-RawEvidence.zip`, 69,482,347 B SHA256 `C9AA16287C565E64F6A1067698C64E7AD64355358B5D51AB2A5E8E5EDFDFC11D`. Both ZIP CRC PASS. Combined `MANIFEST.sha256` SHA256 `F60193A7FFE842F2103078FA127D44D8EB0B29FDF75806050E9FE4CD150692C2`; **130/130 file SHA256 matches, 0 missing, 0 mismatched**.
- **Three author post-push full MSVC Release x64 Rebuilds (logs inspected, NOT independently rerun):** feature-off binary SHA256 `E426AFDF6E80036A467ECDFCB0839325AF6143AB3A0C648AEBE6CB83EF134C8B` (31,456,768 B; real PE import directory contains `d3d11.dll`/`dxgi.dll`, not `d3d12.dll`); feature-on `B9383BE6798CCC9B1BD461F0A5FA3A17E21D9E0B03921C40DC64E6647354F5F1` (31,719,424 B; `d3d12.dll` imported); camera-on `9773764B89185BCBA063C3E47BD34F167CE4562E05719FA6863F7FEDBEEC20AC` (31,734,784 B; `d3d12.dll` imported). Tech Lead independently recomputed all binary SHA and parsed PE import directories; logs/exit files report 0 errors, `MSB8027=0`, `LNK4042=0`, exits 0, MSVC 19.44 / Windows SDK 10.0.26100.0.
- **Author G7 CPU/regression evidence checked:** hierarchy **74/74** and MSVC ASan hierarchy **74/74**, target **9/9**, transaction **6/6**, persistent no-throw **12/12**, parser/capacity PASS, GR preparation PASS, genuine GR backend probe **10/10** with 3 worker callback threads, VFS failure **5/5**, scope guard **5/5**, all author test exit codes 0. Independent Codex earlier reran these CPU probes on byte-identical R7 sources; Tech Lead did **not** independently rebuild or execute Windows tests in this post-push environment.
- **Author G7 in-game evidence checked from original logs:** Jupiter default sector129/root17431, 20 collected, 5 validated, 4 visible CPU packets visual **9/105/106/107**, 1 culled, packet hash `EC3EAADD55DFCD6C`; default/24/20 PASS, 19/8 `LimitExceeded` code6 with success metadata/hash zero, exactly one terminal FAIL and one detail; repeated Jupiter session two PASS with matching hash, reset-after, Jupiter→Zaton teardown/shutdown; feature-off Zaton scene/HUD R4 Present and `ph_dx12=0`. CPU wall time on default **58.601ms** (VFS **45.656ms**); across author runs ~49–66ms is an allowed one-shot diagnostic stall, NOT a production per-frame budget.
- **J1 and J2A coexistence specifically verified from supplied game evidence:** camera-on with both opt-in flags enabled in the **same Jupiter session2/epoch3**, J2A exactly one begin/terminal PASS and hash `EC3EAADD55DFCD6C`, four visible CPU packets, J1 precisely one `DrawIndexedInstanced(1314,1)` visual9, fence3, `removed=0x00000000`, `gpu_completed=1`, image gate PASS, Debug Layer/GBV InfoQueue `error=0/corruption=0/lifetime=0`, R4 Present, reset-after no second Draw, teardown/shutdown. Tech Lead decoded the separate and combined 2560x1600 readback PNGs: both **10,623/4,096,000 nonclear pixels**, byte-identical PNG SHA256 `0CB64B6E3D69A29591D5A3C49BE11AE8F6C0BEC5B075CC43B85ADA8720580398`; this independently confirms image content **not** an independently executed GPU draw. No full native DX12 gameplay Present claimed.
- **Open nonblocking notes / scope restriction:** engine-wide VFS `_register_open_file` registration-time OOM ownership **UNVERIFIED**; forced live-engine GR Submit/Wait failure **UNVERIFIED** (public backend probe available); reset while pending Jupiter J2A **NOT TESTED** (current one-shot synchronous path), J1 camera reset-before-draw harness **NOT TESTED**, one-shot synchronous CPU preparation ~49–66ms may stall that frame, historic aggregate `E295...` mismatch is a metadata ambiguity superseded by 24/24 independent blob verification. These do not invalidate the documented opt-in one-shot contract; they must not be misrepresented as universally solved or extended to asynchronous/steady-state execution.
- **Next milestone:** do **J2B-M0 CPU/source/asset compatibility audit first**, validating the exact Jupiter visuals **9, 105, 106, 107** via existing `ReadVisual` + `BuildXrayLevelAsset12` semantics (vertex declarations/stride/index/base offsets, unsupported formats, bounds) and plan genuine GR registry handles / session+epoch+device-generation, D3D12 owner-thread resource uploads/fence-driven lifetime and preloading outside `OnFrame`. Define a cold/warm/p95 CPU stall budget and per-visual evidence plan. **J2B PREP design only; J2B GPU implementation and J3 remain HOLD** until independent M0 results and an explicit new technical/project-owner authorization. Preserve DX11/R4 and J1 fallback; four J2A CPU packets are **not** four GPU draws.

### F4.0-J2B-M0 — launch of CPU/source compatibility and ownership audit (2026-11-10; AUDIT AUTHORIZED, GPU IMPLEMENTATION HOLD)

- **Gate authorization:** after J2A R7 source was published (`b484f8d795cfdbe37ea29e2282c1f4d18035e648`) and narrowly production accepted with notes, project owner requested continuation; Tech Lead opens **M0 audit/isolated CPU verification ONLY**. DeepSeek may inspect source, read actual Jupiter `level`/`level.geom` through a controlled isolated test, build CPU-only harnesses and prepare a reviewable report/evidence pack. **Do not modify/stage/commit/push production; do not implement J2B native GPU Draw/upload, new registry or J3 parallel command recording.** ChatGPT remains roadmap editor.
- **Code-based compatibility basis (verified live `prypiat`):** `ogsr_engine/Layers/xrRenderDX12/dx12xraylevelgeometry.h/.cpp` `xraylevel12::ReadVisual` exposes one strict MT_NORMAL shared-container visual with copied vertex bytes, uint16 base-relative indices, original VB/IB offsets and computed bounds/sphere. `dx12xraylevelasset.cpp` `BuildXrayLevelAsset12` **requires exactly `vertex_stride == 32`**, finite position float3 at offset0, index count nonzero/multiple of3 and all indices within the compact vertex range; it checks bounds/sphere and replaces normals/UV with flat-fallback placeholders. Existing `GpuMeshRegistry12` handles 3 synthetic catalog meshes plus **one** X-Ray asset slot; **not** a ready four-mesh game registry. Previous J2A 4 CPU packets are **not** proof that all four source visuals can be converted to real GPU assets or jointly visible in one camera sample.
- **M0 strict acceptance:** for **each** IDs 9,105,106,107 measure exact input file hashes, `ReadVisual` return/error, OGF type/declaration/stride, count/offset/byte ranges, index topology, `BuildXrayLevelAsset12` return/reason, output vertex/index count, bounds/sphere and positions; prove no out-of-bounds/overflow, deterministic replay, fail-closed result for unsupported formats, no silent visual dropping or placeholders interpreted as decoded actual material. Negative fixtures and reasonable memory/capacity budgets required. Where compatibility fails, report original reason + bounded minimal design proposal, not direct production changes.
- **Ownership/design deliverable:** identify immutable VFS input snapshot owner, source vs instance identity, reuse of existing **single GR pool**, bounded job handoff/lifetime and transaction rules; propose typed geometry handle and `session/epoch/deviceGeneration` invalidation, real VB/IB upload owner-thread and exact GPU fence/allocator/quarantine contract for *future* M1–M4, without implementing it now. Explain world transform/camera joint-visibility proof prerequisites and p50/p95/p99 latency/cold-warm budget; guard R4 Present/J1. GPU Draw, upload timings and actual four-visual image evidence remain **NOT TESTED**.
- **Next decision:** deliver `F4.0-J2B-M0-Compatibility-Report.md` with per-visual PASS/FAIL/UNVERIFIED table, source anchors, CPU logs, toolchain/version, artifacts SHA256 manifest, design/risks and exact M1/M2 gating proposal. Independent Codex READ-ONLY review and separate Tech Lead/owner authorization before any production J2B GPU code or staged integration. **J2B GPU implementation and J3 HOLD.**

### F4.0-J2B-M0 — real Jupiter four-visual compatibility evidence (2026-11-11; AUTHOR PASS WITH NOTES / TARGETED TECH LEAD PASS WITH NOTES / FULL CODEX PENDING)

- **Scope/disposition:** DeepSeek delivered isolated CPU audit at `2cc0536f08707724043a518e097c4b10a73f6b2f`; **no production changes, GPU resources, Draw or push**. Author verdict `PASS WITH NOTES`; Tech Lead independently checked original ZIP SHA-256, ZIP CRC, its 53/53 SHA manifest, real-visual source harness, four per-visual logs, determinism hashes, negative fixtures and design reports, returning **targeted source/evidence pre-review PASS WITH NOTES**. Actual `level`/`level.geom` bytes are intentionally excluded (game assets), so Tech Lead has **not** independently reproduced the true Jupiter parser/conversion from source payload. **Independent Codex READ-ONLY full M0 review is NEXT and PENDING**. Do not mark GPU readiness or M1/M2 implementation accepted.
- **Artifact provenance:** `F4.0-J2B-M0-Compatibility-Delivery.zip` **1,064,498 bytes**, SHA256 `73F0EE9EB4829D530B0F37000E580316666F768D68BD96F774FE6661D496082A`; `MANIFEST.sha256` SHA256 `65ACD02EB3F3F8771510AD345E85285F83CDFE39882E7839CBBE81F13F264B40`, **53/53 PASS**, no missing/mismatch, ZIP CRC PASS. Real VFS input per author: `level` **6,873,629 B** SHA256 `D91998F5B906F2C92F443033F4E9D7F096E307696F4C1FACB51FDEDA4A54EE9E`; `level.geom` **93,930,032 B** SHA256 `BBF30871726CEF8311239CFC0A3CD155667F9E527F8701ACDE1C0A8FDB6178A8`; input SHA identity **author measured**, not recomputed by Tech Lead without game payload.
- **Actual four real visuals (author logs, source-linked test harness):** 9 = vertex **545**, uint16 indices **1314**, source VB9/vBase42158 and IB4/iBase782316; 105 = vertex **99**, indices **312**, VB24/vBase22188 and IB7/iBase81021; 106 = vertex **120**, indices **192**, VB15/vBase28516 and IB5/iBase221727; 107 = vertex **385**, indices **876**, VB15/vBase42683 and IB5/iBase267702. All `ReadVisual` **PASS**, `BuildXrayLevelAsset12` debug-flat **PASS**, `vertex_stride=32`, canonical 7-entry declaration with position float3 at byte0, compact base-relative min/max indices `0..vertexCount-1`, `first_index=base_vertex=0`, and valid recomputed finite bounds/sphere. Source VB/IB IDs shared by 106/107 **are not equivalent SourceKey identity**: ranges and visual IDs differ. Four asset output index SHA match compact input; converted vertex SHA differ because normals/UV placeholders. Determinism replay **10/10 hash lines match** across two author log captures. Actual source asset conversion is CPU-only, not a GPU upload or 4 Draw.
- **Negative/test evidence:** `xraylevel_cpu_main` synthetic **103 PASS / 0 FAIL / 1 SKIP**, with real Jupiter source file paths **114 PASS / 0 FAIL / 0 SKIP**, standalone M0 reader edge **5/5 PASS**, conversion negative **15/15 PASS**, author logs supplied. Real CPU harness builds and calls production `dx12xraylevelgeometry.cpp` and `dx12xraylevelasset.cpp`; Tech Lead read runner/source. Author VFS `FS.r_open` reading **cold49.594ms/warm46.983ms**; four `ReadVisual` calls **~1.21–1.25ms**, four conversions **~0.026–0.032ms**. Source bytes **100,803,661 B (~96.13MiB)**; `~101MiB` peak transient is **estimate**, not an instrumented peak measurement. Proposed p50≤60/p95≤80/p99≤100ms and ≤128MiB memory are **future targets, not achieved percentiles**.
- **Architecture notes:** actual `BuildXrayLevelAsset12` checks fixed stride and ranges but relies on trusted `ReadVisual` declaration validation (future direct caller defense-in-depth). Normal/UV and flat-color shader/texture identifiers are debug placeholders. Current `GpuMeshRegistry12` = **3 synthetic slots plus 1 X-Ray asset slot**, `GpuQuarantine` matching limited emergency slots; four X-Ray GPU meshes require a separately designed bounded four-slot registry and atomic upload/fence-ready publication. Future: distinct immutable `SourceKey` (visual+VB/IB ranges/hashes), per-instance `InstanceKey`, generation-safe typed `GeometryHandle` and `LiveToken(session,epoch,deviceGeneration)`; single existing GR pool, owner VFS/owner GPU with workers consuming immutable snapshots; `Wait` draining of accepted tasks is not GPU fence completion. Per Microsoft D3D12 command allocator contract, owner must not Reset a command allocator while GPU still executes commands recorded with it; proper queue/fence synchronization must precede reuse. Four GPU Draws, GPU residency, PSO/material decode and tiny-visual per-object visibility/occlusion remain **NOT TESTED**. Do not infer four Draws from J2A four visible CPU packets.
- **Next gate:** request independent Codex **STRICT READ-ONLY M0 source/CPU evidence review**, verifying file/hash inventory, real VFS-to-file provenance, runner calls to production sources, each visual/declaration/base offset/compact hash, synthetic negative cases and two-process repeat, no silent skip, design scalability and correct ownership/fence assumptions, explicit unverified source payload. Codex verdict `PASS`/`PASS WITH NOTES`/`REQUEST CHANGES`/`BLOCKED` with per-visual outcomes. After a positive verdict, Tech Lead/owner separately decide whether to authorize **M1 CPU four-asset immutable batch/loading-phase implementation**; M2 four-slot registry remains design-only until its own review; **GPU J2B and J3 HOLD**, no automatic source modifications/staging/commit/push.

### F4.0-J2B-M0 — full independent Codex verdict and Tech Lead decision (2026-11-11; PASS WITH NOTES / CPU M0 ACCEPTED WITH NOTES; M1 PRODUCTION HOLD)

- **Independent review:** uploaded `F4.0-J2B-M0-Independent-Codex-Review.md` (SHA256 `3377843A540BC96349D49E275A178AA90C8B28F8D89A375288AEBBAE6A171F5A`) concludes **PASS WITH NOTES**, technical recommendation **YES WITH CONDITIONS** for **separately controlled M1 CPU batch**. Tech Lead reviewed the complete report and records **M0 ACCEPTED WITH NOTES for narrow four-Jupiter-visual CPU/source compatibility only**. This supersedes earlier `Codex PENDING` status but does **not** authorize production M1 source edits, commit/push or M2/M3 GPU implementation. Explicit new project-owner permission is required for M1; M1 DESIGN and isolated read-only preflight may proceed.
- **Evidence/replay boundary:** on reviewed M0 source baseline `2cc0536f08707724043a518e097c4b10a73f6b2f`, Codex verified file/hash inventory for ZIP `73F0EE9EB4829D530B0F37000E580316666F768D68BD96F774FE6661D496082A`, **ZIP CRC 55/55**, manifest **53/53**, exact manifest SHA `65ACD02EB3F3F8771510AD345E85285F83CDFE39882E7839CBBE81F13F264B40`, 10/10 production C++ source Git blob matches, real-harness actual compile/link calls to `ReadVisual` and `BuildXrayLevelAsset12`, and author log consistency. Codex verified the then-remote difference to `58f4855...` was docs-only; recheck remote on any new work. **Original Jupiter level/geom bytes, compact/converted buffers and author temporary files absent from review ZIP; no independent real-asset parser/conversion execution**, no new GPU resource/Draw proof. The author-provided `level`/`level.geom` identities remain hashes of absent original payload. Author reported 9/105/106/107: 545/99/120/385 vertices, 1314/312/192/876 uint16 indices, strict stride32 and valid bounds/sphere; 106/107 have same VB15 and IB5 but different base ranges/source keys. Do not promote this evidence into full-level/material compatibility.
- **Tests and exact caveats:** author reader synthetic **103 PASS/0 FAIL/1 SKIP**, real-path reader **114/0/0**, edge **5/5**, converter suite **15/15 including baseline and 14 negative cases**; 10 matching `sha256=` lines in two author logs checked by Codex, not independently rehashed from bytes. Edge5 starts with empty output so does not alone prove success→failure clearing; conversion partial scenario rejects an index **before** candidate allocation and early OOM at first allocation, not a late candidate failure. M1 must add targeted seeded-output and late-allocation faults.
- **Confirmed review findings (test-only P3, NOT proven production regressions):** `tests/real-visuals/m0_real_visuals.cpp:301,345–357` second `deterministic` result can print `DETERMINISM=FAIL` yet exit 0 (not counted as failure); line~80 `ReadFileBytes` accepts short read if stream enters EOF/fail after file length snapshot, leaving zero tail; line~27 `Sha256Hex` returns textual BCrypt error values and equality can treat identical failed hashes as equal. Codex identified these logically/source-verified; did **not** execute new mutation/fault injection. **Before treating a repaired M0 harness as a M1 automated gate**, fail the process on second run/determinism mismatch, require exact `gcount == size` (plus stream error handling), carry explicit SHA success flag and 64-hex validation, and independently test forced mismatch, file-truncation/race and forced BCrypt failure. No reachable production defect established within accepted narrow M0.
- **Architecture conditions for M1:** separate `SourceKey(levelSession, visualId, vb/ib IDs+ranges+hashes)`, `InstanceKey(sector,root,occurrenceOrdinal,visualId)` and live `session/epoch` validation; no slot reuse/ABA or stale-results publication. Owner-thread VFS copy into lifetime-owned immutable snapshot before worker dispatch; single existing GR pool, four pre-sized default-failed slots, correct handling of invalid/no-op `Submit`, backend failure after some accepted jobs, `Wait` draining before releasing snapshot/result storage, worker exception and late OOM, no partial batch if any visual fails; deterministic serial baseline permitted (4 conversions ~0.03 ms; parallel gain not proven) and no worker VFS/game/D3D12. M1 retains CPU-only and does not create/publish GPU handles.
- **Performance boundaries:** author VFS cold49.594ms/warm46.983ms, 4 reader1.212/1.249ms and 4 conversions0.032/0.026ms are two observations, not controlled p50/p95/p99. Input source **100,803,661B ~96.134MiB**, compact + converted copies each **42,156B**. `~101MiB` peak is a guess, not instrumented; proposed p50≤60/p95≤80/p99≤100ms, <=128MiB are **targets, not achieved**. M1 must measure real game loading-phase owner stall, cache effects and peak private/working/allocator memory, using enough samples; choose serial vs GR by evidence, and avoid per-frame VFS copy.
- **Future separate M2/M3 gates:** actual four-slot X-Ray GPU registry + typed `GeometryHandle(slot,slotGeneration)`/device generation and exact source/instance identity are design only. Owner submits GPU uploads, signals exact upload fence and publishes only all-four upload-ready resources; resource recycle requires **last draw-use fence**, not merely upload fence. Detect `GetCompletedValue()==UINT64_MAX` device removal, manage queue/fence ownership and bounded no-throw quarantine/unknown completion, allocator reset only after GPU completion. M3 must prove 4 actual indexed Draw and per-visual pixel contribution using controlled depth/culling/occlusion, readback and InfoQueue, not infer from J2A CPU packets. J1 GPU and DX11/R4 regression mandatory. **No M2 upload/4 Draw/J3 code permission follows from M0.**
- **Next decision:** M0 closed **WITH NOTES**. Owner must explicitly authorize **M1 CPU-only implementation**, then request scoped design/acceptance with strict test/evidence gates; DeepSeek no roadmap edits, no uncontrolled staging/commit/push. If owner does not authorize M1, continue architecture-only review; J2B GPU and J3 remain HOLD.

### F4.0-J2B-M1 — owner-authorized Git branch with incremental commits/push (2026-11-11; CPU IMPLEMENTATION AUTHORIZED / MAINLINE MERGE HOLD)

- **Owner's workflow decision:** no requirement to keep M1 in an uncommitted private worktree. **Authorize M1 CPU-only implementation with a real GitHub development branch and iterative reviewed checkpoints committed and pushed as work progresses.** DeepSeek remains source/test implementer; Codex is independent **STRICT READ-ONLY** reviewer; ChatGPT maintains `docs/08-roadmap.md` in `prypiat`. Publishing the feature branch is **not** production acceptance, and **does not** grant permission to merge M1 into `prypiat` before independent tests/review and final project-owner/Tech Lead merge GO.
- **Baseline/history:** latest actual `prypiat` at authorization `1ba4999dce60d12bab7c012ddb23e0a00bfda5b1`; a prior docs update `161d9a0...` → that HEAD modified documentation only, not renderer sources. Re-fetch immediately before start; do not overwrite local main/PhysX/clouds WIP. Create dedicated remote branch, e.g. `feature/j2b-m1-cpu-asset-batch`; checkout/worktree choice is implementation detail, **branch + verified commits + ordinary pushes required**. Commit in small reviewable milestones; no force push, no amend of already pushed commits, no squash. Retain feature branch until final acceptance and use non-squash merge to retain individual commit history.
- **Allowed M1 scope:** (A) repair M0 test-only harness **three P3** with deliberate fail-injection: determinism FAIL must yield failed process; file read size must match exactly with stream-state/race checks; SHA256/BCrypt API failure is explicit failed status rather than equal error strings. (B) immutable VFS owner snapshot and source identity of **all 4** Jupiter visuals 9/105/106/107, typed or checked session/epoch CPU ownership; serial-first deterministic CPU conversion with optional existing single GR `JobGroup` pathway only if justified, four pre-sized default-fail slots, all-four transactional result. (C) robust partial/invalid/no-op `Submit` accounting and Wait/drain all accepted work, worker exception, late OOM, stale capture/session, test-only failures, bounded peak memory, loading-phase timing. Never assert GPU readiness/4 Draw based on four CPU assets.
- **Recommended checkpoints to commit+push separately:** `M1-A` harness corrections + negative tests; `M1-B` pure bounded immutable snapshot/4-asset CPU package + serial oracle; `M1-C` existing GR one-pool integration, fault-lifetime tests; `M1-D` actual Jupiter run/Windows build regression, manifest/source-hash evidence. Every commit must clearly describe phase; feature branch must be fetchable for Codex; if intermediate checks are incomplete, mark WIP in commit/report and do not claim PASS.
- **Hard holds:** M2 four-slot GPU mesh registry/upload/fence, M3 4 indexed GPU Draw, J3 parallel game command recording, replacing R4/DX11, changing PhysX/clouds or game UI, and direct unreviewed `prypiat` integration are NOT authorized. Before merge require full feature-off/on/camera-on x64 Release verification, CPU negative/fault/ASan suites, Jupiter stable hash/camera/level lifecycle, Zaton R4 and J1 GPU+J2A regressions, exact commit/source identity, independent Codex review and Tech Lead/owner acceptance. Merge without squash, preserve feature commits in GitHub history.
- **Deliverables:** feature branch URL, ordered commit SHA list, expected source diff/paths, per-checkpoint build/test logs, M1 CPU batch and owner/GR ownership design, source asset hashes without distributing game payload, failing-test proof for 3 P3, measured cold/warm/p95 loading-phase CPU and peak memory, Codex handoff; no automatic roadmap changes by implementation agent.

### F4.0-J2B PREP — first real Jupiter multi-object GPU Draw architecture (2026-11-09; DESIGN ACCEPTED WITH NOTES, NOT IMPLEMENTED)

**Input:** owner-delivered `J2B-PREP-architecture.md` (architecture/design evidence, not a source patch). First GPU milestone: one controlled in-game camera sample for Jupiter source visuals `9, 105, 106, 107`, **one owner-thread direct D3D12 list**, four separately validated real indexed Draws, owner fence/device confirmation, offscreen R8G8B8A8/D32, readback/PNG, verified per-visual contribution. DX11/R4 continues owning swapchain and Present. **Neither 4 GPU meshes nor 4 GPU Draws nor their joint visibility is currently proven.**

- **Prerequisite gating:** J2A R5 remains candidate with independent full Codex READ-ONLY review pending. Technical pre-review PASS WITH NOTES is not production acceptance. After Codex PASS, separate tech-lead final acceptance and explicit owner authorization required before J2A integration; post-merge Windows verification required before real J2B production work. J3 parallel command recording is not part of J2B PREP.
- **Source alignment:** `GpuMeshRegistry12` + `GeometryCatalog12` own only three synthetic meshes and one fixed X-Ray asset slot. `GameDx12LevelGeometry12` is single-visual/single draw; current J2A R5 CPU path returns summary and discards VB/IB payload; its Resource12 material/PSO IDs are placeholders. `BuildXrayLevelAsset12` supports a strict 32-byte source vertex declaration and substitutes normals/UV; it has not been proved for all of 9/105/106/107. **Required M0 compatibility gate:** against actual immutable Jupiter level/level.geom bytes, independently validate each of four `ReadVisual` geometries, `BuildXrayLevelAsset12` success, source VB/IB format, index ranges, bounds and position layout. Fail closed if even one cannot be represented. Do not infer readiness from J2A packets.
- **CPU/identity contract (M1):** `SourceKey(levelSession, visualId, overlay/source identity)`; distinct `InstanceKey` with sector, root, occurrence; typed `GeometryHandle(slot, slotGeneration)`, checked against captureEpoch/deviceGeneration and live session. One source VB/IB shared across legitimate multiple instances, but independent per-object constants/transforms; no collisions with synthetic catalog handle namespace. Workers get only copies/immutable bytes and return complete bounded CPU package; VFS `FS` and game state stay on owner thread. Use **one owner-managed GR pool**, no second scheduler/pool. `JobGroup::IsComplete` may be polled owner-side; then explicit `Wait` to drain and propagate exceptions before publishing. No blocking job completion wait in `OnFrame`; sync VFS copy during loading still has to be measured.
- **GPU owner contract (M2):** real bounded multi-asset registry, four GPU VB/IB, one batch upload on existing bridge DIRECT queue, explicit states/barriers and monotonically assigned exact upload fence. Prepared handles are not published for Draw until **all four** uploads have proven completion on the expected queue/device/fence and live token; no partial success. Staging/allocator kept until exact completion and never reset while GPU uses it (Microsoft D3D12 allocator/fence rule). Explicit atomic frame lease/reference to protect registry, PSO, constants, targets and readback over submit and completion; unknown completion → preallocated quarantine/fail-stop. `GameDx12BridgeQuarantine.h` and standalone `dx12quarantine.h` are **experimental process-lifetime fail-safe**, not general native renderer recovery policy; plan engine-level solution before scaling.
- **Serial Draw (M3):** debug-only POSITION layout and PSO (no PBR assertions); confirm source position, world transforms and transpose convention against game camera; 256-byte aligned frame/object constants; four indexed draws in one owner-recorded list with one Execute, exact fence, D3D12 Debug Layer/GBV/InfoQueue and `GetDeviceRemovedReason`. Check `GetCompletedValue()==UINT64_MAX` as device removed, not completion. Correct RTV/depth/copy source/readback states; GPU contribution evidence must identify each visual through markers/ID-pass or isolated controls—four recorded draws and total non-clear pixels alone do not prove four visible GPU objects.
- **Lifecycle/performance (M4):** pre-submit errors do not create GPU work; post-submit completion unknown never releases GPU-dependent resources. Reset / level unload / late CPU job / device re-creation invalidates session/epoch/handle generation; confirmed fences govern retire and allocator reuse. Explicitly measure CPU VFS copy, parse, conversion, GR prep, GPU upload/fence, record/GPU time/readback; eliminate repeated VFS+parse from game frame path. Preserve R4 parity with feature-off/on/camera-on builds, DX11 Present and reset/shutdown.
- **Review notes:** control game-camera sample with all four visuals jointly visible is a **test prerequisite to prove**, not known from current Jupiter CPU evidence. Choosing fixed world=identity is permitted only if source coordinates establish pretransformed static geometry. Physical GPU residency beyond `ID3D12Resource` ownership/upload-ready is not implied by arbitrary handle validity; do not implement eviction without a new explicit contract. `dx12packetplan` is only a CPU coverage/range planner and does not itself own GPU object lifetimes. Full `R5` independent review and actual J2B GPU run NOT TESTED. No production J2B changes, no source commit, no J3.

### F4.0-JOBS — GR Job System в игровом DX12 renderer (решение 2026-11-02; PLANNED)

**Решение:** повторно использовать **существующий GR Job System** (`ogsr_engine/Layers/JobSystem/`,
адаптированный enkiTS) как **обязательную архитектурную основу** для CPU-подготовки
игрового DX12-кадра и параллельной записи D3D12 command lists **до масштабирования
полноценного игрового renderer на множество объектов**. Не внедрять второй
scheduler / второй несвязанный worker pool и не переписывать GR/enkiTS с нуля.
Это требование к будущему игровому renderer, а **не утверждение, что текущий
F4.0-G1B уже работает через GR**.

**Фактическая база:** в standalone `xrDX12Smoke` уже имеются GR-driven CPU
preparation и реальная параллельная запись через `CHW12` (`JobGroup`,
`Submit`/`Wait`, индивидуальные D3D12 allocator/list, owner
`ExecuteCommandLists`; F3.5.3B и F3.5.5C). В проекте
`xrRender_R5_DX12.vcxproj` есть `ProjectReference` на `gr_job_system`,
но наличие build-зависимости **не доказывает игровое runtime-использование**.
Исторический G1B был только служебным single-list bridge; с тех пор **F4.0-J1 R2B source интегрирован** (`656652be7`), а post-merge Windows Jupiter visual9 DX12 Draw/readback **ACCEPTED WITH NOTES** (2026-11-08). Это один диагностический Draw, **не** game GR multi-list recording и не полная геометрия уровня. J2A R5 CPU-prep остаётся **только targeted pre-review PASS WITH NOTES, full Codex verdict PENDING**, production source HOLD. Standalone GR parallel recording имеет самостоятельную ограниченную / conditional acceptance из F3.5; его игровой GPU runtime пока **NOT TESTED**.

| Гейт | Содержание и порядок | Доказательство |
|---|---|---|
| **F4.0-J0 — source/runtime integration audit** | Сопоставить `CHW12`, `FrameBatchPlan12`, API GR и реальные точки G1B / игрового render lifecycle; выбрать единственного владельца GR pool, безопасную инициализацию/остановку и границы модулей. | Схема ownership/threading, минимальный diff-план; отсутствие второй системы задач и зависимости DX11/R4 от GR. |
| **F4.0-J1 — первый игровой Draw (serial fallback)** | Сначала вывести один настоящий static visual Jupiter внутри игрового процесса с игровой камерой, depth и DX12 readback. Одна command list на owner thread; GR не является блокером первого геометрического кадра. | Реальные игровые VB/IB и GPU draw, подтверждённый fence, кадр/изображение, работающий R4 fallback; не выдавать standalone draw за игровой. |
| **F4.0-J2 — GR game-frame preparation** | После J1 передавать в GR только immutable frame snapshots, проверенные geometry/material handles и готовые packet plans; worker'ы не читают mutable X-Ray level/game state. Встроить serial/parallel/verify. | Побайтовое/смысловое равенство packet order и camera/object data, тесты level teardown/reset и lifetime. |
| **F4.0-J3 — parallel game command recording** | До массового переноса статической/динамической сцены подключить GR `JobGroup` для 2+ непустых draw lists; у каждого worker собственные per-frame allocator/list и результат. Owner делает Begin/End, `Wait`/drain, barriers/queue submission/fence; никакого конкурентного Reset общего allocator/list. | GPU capture реальной геометрии, одинаковые draw order/image oracle с serial, отказ одного worker запрещает частичный `ExecuteCommandLists`, все задачи завершены до reset/reload/shutdown. |
| **F4.0-J4 — correctness, fallback, scaling gate** | Прогнать serial vs GR parallel на реальных сценах/объектах, с 1/2/4 workers и разным числом списков; измерить CPU recording/scheduling/Wait, GPU time, VRAM, p50/p95/p99 и validation. Выбирать parallel default только при воспроизводимом выигрыше. | Одинаковые кадры и ресурсный lifetime, нет новых D3D12 WARNING/ERROR/CORRUPTION, корректный serial fallback; результат по FPS не выводить из synthetic Smoke. |

**Инварианты:** одна согласованная GR lifetime/ownership политика на время работы
DX12, без создания пула на каждый кадр/level; исключения и отказ `Submit`
дренируются до любого GPU Execute; GPU resource creation/residency и изменение
общего состояния остаются под контролем owner. Настоящая GPU работа может
начинаться только после подтверждённого CPU job completion и в рамках
существующих fence/quarantine правил. `JobGroup::Wait` не заменяет GPU fence.
При малом числе packets использовать owner-only последовательный путь, без
фиктивных задач. DX11/R4, physics, AI и audio не подключать к GR в этих
милестоунах.

**Связь с общим планом:** J1 относится к F4.0-B (первый игровой geometry
frame), J2/J3 — к последующему росту F4.0/F4 renderer, J4 — к гейтам
приёмки/оптимизации F4/F6. F4.0-C текстуры и F4-PBR могут исследоваться
параллельно, но их игровая запись команд должна наследовать этот же
GR/packet/allocator/lifetime контракт. Обозначения **F4.0-J0–J4** не
переименовывают **DXR-G0–G5** (где G3 — RT-тени). Не принимать native
DX12 Presentation, PBR и DXR на основании одного GR теста.

### F4.0-J3 portability audit — reuse implemented DX12 Smoke multithreading (2026-11-09; READ-ONLY / DESIGN)

**Source-checked in current `prypiat`:** `ogsr_engine/Layers/xrRenderDX12/CHW12.cpp/.h`, `dx12renderprep.cpp/.h`, `dx12packetplan.cpp/.h`, `dx12geometrycatalog.cpp/.h`, `dx12geometryregistry.cpp/.h`, `ogsr_engine/Layers/JobSystem/include/gr/jobs/JobGroup.h`, `JobSystem.h`. Existing standalone `xrDX12Smoke.cpp` has serial/multi/parallel recording modes and fault injection. F3.5 Foundation is implemented and earlier independently **CONDITIONAL PASS** for standalone; synthetic perf does not establish game FPS. This is **reuse of verified architecture**, not need for a new scheduler.

- **Reusable CPU handoff:** `RenderSceneSnapshot12` immutable camera/object copies → GR `PrepareOrdered(..., Mode::Serial/Parallel/Verify)` → deterministic `OrderedFrame12` → `BuildPacketBatchPlan` + `ValidatePacketBatchPlan`, **before the first D3D12 Reset**. The plan owns ranges only and must not outlive the ordered packets it references.
- **Reusable recording pattern in `CHW12::RenderFrame`:** owner first confirms per-frame-slot GPU fence; writes mapped object constants once; creates/retains unique **allocator/list per worker and frame slot**; owner Begin list manages state/transitions/RTV/depth and owner End list handles final state. When `packetPlan.lists.size() <= 1`, owner-only serial recording (no synthetic worker submissions); otherwise `JobGroup::Submit` records nonempty draw list ranges, `Wait` drains *all accepted work* even if later `Submit` throws. Validate every list `Close` and per-worker outcome before owner-only `ExecuteCommandLists` and exact owner fence. Never submit partially recorded lists.
- **Reuse utilities/contracts, not standalone object lifetime:** `CHW12` owns standalone swapchain/backbuffers, `FrameResource`, `GpuQuarantine` and synthetic/X-Ray fixed slots. Gameplay `GameDx12Bridge` owns a **different** device/queue/fence/offscreen target and P3 experimental `BridgeQuarantineStorage`; transplant the algorithm with an adapter and explicit game-session/epoch/geometry generations, not `CHW12` swapchain or its process-lifetime quarantine. First ensure real source 9/105/106/107 `ReadVisual` and `BuildXrayLevelAsset12` compatibility, GPU resident mesh handles/CB slices and **one serial four-draw offscreen frame**, verified per-visual contribution; J3 parallel recording follows that game GPU gate.
- **Hard failure and thread guarantees:** workers never read mutable game/VFS state or create/reset shared owner resources; groups are bound to an authorized GR thread, callbacks' captures live through `Wait/DrainNoThrow`. `JobGroup::Wait` has **no built-in timeout** (risk documented in `CHW12.cpp`), unlike GPU fence waiting; add design/soak/watchdog strategy before runtime parallel default. CPU job completion is not GPU fence completion. Per Microsoft D3D12 docs, allocator `Reset` before GPU completion or concurrently on a shared allocator is invalid; only the owner submits command lists and manages queue fences, resource barriers, quarantine and late GPU failures.
- **Gate order:** J2A R5 Codex PASS → independent J2A source acceptance → explicit authorized source integration → post-merge Windows tests → **J2B-M0 real four-visual conversion test** → J2B-M1/M2 serial four-mesh GPU upload and one-list Draw/image oracle → **J3-M0 reuse `CHW12` CPU plan / per-worker recorder with 2+ nonempty lists** → J3 correctness/failure/lifetime & serial equivalence → only then adaptive parallel defaults / scaling measurements. No J2A source or J3 code change is authorized by this documentation entry.

References: Microsoft [Recording command lists and bundles](https://learn.microsoft.com/en-us/windows/win32/direct3d12/recording-command-lists-and-bundles), [ID3D12CommandAllocator::Reset](https://learn.microsoft.com/en-us/windows/win32/api/d3d12/nf-d3d12-id3d12commandallocator-reset), [ExecuteCommandLists](https://learn.microsoft.com/en-us/windows/win32/api/d3d12/nf-d3d12-id3d12commandqueue-executecommandlists).

### F4-PBR — Physically Based Materials & Lighting (решение 2026-10-30; PLANNED)

**Статус:** архитектурное направление закреплено; **реализация и GPU PASS не
подтверждены**. Это обязательный рубеж качества для полноценного игрового
**DX12 raster lighting**, но **не гейт раннего F4.0** и не требование перед
исследовательскими G0–G2 или первыми G3 RT-тенями. До интеграции игровых
RT-отражений и RTGI (G5) должна быть принята согласованная модель материалов,
общая для raster и ray-hit shading. Само добавление этого раздела не означает
перенос PBR из DX11 или готовность DXR.

**Ориентир:** открытая реализация **IX-Ray 1.6 STCoP**, ветка `default`,
исследованный commit `fb73ad7f3de241bd3e3576f9af9fcd263cd26561`.
Она реализует THM-выбор PBS-материалов, packed `BUMP/BUMP#`, отдельные
legacy/PBS lighting paths, metallic/roughness/AO в G-buffer, GGX/Smith/Fresnel,
IBL и привязку к погоде/небу. Это *референс для анализа*, **не готовый DX12
backend и не основание копировать исходники без анализа лицензии**.

**Контракт совместимости (Asset Compatibility First):**

- `Legacy Materials` используют существующие OGSR/X-Ray OGF, DDS и THM с
  документированными значениями albedo/normal/gloss, roughness, F0, metallic,
  AO, alpha-test и fallback. Массовая переконвертация ассетов **не требуется**;
  режим DX11/R4 остаётся независимым baseline/откатом.
- `Enhanced Materials` по мере появления могут задавать base color,
  normal, metallic, perceptual roughness, AO, emissive и, где необходимо,
  SSS/translucency. Нельзя считать отсутствие карты ошибкой загрузки.
- Для совместимости допускается изучить IX-Ray packing:
  `BUMP` — нормаль в G/A, optional height в R;
  `BUMP#` — metallic/R, roughness/G, vegetation SSS/B, AO/A. Формат,
  соглашения каналов, normal Y, alpha и gamma **сначала проверяются** на
  существующих CoP/OGSR ресурсах; не вводить несовместимое переименование DDS.
- Один типизированный `MaterialID`/material record и проверяемые GPU
  texture handles должны обслуживать deferred raster и будущий DXR
  `ray-hit material lookup` вне экранного G-buffer; не использовать
  временные CPU pointers без lifetime/generation-гарантий.

| Подэтап | Содержание | Гейт / доказательства |
|---|---|---|
| **F4-PBR.0 — Asset/Shader Audit** | Инвентаризировать OGSR THM/DDS, gloss/specular, normals, alpha test, detail/terrain, солнце/sky/hemi, старые HLSL; сопоставить с IX-Ray `tmPBR_Material`, `UsePBRTexures`, `USE_PBR`, `USE_LEGACY_LIGHT` и `BUMP#`. Проверить лицензионные условия перед переносом кода. | ADR: матрица Legacy → Enhanced, карта полей и sRGB/linear, перечень несовместимостей; никакого изменения игрового DX11. |
| **F4-PBR.1 — Material Contract & G-buffer** | Разработать DX12 material/texture binding и explicit layout: albedo, normal, metallic, roughness, specular/F0, AO, material ID, depth, motion vectors; documented alpha/foliage/SSS. Отдельно выбрать RT formats, точность и packed/unpacked политику; реализовать deterministic legacy fallback. | CPU/Shader unit tests, debug views каждого поля, стабильные ID/lifetime при reload, визуально правильный RGB/sRGB и нормали; тесты текстур с отсутствующими каналами. |
| **F4-PBR.2 — PBR Lighting & IBL** | Реализовать и проверить физически обоснованный Cook–Torrance/ GGX BRDF с Fresnel и visibility/Smith, energy handling, диапазонами roughness/F0; direct sun/local lights и атмосферно согласованное IBL от погодного неба. Учесть exposure, linear HDR и смену суток, не копировать эвристические коэффициенты IX-Ray без оценки. | Референсные BRDF/sphere tests (dielectric/metal, rough/smooth), day/night/weather A/B, стабильно работающие raster lighting, GPU Debug Layer/GBV без ошибок. |
| **F4-PBR.3 — Game Integration & Validation** | Применить материал ко всем необходимым игровым классам: статика, terrain/detail, foliage alpha cutout, dynamic/skinned, прозрачность/HUD по отдельному обоснованному контракту. Интегрировать через настоящий CoP/OGSR DX12 runtime, сохраняя DX11 fallback. | Сопоставимые кадры DX11 и DX12: помещение, улица/мокрые поверхности, лес/ветер, ночь/день; G-buffer captures, PSO/SRV validation, resize/reload/shutdown, GPU ms, VRAM, CPU p95/p99. Список unsupported материалов без ложного PASS. |
| **F4-PBR.4 — DXR Material Readiness** | Описать общий material record и доступ к albedo/normal/roughness/metallic/alpha/emissive по ID+UV в ray hit, включая объекты за пределами кадра; проверить descriptor ownership, residency, alpha-tested vegetation и fallback. **Без обязательной реализации DXR в этом подэтапе.** | Контракт и тестовая проверка material lookup готовы для G4/G5; RT-отражения и RTGI не начинают production-интеграцию без этого гейта. |

**Зависимости:** F4.0-C обеспечивает лишь минимальный textured preview.
F4-PBR.0 можно проводить параллельно F4.0, но F4-PBR.1–3 подключаются к
полному F4 по мере готовности игрового geometry/texture path. F5 temporal
опирается на документированные normal/depth/material/motion контракты;
переход F4 → G0–G3 возможен без обязательных PBR-карт. Для игровых G4/G5
материальный контракт F4-PBR.4 обязателен; для RT-отражений/RTGI необходима
принятая базовая PBR-модель. Никаких заявлений о FPS без GPU измерений.

**IX-Ray reference (точные исходники):**

- [IX-Ray PBS/texture packing](https://github.com/ixray-team/ixray-1.6-stcop/blob/fb73ad7f3de241bd3e3576f9af9fcd263cd26561/docs/docs/main/ru/graphics/pbr.md).
- [THM material detection](https://github.com/ixray-team/ixray-1.6-stcop/blob/fb73ad7f3de241bd3e3576f9af9fcd263cd26561/src/Layers/xrRender/TextureDescrManager.cpp) и [shader option binding](https://github.com/ixray-team/ixray-1.6-stcop/blob/fb73ad7f3de241bd3e3576f9af9fcd263cd26561/src/Layers/xrRender/uber_deffer.cpp).
- [Material/G-buffer](https://github.com/ixray-team/ixray-1.6-stcop/blob/fb73ad7f3de241bd3e3576f9af9fcd263cd26561/gamedata/shaders/d3d11/metalic_roughness_base.hlsli), [GGX direct light](https://github.com/ixray-team/ixray-1.6-stcop/blob/fb73ad7f3de241bd3e3576f9af9fcd263cd26561/gamedata/shaders/d3d11/metalic_roughness_light.hlsli), [IBL](https://github.com/ixray-team/ixray-1.6-stcop/blob/fb73ad7f3de241bd3e3576f9af9fcd263cd26561/gamedata/shaders/d3d11/metalic_roughness_ambient.hlsli).
- [IX-Ray license](https://github.com/ixray-team/ixray-1.6-stcop/blob/fb73ad7f3de241bd3e3576f9af9fcd263cd26561/LICENSE.md): проверить совместимость до любого дословного переноса; в этом milestone закреплены только архитектурные решения.

### Принципы F

- Не заменять существующий `CHW` на D3D12 в одном большом коммите и не
  подменять `ID3D11DeviceContext` ссылками на command list «по названию»:
  **D3D12 требует явной синхронизации, resource barriers, descriptors и PSO**.
- Не переносить весь HLSL на SM6 одним шагом. Сначала исследовать
  совместимость существующих raster shaders с DX12, выделить DXC/SM6
  как отдельную задачу для DXR и новых функций.
- Не требовать появления универсального render graph на F0. При необходимости
  добавить минимальный state/lifetime tracker, обоснованный профилями.
- **До массового переноса F4** завершить минимальный архитектурный гейт F3.5:
  immutable snapshot, ownership/lifetime и проверенный вариант multi-list CPU
  recording. Параллельность по умолчанию включать только после профилирования;
- Не добавлять поддержку DX12 в пользовательские опции до реального
  прохождения F4–F5; экспериментальный режим переключать через сборку/флаг.
- F0 можно выполнять **параллельно** B2/D0; F3+ — только после F2.

### Условия остановки F

Если аудит F0 выявит необходимость необоснованно переписать системный код,
либо на F2/F3 не удаётся обеспечить стабильную синхронизацию, сначала
пересмотреть границу backend и технические требования; не переносить дальше
всё подряд по инерции.

---

## Этап G — Аппаратный DXR (новое направление; зависит от F)

**Цель:** реальный hardware ray tracing, начиная с **одной ограниченной
функции**. Не путать с DX11 DDA/SSGI, не обещать GI/reflections до
стабильного RT prototype.

| Подэтап | Работа | Гейт / результат |
|---|---|---|
| **G0 — capabilities** | На DX12-устройстве запросить `D3D12_FEATURE_D3D12_OPTIONS5` / `RaytracingTier`; проверить `ID3D12Device5` / `ID3D12GraphicsCommandList4` и fallback на GPU без DXR. | Диагностика точного tier и понятное отключение RT при отсутствии поддержки. |
| **G1 — геометрия для RT** | Сопоставить реальный поток vertex/index с RT geometry. Построить обычный BLAS для **небольшого статического** набора, TLAS для инстансов. Проверить ресурсы, lifetime, scratch buffers, transforms; этот путь сохраняется базой и fallback для G-CLAS. | Видимая тестовая сцена с валидными BLAS/TLAS; RenderDoc/PIX & validation. |
| **G2 — минимальный трассировочный проход** | DXC/SM6, raygen/miss/closest-hit, shader tables/RTPSO, `DispatchRays` в простую UAV-маску. | Предсказуемые hits/misses и стабильная работа без серьёзных ошибок. |
| **G3 — RT-тени** | Начать с одного света/ограниченной геометрии, интеграция с существующим deferred lighting. Временная/пространственная фильтрация при необходимости. | Включаемые RT-тени рядом с текущим CSM, сопоставимые кадры и GPU ms. |
| **G4 — динамика и материалы** | Skinned/dynamic objects, обновление/rebuild BLAS/TLAS, alpha-tested foliage, invalidation, emissive и material lookup. | Нет существенных артефактов при анимации NPC/растительности и движении камеры. |
| **G5 — дополнительные эффекты (опц.)** | Только после G3/G4: **RT-отражения как отдельный проверяемый рубеж**, затем по отдельному решению diffuse GI и denoise; DLSS Ray Reconstruction — отдельная интеграция при проверенной поддержке SDK/API. | Для RT-отражений отдельно зафиксированы качество, GPU ms, CPU ms и frametime. После работающих RT-теней и отражений — переход к H-PERF-1 (аудит многопоточности всего движка). Каждый дополнительный эффект имеет собственный performance budget. |

### G-CLAS — Clustered Geometry & Partitioned TLAS (решение 2026-11-03; PLANNED)

**Статус:** архитектурное исследование / будущий эксперимент, **NOT IMPLEMENTED /
NOT TESTED**. Нельзя подменять принятый обычный DXR BLAS/TLAS экспериментальным
путём. Приоритеты остаются: реальный игровой DX12-кадр F4.0, обычные G0–G2,
затем RT-тени G3; G-CLAS не является условием принятия G1/G3 или запуска игры.

**Две независимые оптимизации:**

- **CLAS (Cluster Level Acceleration Structure)** хранит компактные кластеры
  треугольников. Из нескольких CLAS строится **Cluster BLAS**; отдельный CLAS
  **нельзя помещать прямо в TLAS**. По спецификации DXR2 один CLAS ограничен
  256 треугольниками и 256 уникальными индексами вершин. Обычные BLAS и
  Cluster BLAS могут сосуществовать в одном наборе RT-инстансов.
- **PTLAS (Partitioned TLAS)** — альтернативная верхнеуровневая структура:
  частичное обновление пространственных групп инстансов вместо перестроения
  обычного TLAS целиком. PTLAS не является обязательной частью CLAS и
  исследуется отдельно, в том числе на обычных BLAS.
- **Ожидаемый эффект — гипотеза:** сокращение AS build/rebuild, повторное
  использование кластеров и экономия части памяти. Требуются реальные
  профили: scratch и дополнительные метаданные могут вырасти, ray traversal
  может замедлиться; нельзя обещать проценты экономии VRAM/FPS без замеров.

| Подэтап | Содержание | Acceptance gate |
|---|---|---|
| **G-CLAS.0 — Capability/SDK Audit** | Проверить текущую официальную DXR2 спецификацию и статус preview, Agility SDK/драйвер/DXC, `ClustersAndPTLASSupported`, tier/SM, поддерживаемые DXR pipeline/RayQuery flags. Выделить отдельный opt-in эксперимент: не обновлять основной shipping SDK ради preview. | Матрица GPU/драйвер/API и feature guards; unsupported устройства и обычный BLAS/TLAS гарантированно работают; никаких новых зависимостей DX11/R4. |
| **G-CLAS.1 — Реальная геометрия OGSR** | После работающего обычного G1 BLAS/TLAS сравнить на доступных совместимых реальных static/terrain мешах: classic BLAS+TLAS против CLAS→Cluster BLAS+TLAS; сохранить geometry/material IDs и hit-результат. | Сопоставимые ray hits, изображения, GPU Debug Layer/GBV; build/update GPU ms, trace GPU ms, VRAM/AS size, peak scratch и CPU submission; без допущения об ускорении. |
| **G-CLAS.2 — LOD, foliage и dynamic** | Отдельно исследовать крупные outdoor-секции, vegetation LOD, wind/animation, streaming и reuse кластеров. Skinned NPC сравнивать с классическим BLAS update/rebuild; не считать CLAS автоматически оптимальным для всех объектов. | Одни сцены, камеры и бюджет: cold/warm build, rebuild frequency, VRAM/residency, GPU time, визуальная и hit-корректность, teardown/reset/epoch. |
| **G-CLAS.3 — PTLAS partitions** | Отдельно сравнить TLAS rebuild/update с PTLAS на статичных секторах и меняющихся инстансах (NPC, foliage, LOD, streaming); оценить гранулярность partitions и lifetime. | Количество перестроенных partitions, build/update/trace GPU ms, память/scratch, корректность spatial transforms, partial updates, level reload; fallback на TLAS. |
| **G-CLAS.4 — Hybrid decision / optional integration** | В RT Geometry Manager выбирать Classic BLAS/TLAS или Cluster BLAS и/или PTLAS по capability, типу геометрии и профилю. Сохранить единые material/geometry IDs, owner fence/quarantine и GR Job System для CPU preparation без второго scheduler. | ADR с порогами на основании измерений и независимым review; стабильные RT-тени G3 и DX12 raster, отсутствие новых DX11/R4 регрессий. Если преимущества нет — оставить classic. |

**Риски и инварианты:** lifetime каждого CLAS должен переживать все Cluster BLAS,
которые на него ссылаются, и незавершённую GPU-работу; соблюдать AS barriers,
scratch allocation, epoch/generation, residency и owner fence/quarantine.
Разделить CPU-планирование существующим GR Job System и GPU-driven indirect
RTAS operations; **не** создавать второй scheduler. Не требовать массовой
переконвертации оригинальных OGF/DDS/THM. Отладка и perf должны охватывать
включение/отключение RT, game level teardown/reload и unsupported GPU.

**Официальные источники (документация, а не результат реализации):**

- [Microsoft: DXR Functional Spec, Part 2 — Clustered Geometry / PTLAS](https://microsoft.github.io/DirectX-Specs/d3d/Raytracing2.html).
- [Microsoft: DXR Functional Spec — tiers, capabilities, BLAS/TLAS](https://microsoft.github.io/DirectX-Specs/d3d/Raytracing.html).
- [NVIDIA RTX Mega Geometry SDK — исследовательский референс](https://github.com/NVIDIA-RTX/RTXMG).

---
### X-Ray DX12/DXR — Hybrid Rendering Architecture (решение 2026-10-22)

**Статус:** ✅ **принято как направление проектирования; НЕ реализовано и НЕ
протестировано на GPU**. Это архитектурные ограничения и исследовательские
ориентиры, а не обещание конкретного качества, FPS или буквального
воспроизведения Northlight/4A Games. Решения о каждом алгоритме — отдельные
ADR, прототип и гейт с измерениями.

**Главный принцип:** обычный **DX12 raster — самостоятельный полнофункциональный
рендерер** (основная геометрия, G-buffer, CSM/shadow maps, свет и постобработка);
**DXR добавляет выборочные проходы**, устраняющие конкретные ограничения
raster/SSR. Сохранить рабочий **DX11/R4** как независимый baseline и откат.
Отсутствие DXR-capable GPU, ошибка RT-инициализации или отключение RT **не
должны препятствовать** запуску базового игрового DX12-пути. DX12 raster,
DX12 + DXR и DX11 сравниваются и тестируются раздельно.

| Источник | Что изучаем | Что НЕ переносим автоматически |
|---|---|---|
| **Control / Remedy Northlight** | Общие acceleration structures для нескольких RT-эффектов; выборочные opaque/transparent reflections, near-field indirect diffuse и contact shadows поверх raster; облегчённый ray-hit shading, отдельное вычисление света, специализированные spatial/temporal denoisers. | Фиксированные дистанции лучей, лимиты источников света, предположения об интерьерах и готовом baked/voxel GI: параметры определяются **сценами X-Ray и профилями**. |
| **Metro Exodus PC Enhanced Edition / 4A Games** | Динамический RTGI от солнца, неба и локальных/эмиссивных источников; представление сцены для лучей, упрощённые GI-материалы, временное накопление, кандидаты вроде DDGI для дальнего непрямого освещения открытых пространств. | Обязательный DDGI/RTXGI, полный path tracing, перенос конкретной структуры проб или бескомпромиссная замена shadow maps. RTGI — отдельное решение **после** стабильных теней и отражений. |
| **X-Ray / OGSR** | Большие outdoor-локации, динамические сутки/погода, ветер и foliage, сталкерская атмосфера, Legacy Materials, скелетная анимация и совместимость с игровым runtime. | Требование массовой переконвертации моделей и текстур; слом DX11 и «RTX-only» игра. |

**Технические контракты, которые должны пережить F → G:**

1. **Базовые данные кадра (F4/F5):** стабильные depth/normal/material IDs,
   преобразование существующего gloss в документированную roughness/BRDF
   политику; motion vectors, jitter, exposure и сигналы сброса temporal history
   для denoisers/upscalers. Данные и их формат фиксировать в контракте
   deferred lighting; не объявлять все карты PBR обязательными для Legacy.
2. **RT Scene и lifetime (G1/G4):** общий для выбранных RT-проходов
   BLAS/TLAS path на базе существующей геометрии, стабильные render handles,
   explicit GPU lifetime/fences и проверяемые правила build/refit/rebuild.
   Геометрия RT должна учитывать объекты **вне camera frustum**, влияющие
   на отражения/освещение/тени; RT selection, LOD, distance masks и residency
   измерять, а не просто копировать raster visibility или весь игровой мир.
   Динамика, NPC, foliage и streaming имеют отдельные invalidation-гейты.
3. **Ray-hit material lookup (G2/G4/G5):** точка попадания вне экранного
   G-buffer обязана получить material ID, UV, нормаль и нужные ресурсы.
   Изучить компактную запись hit attributes и отдельный compute shading pass
   как **кандидат оптимизации**, не как обязательный API. Alpha-tested
   растительность/заборы и прозрачность не объявлять opaque по умолчанию.
4. **Гибридные эффекты (G3/G5):** G3 — ограниченные RT contact/local shadows
   как дополнение к CSM/shadow maps, со строго определённым fallback.
   В G5 **сначала отражения** с отдельным A/B-гейтом (SSR/environment
   fallback, шероховатость, стекло и мокрые поверхности); **затем** отдельно
   исследовать near-field indirect diffuse и RTGI/DDGI для смены погоды и суток.
   Никакой перенос G5 в F4.0 и никакого «всё RTX сразу».
5. **Denoising/temporal (F5, G3/G5):** для shadows, reflections и diffuse GI
   предусмотреть *разные* фильтры/истории, используя depth, normals, motion и
   confidence/roughness при необходимости. Проверять disocclusion, смену
   камеры/уровня, resize, движение NPC/ветра и смену солнца/погоды; историю
   инвалидировать предсказуемо, без ghosting/light leaking. Сначала baseline
   denoiser с проверяемым поведением; DLSS Ray Reconstruction — **отдельная
   интеграция**, не автоматическая часть DXR.

**Порядок принятия (не меняет номера и зависимости существующих этапов):**

- **F3.6/F4.0:** завершить реальный игровой DX12 geometry frame; никакой
  зависимости от трассировки. **F4/F5:** полноценные raster-проходы и
  готовность G-buffer/temporal данных; только затем RT в штатном игровом кадре.
- **G0–G2:** feature query, BLAS/TLAS, raygen/miss/hit и диагностика без
  объявления игрового RTX. **G3:** первые контактные тени + fallback и
  GPU budget. **G4:** skinned/foliage/material/RT lifetime validation.
- **G5:** независимый milestone RT reflections; после его измерений отдельный
  ADR о целесообразности near-field GI, DDGI или иного outdoor RTGI.
  Path tracing — только самостоятельное долгосрочное исследование без
  обязательства реализации.

**Матрица доказательств и критерии для каждого RT milestone:**

- Сравнивать **DX11/R4**, **DX12 raster (RT off)** и **DX12 + конкретный
  RT-эффект (RT on)** на одной сцене, разрешении, погоде и времени суток;
  фиксировать неизвестные/различающиеся функции renderer.
- Набор сцен: **помещение/подвал**, улица **Припяти** (окна, мокрые поверхности),
  **Кордон/лес** (листва, alpha test, ветер), открытый горизонт/солнце;
  день/ночь и переход освещения/погоды — по мере доступности runtime.
- Сохранять GPU captures/markers, отдельные visual debug outputs
  (shadow/reflection/GI mask, ray hit/miss, history validity), A/B screenshots,
  Debug Layer/GBV/DRED; показатели GPU pass ms, CPU frame, p50/p95/p99
  frametime, VRAM/residency и изменение количества RT primitives/instances.
- Проверять холодный старт/переключение RT off/on, GPU без DXR, resize,
  level reload, teleport/camera cut, массовые dynamic objects, wind/foliage
  и длительный прогон. При ошибке или неподдерживаемом tier — корректный
  fallback, а не device loss. **Нет объявленного FPS-бюджета до baseline**.
  Положительный результат измерений не заменяет проверку артефактов и отката.

**Первоисточники (для выбора алгоритмов, не доказательство их реализации):**

- [Remedy / NVIDIA: Ray Tracing in Control, Ray Tracing Gems II, глава 46](https://link.springer.com/chapter/10.1007/978-1-4842-7185-8_46) — архитектура гибридного RT, reflections, indirect diffuse, contact shadows и denoisers.
- [4A Games: In-Depth Technical Dive into Metro Exodus PC Enhanced Edition](https://www.4a-games.com.mt/4a-dna/in-depth-technical-dive-into-metro-exodus-pc-enhanced-edition) — динамический RTGI/DDGI и материалы.
- [4A Games: Everything Technical about Metro Exodus Upgrade for PS5 and Xbox Series X|S](https://www.4a-games.com.mt/4a-dna/everything-technical-about-metro-exodus-upgrade-for-playstation-5-and-xbox-series-x-s) — аппаратные/производительные ограничения.
- [Microsoft: DirectX Raytracing Functional Specification](https://microsoft.github.io/DirectX-Specs/d3d/Raytracing.html) — нормативные DXR API, capabilities, BLAS/TLAS и dispatch.
- [Microsoft: Direct3D 12 Programming Guide](https://learn.microsoft.com/en-us/windows/win32/direct3d12/directx-12-programming-guide) — resource lifetime, command lists, descriptor/barrier model.

### Совместимость материалов Legacy / Enhanced (проектное правило)

**Asset Compatibility First:** существующие OGSR/X-Ray текстуры, модели и материалы должны отображаться на DX12 и поддерживать начальные DXR-тени **без обязательной конвертации ассетов**. `Legacy Materials` сохраняют стиль старого контента через документированные fallback-параметры; `Enhanced Materials` — опциональные карты/метаданные для более точного PBR, мокрых поверхностей, отражений и расширенных эффектов. Это правило проектирования, а не подтверждённая реализация.

- **F4:** работающий Legacy raster path, сравнение с DX11 в одинаковой локации, при одинаковой погоде и освещении; корректные normal/gloss, alpha cutout и material lookup.
- **G1–G3:** BLAS/TLAS и первые RT-тени используют существующую геометрию, дополнительных roughness/metallic-карт не требуют.
- **G4:** обеспечить доступ к свойствам поверхности в точке ray hit (в том числе вне экранного G-buffer), alpha-tested foliage и динамические материалы; проверить обе модели материалов.
- **G5:** дополнительные карты повышают точность отражений/indirect lighting, но эти эффекты — отдельные необязательные рубежи.
- **Качество:** Legacy не обязан быть физически идентичен Enhanced; при этом отсутствие новых карт само по себе **не повод ухудшать** визуальную совместимость с DX11. Все эффекты проверяются A/B и GPU profiling.

Подробный контракт, ограничения DXR, правила fallback и матрица приёмки: [DX12/DXR Material Compatibility](dx12-dxr-material-compatibility.md).

### Условия G

- **Начинать G0/G1 после F3**, но встраивать RT в игровой кадр после F4.
- Не считать `D24_UNORM_S8_UINT` самостоятельным запретом DXR:
  acceleration structures строятся из геометрии. Формат depth и
  reconstruction выбирать исходя из конкретных RT/denoise-проходов.
- `metallic/emissive` не лежат в текущих четырёх MRT, а нормали и gloss
  уже есть: `common_iostructs.h:287-293`. Для качественных ray hits нужен
  способ получать свойства **попавшей** поверхности, в том числе вне экрана.
- NVIDIA **RTX** — линейка оборудования/фич; аппаратная трассировка в
  движке — через **Microsoft DXR**. DLSS Super Resolution не означает DXR.
- DLSS Frame Generation, Reflex и Ray Reconstruction — **отдельные
  интеграции** с собственными требованиями и тестами. Они не появляются
  автоматически при включении DX12.

### F3.5-IX — IX-Ray Multithreading Reference (deferred)

**Статус:** PLANNED / DEFERRED. **Приоритет:** medium. **Начало:** только после принятия текущего DX12 milestone и открытия F3.5 (после F3, до F4). **Сейчас никаких изменений runtime, Job System или DX11.**

**Цель:** использовать проверенные паттерны IX-Ray 1.6 как архитектурные референсы, не переносить его планировщик целиком. Исходники: <https://github.com/ixray-team/ixray-1.6-stcop>.

**Кандидаты на изучение:** `xr_task_group` (PPL/oneTBB), `xr_parallel_for`, задачи кадра `PreRenderThread` / `GameThread`, асинхронная подготовка деталей с двойной буферизацией (`DetailManager.cpp`), HOM/culling (`HOM.cpp`), синхронизация и жизненный цикл данных. Сначала проверить, какие эквиваленты уже существуют в OGSR, чтобы не дублировать код.

| Подэтап | Содержание | Гейт |
|---|---|---|
| **F3.5-IX.0 — аудит** | Сопоставить существующий OGSR Job System, frame loop, thread ownership и решения IX-Ray; проверить лицензии до копирования кода. | Карта потоков, сравнительная таблица, список точек интеграции и рисков. |
| **F3.5-IX.1 — решение** | Выбрать минимальные полезные изменения: task groups, ParallelFor, frame snapshots, зависимости и lifetime; оценить готовые schedulers вместо преждевременного собственного work stealing. | ADR с принятыми/отклонёнными решениями, без изменения production code. |
| **F3.5-IX.2 — прототип** | Только после отдельного ревью: изолированный CPU task prototype и, при необходимости, минимальная DX12 parallel command recording проверка с per-worker/per-frame allocators и sequential fallback. | Тесты race/deadlock/shutdown/resize, безопасный GPU fence lifetime. |
| **F3.5-IX.3 — измерения** | Сравнить 1/2/4/8 workers (по доступности), CPU frame time, p95/p99, task wait, scheduler overhead, GPU timeline. | Воспроизводимые замеры; оставить изменения только при доказанной пользе. |

**Оценка трудоёмкости (гипотеза до аудита):** IX.0 — 1–2 рабочих дня; IX.1 — 1–3; IX.2 — 3–7; IX.3 — 3–7. Всего **8–19 рабочих дней** при отсутствии серьёзной переделки существующей системы. Это не календарный срок и не обязательство реализовать все подпункты.

**Дальнейшее развитие:** F6 — интеграция/оптимизация по реальным профилям игрового DX12 кадра; H-PERF-0 — ранние baseline-замеры; H-PERF-1–H-PERF-3 — сквозной аудит и адресная оптимизация AI/A-Life/physics/simulation **после G3 RT-теней и G5 RT-отражений**.

**Ограничения:** DX11 baseline не менять; не заменять рабочий scheduler без измерений; не вводить универсальный RHI или полный Render Graph; не менять текущий milestone; код IX-Ray напрямую не переносить без лицензионной проверки. Изменение этой записи не означает начала реализации.

---

## Этап H — Многопоточность и производительность всего X-Ray (после RT-теней и отражений)

> **Каноническое обозначение: H-PERF-0–H-PERF-3.** Исторический заголовок сохранён для стабильности ссылок. Это поздний performance track, не EH-0–EH-6 (#51). Старые H0–H3 в контексте этой секции соответствуют H-PERF-0–H-PERF-3; исходные зависимости и статус не изменены.

**Цель:** после работающих **G3 RT-теней** и **G5 RT-отражений**
проверить, насколько эффективно OGSR использует многоядерный CPU и
готовит кадры для DX12/DXR. Оптимизировать реальные узкие места, а не
распараллеливать код по предположениям. **DX11 baseline сохранить.**

**Различие между F3.5 / F6 / H-PERF:** F3.5 заранее определяет безопасные границы
многопоточного **CPU-side DX12 renderer** и испытывает минимальный parallel
recording prototype **до F4**. F6 стабилизирует и оптимизирует готовый игровой
рендер по измерениям. H-PERF — **сквозной аудит simulation/A-Life/physics/AI и
игрового движка** после затратных RT-эффектов; не откладывает фундамент F3.5.

| Подэтап | Работа | Гейт / проверяемый результат |
|---|---|---|
| **H-PERF-0 — исходные профили** | Ещё до DXR сохранить воспроизводимые CPU/GPU frametime, 1% low, загрузку потоков, draw calls и накладные расходы синхронизации в одинаковых сценах/настройках DX11 и DX12. Инструменты — Tracy, Visual Studio Profiler, PIX/ETW по применимости. | Есть baseline, методика и конфигурация замеров, чтобы отделять регрессии DXR от старых ограничений X-Ray. |
| **H-PERF-1 — аудит многопоточности** | **После G3 и подтверждённых RT-отражений G5** исследовать реальный frame loop, main/render threads, A-Life/AI, физику, анимации, culling, очереди рендера, загрузку ресурсов, создание PSO, worker/job systems, mutex/lock contention, ожидания CPU↔GPU и распределение задач по ядрам. Сначала составить карту существующих потоков и зависимостей, затем снять профили тяжёлых игровых сцен. | Markdown-отчёт с картой потоков, горячими участками, величиной блокировок и перечнем приоритетных проблем **с измеренным вкладом в frametime**; никаких архитектурных переписываний на стадии аудита. |
| **H-PERF-2 — адресная оптимизация** | По результатам H-PERF-1 выносить независимые задачи simulation/A-Life/AI/physics в workers, уменьшать блокировки и main-thread stalls, улучшать сквозной streaming и связку игры с рендером. Развивать, но не изобретать заново, F3.5/F6 parallel D3D12 recording; дальнейшее масштабирование только по измеренной выгоде. | Для каждой правки — изолированный diff, до/после CPU ms, GPU ms, frametime/1% low, отсутствие новых race/deadlock, validation errors и потери корректности игрового поведения. |
| **H-PERF-3 — масштабирование и регрессии** | Проверить несколько сцен (NPC/A-Life, тяжёлая геометрия, RT-тени/отражения), разные нагрузки и число доступных CPU-потоков; сравнить DX11/DX12, проверить стабильность длительных сессий. | Воспроизводимый regression suite и таблица выигрыша/потерь; откат изменений без пользы; DX11 fallback и корректность игровой логики сохранены. |

**Правила H-PERF:**
- H-PERF-1 начинается **после рабочих RT-теней и RT-отражений**, а не после одного
  DX12 Clear/Present. **Это не запрещает ранний F3.5 — архитектуру и
  тестирование многопоточного DX12 до F4.** RTGI и прочие тяжёлые эффекты
  можно планировать отдельно по итогам замеров.
- Низкая загрузка GPU сама по себе не доказывает bottleneck главного потока:
  сопоставлять CPU/GPU timeline, очереди, ожидания и профиль конкретной сцены.
- Не заменять целиком scheduler, физику или AI, не вводить «многопоточность
  везде» и не переключать DX11 на новый backend ради оптимизации.
- Все изменения вносить поэтапно: **профиль → гипотеза → минимальная правка
  → измерения → регрессия → решение оставить/откатить**.

**Статус:** ⬜ **NOT STARTED**. H-PERF-0 — запланирован как ранний baseline;
H-PERF-1–H-PERF-3 — после указанных RT-рубежей. Реализованных оптимизаций этапа H-PERF пока нет.

## Порядок выполнения и зависимости

> Историческая общая схема ниже сохраняет стратегический порядок F/G. Актуальные оперативные зависимости F4.3–F4.5 и ближайший Windows baseline указаны в начале документа и в актуальной матрице F; ранние этапы не требуют повторной реализации.

```text
База CoP / DX11:
    A ✅ DLSS 310.9.1, CoP runtime проверен
    B1 ✅ NIS submodule активирован; clean CI ещё проверить
         │
         ├──▶ B2.0/D0: общий compute smoke-test
         │       ├──▶ B2–B4: NIS SDK → DX11 интеграция → Lua UI
         │       └──▶ D1–D2: Hi-Z / DDA → STOP/GO → D3–D5 SSGI
         └──▶ C: DLSS quality / flags (независимо)

Параллельная стратегическая ветка:
    F0: аудит зависимостей DX11/DX12
         ↓
    F1: решение по границе backend и план миграции
         ↓
    F2: DX12 Clear/Present → F3: ресурсы/mesh/depth
         ↓
    F3.5: snapshot + frame scheduling + per-worker/per-frame allocators
         └──▶ serial/parallel recording и 1/2/4/8-worker гейты
         ↓
    F4.0: первый реальный DX12 кадр уровня → текстурированный preview
          ↓
    F4: полный перенос игрового кадра; F4-PBR.0–3 — параллельный PBR-трек
         ↓
    F5: temporal/DLSS/FSR3 + согласованные G-buffer/motion data
         ↓
    F6: стабильность и измеренное расширение parallel path
         ↓
    G0: DXR tier → G1: BLAS/TLAS → G2: DispatchRays
         ↓
    G3: RT-тени (без гейта новых PBR-карт)
         ↓
    G4: динамика + F4-PBR.4: material lookup readiness
         ↓
    G5: RT-отражения (PBR PASS); RTGI позднее по отдельному ADR
          ↓
    H-PERF-1: аудит многопоточности ВСЕГО X-Ray → H-PERF-2: точечные оптимизации
          ↓
    H-PERF-3: масштабирование/регрессии; G5 (опц.): diffuse GI/denoise — отдельно

    H-PERF-0: ранние baseline-замеры CPU/GPU до G3/G5 (параллельно F4–F6)

E: отдельные согласованные исправления техдолга, без bulk-cleanup.
```

**Необязательные зависимости:** NIS и SSGI на DX11 **не являются
блокерами** для F0–F4. F3.5 — обязательный **архитектурный** гейт перед массовым
переносом F4, но не требование ускорения на 8 workers. Прототип DXR G0–G2 может развиваться на небольшом
тестовом render path до завершения F5, но RT-функции в полноценном CoP
проходят интеграцию и приёмку только после F4/F6.

---

## Что сознательно не делаем без отдельного решения

| Идея | Причина |
|---|---|
| Полная замена DX11 в текущем R4 одним коммитом | Нет RHI; большой радиус регрессий, нечем откатиться |
| Обязательный программный BVH для DX11 SSGI перед DXR | Это иной проект; DXR BLAS/TLAS строятся отдельно |
| Автоматическое включение всех DLSS-флагов | Требуется соответствие motion vector / alpha / sharpening контрактам |
| Безусловная замена FSR3 на NIS как DLSS fallback | Нужны сравнительные тесты качества и latency |
| Полный RTX GI, path tracing и FG одновременно | Сначала RT shadows и GPU performance budget |
| Тотальная миграция всех шейдеров на SM6 сразу | Не является обязательным первым шагом DX12 raster |
| Перенос всей simulation/A-Life/job system в F3.5 | В F3.5 только рендер-границы и минимальный parallel prototype; оптимизация игрового движка остаётся H-PERF |

### Внешние технические ссылки для новых F/G (не результат локальной сборки)

- [Microsoft: Direct3D 12 Programming Guide](https://learn.microsoft.com/en-us/windows/win32/direct3d12/directx-12-programming-guide)
- [Microsoft: Changes from D3D11 to D3D12](https://learn.microsoft.com/en-us/windows/win32/direct3d12/important-changes-from-directx-11-to-directx-12)
- [Microsoft: D3D12 raytracing feature query](https://learn.microsoft.com/en-us/windows/win32/api/d3d12/ns-d3d12-d3d12_feature_data_d3d12_options5)
- [NVIDIA: Image Scaling integration](https://github.com/NVIDIAGameWorks/NVIDIAImageScaling)

---

## Игровые данные — требование для повторения рантайм-тестов

**Рантайм baseline уже проверен в установленной CoP** (см. этап A).
При этом чистого клона репозитория недостаточно, чтобы повторить такой тест.
Для CoP требуется соответствующая версия игровых ресурсов/распакованная
`gamedata`, а не данные Shadow of Chernobyl. Оверлей форка:
`Game/Resources_CoP_1.6.02/gamedata/`.

В исходном roadmap записан состав оверлея (числа не перепроверялись при
правке этого файла):

```text
anims/ 6; levels/ 3; configs/ ~21; scripts/ 9;
shaders/ 552; textures/ 50 (~72,5 MB)
```

В GitHub реально присутствует путь `gamedata/scripts/` (нижний регистр).
Остальные точные имена каталогов проверять по дереву перед автоматизацией.

В репозитории отсутствует часть оригинальных данных CoP: конфигурации,
геометрия уровней, звуки, значительная часть текстур и скриптов.
**Для CI:** разделить smoke-test сборки без игровых данных и графический
runtime-test на доступной, легально установленной CoP с проверяемым набором
сцен. Не публиковать оригинальные игровые ресурсы вместе с артефактами CI.

---

## Примечание к редакции 2026-10-14

Эта редакция основана на **прикреплённом исходном `08-roadmap.md`** и
исследовании документов `cop-rtx/docs`. Подтверждённые владельцем результаты
A/B1 не переоценивались; добавлены **планируемые**, а не выполненные
F (DX12) и G (DXR). Принципиальные правки: NIS-входы SDK/compute-gate,
корректный путь Lua-UI, разделение SSGI и DXR, реалистичные проверки
resize/fallback, а также исправление устаревшего вывода «DX12 не делать».

---

## Этап I — World Partition и асинхронный World Streaming (план; не реализован)

**Цель:** по мере движения игрока подгружать и освобождать GPU/CPU-ресурсы секций мира без остановки кадра, сохраняя совместимость с классическими переходами между уровнями. **Это не тождественно frustum culling:** объект может не рисоваться, но оставаться резидентным; игровой AI/A-Life не должен автоматически выгружаться вместе с его рендер-представлением.

| Подэтап | Работа | Гейт / проверяемый результат |
|---|---|---|
| **I0 — аудит и метрики** | Исследовать существующие OGSR level geometry, details/trees, visual/LOD formats, spatial DB, lifetime и владение ресурсами, загрузчик уровней, Game/A-Life. Снять RAM/VRAM/frametime и причины блокировок в нескольких сценах; установить интерфейс секций без допущения о текущем формате данных. | Документ: что уже делится на части, что загружается монолитно, где безопасна выгрузка, матрица рисков. Никакого рефакторинга в I0. |
| **I1 — пространственные секции** | Прототип manifest/index с AABB/иерархическими ячейками и ссылками на ресурсы; поддержать неравномерное деление для леса, зданий, подземелий; reference counting общих ресурсов. | Дебаг-оверлей границ и список ресурсов секции; повторяемые тесты загрузки/выгрузки небольшого тестового участка. |
| **I2 — async IO / upload / eviction** | Рабочие очереди чтения/декомпрессии, CPU staging, D3D12 upload queues/fences, budgets, residency, безопасный deferred destruction после GPU fences; приоритет ближайших/ожидаемых секций, контроль thrashing. | Нет заметных main-thread IO stalls, use-after-free, GPU validation errors; RAM/VRAM и worst-frame измерены до/после. |
| **I3 — predictive streaming** | Приоритет от 3D camera position, frustum, скорости/направления и предполагаемого маршрута; hysteresis, предзагрузка на поворотах/при подъёме и запасные LOD при cache misses. | Тестовые маршруты с резкими поворотами и подъёмами, статистика late loads и видимых pop-in; отсутствие жёстко фиксированного радиуса в качестве единственного критерия. |
| **I4 — compatibility / stress** | Сохранение старого режима загрузки уровней, дебаг-инструменты, memory pressure, частые перемещения, alt-tab/resize, cold/warm cache, DX11 fallback. | Откат одной настройкой/сборкой; длительная сессия без утечек и повреждений ресурса, критерии измеряются на фиксированных маршрутах. |

**Зависимости:** I0 можно исследовать параллельно F3–F4; GPU-resident streaming внедрять после F4 и базовой синхронизации F6 (с использованием правил ownership/snapshot из F3.5). Не делать streaming обязательным блокером G0–G3. Не обещать абсолютного отсутствия stalls до замеров и настройки бюджета.

## Этап J — Height-Aware Visibility, LOD, растительность и тени (план; не реализован)

**Цель:** устранить заметное «появление в пяти метрах» травы, деревьев и теней без безусловного увеличения дальности рисования. J использует менеджер секций I, но **видимость, уровень детализации, резидентность и тенеобразование остаются разными решениями**.

| Подэтап | Работа | Гейт / проверяемый результат |
|---|---|---|
| **J0 — инвентаризация** | Проверить реальные форматы и механизмы progressive/static LOD, деревьев, detail objects, foliage shaders, CSM/sun, существующие shadow LOD и impostors непосредственно по исходникам и ассетам текущей ветки. | Матрица «существует / нуждается в конвертере / отсутствует»; никаких предположений, что все модели уже имеют пригодный LOD. |
| **J1 — система высот** | Определить единый vertical datum: условное **0 м относительно согласованного уровня моря** как метаданные мира; per-level vertical offset из локального X-Ray Y (ось проверить в коде), без перемещения старой геометрии. Хранить altitude камеры, AGL (над поверхностью), 3D camera pose, FOV, скорость. Геодезическую привязку к реальному уровню моря делать только при наличии достоверных исходных данных и datum. | Два тестовых уровня с разными локальными нулями дают непрерывную высоту, корректны на крыше/холме/в подвале; старые уровни не ломаются при отсутствии метаданных. |
| **J2 — visibility и screen-space LOD** | Выбирать LOD по projected screen-space error/размеру, применить hysteresis, dither/cross-fade и стабильные temporal переходы; окклюзию и дальний силуэт считать отдельно; поддержать HLOD/impostors для горизонта, terrain tiles для дальнего рельефа. | Одинаковые маршруты у земли и на высокой точке: дальние силуэты сохраняются, в движении нет заметного popping/мерцания, LOD переключается стабильно. |
| **J3 — vegetation streaming** | Секции деревьев/detail grass, плотность и анимация по бюджетам, density LOD и HLOD леса, предзагрузка растительности до входа в кадр; proxy fallback при запоздавшем детальном ассете. | Нет очевидной растительности, появляющейся непосредственно перед игроком; измерены density, pop events, GPU ms, RAM/VRAM на лесной сцене. |
| **J4 — shadow coverage** | Согласовать растительный LOD и caster LOD с cascaded shadow maps; **shadow casters включать также вне frustum камеры**, если они отбрасывают тени в видимую область. Стабилизация cascades, blend/hysteresis, distance shadow representations / контактные тени — по измерениям. | На солнце и при ходьбе по лесу нет резкого включения теней у ног; проверены motion/camera height, GPU ms и shimmering. |
| **J5 — DXR integration** | Streaming-aware BLAS/TLAS, выбор RT proxies для растительности, alpha-tested foliage, ограничение RT-caster region по влиянию света и памяти, async rebuild/refit по валидным гейтам G. | Отсутствуют missing RT shadows/invalid TLAS при границах секций, корректный raster fallback, DXR cost измерен. |

**Принцип:** высота над морем — **общая координатная ссылка**, а не магическая формула дальности; обзор определяется геометрией/окклюзией, AGL и проектируемым размером объектов. Для distant shadows не просто расширять CSM без бюджета: допустимы HLOD/proxy, impostors, baked/distant occlusion по качеству.

**Зависимости:** J0–J1 проектировать после I0, части J2/J4 можно прототипировать после F4 и до полного streaming; J3 требует I1–I3; J5 — после G1–G4 + I2. DX11-сохранность обязательна.

## Этап K — Seamless World / экосистема бесшовных модов (долгосрочно, не реализовано)

**Цель:** после внедрения I/J предоставить техническую возможность создавать бесшовные объединённые регионы без экранов загрузки. Это **не отдельный режим рендерера или движка** и не обязательное автоматическое объединение старых уровней. Существующие level transitions и моды продолжают работать; новые проекты смогут использовать streaming для перехода между регионами без загрузочного экрана.

| Подэтап | Работа | Гейт / проверяемый результат |
|---|---|---|
| **K0 — world composition contract** | Global transform/coordinates (при больших размерах camera-relative GPU positions / precision strategy), per-level offsets, границы, порталы и региональные метаданные, отдельная система абсолютной высоты J1. | Технический формат сцепления двух тестовых уровней и правила миграции/версий, без копирования игровых ассетов в репозиторий. |
| **K1 — render-only crossing** | Бесшовный рендер двух тестовых регионов на I/J, не обещая seamless AI; текстуры, геометрия, небосвод и освещение непрерывны. | Проход через границу без загрузочного экрана и заметного скачка геометрии/экспозиции, фиксированные frametime/VRAM. |
| **K2 — gameplay persistence** | Сериализация/переход владения игровыми сущностями, A-Life offline/online, межрегиональные navmesh/AI paths, физика, звуки, задания, сохранение/загрузка, спавн. | NPC/объекты/квесты не дублируются и не пропадают, долговременный переход туда-обратно и save/load воспроизводимы. |
| **K3 — modding tools и compatibility** | Утилита сборки world manifest, валидатор границ/высоты/LOD, диагностические overlay, версия формата; единая архитектура world streaming для обычных и бесшовных локаций без отдельного переключателя «Classic / Seamless». | Малый пример бесшовного мода и документация для моддеров; существующие переходы CoP и старые моды не регрессируют. |

**Не включено автоматически:** объединение всех канонических уровней CoP, seamless A-Life, единая глобальная навигация или сохранность существующих модов при включённом новом режиме. Каждое направление требует самостоятельного теста. Зависит от I и J; K2 не блокирует K1.

## Этап L — Переносимый DX12/DXR модуль и возможное сотрудничество с IX-Ray Platform (предложение, не согласовано)

**Цель:** сделать результат полезным вне OGSR. **IX-Ray Platform — потенциальный партнёр, не заявленный участник проекта и не получатель согласованного кода**. Никаких утверждений о сотрудничестве до контакта и согласия команды.

| Подэтап | Работа | Гейт / проверяемый результат |
|---|---|---|
| **L0 — legal / technical feasibility** | Сравнить лицензии, provenance кода/шейдеров, сторонние SDK, актуальные renderer interfaces OGSR и IX-Ray, форматы ассетов, toolchains и API; определить допустимые условия перераспределения. | Compatibility matrix и архитектурное ADR; без предположения, что весь OGSR backend можно просто скопировать. |
| **L1 — backend boundaries** | Минимизировать зависимости D3D12 device/queues/descriptors/PSO/resources/RT path от OGSR game layer, API-specific adapters и ownership; не переписывать уже работающий рендер без доказанной причины. | Изолируемые компоненты, минимальный integration harness, документированная зависимость на игровые типы. |
| **L2 — reproducible technical preview** | После F4/F6 и достаточной зрелости G3 собрать пример, test scenes без лицензируемых игровых данных, CI build-only + отдельные GPU runtime измерения, feature matrix, известные ограничения и DX11 fallback. | Повторяемый preview с проверяемыми RT shadow результатами и реальными GPU timings; DXR не заявлять готовым раньше G. |
| **L3 — outreach / optional integration** | Подготовить техническое предложение IX-Ray Team с краткими ограничениями, ссылкой на репозиторий, bench evidence и возможным небольшим экспериментальным портом, **только после самостоятельного решения о публикации**. | Заинтересованность/обратная связь команды; дальнейшие действия зависят от их решения. |

**Общая стратегия:** OGSR-Engine-rtx сохраняется самостоятельным экспериментальным форком. Не менять лицензии, авторство и attribution без юридической проверки; не заявлять совместимость с IX-Ray до прототипа.

### Межэтапные приоритеты и ограничения I–L

1. **Ближайший исторически записанный шаг:** F3 — минимальная DX12 геометрия. **После достижения тестовых F3.x — F3.5 до массового F4**; I–L не сдвигают графический путь F/G. Актуальность F3-статуса проверять по коммитам и GPU-логам, а не по этой записи.
2. **До окончания F4:** допустим только исследовательский I0/J0/L0; не смешивать массовое переписывание загрузчика/игрового мира с DX12 bring-up.
3. **После игрового кадра F4/F6:** секционный streaming I, затем Height-Aware LOD/vegetation/shadows J, поэтапно и с контролем DX11.
4. **DXR G и streaming I/J могут развиваться параллельно:** RT streamer J5 интегрировать только когда базовые BLAS/TLAS и foliage path валидны; полное K не является предпосылкой аппаратных RT-теней.
5. **K (seamless) — долгосрочная возможность, возникающая на базе I/J**, а не отдельный режим или обязательный deliverable первой DX12/DXR версии. Классические переходы остаются поддерживаемыми как контентная механика; L — необязательный путь сотрудничества после проверки лицензий/переносимости.
6. **Контроль качества:** fixed routes — Кордон/лес, Припять/улица и крыша, холм/горизонт, помещение/подвал, переход через границу двух тестовых регионов; capture screenshots/video, sudden pop-in counters, frame-time percentiles, GPU/CPU times, VRAM/RAM peak и resource residency. Численные целевые пороги назначать только после baseline.
7. **Никаких ложных PASS:** каждый milestone требует соответствующий commit, воспроизводимые логи/тесты и указание реальных ограничений. Streaming, RT или seamless не считать реализованными из факта DX12 bootstrap.

**Статус I–L на 2026-10-15:** ⬜ **PLANNED / NOT STARTED**. Вся эта секция — roadmap proposal, не реализованная функциональность.

---

## Этап V — Volumetric Clouds (самостоятельный параллельный DX12-трек; план)

**Решение 2026-10-22:** выделить процедурные объёмные облака из дорожной
карты F в независимое направление **V** (Volumetric Clouds). Работу над V0–V2
можно вести **параллельно F4.0** в отдельном чате/рабочей ветке с общими
техническими стандартами DX12. **Ни F4.0 PASS, ни F4/F5/G не зависят от V**;
готовность standalone-прототипа не означает его интеграции в игру.

### V-ENV — Dynamic Sky & Atmosphere System (2026-11-30)

**Решение владельца:** расширить V до полноценной динамической системы окружения, сохранив прежние V0–V5, V-Q, V-WEATHER, V-L/V-S, принятые математические исправления и действующие гейты. Это последовательные рабочие пакеты направления V, не новые глобальные milestones F/G и не разрешение на production integration. Цель — согласованное небо и освещение мира на протяжении полного суточного цикла с сохранением атмосферы S.T.A.L.K.E.R. Связанные требования: [#15 F4.2-SKY](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/issues/15), [#50 ARCH-3](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/issues/50), [weather/surge contract](dx12-v-weather-surge-visual-contract.md), [R6 environment boundary](dx12-f43-q-r6-ixray-solar-environment-plan.md), [модульность DX12](dx12-modular-production-adr.md).

#### Актуальная сверка V-MATH (перенос документационного checkpoint, не повторная приёмка)

Источник статусов и подробных численных доказательств — [d2db479f3229909b837fd4b495005d7c2b559a6f](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/commit/d2db479f3229909b837fd4b495005d7c2b559a6f). Истории Git разошлись; переносим результаты в центральный roadmap, не cherry-pick/merge кода. Frozen published R4-R1: [d1d1344635b7ee234c7df78f534255aed98ead8c](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/commit/d1d1344635b7ee234c7df78f534255aed98ead8c). Кандидаты — инкрементальные патчи в отдельном экспорте, не production commits.

| Этап | Статус / проверенный объём | Ограничение / следующий гейт |
|---|---|---|
| V-MATH-01 — аудит математики | PASS WITH NOTES (адресный аудит) | Не общий V2/GPU/visual PASS. |
| V-MATH-02A — погодные переходы | TARGETED SOURCE PASS WITH NOTES, 29.11; patch SHA256 `c8fa2de55537dd0c765cd468f6c4c8c3071750e38504c49910c835f18aecc026`; 50/50 hunks, 9/9 blob prefixes; union of contributing envelopes, bounded extension sampling, density/extinction blend | Author CTest 4/4, FXC 8/8, targeted RTX; raw GPU evidence not independently replayed. |
| V-MATH-02B — bounded rays / thin optics | TARGETED SOURCE & CPU PASS WITH NOTES, 30.11; patch SHA256 `509ccb1d7414ebad4276019a54c6c39f967a23a8e37145672072a80f3c8d5f44`; 64/64 hunks, 11/11 blob prefixes; actual shared helper GCC tests pass, 200000 rays and 20000 heterogeneous paths, no hit/miss mismatch or negative/nonfinite weights in tested scope | Author 23 finite readback summaries, thin T=0.942329884 CPU oracle, short A/B cloud p50 0.591424→0.639648 ms (+8.15%); no independent raw GPU/MSVC/FXC replay, no GBV/performance qualification; three-state epsilon T RMS increased, convergence remains to verify; existing Live ID3D12Device warning. |
| **V-MATH-03A — wind/time continuity** | **TARGETED PATCH & CPU HELPER PASS WITH NOTES (30.11)**; exact new helper independently compiled, 200000 intervals + 24h CPU simulation; author 7 standalone RTX run receipts, 54/54 sequence phases independently reconciled, contact sheet pixels independently compared | CPU FP64 phase accepted within standalone scope, current FP32 GPU ABI/large-world rebase remains OPEN; complete 02A/02B patch chain, Windows build, raw GPU/EXE and six full CPU suites not independently replayed this session. V-ENV-01 NEXT; no game acceptance. |

Remaining independent gates: standalone R4-R2 diagnostic/lifetime 4×P2/1×P3, historical PNG 4/16 NOT MET, transition+GBV full completion unresolved, V1/V2 visual NOT ACCEPTED, V-WEATHER-01C-C GPU performance NOT RUN, V-Q4/Volumetric 3D HOLD. Solar math, FP16/format/capability, linear HDR/depth/ABI and game-owned lifetime remain separate. No new test, merge or acceptance claimed in this docs-only reconciliation.

#### V-MATH-03A — continuous wind phase (2026-11-30; TARGETED PATCH & CPU HELPER PASS WITH NOTES)

- **Provenance:** supplied patch SHA256 `893163c6910fdbb9301aa2b51f184b0f00480b55f54c3cd33bff9eb2fc2e1e32`, report `128ddf69088005ae08fc1137b7c20497aeeffe38d9056eb9a72f9ba13e7756ea`, GPU summary JSON `99d30c6aaabe74dbae0adf13164d188248f88ef43bc72eb8ed252a89ddc1b972`, PNG `c56d5b0dfbeaca5d7b91adcf4f82b1585e3d3a036c19dce63aeeb53505a68f32`. 8 paths/70 hunks, new CloudAdvection.h and cloud_advection_test.cpp byte hashes match patch blob prefixes 2/2. Read changed paths and relevant R4-R1 baseline Application/CloudTypes/HLSL source. Earlier 02A/02B patch attachments not available in this session; author 139/139 base and 141/141 candidate reconstruction, 36/36 deployed shader files identity and MSVC/6 CPU EXE results not independently replayed. No HLSL edits in 03A incremental patch (not proof of shader-bytecode identity). No source push.
- **Source / independent CPU:** CloudAdvection accumulates horizontal displacement and elapsed time in double using interval-start velocity, skips duplicate/stale frame IDs, freezes on pause/hold/invalid dt; Application central advance and static/two/three-state builders consume common sample; per-state noise scales retained; no global modulo. Extracted actual header compiled GCC C++17, hour at 24m/s = 86400m, next 1s at 36m/s = 86436m, reversal/calm/turn/hold/invalid dt/duplicate tests pass. Additional 200000 random intervals including held/duplicate frames, max phase residual 4.01e-10m vs long-double sum; 24h at 60Hz (5184000 increments, 24m/s) displacement 2073599.999804m vs 2073600m. At 4e9m CPU keeps 0.4m increment while float packing loses it; at 24h example FP32 phase ULP already 0.125m. Scope: actual helper, not whole Windows app/author test EXEs. Current snapshot accessor returns owner-local const reference; future game publication must copy immutable value tagged frame/session/epoch, no mutable alias.
- **Author GPU evidence / independent consistency:** 7 exit0 non-timeout receipts; 3 sequences ×18 frames, independently recomputed phase/time 54/54 match; RainSF 8 repeated-phase hash pairs match; hold 18/18 same reported hash (static weather only; not hold + playing weather). Independent exact RGB crop comparison of supplied 1338×486 contact sheet: static vs F00, F04 vs camera-72m 02B, F04/F10 and F10/F12 each 0 differing pixels; F12/F15 25625 differing pixels, max18 RGB8, RMS2.3884967, matches JSON. Author 17s fixed capture reports same raw SHA and max RGB/T delta0; raw binaries/BMP/Windows logs not supplied, cannot independently replay GPU. Interrupted timeline kinds 3→4 and lifecycle 13 stages consistent with reported phase; pause retains 6.250524914/1.375115474m, clouds-off/quality/resize preserve accumulated progress. Not broad visual/GBV/performance or shipping-controls acceptance.
- **Notes / deferred gates:** true game time versus wall-time/timeFactor, discontinuity/reset/save/load and initial phase history need explicit CEnvironment contract; no reconstruction of variable history from instantaneous velocity × absolute time. Current GPU ABI FP32 and rebase incomplete, periodic fields require actual transformed periods and nonperiodic RainSF anchors must not wrap. Future tests cover joint camera/phase/anchor rebase and ordinary accelerated long-game sessions; no HLSL/ABI change now. Developer wind-keyframes guard and fixed-delta parser fix reviewed by diff, full shipping negative-control and lifecycle gate separate. Reported fixed-time / constant-wind identity scoped to tested RainSF; not all legacy fixtures. Existing standalone R4-R2, historical PNG 4/16, transition/GBV, V1/V2 visual and 01C-C qualification remain open; V-Q4/Volumetric 3D HOLD. **NEXT V-ENV-01 READ-ONLY:** audit actual CEnvironment/calendar/time APIs, source sun trajectory (raw geometry vs legacy clamped light), axes and time/rate contracts, night assets and WeatherFX, snapshot ownership/radiance and rebase design; no new independent clock, no edits to concurrent R6 or cloud implementation. Stop for review before selecting/implementing atmosphere or moon models. No production merge.

#### V-ENV-01 — celestial coordinates & snapshot review (2026-11-30; DESIGN & TARGETED SOURCE REVIEW PASS WITH NOTES)

- **Evidence/provenance:** supplied `V_ENV_01_REPORT.md` SHA256 `b55e2173a26627d16811bd8a56b19f19b29e4d88a9897c1b382e72adb4e83568`; author READ-ONLY source pin `bd6b3800bc6d2e8ae8d2a26d1ae92a54c07603a2`, R6 `8f30d651bab7c047600ff72d4d11d36d8faa9c34`, local V checkout `a1c098019f16b7a38e07f5ce4a99bc47b4768455` and R4-R1+02A/02B/03A export reported. Tech Lead reread targeted public source at pinned bd6b3800: Environment.cpp blob 462b79a0, Environment.h f87a43cf, Environment_misc.cpp 52d01c8d, GameDx12Bridge.cpp f567007e, _vector3d.h 32b889a8, game_base/ALife time/date_time/Level/device, priority registry, thunderbolt, lighting/water. No Windows/game/GPU run needed for this design review; local gamedata/archive payloads and entire local checkout not independently available. No source push.
- **Confirmed solar defects for F4.3-Q-R6-SUN-01 coordination:** (P1 potential out-of-bounds) [Level.cpp:882–886](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/blob/bd6b3800bc6d2e8ae8d2a26d1ae92a54c07603a2/ogsr_engine/xrGame/Level.cpp#L882-L886) integer day-ms to FP32 seconds rounds 86399996..86399999 to exactly 86400. Independent float32 arithmetic yields index24 in [calculate_config_sun_dir](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/blob/bd6b3800bc6d2e8ae8d2a26d1ae92a54c07603a2/ogsr_engine/xr_3da/Environment.cpp#L523-L555), declared sun_hp[24]. Source/arithmetic defect conditional on actual tabular mode, not observed crash. Normalize integer remainder/FP64 before bounded index; retain authored angular-wrap policy, test 359→1 and midnight. (P2 discontinuity) independent FP64 reproduction of dynamic formula at 86399.999s→0s: signed elevations -11.50628735°→-11.46802865°, geometric vector angle 0.07408715°, clamped legacy angle 0.06473124°, legacy intensity zero in both cases. Continuous day181 phase yields 0.00000383° over 1ms. Not evidence for daytime CSM flicker. Preserve legacy R4/mod mode and rate1; enhanced periodic-day or continuous calendar model explicitly decide at V-ENV-03/SUN-01 shared contract, no inferred geographic north/timezone or independent production clock. R6-D FAIL and #25 OPEN; do not modify concurrent R6 or duplicate fix in V.
- **Coherent environment publication:** source IGame_Persistent HIGH+1 calls Environment.OnFrame before CLevel NORMAL calls SetGameTime; mixer samples its current time then Level may advance fGameTime. Capture actual mixer input timestamp (integer game ms if available; explicit editor/unknown provenance otherwise), not reconstruct by reading fresh game clock afterward; keep authoritative now and sampled time distinct, frame vs environment revision separate during pause/reuse. No reordering or second lerp without separate regression (wetness is updated per lerp, not dt). Source [Environment::OnFrame](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/blob/bd6b3800bc6d2e8ae8d2a26d1ae92a54c07603a2/ogsr_engine/xr_3da/Environment.cpp#L480-L518) then [thunderbolt.cpp:286–312](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/blob/bd6b3800bc6d2e8ae8d2a26d1ae92a54c07603a2/ogsr_engine/xr_3da/thunderbolt.cpp#L286-L312) explicitly alters sky/sun/fog and replaces sun_dir. Snapshot must preserve geometric toSky, pre-FX effective ray/color and post-FX legacy ray/color separately; future explicit lightning cannot also reuse already boosted legacy energy. Direction convention +Y up, toSky azimuth from +Z toward +X, legacy rayDir=-toSky only for the same geometric direction (legacy clamp/FX may differ). Direction-to-source and propagation sign explicit; no camera translation parallax. Authored/config/editor solar source may not encode true below-horizon geometry; mark provenance/validity, don't invert clamp.
- **Time/wind/ownership design accepted, not runtime-ready:** absolute u64 game ms and integer day remainder; capture epoch/discontinuity, timeFactor, simulation delta and continuous game delta separately; no unsigned underflow, backward/skip/load history reconstruction. Existing Device.fTimeDelta smoothed/clamped/pause-aware and artistic wind_velocity*0.001/minimum in legacy wind_anim are not proven physical m/s or elapsed wall time. Initial standalone 03A semantics retained; actual game wind conversion/clock/save/load and WeatherFX round-trip require explicit calibration/tests. Frame snapshot is immutable owned CPU value (with environment revision and sample time), renderer resolves lifetime-safe asset IDs/leases into same NativeFrame, not D3D11 mutable FactoryPtr/CurrentEnv. Separate camera snapshot synchronized by frame/epoch from environment simulation; FP64 relative position/phase and per-field residual/period, no global modulo of RainSF; retire GPU refs by confirmed fence. No claimed actual publisher/ABI/rebase implemented. Linear directional irradiance at named boundary distinct from disk/sky radiance, T_atm/T_cloud/V_geometry each once, no double hemi/fog/exposure.
- **Author CoP inventory:** seven DB archives; 12 weather cycles/8 FX, 21 referenced sky DDS with #small pairs, sky_14_cube has baked stars, fx/fx_moon.dds separate lunar disk, suns.ltx [moon] exists but no sun=moon in checked 20 weather LTX; patch surge_manager refers fx_surge_day_3. Reported CRC/SHA and visual inspection not independently re-read here; no assertion for all mods or effective runtime mount precedence. Exclusive owner of stars/disks/cloud layers, legacy fallback intact; no asset copying. Actual nighttime/FX and save/load visual gates remain open.

#### V-ENV-02A — atmosphere transport reference (completed scoped review; original task below)

- **Reference direction:** spherical ground/top atmosphere, physically motivated RGB coefficients and profiles in explicit meter/km and inverse-length units; Beer–Lambert RGB transmittance, Rayleigh and normalized documented Mie phase function, absorption (including optional ozone profile), single-scattering radiance with per-sample solar path and planet occlusion, view segment bounds and ground/top separation. CPU FP64 reference independent of production FP32 approximations; analytic homogeneous/vacuum tests and refinement/convergence, stable near tangent and below-horizon illumination. Explicit input direction fixtures at fixed elevations; no new game celestial evaluator or final astronomical model in 02A. Sun irradiance at TOA distinct from disk radiance; no arbitrary ambient/night floor; multiple scattering/ground bounce and moon/stars deferred, no claim of final visual twilight.
- **Technical references:** [Bruneton 2017 documented/reference implementation](https://ebruneton.github.io/precomputed_atmospheric_scattering/index.html) for transport/units/oracle and [Hillaire 2020 production-ready method](https://doi.org/10.1111/cgf.14050) for later compact LUT / multiple scattering evaluation. Use formulas and clearly sourced parameters; audit licenses if copying code, no mandatory full third-party port. 02B LUT optimization/multiple scattering only after 02A review. No fixed GPU budget, shader target upgrade or full-screen architecture decision inferred.
- **Delivery:** narrow standalone module/test-only atmosphere preview or compact actual compute shader reference readbacks using existing device/queue/lifetime and agreed linear HDR contract, not new renderer. Preserve 03A cloud shaders/morphology/settings and baseline controls, no atmosphere/cloud compositing or production fog change in 02A. CPU tests at ground/top/above atmosphere, tangent/miss/invalid inputs, daylight/low sun/twilight/night, high sample vs refined oracle, finite nonnegative radiance and T in [0,1], blocked direct separate from geometric T. Targeted Windows build and limited GPU raw float outputs with paired CPU samples, absolute/relative error and convergence, fixed exposure visual contact sheet; report precision/cost and limitations. No historical full matrix, no game integration, no parallel R6 edits; STOP after 02A. V-ENV-08/V-Q4/Volumetric 3D HOLD, existing R4-R2/GBV/visual/performance/HDR/depth/ABI gates preserved.

#### V-ENV-02A — independent acceptance (2026-11-30; TARGETED SOURCE, CPU & RAW GPU EVIDENCE REVIEW PASS WITH NOTES)

- **Evidence:** ZIP SHA256 `c5d2651cd600cdf74dd6b52b8fac5e270e26a89f5fbc2b651f70d4ed0d6a0ab0`, 44 entries/36 files, CRC PASS; report `68d3257f5d98a2bbd06f43a50fd1b2e165f583f3128edcef1b73bc93b4c492ca`, patch `b3b06a47aff3bb4c387351eaca8324042be39ae4482edad5e1285af1ff5104cd`, JSON `ccd205bffbb9825cc9c1f128e0d2e759f4fe06905e026d98cbd80da74bed4ad2`, supplied PNG `d08491662ea2c1212e52ea6fd7bdc1f19ed14561a5fe8f71cf03d8f59cd134c3`. 10 changed paths, 6 new paths reconstructed with git apply (all 6 new blob prefixes and report SHA256 match), offline 59324-byte DXBC SHA256 `f70f5499316b22d0f3f338c419724b043ec1dd38ba9c5c8ceb2d4c7a2d037efe` matches. HLSL `86bafc7091c572894ab21e7f558178ece71257b525830fccdbfacc5b0070979f`. No cloud HLSL modified in incremental diff. Author reports exact 141→147-file reconstruction, 137 unchanged files incl 35 legacy HLSL, seven MSVC tests/FXC and RTX 5070 Laptop runs; earlier 02A/02B math patches and full exported source/EXE not supplied in this kit, so not independently reconstructing all changed pre-existing paths or runtime bytecode association. No independent Windows/GPU execution.
- **Independent CPU:** exact new AtmosphereReference.cpp + atmosphere_reference_test.cpp compiled GCC C++17 and run, zero failures. Collinear homogeneous L/E=0.320916250328, phase integrals 1/1, -6deg zenith L680=8.48382085973e-6 and lit length24.967342km. Extracted actual Fixtures/Pack and regenerated 72 records using reference panels12/24km: first 72 packed inputs byte-identical, all flags/names match CPU CSV, max reproduced L difference 9.72e-17 (decimal CSV), other main fields equal at reported precision; convergence max dL2.98444e-9 and dT5.7343e-13. Independent closed-form vertical exponential/ozone integration at h=2m T=(0.94040343,0.86770141,0.76247788), max CPU residual1.25e-14. Scope valid controlled models, not arbitrary inputs. Source uses separate phase-normalized Rayleigh/HG, aerosol albedo, ozone absorption, nested FP64 Gauss-Legendre vs FP32 midpoint, geometric planet occlusion independent of T. Existing Renderer::ExecuteImmediate baseline uses terminal fail-closed on unknown completion; normal submission receipt confirms fence before readback, no new GPU owner.
- **Raw GPU evidence:** final 37776 x 64B outputs (SHA256 `827d1271ee90ff52ec71651da534d468eafc94d5d9bff9b30de3a17a01159a5a`), 37776 x112B inputs (`04364225174fb912dd66d54875df12babcddf3d950efda23b578928a68a599cf`), CPU CSV `884649f468f58f7b8f1bb94181223a4128cd07b19b491bbc8ed6ed055f789b3b`, all three exact match debug-off run. Independently parsed buffers and threshold comparisons: first-gpu 71/72 on each grid (planet_tangent ground misclassification, max endpoint error830.912km); final and timing 72/72 both grids, flags match, all 37776 finite/nonnegative, T in [0,1], binary flags and ordered intervals. 64/32 max abs dL4.05250e-4, dTview2.11177e-4, dTsun6.44338e-4; 192/96 dL3.46878e-5, dTview2.08523e-5, dTsun7.30872e-5, max relative L0.030124% when ref L>=.001; max bounds0.31339m, lit length difference93.539m for tangent, not general precision guarantee. Rebuilt six image areas from raw spectral samples/exposure12/tone curve and sRGB, 0 differing pixels all six. All 6272 night rays L=0; twilight nonzero (peak0.00206422); dark twilight/night expected in direct-only model, no final visual acceptance or colorimetric RGB.
- **Author timing, recalculated from integer timestamp deltas:** without Debug Layer 112x56, 128/64, day0.661ms, low0.665, sunset0.659, twilight1.299, night0.033, aerosol0.663; 72 special rays 64/32=1.116ms, 192/96=9.233ms. One batch each, no repeat percentile/1080p extrapolation or performance acceptance; samples per nonempty subspan (not fixed total). Debug run 0 errors/warnings before teardown, existing Live ID3D12Device refcount3, no non-device live objects reported, GBV NOT RUN. Keep original failed run; do not overwrite old controls.
- **P2 horizon contract before LUT:** actual HLSL Roots:50–67 rejects D<=4*FP32epsilon*max(B²,AC) as tangent even when D>0. Reproduced via scalar FP32 arithmetic (not actual GPU) plus actual FP64 helper at Earth h=0.002km, packed view=(0.999999702,-0.00079305144,0): D=3.81469727e-6, band=1.21307412e-5; reference ground=true exit5.04301099km, emulated FP32 ground=false outer exit880.714966km. h=80km packed direction=(.987577617,-.157131821,0), normalized emulation: D=.1875, band=.488281399, reference ground exit1011.41568km vs outer1887.6001km. Very near grazing (rounding/normalization uncertainty), not proof of visible ordinary-camera error or GPU replay. Need explicit classification/tie policy consistent with chosen precision, ground/top geometry, camera/light local samples, horizon and LUT generation/lookup; distinguish unambiguous hits from ambiguous rays, don't blindly shrink epsilon or mix ground/sky branches. Preserve fixed 02A fixtures and quantify any intentional delta. True tangent convention explicit; no claim to resolve arbitrary sub-ULP geometry.
- **Other notes:** HLSL probe only validates some geometry inputs, unlike FP64 coefficient/finiteness checks; controlled fixture ABI acceptable now, validate trusted CPU packing/domain or fail closed before general LUT inputs, no NaN/g=1/zero scale. C++17 baseline CMake, new AtmosphereProbe.cpp uses designated initializers (C++20 syntax); reported direct MSVC /std:c++17 success, portable standard compliance and CMake developer/shipping validation follow-up. 680/550/440nm samples not linear display RGB, radiometric→colorimetric and artistic calibration later. No disk, refraction, ground bounce, multiple scattering, moon/stars, actual atmosphere/cloud or depth/HDR composition. Existing R4-R2, PNG, V1/V2, 01C-C and integration gates remain open; Volumetric 3D/V-Q4 HOLD.

#### V-ENV-02B.1 — horizon contract and Transmittance LUT (completed scoped review; original task below)

- Freeze original 02A source/bytecode/raw readbacks/CPU FP64 reference. First targeted horizon classification improvement and precision/error/ambiguity contract for ground/top/cap and local solar rays; exact tangent, representable adjacent rays on both sides (2m/30km/above-atmosphere and existing x100 fixture), shared geometry for direct and LUT, no unsupported claims for sub-ULP inputs; avoid erasing actual unambiguous ground hits or sampling through planet. Validate bounded/finite model and packed parameters, C++17-compatible fixtures, preserve prior tests. Keep the old direct integrator as A/B reference.
- Implement only 2D Transmittance LUT with documented radius/height and zenith cosine or distance-to-top parameterization (Bruneton documented [functions.glsl](https://ebruneton.github.io/precomputed_atmospheric_scattering/atmosphere/functions.glsl), Hillaire [2020](https://doi.org/10.1111/cgf.14050)). Domain: paths to top not crossing ground; visibility separate from atmospheric T, no ground/sky interpolation bleed; for finite segments validate ratio/optical-depth difference, underflow/near-unity stability, reciprocity. Choose format/grid by measured error vs actual FP64, include boundary/texel-center mapping, independently sampled off-grid angles/altitudes and aerosol variants. Initially FP32 storage/reference, assess FP16 separately, no guessed shipping resolution. Compare single-scattering with LUT solar path to direct 02A on matched fixtures/scenes, report raw L/T and numerical/visual differences, timestamps for LUT generation and lookup pass, memory and invalidation when medium changes (sun/view changes alone do not change fixed medium transmittance).
- Existing DX12 device/queue/fence owner only, developer test path, no second renderer, no per-frame forced wait in prospective production path. Keep scope compact: build/CPU/HLSL targeted GPU readbacks, one comparative sequence/sheet, no broad fault matrix. Deliver incremental patch, compact report, raw input/output and metrics. STOP after 02B.1; multiple scattering/ground bounce, Sky View LUT, aerial perspective, spectral→RGB calibration and cloud/world integration remain later distinct gates. No edits to concurrent SUN-01/R6 or cloud morphology/shaders, no production merge.

#### V-ENV-02B.1 — independent acceptance (2026-11-30; TARGETED SOURCE, CPU & RAW GPU EVIDENCE REVIEW PASS WITH NOTES)

- **Provenance:** ZIP SHA256 `1cb63e6b2401e712ce7b6f86e2337bef1609d45b5e594511d4993ef27be65c72`, 266 entries incl directories, CRC PASS; report `af0efb07da456b3809686b39eaf4a7a2f02794a49a3dd4c7c0df07da1c62baa2`, patch `f50ed70004244c706bb88a2fd87d96a9d1da0f4839bbb5b2a485890bf5224927`, GPU JSON `6f47341921b95e3f7c563948838dbc83932a054bf0ec102c380eb05778a0459b`. Applied complete two-path/6-hunk incremental patch to preserved 02A source extraction, both resulting Git blobs match `06115879e125c4302e87e882331914b4678a7d2f` (AtmosphereProbe.cpp), `4ee7c9857cc98f545c547ab7e6b5bddec49df048` (AtmosphereLutProbe.hlsl). New HLSL SHA256 `9fe6ad19b83a14b1c636a3cc11ca5b0d93fa0d929d42545111bd6d3c84c5d380`. Actual FP64 reference/test independently rebuilt GCC C++17, 0 failures. Actual Pack/Fixtures/WriteCpuTable extracted and rerun: 155/155 names and first 155 packed records byte-identical; all main CPU reference columns match decimal precision (max L residual1.11e-16). Author 148/148 entire-tree reconstruction, seven MSVC test runs, FXC five entry points and RTX logs not independently replayed; actual EXE/new shader bytecode absent. No independent Windows/GPU run, no source push.
- **Horizon:** legacy archived GPU values 2m lead ground=false exit880.71496582km, 80km ground=false exit1887.60046387km; corrected ground=true exit5.0430188179 and 1011.487793km. Independent Decimal 75-digit calculation on packed inputs yields 5.04301907062km at 2m (absolute GPU residual0.253mm; old CPU oracle near tangent differs ~8mm). All 155 direct camera path codes incl tangent/cap and solar visibility independently agree with Decimal; no claim of universal FP32 correctness. Adaptive FP64 discriminant uses error bands to select precision, stable roots and local collinearity correction; old Roots retained for splitting shadow-cylinder integration only. Explicit DoublePrecisionFloatShaderOps gate and format support; current probe fails closed on unsupported hardware, future non-FP64 policy/fallback required before production. C++17 aggregate syntax and CPU pack sentinel constraints addressed for controlled fixtures; not general hostile GPU input validation.
- **Raw numeric review:** 114601 records x64B and matching x112B inputs, exact coverage of batch ranges, all finite/nonnegative and T∈[0,1]. Recomputed author thresholds vs independently regenerated CPU table: legacy139/155; robust direct155/155; scatter tau32 128×32 154/155, 256×64 154/155, 512×128 155/155; corresponding finite153/155,155/155,155/155; T32 finite147/155, tau16 scatter151/155 and finite149/155. Selected grid max abs dL8.32394e-5, dTview2.70877e-5, dTsun.002298932, finite dT.000680360. Raw selected LUT SHA256 `35e443cf311e14d819ed0db6aa88c3db4c5dcda651351dfd942822713ebac150`, outputs `0663fa043d0dbe0641c8c14fff2d4ca6f0d93883b9713bb44faa45d5a235f5b1`. All 45 LUTs finite, correct top-outward texel, all 47 binary payloads (45 LUTs, inputs and outputs) exactly repeat in debug-off run. Legacy first72 and all six archived 02A frames bit-identical; optimized max frame dL1.00911e-4 (aerosol), night0. Independent extra 8192 off-grid Earth tau32 raw-LUT interpolation queries incl 512 biased toward grazing/low altitude, compared to separately implemented FP64 composite 16-point Gauss quadrature (closest point/ozone breaks, max8km panels): max abs T error .00176507, RMS3.58303e-5, 0 exceed .004. This is CPU sampling of actual readback table, not GPU lookup replay or proof for every medium.
- **Decision:** accept RGBA32F optical depth 512×128 (1MiB resource) for experimental 02B.1 baseline, not production default. T-ratio loses underflow tails; tau32 recovers dense 0.2km segment T≈(.669982,.448875,.201489), FP64≈(.670320,.449329,.201897). However 1mm dense segment tau32 returns1 vs analytic deviation up to8e-6: accepted within current absolute tolerance, not a correct relative thin-segment contract for AP/particles. For 02B.4 define short-path direct/local-integration fallback or validated higher-precision difference, avoid silently losing small positive extinction; test small optical depths, dense medium and composition. Long true T can underflow to zero; document distinction. No FP16/T32 shipping substitution.
- **Timing:** recomputed from integer GPU timestamps (single batches, 112×56, view128 per nonempty subspan, same timing run no Debug Layer). Earth bake .347456ms; direct→LUT day .660480→.062240ms (10.61x), low .663072→.072448 (9.15x), sunset .644608→.083424 (7.73x), twilight1.281568→.127040 (10.09x), night .039744→.038624 (1.03x), aerosol .659872→.079968 (8.25x). Generation reuse within one test; not full-screen/frame or shipping performance qualification, not proof of persistent runtime LUT invalidation. Existing ExecuteImmediate fence completion logged; Debug Layer0 errors/warnings before teardown, prior Live ID3D12Device refcount3; GBV NOT RUN. Keep failed/intermediate runs and old 02A. No deletion/dedup authorization.
- **NEXT batch (02B.2–02B.6):** preserve independent 02A and corrected direct/tau32 controls; multiple scattering with documented Hillaire 2D approximation + independent order-2/higher-order convergent reference where feasible, isotropic approximation error explicit, ground Lambertian albedo/bounce and energy/convergence checks (transfer factor <1 or reject unsupported case, no silent clamp), zero irradiance/vacuum/pure absorption and below-horizon tests. Sky View after checkpoint, explicit mapping/texel/horizon branches and invalidation. AP finite-segment service with short-path precision and ordered composition, independent RGB/spectral T, synthetic opaque/alpha/additive/depth endpoints and no duplicate fog; no full game integration. Complete read-only legacy source/effect audit early enough to constrain AP interface, then shared composition design per compatibility section. Each slice compact source/CPU/author GPU evidence and immutable checkpoint, one aggregate packet after 02B.6; stop on unresolved blocker, not automatically declare independent PASS. No cloud shader/morphology or R4/native game changes. V-ENV-08/V-Q4/Volumetric 3D HOLD, previous integration/visual/GBV/perf/HDR/ABI/rebase gates remain.

#### V-ENV — R4 effects compatibility and shared atmospheric composition (2026-11-30)

**Owner decision:** preserve original X-Ray gameplay/weather/effects and design new V-ENV features so they do not duplicate existing fog, fine particles, volumetric lighting or post effects. This is a binding design and acceptance requirement, not permission to rewrite R4 or port the entire post chain now. Source-only targeted audit at native DX12 roadmap HEAD [3df46779db6939feab3cedc756859a31e25ab2da](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/commit/3df46779db6939feab3cedc756859a31e25ab2da); original checked-in CoP shader sources, not proof of installed gamedata overrides, actual runtime shader permutations or all mod assets. No game/GPU run in this audit.

##### Verified original R4 and current native DX12 boundaries

| Existing subsystem | Source finding | Required coexistence policy |
|---|---|---|
| Distance fog / horizon | [combine_1.ps:89–113](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/blob/3df46779db6939feab3cedc756859a31e25ab2da/Game/Resources_CoP_1.6.02/gamedata/shaders/r3/combine_1.ps#L89-L113) converts color with LinearTosRGB, then mixes fog, returns skyblend=pow(fog,3); [combine.s:1–22](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/blob/3df46779db6939feab3cedc756859a31e25ab2da/Game/Resources_CoP_1.6.02/gamedata/shaders/r3/combine.s#L1-L22) uses inverse-source-alpha/source-alpha blending into existing background. | Legacy mode retains authored fog and sky blend. Enhanced mode must explicitly replace/calibrate overlapping distance-fog terms, not run an extra atmospheric extinction/sky blend on top. Preserve visibility/far-plane and sky mask semantics; never combine encoded LDR as linear radiance. |
| SSFX ground/height fog | [screenspace_fog.h:19–49](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/blob/3df46779db6939feab3cedc756859a31e25ab2da/Game/Resources_CoP_1.6.02/gamedata/shaders/r3/screenspace_fog.h#L19-L49), [settings_screenspace_FOG.h](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/blob/3df46779db6939feab3cedc756859a31e25ab2da/Game/Resources_CoP_1.6.02/gamedata/shaders/r3/settings_screenspace_FOG.h#L1-L8), [r4.cpp:779–785](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/blob/3df46779db6939feab3cedc756859a31e25ab2da/ogsr_engine/Layers/xrRenderPC_R4/r4.cpp#L779-L785) implement optional height-fog branch and authored controls. | Distinguish near-ground haze from global atmospheric aerosol. Explicit mapping/ownership and fallback; no double density, no hardcoded physical conversion of existing parameters. |
| Local CEnvModifier / weather | [Environment_misc.cpp:110–165](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/blob/3df46779db6939feab3cedc756859a31e25ab2da/ogsr_engine/xr_3da/Environment_misc.cpp#L110-L165) sphere/OBB distance-to-view weighting, [mixer:583–653](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/blob/3df46779db6939feab3cedc756859a31e25ab2da/ogsr_engine/xr_3da/Environment_misc.cpp#L583-L653) modifies far plane, fog color/density, sky/ambient/hemi and derives fog_near/far; weather also owns sunshaft/bloom settings, rain/wind. | Capture effective and source/authored state from one environment revision. Camera-based modifier is not a volumetric density field; preserve indoor/anomaly/level semantics, calibrate separately before interpreting a modifier as ray-integrated medium. No second weather system or extra mixer updates. |
| Sky/clouds/disks/flares | [dxEnvironmentRender.cpp:181–279](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/blob/3df46779db6939feab3cedc756859a31e25ab2da/ogsr_engine/Layers/xrRender/dxEnvironmentRender.cpp#L181-L279) rotates/translates original sky and classic clouds, draws sun source separately; [Environment_render.cpp:15–67](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/blob/3df46779db6939feab3cedc756859a31e25ab2da/ogsr_engine/xr_3da/Environment_render.cpp#L15-L67) gates clouds, renders rain/thunder; V-ENV-01 author inventory reports baked stars and separate moon disk. | Exactly one owner for each disk/star/cloud contribution in chosen mode; legacy sky A/B/rotation/resources remain fallback. Optical flare effects separate from physical luminous disk. Explicitly validate baked content, not blind overlay. |
| Fine particles / transparent effects | [Blender_Particle.cpp:83–138](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/blob/3df46779db6939feab3cedc756859a31e25ab2da/ogsr_engine/Layers/xrRender/Blender_Particle.cpp#L83-L138) six blend contracts SET (deferred alpha test), BLEND, ADD, MUL, MUL_2X, ALPHA-ADD, shadow variants; [particle.ps:15–46](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/blob/3df46779db6939feab3cedc756859a31e25ab2da/Game/Resources_CoP_1.6.02/gamedata/shaders/r3/particle.ps#L15-L46) soft intersection using scene depth, fog alpha squared, additional MRT for effects. | Preserve original producer/simulation, PSO blend semantics, sorting, depth/soft fade and additional channels (including heat-related paths where applicable); no generic-alpha substitution. World particles sample transport at their own depth; additive emission attenuates along its actual path, not full background distance; ordinary alpha coverage distinct from medium extinction. Multiplicative and special blend modes need separate compatibility tests in HDR. No duplicate particle fog. |
| Volumetric local light / solar shafts | [r4_rendertarget_accum_spot.cpp:152–220](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/blob/3df46779db6939feab3cedc756859a31e25ab2da/ogsr_engine/Layers/xrRenderPC_R4/r4_rendertarget_accum_spot.cpp#L152-L220) light flags/intensity/range/shadows; [accum_volumetric_sun.ps:65–111](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/blob/3df46779db6939feab3cedc756859a31e25ab2da/Game/Resources_CoP_1.6.02/gamedata/shaders/r3/accum_volumetric_sun.ps#L65-L111) shadowed samples and fog fade; [RenderTargetPhaseSSSS.cpp:1–71](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/blob/3df46779db6939feab3cedc756859a31e25ab2da/ogsr_engine/Layers/xrRender/RenderTargetPhaseSSSS.cpp#L1-L71) optional screen-space OGSE/MANOWAR shafts. | Sky View LUT is unoccluded atmospheric transport, not local occluder visibility. Preserve beams in rooms/forest, existing settings and shadowed local lights; enhanced shadowed in-scattering and legacy volume/screen shafts must have explicit energy/ownership policy (replace overlapping terms or calibrated non-overlapping contributions). Avoid double god rays; CSM/cloud transmission/local visibility remain separate. |
| Rain/wetness/water | [Environment_render.cpp:43–66](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/blob/3df46779db6939feab3cedc756859a31e25ab2da/ogsr_engine/xr_3da/Environment_render.cpp#L43-L66) existing rain update/render and thunder; [dxRainRender.cpp:203–275](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/blob/3df46779db6939feab3cedc756859a31e25ab2da/ogsr_engine/Layers/xrRender/dxRainRender.cpp#L203-L275) rain factor/collision ray picks; [r4_R_rain.cpp:30–50](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/blob/3df46779db6939feab3cedc756859a31e25ab2da/ogsr_engine/Layers/xrRenderPC_R4/r4_R_rain.cpp#L30-L50) wet-surface path; [water.ps:128–218](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/blob/3df46779db6939feab3cedc756859a31e25ab2da/Game/Resources_CoP_1.6.02/gamedata/shaders/r3/water.ps#L128-L218) reflection fog, water-depth turbidity, air fog/alpha; [RenderTargetPhaseRainDrops.cpp:22–82](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/blob/3df46779db6939feab3cedc756859a31e25ab2da/ogsr_engine/Layers/xrRender/RenderTargetPhaseRainDrops.cpp#L22-L82) shelter-aware timed screen drops. | Distinguish atmospheric path, cloud attenuation, underwater transport, material wetness, screen droplets and precipitation geometry. Retain original rain/wetness/shelter/WeatherFX ownership and timing; cloud density must not trigger another rain simulation. Water reflection/SSR miss use directional sky radiance; explicitly specify SSR/refraction source domain and segment ownership so camera-path fog is not reapplied to already fogged samples. |
| Postprocessing / gameplay | [r4_R_render.cpp:341–574](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/blob/3df46779db6939feab3cedc756859a31e25ab2da/ogsr_engine/Layers/xrRenderPC_R4/r4_R_render.cpp#L341-L574) sky/deferred/forward/rain order; [r4_rendertarget_phase_combine.cpp:27–308](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/blob/3df46779db6939feab3cedc756859a31e25ab2da/ogsr_engine/Layers/xrRenderPC_R4/r4_rendertarget_phase_combine.cpp#L27-L308) classic clouds, combine, forward, volume, distortion, bloom/tone mapping, AA, screen shafts, DOF/LUT/rain drops/flares/PP; [CameraManager.cpp:404–478](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/blob/3df46779db6939feab3cedc756859a31e25ab2da/ogsr_engine/xr_3da/CameraManager.cpp#L404-L478) blends gameplay PP effectors; [r4_rendertarget.cpp:226–233](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/blob/3df46779db6939feab3cedc756859a31e25ab2da/ogsr_engine/Layers/xrRenderPC_R4/r4_rendertarget.cpp#L226-L233) float RTs do not alone prove every value is linear. | Preserve exposure/adaptation, tone mapping, bloom, grading, distortion, vision modes, scripted effects and HUD/optics semantics. Audit actual conditional branches/resources/color domains before fixing new graph order. One final display transform, no arbitrary duplicate bloom/sun disk/fog or post applied to wrong HUD depth. Do not treat existing R4 sequence as mandatory unchanged order for enhanced linear HDR; compare legacy path and approve deliberate changes. |
| Native DX12, checked source vs runtime | [GameDx12NativeFrame.cpp:478–503](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/blob/3df46779db6939feab3cedc756859a31e25ab2da/ogsr_engine/xr_3da/GameDx12NativeFrame.cpp#L478-L503) clear-color background, D32 depth, RGBA8 frame; [GameDx12StaticScene.cpp:1994–2027](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/blob/3df46779db6939feab3cedc756859a31e25ab2da/ogsr_engine/xr_3da/GameDx12StaticScene.cpp#L1994-L2027) ambient/hemi/local/sun and LDR clamp + display encoding; [water path:1721–1840](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/blob/3df46779db6939feab3cedc756859a31e25ab2da/ogsr_engine/xr_3da/GameDx12StaticScene.cpp#L1721-L1840) SSR/opaque copy and weather-RGB fallback; [GameDx12Bridge.cpp:2075–2151](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/blob/3df46779db6939feab3cedc756859a31e25ab2da/ogsr_engine/xr_3da/GameDx12Bridge.cpp#L2075-L2151), [2315–2339](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/blob/3df46779db6939feab3cedc756859a31e25ab2da/ogsr_engine/xr_3da/GameDx12Bridge.cpp#L2315-L2339), [2419–2445](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/blob/3df46779db6939feab3cedc756859a31e25ab2da/ogsr_engine/xr_3da/GameDx12Bridge.cpp#L2419-L2445) independent lighting/water snapshots and particle diagnostics. F4.4 A1/A2a/A2b.1 scoped CPU/source work, A2b.2 GPU/material next under ARCH order; full F4.5/PP parity pending. | Actual shared linear scene/HDR, directional sky, depth and common immutable snapshot still need implementation/acceptance. No blending of physical L/T into encoded backbuffer, no assumption that current particles/water are R4 parity. Coordinate ARCH-3/ARCH-5, F4.2-SKY #15, F4.4, F4.5 and F5, reuse existing owners; avoid monolithic Bridge/StaticScene. |

##### Shared transport/composition contract — mandatory design requirements

- For a segment from a (near observer) to b (far endpoint), expose linear, calibrated spectral/RGB in-scattered radiance L_ab and transmittance T_ab, with L_out=L_ab+T_ab*L_behind. Ordered disjoint segments compose as L_ac=L_ab+T_ab*L_bc and T_ac=T_ab*T_bc. Overlapping participating media instead sum extinction and appropriate scattering/emission source terms within shared integration (or a validated approximation); do not independently composite overlapping whole-ray integrals or count the same extinction twice. Keep direct irradiance, sky radiance/irradiance, local emitters and geometry visibility distinct; direct and view transport are different paths. Calibrate legacy weather sun/ambient/hemi, fog and cloud attenuation to avoid already-dimmed inputs being dimmed twice.
- **Aerial Perspective is a shared service** for opaque geometry, cloud composition, transparent surfaces, particles and reflection/refraction paths: finite-segment L/T with explicit start/end, camera/depth/coordinate conventions, background/no-hit behavior and valid domains. Sky/Transmittance/Multiple Scattering LUTs carry their own dependency keys and units; AP must support world distances/transparent depth, not just a fullscreen color overlay. Establish color/alpha convention, true linear scene target, pre-exposure policy if used, single tone/display transform, and lossless/validated FP32→FP16 decisions; no direct interpretation of three spectral samples as calibrated display RGB. Sky irradiance/hemi, terrain/scene occlusion, local lights, water/SSR and depth paths must have named owners and explicit handoffs.
- **Pass/resource contract:** identify opaque color/depth production, linear depth reconstruction/sky sentinel, read-only depth where applicable, copy/sample/RT/UAV dependencies, barriers, descriptor ownership, per-frame leases/fences and temporal invalidation on weather/camera cuts/time/resize/rebase. No second device/queue, no parallel weather authority, no unconditional CPU/GPU wait per frame. HUD world/weapon separate projection and screen UI separate composition; preserve no-level/menu behavior. Use existing NativeFrame/GR and agreed ARCH migration slices. Check actual R4 permutations and original asset inputs before changing defaults.
- **Acceptance:** feature-off original R4/legacy compatibility first; feature-on paired matched real Jupiter/Zaton and indoor scenes with fog/weather/height modifier transitions, near/far opaque and alpha-test geometry, smoke/dust/soft intersections and all six particle blend modes, additive sparks/heat/anomaly distortion, flashlight and solar shaft occlusion, rain/shelter/wetness/water/reflection/refraction, dawn/dusk/night/WeatherFX lightning/surge, bloom/adaptation/night vision/PP/HUD/optics. Include synthetic analytic transport/occlusion/color-domain A/B to identify double fog/lighting, depth leakage, order/ghosting, duplicate celestial effects. Targeted raw readbacks and actual owner visuals; GBV/lifetime and same-session p50/p95/memory before acceptance. Exact scene/resources/effect flags to establish by audit, not invent. Do not require whole historical test matrix for each narrow standalone LUT stage.

##### Planned follow-up after V-ENV-02B.1 (scope, not a dispatched task)

| Work package | Scope / gate |
|---|---|
| V-ENV-02B.2 — Multiple Scattering LUT | PLANNED after independent 02B.1 review; validated direct reference, documented ground-albedo/bounce and convergence/energy model, no arbitrary ambient floor. |
| V-ENV-02B.3 — Sky View LUT | PLANNED after accepted multiple-scattering checkpoint; matched view/solar/altitude/weather reference, horizon/domain seams, temporal/invalidation contract, linear radiance before display transform. |
| V-ENV-02B.4 — Aerial Perspective reference/service | PLANNED, standalone finite-segment L/T and depth-aware synthetic proof, not game fog replacement; depth/endpoint/units and overlapping-medium boundaries defined up front, reference tests and A/B. Remaining source/effect audit may run in parallel, its results must inform final AP interface before freezing it. |
| V-ENV-02B.5 — legacy effects audit completion | PLANNED READ-ONLY delta to above verified source map: actual selected R4 runtime shader permutations, scene resource/PP/order details, material/particle/HUD/fog consumers, local environment assets and effective mod overrides as available; cross-check current ARCH/F4.4/F4.5/F5 contracts, no repeat of already verified work. |
| V-ENV-02B.6 — shared composition design | PLANNED: per-pass owner matrix, Legacy/Enhanced/fallback behavior, linear color/depth/resource graph, no-double-attenuation rules and integration test gates. Design only; approve separately before game code changes. |
 
The 02B.2–02B.6 and 03A–04B autonomous tasks are complete at their respective scoped independent reviews, including selected celestial raw GPU evidence at a7e5c2ca. Original tasks and evidence retained. Owner authorizes one bounded standalone 05A→05B batch; preserve separate incremental checkpoints, successful 05A author gate including measured bounded LUT readiness is mandatory before 05B, independent review after whole batch or blocker. No automatic progression to 06/07/08 or production integration. Existing 02A/V-MATH, R4-R2/PNG/GBV, performance, HDR/depth/ABI/rebase and visual gates remain unchanged. V-ENV-08/V-Q4/Volumetric 3D HOLD; no automatic merge, issue closure or new implementation claim.

#### V-ENV-02B.2–02B.6 — independent night-batch acceptance (2026-11-30)

**Verdict:** 02B.2–02B.4 TARGETED SOURCE, CPU & RAW GPU EVIDENCE REVIEW PASS WITH NOTES (standalone); 02B.5–02B.6 TARGETED SOURCE/DESIGN REVIEW PASS WITH NOTES. No full physical, visual, shipping/performance or game acceptance. Source and controls kept. Next V-ENV-03A scoped standalone shared celestial/solar radiometric work; 03B disk/twilight after review.

- **Provenance:** ZIP SHA256 `9f036cfaa9c7ac392e0ed54a48be3e29acbc1e65a9491e3a48e2b42011946cf5`, 465 files, CRC PASS, 464/464 SHA256 manifest entries (manifest itself not self-listed), attached report byte-identical SHA256 `329e769211a16f587c3fc2b88d6eda9015c1f0bdb515c6ac7f7f0238887a3d2e`. 216/216 canonical aliases verified by bytes/hash:165 archive aliases,51 external accepted 02B.1 payloads against available original ZIP. 51 control hashes reconcile; deduplicated replay bytes not independent runtime re-execution (author recorded equality). Cumulative patch SHA256 `935d724436d5bb92508e0f8067d35f22f2a84a2ffd3937d396a75eb098b5003a`, 9 changed paths (CMake +8 new); actual eight new files reconstructed independently from cumulative AND sequential 02B.2/3/4 patches, 8/8 Git blob prefixes and bytes match. Patches SHA256 A `d424dfcd8d8dac6bb519fc6caae5c8671c72c278f0e34ba3b0714fcd3b695ba3`, B `6411301818ffd31bec0f51b05676f83559cd547c7dc5c1372e9bc289aaef30c5`, C `c088c303f608bc1f3ca34ace86260411fa1db95abcdb52961208c690fab986fa`. Author reports 156 files replay/147 unchanged, CMake developer-only target, final MSVC/FXC/DXC/7 regressions/GPU exits0. CMake exact baseline and full 156-file tree not reconstructed independently here; no EXE/actual bytecode replay. New CPU test + exact 02A reference recovered and compiled GCC C++17; 36 MS points and 9 AP paths exit0, numeric CSV max residual3.47e-18 for MS, AP exact at printed precision. No independent Windows/GPU execution.
- **02B.2:** independent parse 18 sets /12960 diagnostics and corresponding RGBA32F texels, finite/nonnegative/valid, max f .6528953314, transport closure1.78814e-6, psi formula residual4.253e-8. Independently sampled 48×24 vs regenerated FP64: max abs psi1.65013e-4 sr^-1, primary air1.12750e-4, ground4.35628e-5, f .00562785. Directional local second-scattering source discrepancy Rayleigh max.000327842 and Mie .039774092 sr^-1 in selected directions. Closure is per-ray extinction accounting and local isotropic geometric series convergence, NOT proof of global energy conservation or directional multi-order transport. 48×24×RGBA32F payload18432B/allocation65536B accepted as experiment, not shipping; no indirect ground re-irradiance in final sky surface term. Final raw timestamps 159.38–160.70ms per selected-grid MS bake (earlier A-review ~156–157ms), expensive quadrature; preserve high-accuracy control, need optimized/cacheable/budgeted generation later. Existing FP64 feature dependency and fail-closed capability remain.
- **02B.3:** independent parse final 14 tables 1720320 texels and 323120 direct/lookup rays; finite, recorded validity/ground branch match, T in range. Selected 192×128×8 payload3145728B; max combined delta/peak of matching direct panorama1.32687% (day), target horizon .171669%, T abs max near horizon .00223613, panorama .00163090. Not total atmospheric physical error: shared direct uses same approximate MS source and tau LUT. Final direct 160×72+20 rays ~.119–.287ms, lookup .00531–.00586ms, bake ~.278–.891ms; bake+lookup slower than direct in tiny fixtures. Camera/solar-dependent keys and no cross-branch interpolation correct in captured scope; actual arbitrary basis/orbital/pole/seam, moving horizon and async history/publication not established. Visual panes inspected, no final twilight acceptance; preserve previous B failed mapping evidence. Final one-batch timing only, Debug Layer not GBV.
- **02B.4:** independent raw parse six cases, 55368 ray records, 6 atlases ×3120 texels; same synthetic sky rows bit-identical. Atlas max dL7.84546e-5 and dT3.69310e-4; ordered dL2.53320e-7/dT5.36442e-7, homogeneous analytical/composition abs error <=1.541e-6. Dense fog serial-layer wrong vs combined analytic L difference .010590707; joint sigma and j verified for prescribed view coefficients/source terms, NOT mutual cloud/fog shadowing or real particles. 1mm earth loss=(1.02334932e-8,1.79869737e-8,3.75243232e-8), tau positive and T rounds1; short relative tau error4.81881e-5. Retain tau/stable loss through downstream segment composition (don't reconstruct tau from rounded T); actual AP atlas 65 depths×24 fixed directions×2 RGBA32F, payload49920B/allocation131072B, not production 3D froxel. AP all captured solar fixtures +5deg; direct EvaluateAp splits only at radial minimum, unlike TraceSky splitting planet shadow cylinder. Additional CPU FP64 emulation of AP midpoint view grid96 vs8192 on Earth zenith with direct-only source, solar depth from common independent test: at -6deg red L residual +.272%; -7deg red -.538%, blue -1.197% (small absolute radiance). Not actual HLSL/FP32 GPU failure; require matched twilight reference and shadow boundary-aware quadrature/regression before relying on AP during dynamic sun. AP from above atmosphere unsupported, source coupling and scene depth/geometry occlusion synthetic only. Inputs trusted fixed fixtures, full finite/physical parameter validation and fail-closed consumer status to be designed for general API.
- **02B.5 / 02B.6:** audit doc SHA256 `18ccc98ce0e473bb9ea368059206f8cb36ebbf116c8c46c64f85fbc7bb5dffcd`, design `8b40c3fbff56d09944bd4599d90fed9f9510ebef1d0a14f31e7d0637654b5c37`. Independently checked earlier pinned 3df46779 R4 fog binder (Blender_Recorder_StandartBinding.cpp:99–153), forward model_env_lq VS/PS, combine_distort.ps:7–17, phase_combine:130–180, consistent with prior R4 audit. Author reports 9 installed loose shader comparisons ignoring CR at EOL, 3 historical DXBC dumps, config checks; no installed bytes/actual runtime permutation replay. Local 6e260ab ARCH source not available as remote ref in prior review, source claims for current local branch author-backed. Approve design: single immutable environment revision with sampled time/pre-/post-FX and resource leases, explicit fog/height fog ownership, original six blend/soft-depth/MRT contracts, water segment provenance, local volume/shafts/WeatherFX, one linear scene and final display boundary; Classic whole compatible fallback. ARCH-3 common borrowed Environment and ARCH-5a narrow copy graph are NOT final immutable snapshot or general scheduler; reconcile future actual graph/slot/fence contracts. Material-local fallback cannot blend encoded R4 output into linear HDR arbitrarily: require validated domain bridge or coherent whole-frame fallback.
- **Color & dynamic cache gate:** existing 680/550/440 nm values are spectral samples, not display/working RGB. A non-diagonal spectral-to-RGB transform does not commute with componentwise T*L; define transport basis/approximation and validate colored surfaces/neutral ramps/solar spectrum, rather than apply a matrix independently to T and L. Reference [Bruneton model API](https://ebruneton.github.io/precomputed_atmospheric_scattering/atmosphere/model.h.html) distinguishes spectral radiance/irradiance and luminance/illuminance. Keep 02A/02B reference data and explicit calibration; no arbitrary per-frame tint or double exposure. Before V-ENV-05 weather/source coupling, demonstrate bounded LUT bake/update, exact parameter keys/versions, coherent tau/MS/Sky/AP publication and transition behavior, no synchronous ~160ms per-frame rebake, controlled measured quality vs reference, FP64/format capability and safe fallback. Defer actual cache/native integration under existing V-ENV-06/08 and ARCH gates; no new device/queue.
- **NEXT V-ENV-03A:** read exact available SUN-01-WFX/ARCH-3 source and 01 contract, reconcile geometric toSky vs propagation direction/legacy pre/post-FX, authoritative sampled time/calendar and phase/rate policy. Use actual shared portable evaluator if available without modifying concurrent checkout; otherwise use pinned directional fixtures with explicit provenance/blocked shared adapter, no duplicate production trajectory. Standalone source/disk irradiance/radiance unit and color-basis reference (spectrum-to-color approximation validated, do not silently modify accepted 3-channel references); targeted 24h/day-wrap, horizon, pause/seek/reload/Fx-direction override and normal rate1 semantics, no game clock changes. Verify AP direct-only twilight (with separate raw L/T) against reference including planet shadow boundary; fix only proven bounded standalone issues, no multiple scattering rewrite or cache production port. 03B solar disk/solid angle/horizon/continuous twilight, 04 moon/stars, 05 atmosphere+clouds separate. All game/visual/performance/GBV/rebase/shipping controls gates remain, V-ENV-08/V-Q4/Volumetric 3D HOLD. No source push, merge, issue closure or artifact cleanup.

#### V-ENV-03A–04 — owner-authorized Dynamic Celestial System batch (2026-11-30; NEXT)

Owner approves running solar/color contract, solar disk/twilight and Moon/stars in one autonomous Codex task. This supersedes the previous 03A-only STOP for this task only. Existing independent 02B acceptance and all constraints remain. Baseline accepted batch cumulative patch SHA256 `935d724436d5bb92508e0f8067d35f22f2a84a2ffd3937d396a75eb098b5003a`, previous roadmap checkpoint [a2011f91](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/commit/a2011f9119faad0e1b00df78c1aa2d6851c4004e). Keep existing isolated export/build roots, frozen V-MATH/02A/02B controls, per-slice incremental patches and exact source/resource/parameter identities. No production merge, no parallel source edits.

| Slice | Authorized scope and author continuation gate |
|---|---|
| 03A — Shared celestial source / radiometric & color contract | Reuse actual compatible SUN-01-WFX evaluator if exact source available, otherwise explicit sampled-time/directional fixtures (native adapter still BLOCKED). Calendar/epoch, world-to-celestial basis, pre/post-FX vs geometric Sun, timeFactor/seek/pause and temporary solar-rate policy. TOA spectral irradiance, disk radiance, ground direct and sky irradiance separate; finite uniform disk normal irradiance E=pi*L*sin²(alpha), angular units and energy tests. Preserve existing three spectral-channel controls, independently validated working-color strategy, no naive non-diagonal matrix applied to T and L separately. Twilight AP reference at +5/0/-2/-3/-6/-7/-12 deg and shadow-boundary split only if justified, short-path stable tau/loss retained. Gate: target actual helper/reference tests and raw readbacks for changed paths, explicit fixture-only limitations; no unverified astronomical claim. |
| 03B — Solar disk & dynamic twilight | Finite angular solar disk with consistent source direction, explicit angular radius from reference or named artistic configuration (no hidden disk/lighting-energy scaling), partial planetary limb occlusion and atmospheric transmission along visible disk directions, analytic/pixel coverage/AA tests including near horizon, no baked disk or duplicate flare. Existing point-source scattering approximation separately identified from finite-disk transport. Linear unclipped radiance, shared time/source/exposure, no legacy clamped Sun used as celestial geometry. Continuous fixed-medium day sequence with generation-coherent Sky/AP inputs, analytic and GPU raw evidence, compare disk-on/off outside disk. No refraction/eclipses or production LUT/cache implementation required. |
| 04A — Lunar coordinates, phases & light | Select/document deterministic bounded astronomical or game-compatible model, epoch/time scale/location/axes and source license. [JPL Horizons](https://ssd.jpl.nasa.gov/horizons/) and [USNO illuminated fraction](https://aa.usno.navy.mil/data/MoonFraction) offline reference fixtures where physical mode applies; no runtime web/network dependency, no invented geographic/timezone mapping to OGSR. Topocentric/geocentric distinction, direction/rise/set/phase over multiple days and at least one lunar cycle, observer/Sun/Moon geometry, illuminated crescent orientation and phase fraction distinct from total irradiance. Finite disk shading, documented reflected solar radiance/albedo/phase model, moon irradiance at TOA and atmospheric transport using same linear reference, no forced opposition to Sun or constant night ambient. Simultaneously visible Sun/Moon legitimate; separate source visibility and radiometric terms, no duplicate application of atmosphere. Legacy inconsistent orbit handled as explicitly calibrated/fixture mode, not claim real ephemeris parity. No new native world light/CSM, no eclipse/earthshine unless separately approved. |
| 04B — Stars & full celestial cycle | Deterministic star directions/optional licensed data or procedural test field in named inertial basis, documented sidereal rotation ([USNO sidereal time](https://aa.usno.navy.mil/faq/GAST)), no camera-translation parallax, no midnight reseeding. Per-star atmospheric transmission, horizon occultation, HDR/exposure/twilight visibility without artificial night floor or duplicate baked stars; optional synthetic cloud/scene visibility inputs only. Preserve real star/disk flux under sampling/AA, deterministic time seek and camera rotation. One full 24h sequence plus representative lunar phases/multi-day comparisons, same fixed-exposure control and separate declared display-only night adaptation; measured GPU generation/lookup/render costs and separate raw radiance for Sun/Moon/sky/stars. |

**Shared constraints:** a single CEnvironment-derived time authority and immutable celestial/frame revision; standalone time fixtures are not a competing game clock. Keep legacy source direction/FX and actual astronomy/calibrated enhanced model explicit; when unavailable do not invent duplicate evaluator or claim synchronism. Sun/Moon disk radiance vs atmosphere/sky vs ground lighting/IBL and geometric visibility must remain separate. Test two directional sources via linear superposition only in its valid fixed-medium approximation; multiple-scattering LUT dependencies and spectral/working-color basis documented, no reuse with inconsistent source spectrum/medium. No per-frame synchronous MS bake (~160ms); fixed-medium batch reuse for proof, measure update cost and preserve production invalidation/publication/fallback gates. No modifications to cloud shaders/morphology, R4 fog/particles/WeatherFX/postprocessing, native renderer or shared ARCH/SUN work. Cloud occlusion contracts/synthetic tests only; actual clouds + solar/lunar scattering and weather remain V-ENV-05. No final astronomical, visual, performance, GBV or game acceptance.

**Delivery/STOP:** independently preserve each of 03A,03B,04A,04B with exact parent and child patch/manifest, CPU/reference tests, targeted shader/Windows/GPU evidence and raw linear outputs, meaningful negative controls and timings. Establish error tolerances from reference/units before comparisons; do not relax to pass. Author gate permits next slice only within authorized scope; stop on unresolved math/geometry/color-domain/capability/lifetime/provenance blocker, retain all prior passing artifacts, report missing real source as explicit fixture-only scope. Final combined regression against accepted V-ENV-02B and V-MATH controls once. One consolidated archive and report; no independent acceptance claim. STOP after 04B or blocker, V-ENV-05 not started, V-ENV-08/V-Q4/Volumetric 3D HOLD. No source push, artifact cleanup, issue closure or automatic merge.

#### V-ENV-03A–04B — targeted raw GPU follow-up (2026-11-30)

**Decision: TARGETED SOURCE/CPU & SELECTED RAW GPU EVIDENCE REVIEW PASS WITH NOTES.** This completes the limited evidence-delivery gate in [independent review 5af15648](dx12-v-env-03-04-independent-review-20261130.md), not the entire author GPU matrix or production qualification. Permit next bounded standalone 05A; V-ENV-08/V-Q4/Volumetric 3D/game integration HOLD, no source merge.

- **Publication and provenance:** source [9247612b6a8d483cc178c314b6a1423f4b830f4f](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/commit/9247612b6a8d483cc178c314b6a1423f4b830f4f), evidence-only child [a7e5c2ca6655d4a6dfb3ebac0ab8e2671983acd2](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/commit/a7e5c2ca6655d4a6dfb3ebac0ab8e2671983acd2); remote review ref confirmed, 220 added files all under review/gpu-evidence-text (no source changes). Independently reconstructed exact pinned indexes from original source commit, Git blob SHA1 c1f0908e567a03d45932311a232656e9b7489212 / 0d77a62a9215e6342773453bc8f543f0c2acee33 / 07d00d4ce72e6d4b75beb8a6979ec0d70a167d61; 51 original size/SHA256 entries all match evidence manifest blob 987ac681cb55205d6b5c5094a0fe57d4fe1c05fb. Extracted 214/214 b64 files from nine pages of commit additions, all exact lengths, SHA256 and Git blob SHA1; independently decoded and inflated 51/51 streams, checked compressed and original SHA256, sizes and original Git blob SHA1. 116842414 original bytes, 24/24 full selected frames, 1824810 records of 64 bytes. No independent Windows/RTX rerun; author packaging verified by replay of original recorded data, not actual new GPU execution. Full 169-source tree, all 869 original archive payloads, shader-bytecode provenance and complete historical matrix not independently reproduced.
- **Numerics/composition:** all output floats finite/nonnegative, view T channels <=1; zero component mismatches for FP32 solar sky S+MS+ground, combined sky+disk+moon air+moon disk+stars and copied T in all 24 frames. No positive disk coverage outside checked candidate angular bound. Solar AP selected landmark tolerances pass 24/24, lunar AP 18/18; not full arbitrary-depth AP proof. Maximum positive lunar disk-minus-unattenuated rounding residual 4.656613e-10, within original 1e-8 tolerance. All recorded timestamp pairs nonnegative.
- **Sun (six b-solar-buildfix frames):** full-disk coverage .9999996647/.9999997923, half .5000000522/.5000001043 at 160x72/320x144, hidden 0. Full-disk projected energy max rel error .000262961; high-res .0000608763. Half projected energy ratios ~.49983975/.49996606, vacuum T unchanged. Earth half projected energy ratios vs full TOA (680/550/440nm) .0601016443/.00597350933/.0000422397628, geometric coverage .5000000522, no energy increase. AP landmark max error1.870212e-7 for selected solar set. Recorded additive composition equality is not a separate shader-off dispatch proof. Full author solar sequence not rechecked.
- **Moon (ten c-lunar frames):** eight vacuum phase fixtures pass original abs2e-9+2.5% relative energy tolerance. Max pure relative residual .025981685 (thin crescents), quarter .00007263, full .00445575. Ideal new moon portrait zero, quarter portrait moments +771.157735/-771.157737, correct side; vacuum scattering0. Two actual time fixtures simultaneous sun +1.162776deg/moon +30.758964deg and sun -11.468028deg/moon +27.033384deg both have visible lunar disk, positive lunar atmosphere; attenuation not incorrectly tested against vacuum tolerance. All lunar selected AP landmarks pass. Lambert phase model, real vs game phase (41.95pp divergence in checked 32-day series), extended date range, intraday ephemeris, eclipses and actual game lighting remain scoped limitations.
- **Stars (eight d-unified frames):** vacuum 160/320 flux max rel difference9.097673e-7; independent AB0 normalization vs summed visible catalogue flux max error1.057574e-6. Recovered seek and vacuum160 buffers identical SHA256/length; mask energy exactly0, aligned lunar occultation removes relative flux .03070666047, visible flux agrees with CPU CSV within2.926e-9 relative. Day unified_840 peak positive star radiance, 0 RGB8 differences at fixed exposure12; deep_night 2842 differences at declared display-only exposure22e6; moonlit_twilight 1257 differences with lunar contribution vs2842 without. No night ambient floor introduced. Current procedural field retained, actual constellation catalog POST-STARS after integrated game acceptance. Temporal and arbitrary camera paths, actual clouds and full-screen production performance remain open.
- **Timing scope:** existing recorded 160x72 vacuum combined sky bake/lookup, two disks, stellar and compose sum .937248ms; stars alone .008032ms, 320x144 .020128ms; no new timing, allocation/readback/submit, AP/portrait, medium/MS bake not included. Prior MS ~160ms remains actual readiness blocker for synchronous dynamic medium. No extrapolation to game FPS; FP64 feature dependency, prior Live ID3D12Device, GBV NOT RUN and previous visual/performance/lifetime gates preserved. [Post-integration backlog](08-roadmap-post-integration-atmosphere.md) unchanged.

#### V-ENV-05A — shared atmosphere/cloud transport reference & readiness (first gate of authorized 05A–05B batch)

- **Baseline:** use exact published standalone source 9247612b (evidence child only), accepted V-MATH and atmosphere/celestial controls. Keep old cloud path byte-preserved or demonstrably identical feature-off, no cloud density/noise/morphology, Original RainSF, phase/time or transition rewrite. Read actual static, two/three-state and OD/Inner variants and existing Renderer ownership. New mode isolated standalone, not native integration.
- **Confirmed overlap:** [CloudComposite.hlsl](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/blob/9247612b6a8d483cc178c314b6a1423f4b830f4f/experiments/volumetric-clouds/v-env-03-04/source/shaders/CloudComposite.hlsl) computes legacy gradient/sun glow, sky*T+cloudRGB and exposure/tone mapping/sRGB; [CloudRayMarch.hlsl:791–826,1280–1376](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/blob/9247612b6a8d483cc178c314b6a1423f4b830f4f/experiments/volumetric-clouds/v-env-03-04/source/shaders/CloudRayMarch.hlsl#L1280-L1376) and [transition path:1410–1520](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/blob/9247612b6a8d483cc178c314b6a1423f4b830f4f/experiments/volumetric-clouds/v-env-03-04/source/shaders/CloudRayMarchTransition.hlsl#L1410-L1520) apply authored ambient/sky/direct horizon fade and cheap view atmospheric T. Do not layer enhanced physical sky/AP over these already overlapping terms. Keep legacy behavior in control, define explicit source/medium term ownership for enhanced path. Avoid naive independent spectral-to-RGB conversion of T and L. Start with neutral/gray cloud scattering in named common spectral transport basis, preserve legacy artistic controls as separate calibration, documented units and m/km conversion, horizontal world/local planet coordinate mapping and ground/upper boundary handling.
- **Reference lighting/composition:** same immutable sun/moon/medium/wind state, source directions to light, TOA spectral irradiance distinct from disk radiance/ground light, per-cloud-point atmospheric T and planet visibility, bounded existing self-shadow independently for sun and moon; no global sunAboveHorizon for high clouds. Sky illumination from validated angular integral or documented bounded approximation, distinguish direct/ambient/legacy and cloud MS proxy. Joint view integration in overlapping air/cloud interval sigma_total=sigma_air+sigma_cloud and summed local source terms, ordered prefix/overlap/suffix L/T with background disks/stars applied once. Establish limits of neglected mutual cloud→air/sky shadowing and ground lighting explicitly; no claim fully coupled multiple scattering. Short paths retain tau/loss, no accidental early cutoff of remaining sky/air. Independent analytic homogeneous overlap/vacuum/no-cloud/cloud-only/zero-source and direct reference comparisons. Validate fixed-medium clear/RainSF/overcast, day/low sun/below horizon with lit high clouds, lunar/no moon/zero-source and sky/disk visibility, matching camera projection and cloud ray geometry, static/transition contract check with actual raw values. Keep old 02B/03A–04B controls; no full historical fault matrix.
- **LUT readiness gate before 05B:** preserve accurate tau/MS reference, use measured fixed-medium cache and explicit keys for all physical coefficients, albedo, spectral basis/source normalization; distinguish unit-source MS table vs source-scaled data, generation coherence, reject stale/mixed resources. Demonstrate bounded update scheduling/quality candidate for changing medium with measured actual GPU costs, no synchronous full ~160ms MS bake each render frame, no new renderer/device/queue. Do not require a full production cache port here; if bounded changing-medium solution not ready, STOP at 05A with fixed-medium evidence and explicit 05B BLOCKED. Document FP64 capability/fail-closed and existing queue/fence ownership, no unmeasured shipping defaults. Preserve the separate 05A patch/CPU/raw GPU evidence, fixed-medium comparison sheet, generation/timing records and limitations before starting 05B. Owner-authorized author gate replaces earlier intermediate independent-review STOP only within this bounded batch; independent acceptance still required after batch or blocker. No production game source edits/merge.

#### V-ENV-05B — dynamic weather & unified lighting (second conditional slice)

Owner authorizes 05A and 05B in one autonomous Codex assignment. Baseline: published standalone source 9247612b and evidence-only a7e5c2ca; preceding roadmap checkpoint [a1fdaac2](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/commit/a1fdaac2671504511dbfc976a58424022a55b145). Earlier 05A-only STOP superseded only for this bounded task. Preserve accepted controls and separate checkpoint/patch for each slice. **05B continuation gate:** actual analytic/CPU/raw GPU results of 05A, unchanged density/noise/weather/advection and feature-off controls, correct common transport and measured bounded changing-medium LUT readiness. Author PASS allows continuation, not independent acceptance. Stop on unresolved correctness, color/units, GPU lifetime, capability, provenance or readiness blocker; retain successful work and do not widen scope.

- **Weather contract:** use existing deterministic standalone weather timeline, descriptors and captured transition state; no new production clock, RNG, weather simulator or second mixer. Preserve exact/epsilon endpoints, static equivalence, two-state and interrupted three-state density/extinction, independent per-state noise scale and continuous FP64 advection. Separate cloud shape/density and lighting parameters from spherical atmospheric coefficients, albedo and source intensities. Existing artistic weather colors/fog controls are not automatically physical units. Document mapping/calibration, fixed-medium weather transitions independently from actual medium changes; only claim variable-medium support where tested.
- **Coherent transition of atmospheric resources:** specify medium/source/observer/generation keys and publication strategy. Cache/precompute or incremental/budgeted update, or validated bounded approximation, only after measured comparison to direct reference at intermediate states. If blending transport fields, distinguish optical depth, transmission, radiance and source normalization; do not assume linear interpolation of endpoint LUTs equals transport in the interpolated medium. Use complete matching resource sets for all consumers in a frame; validate interrupted transition, stale candidate rejection, hold/reuse/fallback, resize/seek/time discontinuity and fence retirement. Record actual update latency, update cost and per-frame work including pending generations; no hidden synchronous full MS bake, no new queue or production cache port. Do not fake a changing medium by silently retaining stale LUTs.
- **Lighting continuity & cases:** shared Sun/Moon directions and TOA/incident lighting, consistent planet visibility at cloud altitude and per-source bounded self-shadow, common view integration of overlapping air/cloud (retain 05A limitations). Day/dusk/night and weather changes, clear→overcast→RainSF and interrupted transition using actual existing presets, exact/epsilon and unchanged-state negative controls, wind/camera movement, clouds-off, zero-source and coherent medium/source update. Verify raw linear radiance, spectral T/tau, phase, density and source terms before one display transform; actual synthetic masks are not game occlusion. No arbitrary night floor, new cloud morphology, rain simulation, global brightness fixes or duplicate fog. Measure actual CPU/GPU p50/p95 and worst update/spike where repeated measurements are available, memory and sample counts, no guessed shipping budget or extrapolation from small fixtures.
- **Delivery & STOP:** separate 05A/05B incremental patches plus cumulative patch, exact source and shader provenance, compact independent-reference and author GPU readbacks, weather sequence and comparison frames, generation/publication and timings, logs and manifest. One final affected regression including prior accepted controls, preserve failed results. Report actual limitations and blocked cases; STOP after 05B or any unresolved intermediate gate. Independent Tech Lead review before 06. V-ENV-06 optimization/temporal, 07 ground cloud shadows, 08 native integration, POST-STARS/smoke/fog/marево remain separate. No code changes to game/R4/SUN-01/ARCH, no production merge.

#### V-ENV-05A–05B — independent targeted closeout / sampling blocker (2026-12-01)

**Decision: scoped source/selected raw GPU transport and LUT readiness PASS WITH NOTES; combined standalone acceptance BLOCKED — sampling continuity.** Author 05A/05B standalone gates passed before targeted closeout; subsequent hardware counterexamples supersede the acceptance claim. Keep the existing standalone candidate, original density/weather/advection and all accepted earlier controls. V-ENV-06, 07/08, V-Q4 and production merge remain HOLD; no new game code authorization.

- Evidence archive `V-ENV-05A-05B-TARGETED-REVIEW.zip`: SHA256 `4ee52344619944db7d9d6b947148a76401cac45b34749b65d24c17d0e2d32657`, 755 files, CRC and 754/754 internal manifest hashes independently verified. Ten exact preimages match the pinned 9247612b Git blob IDs, independent git apply gives 11/11 intermediate paths and 14/14 final paths in both sequential and cumulative replay. Independent cleanup log reconciliation: 1806/1807 authorized removals, 28185042944 allocated bytes reported freed, no recorded out-of-plan removal; seven extra preserved entries, recorded Git status/index unchanged; final tracked intermediate scan 82880629335 bytes under 100GB limit. Storage blocker closed on documentary evidence, not an independent NTFS execution. Control table 76/76 recorded matching hash pairs, 63/76 matching hashes independently found in archive, not both complete original sets.
- Sampling negative gate: 24 full 64x28 raw frames (258048 records, finite). Overcast→RainSF 0→2^-24, pixel (16,13), 680nm T .472428888→.688738048 vs 768-step same-algorithm reference .470516175→.471975684, 640 spectral/pixel T violations. Interrupted Overcast/RainSF→Clear outer 1→1-2^-24, pixel (20,13), T .505994737→.659294486 vs .517225325→.517124832, 927 violations. Fixed-point shadow T delta <=3.04e-6; other two endpoint T controls within threshold, weak L channels retain noted scale sensitivity. Support union changes abruptly while physical extinction weights change infinitesimally; uniform CloudSteps grid in SharedSpan and SharedCloudViewTau redistributes samples. Atmospheric prefix/suffix subdivision also changes. Preserve the accepted BuildTransitionMarch/TransitionSamplingBounds central-grid contract and bounded wing sampling, use a shared primary/celestial cell policy, verify complete ordered joint air/cloud integration incl air-only boundaries, clipping, no gaps/overlap, exact/epsilon and zero-density controls. Check audit UAV/CPU capacity before writing when cell counts increase. No epsilon snapping, density/shadow art changes or brute-force reference step count as the fix.
- LUT readiness independent comparison of full recorded serial/sliced maps: 5/5 identical packed inputs and tau, max Psi 2.8685e-7, feedback 2.3842e-6, closure 1.7882e-6; 20 stored CPU-reference landmarks max Psi .000126801 and feedback .00547938, all within original tolerances. Recomputed GPU row p95 .399776ms (120 rows); dynamic update p95 .689248ms (54 work portions). 111 logged frames/packed inputs coherent, 58 holds, candidate 2 never active; gen3 publishes frame40 (ready47/consumer50), gen4 frame84 (ready91/consumer94), 27 frames each. 222 AP rays finite; T/stable loss residual <=7.553e-8. Mie contract corrected to scale scattering and absorption at fixed albedo. Actual complete texture readbacks of published gen3/4 not retained; isolated visual publication jump, runtime device-removal/residency/GBV and exact historical in-memory shader bytecode provenance open. No new independent Windows/GPU execution.
- NEXT: bounded V-ENV-05 sampling-continuity corrective delta only, preserve failed evidence and run targeted CPU geometry/cell coverage and GPU endpoint/transport regressions; independent review before 06. Maintain feature-off and original RainSF controls; do not rerun historical matrix or allocate large build roots. Record actual GPU timings; 90.99ms interrupt_2 (solar25.34ms/lunar62.61ms) remains V-ENV-06 optimization issue, not a shipping budget. No source push/merge, no automatic issue closure, no scope expansion into ARCH/SUN/native game. 

#### V-ENV-05-FIX-01 — independent corrective delta acceptance (2026-12-01)

**Decision: TARGETED SOURCE / CPU / RAW GPU SAMPLING CONTINUITY PASS WITH NOTES; V-ENV-05A–05B scoped standalone baseline accepted with explicit residual qualification gates.** Supersedes the sampling BLOCKED decision above only for the tested standalone scope. Historical normalized weak-L gate remains FAIL (inherited, not a FIX-01 regression); GBV INCOMPLETE. No unconditional author/full GPU/visual/production PASS. V-ENV-06 may be proposed to the owner, not automatically started; no native game integration or source merge authorization.

- Evidence `V-ENV-05-FIX-01.zip`, SHA256 `a00cc941c4a6d531cbc4ab8d0e3693f8a15c7b0dfa31c2afd365695a48b4a1ce`, 642 files, CRC and 641/641 manifest hashes verified. Delta SHA256 `93a7e9e57b8b85a5ba9db9d2c1a2775860030917305fd5b7b80ce7e3f0177844`. Three preimages independently match replay of preceding cumulative patch 6418ff6f; git apply matches 4/4 exact postimages. All 98 historical input-baseline files match prior Targeted Review archive; eight production input/CBV pairs byte-identical before/after. Exact CPU test source compiled/run independently GCC C++20, three groups pass (geometry, optics, audit range). Windows/RTX execution is author evidence only.
- Source decision: shared transition-aware cloud-cell policy for primary and celestial extinction; independent air grid with ordered intersection of air/cloud cells and conserved original midpoint coefficients. No epsilon snap, density/noise/weather/advection rewrite or LUT publisher change. Both original T discontinuities removed: two-state (16,13) 680nm .472440630/.472440630, three-state (20,13) .506002843/.506002843; old 640+927 violations become 0/21504 under original predeclared T criterion, also 0 with matched six-step shadow reference. 384/768 are higher-sample same-algorithm cloud references, not exact independent physical truth. Four endpoint pairs, selected 11-weight sweeps, 1216+1216 rising wing-only rays, max wing-only air tau delta 4.7684e-7/T delta 1.1921e-7. 39 full new 64x28 frames/419328 records finite, 35 nonempty audit rays/7173 cells ordered, independent FP64 replay max T residual 9.249e-8, tau_cloud 6.075e-7, L_cloud 3.526e-8 (given sampled sources). Two feature-off controls unchanged in measured channels; enhanced static RainSF (205 occupied pixels) max |delta T|4.125e-5, |delta L_cloud|1.140e-5, |delta tau_cloud|.002025, disk/star measured L identical. Not byte-identical enhanced static quadrature nor all-camera proof.
- Weak-L exception remains visible: at two-state RainSF 1→1-2^-24, old/new violation masks exactly identical for cloud L 538/538, solar 389/389, lunar 698/698 and diffuse 1339/1339, no newly failing pixel/channel, also with matched shadows. Cloud reference peak 1.22268e-7, historical scaled tolerance 2.445e-10, max residual 6.36331e-9, max old/new delta-change 2.246e-12. This is evidence of no new regression, not proof that the relative quadrature error is rounding or visually negligible at arbitrary exposure. Do not relax/relabel historic FAIL. Carry independent thin-signal accuracy/convergence and absolute+relative physically calibrated quality criteria into V-ENV-06 before game integration; keep negative control and original criterion.
- Safety/provenance: audit bound 6A+3C+1 with checked allocation, AP offset and explicit pre-write capacity guard; author logical-capacity-one negative test returns overflow/exit1, not a one-record physical allocation. Recorded regular Debug Layer 0 errors, live ID3D12Device shutdown warning retained. Both GBV attempts (16x8 full, 1x1 view-only) cancelled before first readback: INCOMPLETE, root cause unlocalized, not PASS or proof of a hang. Recomputed 166/166 archived provenance hash references (40 unique paths), all 66 logged FXC hashes match packaged products; test harness instrumentation and historical in-memory blobs retain provenance limits. Explicit UAV capacity guard remains required independent of GBV. Production GBV, lifetime and fault qualification not waived.
- Recomputed archived GPU timestamps (eight paired 64x28 cases, not same-session benchmark): max view 2.932064→4.366432ms; max solar 44.033152→47.489120ms, lunar 55.742592→61.760768ms. Worst sum of five measured passes 104.53456→115.026112ms (three_before_one_96), not end-to-end or shipping budget. NEXT proposal V-ENV-06A: eliminate duplicate per-disk-sample transport across pixels with original 16x32 quadrature, keep pixel weights/coverage/order/occultation and exact state; same-session A/B and raw energy/continuity, descriptor/barrier/fence contract, localized full-mode GBV. Only owner authorizes start. V-ENV-06 later temporal/quality and actual publication continuity remain required; 07 planned, 08/V-Q4/game/production HOLD. No changes to ARCH/SUN, no extra large roots/cleanup, source push/merge or issue closure.

#### V-ENV-06A — celestial disk transport deduplication / independent accuracy STOP (2026-12-02)

**Decision: PERFORMANCE / targeted source, CPU, recorded GPU regression and disk-only hardware GBV PASS WITH NOTES; V-ENV-06A acceptance BLOCKED — original accuracy gate.** Owner-authorized standalone candidate evaluated, not accepted as default. Preserve exact FIX-01 default DXBC, candidate opt-in only, no scope expansion, no 06B/07/08 or source merge. Do not relax historical radiometric tolerances post hoc.

- Evidence `V-ENV-06A-review.zip` SHA256 `d6de125c66df7b7ee26777c5d602b03d10575497c863cb59e7fe65f83f72fcc0`: 987 files, CRC and 986/986 internal SHA256 verified. Delta SHA256 `9e2c274c31649a6cf722ff56969a6226e3ff4c17351028416618012231e650b8`; independent git apply over supplied FIX-01 snapshot matches 20/20 supplied candidate paths incl all six modified files; four FIX-01 postimages and nine retained control DXBCs match previous independent archive. All 66 archived reference files match preceding archives, 402 provenance path/hash references (87 distinct pairs) verified. Full 174-file pinned-source replay remains author evidence. Independent GCC C++20 sampling, celestial, lunar and atmosphere CPU tests exit0. No independent Windows/RTX execution.
- Independent raw analysis: 88 full frames (22 scenes, A/B and A/B audit), 17252352 FP32 values, 22528 node records finite; view/stars/source layers byte-identical A/B, visibility masks identical. Six accuracy-failing scenes: disk_half_horizon, disk_hidden, two_zero_96, two_after_zero_96, three_zero_96, three_after_zero_96. Max solid-angle-weighted energy residual 4.477798e-5 at weak lunar 440nm three_after_zero_96 vs predeclared 3.1e-5; max normalized disk/T/HDR residuals 1.41566/1.17269/1.14508 times respective limits. Six-scene unattenuated energy difference <=1.35e-7; independent FP64 gather reconstruction from B node buffer (same contributing pixel mask) energy difference <=9.56e-7, exp(-airTau-cloudTau) max absolute residual 1.013e-7. In two_after_zero_96, three_zero_96 and three_after_zero_96 A-audit itself shifts almost the full A/B residual; A-audit/B-audit worst affected disk energy difference <=1.76e-7. Other three affected scenes still differ under instrumentation. Weighted atmospheric T unchanged in checked affected disk aggregates, cloud T differs in three cases. Evidence narrows cause toward cloud transport/sample arithmetic; exact first diverging value not yet localized, not proof of compiler rounding alone. Retain original A binary as acceptance oracle, diagnostic variants do not replace it.
- FIX-01 four exact/epsilon pairs: independently zero/21504 T violations against each historical/matched-shadow reference and zero newly failing T/L channels; inherited weak-L counts 538/389/698/1339 unchanged. Same-session archived eight A/B pairs (separate process invocations, alternating order, warmups excluded): three_before_one_96 64x28 p50 pass sum 113.298624→5.609168ms (20.20x), p95 113.493922→5.733002ms; interrupt_2 128x57 p50 119.286816→4.492784ms (26.55x), p95 119.645901→4.60004ms. Disk-only p50 incl evaluate+gather 107.941584→.303728ms and 115.012352→.312016ms. Separate GPU audit 4096→1024 transport evaluations, density 393216→98304 and 514048→128512, additional allocation 65536 bytes/frame. All 22 pass-sum medians improve; diagnostic resolutions, no shipping FPS claim.
- DX12 source: one queue/list, frame-local 1024x64B sample buffer, u5→t8 transition UAV to NON_PIXEL_SHADER_RESOURCE, ordered gather, no atomics; retained deferred owner capture and existing fences. Dynamic publisher source unchanged; dynamic resize/seek/publication sequence and AP not rerun in 06A. Final disk-only hardware GBV on transition evaluate+both gather passes: 229376-byte disk-layer readback exactly matches normal B, matching packed inputs; zero errors, one live-device warning. Full GBV earlier run INCOMPLETE at CPU CreateComputePipelineState for transition RenderSharedCloud (>140s, cancelled before frame recording); no GPU execution hang proved, no full coverage. Candidate env selector currently tests variable presence, not exact value: ensure unset/0 selects FIX-01 and 1 candidate in corrective delta. Recorded intermediate scan 97968991756 bytes near 100GB limit; no additional large roots or cleanup without approval.
- NEXT bounded 06A-FIX-01 accuracy localization/corrective delta: compare retained exact A with diagnostic A and B, same node identities/directions/projection/cos/reflection, per-node air path, cloud grid/cells, tau, exp and gather; isolate FXC instruction refactoring with disassembly and narrowly controlled precise/strict experiments; prove diagnostic perturbation, no arbitrary numeric bias or tolerance adjustment. First six failed scenes plus controls, then one affected 22-case gate and FIX-01 pairs, measured A/B performance. Validate targeted dynamic resource lifetime/resize/publication and affected disk GBV after changes; full view GBV still explicit qualification item. If original gate cannot be met, STOP and present independent reference/convergence evidence for separate owner decision, do not auto-accept. Preserve all historical artifacts, no 06B/07/08 or game/R4/ARCH/SUN changes.

#### V-ENV-06A-FIX-01 — targeted independent numerical review / reference decision pending (2026-12-02)

**Decision: switch corrective delta SOURCE / recorded CPU and GPU controls PASS WITH NOTES; dynamic lifetime observed-window evidence PASS WITH NOTES; 06A numerical acceptance remains BLOCKED.** No numerical shader delta accepted. Preserve A0 FIX-01 as default and B0 as opt-in. Historical accuracy contract unchanged; no automatic waiver or promotion, no 06B/07/08 or source merge.

- Evidence `V-ENV-06A-FIX-01-review.zip` SHA256 `839996bae1174b7e304dd2ce8546240b9fbcb807b3a5efd8de3b825a0037b8b3`: 727 files, CRC and 726/726 manifest hashes independently verified. 40/40 targeted raw frames A0/A1/B0/B1 match prior archive exactly; 8994816 FP32 values finite, 30/30 input/CBV/cell sets match across modes, ten normal shared view/star/source layer controls and visibility masks unchanged. All 27 retained DXBC hashes and original ACCURACY.md match prior 06A. Independent A0/B0 maximum energy 4.477798e-5 vs 3.1e-5; normalized disk/T/HDR ratios 1.415659/1.172693/1.145079, six failing scenes reproduced. Seven alternative recorded results still fail (specialized/legacy-loop/position-precise unchanged, /Gis 4.326177e-5, tau precise 4.473230e-5, precise MAD 4.484924e-5, /Od 1.615529e-4 with four failing scenes). 35/35 trial source/product hash references verified; alternative raw outputs not included, so their numerical results remain author evidence. No repeat 22-scene or new performance gate.
- Independent read of 12 v2 traces, 1152 cloud cells plus 48 headers; max FP64 recurrence residual 4.253206e-7, FP32 fused recurrence agrees with all logged partial sums, does not establish actual GPU instruction execution. Both three_* instrumented lunar node1009 traces have identical recorded geometry/airTau/world positions and 95/96 equal densities. Cell19 density .00010040817142→.00010069255222; delta tau 4.148483e-5, independently recomputed density contribution 4.147231e-5 (99.97%), step-width contribution zero, residual 1.253e-8. Horizon/hidden traces first differ in projection; two_* first differ in measure. Instrumentation changes A results; no proof of first difference in original A0/B0, nor that B0 is physically more accurate. Candidate and oracle share accepted approximate density formulas; investigate actual sampler inputs/filtering and per-state density terms as hypothesis, not established defect.
- Switch patch SHA256 `8f731a6be1619224e7755b34c48eb6fe4d1e4fe661ed49132dbb613523fc2868`; independent git apply over prior 06A gives expected 3/3 postimage Git blob prefixes. Probe-source contains extra fixture-selection overlay, not part of delivered switch delta. Unset/0 selects FIX-01, 1 candidate, invalid/empty fails before shared-cloud output setup; recorded Win32 CPU 9/9 exit0 and GPU unset/0 byte equality (zero raw not included), invalid2 exit1 log verified. No independent Windows run. Retained disk-only GBV log matches prior archive; ten packaged trace DXBC hashes and three runtime EXE hashes verified. No new disk GBV or full view GBV acceptance; full remains INCOMPLETE.
- Dynamic lifetime: independent reconciliation of 86 submit/retire events across 43 frame and LUT records; all frame/epoch/generation/consumer-fence identities match, no logged GPU VA reuse before retire, maximum 4 outstanding owners / 2 prior in-flight frames, slots 0/1/2, resize frame22, gen3 publish frame39 ready48/consumer50, seek frame43 epoch4 returns to gen1. Source overlay checks IsFenceComplete before retirement. Recorded zero Debug Layer errors and one live-device warning. This is observed-window validation of instrumented harness, not complete resource fault/GBV coverage or isolated visual publication continuity. Storage precompile scan 98041236006 bytes; final report does not establish a new full post-task intermediate scan. No extra build roots or cleanup without approval.
- NEXT proposal: bounded 06A-REF-01 independent numerical reference investigation, not another blind FXC flag sweep. Retain original A0/B0 and immutable gate failure. Reconstruct fixed 512-node/96-cloud-step transport from exact packed inputs and actual texture bytes/format/sampler state, independent CPU FP64 density/transport/gather, explicitly account for texture addressing/filter precision and uncertainty; separate same-grid arithmetic reference from higher-sample integration convergence. Start node1009/cell19 and six failures with two controls, predefine reference accuracy/uncertainty and negative controls. Compare uninstrumented A0/B0 raw results to independently bounded reference, no bias/tolerance tuning or density changes. If evidence cannot rank accuracy, report INCONCLUSIVE and stop. Any proposed new acceptance policy/replacement of original historical gate requires explicit Tech Lead/owner decision after evidence; no automatic candidate promotion or new production acceptance. Full view GBV, thin-L and publication visual continuity remain open. V-ENV-06B HOLD.

#### V-ENV-07 — owner-authorized first terrain-shadow proof (2026-12-03)

Standalone optimization cycle ends at accepted 03A over 02E with six internal cloud-light steps; [V-OPT-01 independent closeout](dx12-v-opt-01-independent-review-20261203.md) rejects both new candidates. Owner explicitly proceeds to shadows rather than another optimization experiment. Scope: one short standalone implementation and review, no new renderer or automatic V-ENV-08.

Accepted source inspection: `patches/03A/postimages/shaders/SharedAtmosphereCloud.hlsl` in the supplied 03A review archive, `RenderSharedCloud` ground branch lines 404–409, adds existing `GroundDirect` solar/lunar terms to view-transmitted air output. `runtime/shaders/AtmosphereTransport.hlsl` in 02E computes atmospheric incident light and Lambertian surface factor; the receiver-to-light cloud attenuation is absent in this branch. Implement cloud-only optical depth for ground receivers using the existing bounded cloud slab, shared extinction and transition-aware density/FP64 advection. Establish a direct receiver reference and a small world-space solar transmission field (flat receiver height, explicit coverage/validity; outside supported scope use reference/fail closed). Ground shadow integration steps are a separately justified setting, not a change to the six internal shadow steps. Light/world coordinates, planet visibility, finite path caps, units, wind alignment and update generation must be explicit. Multiply only the existing direct solar ground contribution by cloud T once, not view T, ambient, lunar contribution, sky radiance, or entire HDR. Moon may remain unchanged and explicitly unqualified in the initial solar-only proof. Clear/cloud-off identity, analytic slab, sun angle, wind/weather transition and camera-rotation world stability controls; same-input direct comparison and predeclared field quality; fixed-exposure image/short sequence, raw T/tau, timing including map update, Debug Layer/targeted GBV and fenced publication. Preserve failed evidence and existing validation limitations, no new optimization cycle. Storage exception for V-OPT-01 not inherited: verify current owner-authorized budget, no cleanup. No source commit/push/merge, default change or issue closure. STOP with one compact review ZIP before native integration.

#### Утверждённая последовательность V-ENV

| Этап | Содержание | Гейт / зависимость |
|---|---|---|
| **V-ENV-01 — celestial contract / суточный цикл** | **DESIGN & TARGETED SOURCE REVIEW PASS WITH NOTES (30.11)**: source/time/axes/pre-post FX verified at bd6b3800; independent FP64 midnight discontinuity and FP32 hourly-index counterexamples; author CoP archive inventory; proposed immutable Environment Snapshot accepted as architecture with notes | Not implemented; runtime/calendar policy, wind units/save history, actual publisher/leases/epochs and GPU rebase unresolved. Share P1 tabular bound and P2 wrap/trajectory evidence with SUN-01; #25/R6-D unchanged. V-ENV-02A NEXT. |
| **V-ENV-02 — Atmosphere Scattering** | 02A/02B.1 and **02B.2–02B.4 TARGETED SOURCE, CPU & RAW GPU EVIDENCE REVIEW PASS WITH NOTES**; 02B.5–02B.6 **TARGETED SOURCE/DESIGN REVIEW PASS WITH NOTES**. Independent patch reconstruction of eight new paths, CPU references and raw LUT/transport checks. Experimental 48×24 MS, 192×128×8 Sky View, 65×24×2 AP atlas. | Isotropic higher-order approximation, exact directed orders/indirect ground lighting, AP twilight/overlap coupling, spectral→working RGB, hardware FP64 portability, runtime cache/invalidation/publish and performance qualification OPEN. ~160ms MS bake incompatible with per-frame sync dynamic weather. R4 actual permutations/installed data/runtime integration separate. No final visual or production PASS. |
| **V-ENV-03 — Sun / Disk / Twilight** | **03A/03B TARGETED SOURCE/CPU & SELECTED RAW GPU EVIDENCE PASS WITH NOTES:** published source/CPU reference, AP192 twilight 42/42, finite disk 6 raw frames, correct horizon coverage and projected energy. | Full original 35-frame solar matrix not independently replayed; preserve legacy rate1/mod semantics, sampled time/pre-post FX, explicit spectral/working-color and native adapter gates. #25/R6-D separate, no native code changes. |
| **V-ENV-04 — Moon / Stars** | **04A/04B TARGETED SOURCE/CPU & SELECTED RAW GPU EVIDENCE PASS WITH NOTES:** 32 daily archived JPL comparisons, 10 lunar frames incl eight phase fixtures, 8 unified/star frames incl resolution, seek, mask, occultation and day/night contrast. | Game phase differs from physical JPL phase, broader dates/intraday not qualified; procedural 2048 stars retained. POST-STARS real catalog deferred until accepted V-ENV-08. Cloud coupling next, actual game lights/shadows and full GPU/visual/perf gates separate. |
| **V-ENV-05 — Atmosphere + Clouds / Weather Lighting** | **SCOPED STANDALONE PASS WITH NOTES (2026-12-01), FIX-01 sampling blocker CLOSED.** Targeted independent source/CPU/raw GPU transport, LUT readiness/publication and exact/epsilon T review accepted. | Historic weak-L FAIL inherited (no new failing channels), GBV INCOMPLETE, publication visual continuity, historical runtime provenance, production performance and native HDR/depth/game remain open/HOLD. Preserve Original RainSF, density/noise/wind and V-MATH controls. |
| **V-ENV-06 — Temporal Stability & GPU Qualification** | **Standalone optimization cycle closed (2026-12-03); scoped accepted 03A over 02E, six light steps retained; A0/FIX-01 default, B0 and measured history opt-in.** See [V-OPT-01 closeout](dx12-v-opt-01-independent-review-20261203.md), [03A–03D](dx12-v-env-06b-03a-03d-independent-review-20261203.md), [R1–R3](dx12-v-env-06b-03b-r1-r3-independent-review-20261203.md), [Sky Cache](dx12-v-env-06b-04a-04d-independent-review-20261203.md). | **Not a full accuracy or production PASS.** Historical A0/B0 FAIL 4.477798e-5 vs 3.1e-5, weak-L FAIL, REF-01 D INCONCLUSIVE, full transition GBV INCOMPLETE; other runtime/visual/performance gates remain open. R2 guard quality-only NO BENEFIT; angular Sky Cache FAIL; V-OPT-01 A/B rejected. Owner proceeds to bounded 07 standalone; no automatic game integration or default promotion. |
| **V-ENV-07 — Cloud-to-ground Transmission** | **OWNER AUTHORIZED — bounded standalone terrain shadow proof (2026-12-03).** World-space cloud-only direct-light transmission, first solar receiver field; reuse actual density, weather and light direction. Ground receiver reference, visible moving terrain shadows, measured update cost. | Preserve original A0/B0/03A/02E controls, apply cloud T only to ground direct source once, no double atmosphere or geometry attenuation. Standalone flat receiver scope explicit, existing device/queue/fences, quality/raw/visual/GPU evidence, STOP before game integration. V-ENV-08 HOLD and all native dependencies unchanged. |
| **V-ENV-08 — Game Integration / Reflections** | Shared immutable CEnvironment-derived snapshot in NativeFrame/GR/Render Graph; actual game-owned sky/scene depth and linear HDR, Classic 2D fallback, clouds, directional sky/environment lighting, water/SSR/reflections and fog, future hybrid DXR consumers. | **HOLD.** SKY-0/1 original R4 cubemap/background parity first (#15); V-Q4/V3 and relevant F4/F5/ARCH-3 gates, shader provenance, descriptors/barriers/queue/fence lifetime, indoor occlusion, fallback, reload/resize/save/load and real Jupiter/Zaton owner acceptance. No production merge without explicit approval. |
| **V-L / V-S — Lightning / Surge** | Existing separately planned lightning, storm and anomalous WeatherFX integration after appropriate cloud/atmosphere readiness. | DEFERRED; V-L0–L2/V-S1–S2 after independent V1/V2 gates, V-S0 read-only gamedata inventory separately, game V-L3/V-S3 gated. Preserve original scripts, rain/thunder timing and avoid duplicate lightning energy. |

**Общий архитектурный контракт:** CEnvironment (единственный владелец игрового времени, WeatherCycles/WeatherFX и сценариев) → immutable Environment Snapshot after update → Sun/Moon/Stars/Atmosphere/Clouds/Weather → Sky/Atmosphere, directional shadows, world lighting, cloud pass, water/reflections and fog/WeatherFX → game-owned NativeFrame/Render Graph/DX12; future hybrid DXR. Snapshot contains lifetime-safe resource handles, frame/session/epoch, actual descriptor A/B and weight, source weather/lighting plus explicitly derived celestial state. Standalone fixtures use deterministic test input, not a competing production weather owner. Explicit source-radiance boundary: direct-light factors atmospheric transmittance, cloud transmittance and geometry visibility must be applied exactly once; do not reapply atmospheric extinction if radiance already represents ground-level incident light. Separate sky irradiance/hemi and local lights. Preserve legacy fallback and all R4/DX11 semantics, avoid new monolithic Bridge/StaticScene code, follow shared frame/resource/fence ownership.

**Порядок приёмки:** V-MATH-03A, V-ENV-01, 02A/02B.1, 02B.2–02B.6 and 03A–04B accepted in their documented scoped independent reference/source/design/selected raw GPU volume WITH NOTES. Owner-authorized bounded 05A→05B standalone batch with separate patches/checkpoints, 05A correctness and measured LUT readiness author gate before 05B, independent Tech Lead review after entire batch or blocker. No full historical matrix per narrow stage. Actual runtime legacy effects/HDR/depth, capability/fallback, visual/performance/lifecycle and game acceptance remain separate. Temporary native-only slower solar rate must be reconciled before shared enhanced sky integration. [Post-integration atmosphere and real stars](08-roadmap-post-integration-atmosphere.md) only after accepted V-ENV-08, not prerequisites.

**Визуальный ориентир V (решение 2026-10-22):** облачная система
*Red Dead Redemption 2* — основной **референс по визуальному качеству**
(масштаб, трёхмерная морфология, внутреннее освещение, самозатенение,
погодные переходы, стабильная картинка), но **художественная идентичность
S.T.A.L.K.E.R. сохраняется** (холодное пасмурное небо, тёмные дождевые фронты,
атмосфера Зоны). Это цель для V1–V5, **не готовая реализация, не копирование
закрытых технологий Rockstar и не новый гейт V0**. Критерии качества,
погодные сценарии и ограничения описаны в
[Volumetric Clouds — Visual Target](dx12-v-cloud-visual-target.md).

**Научная морфология и переходы (решение 2026-10-23):** долгосрочно
поддержать **10 основных родов облаков WMO**, в том числе **тонкие
перистые/волокнистые формы**, а также логические high/middle/low и
вертикально развитые облачные слои, совместное существование нескольких
форм, независимую адвекцию ветром на высотах и постепенное образование,
распад и смену пространственных погодных фронтов. **Не принуждать все
облака выглядеть как Cumulus; не считать отдельный похожий фрактальный
узор автоматически физически достоверным Cirrus.** Визуальные переходы
опираются на `CEnvironment`, но не пытаются заменить игровую систему
погоды физической CFD-симуляцией. Архитектура и требования к тестированию:
[Scientific Cloud Taxonomy & Transitions](dx12-v-scientific-cloud-taxonomy-and-transitions.md).

**Исторический гейт/приоритет на 2026-10-23:** после V2.1 технического
checkpoint **визуальная морфология ещё не была принята**; задача DeepSeek
тогда — **V2.2** (высотная геометрия, крупные объёмы, erosion, seam и
performance), не полная реализация 10 родов. На 2026-11-01 это уже не
текущая задача: см. ниже независимый аудит V2.3h-A03b-R02 и план R03A.
Multi-layer расширение — **отдельный последующий этап после V2 PASS и
архитектурного review**. Вводить новые слои только с учётом стоимости GPU
и возможности дешёвых альтернатив ray marching.


**Требование совместимости и выбора:** DX12 поддерживает два альтернативных
варианта облаков в пользовательских настройках графики:

- **Classic 2D — по умолчанию:** сохранить оригинальные облачные текстуры,
  погодную семантику, внешний вид и анимацию X-Ray. Реализацию классического
  пути потребуется адаптировать для DX12; наличие работающего DX11-пути само по
  себе не доказывает готовность DX12-варианта.
- **Volumetric 3D — опционально:** процедурный 3D noise, ray marching,
  освещение облачного объёма и последующие оптимизации.
- В один момент активен **один** облачный путь; режим выбирается через
  настройку графики и сохраняется в пользовательском конфиге. Предусмотреть
  безопасный возврат к Classic 2D при недоступности/ошибке Volumetric 3D,
  корректные resource lifetime/barriers и сброс temporal history при смене
  режима. DX11/R4 **не изменять**.

**Архитектурная граница:** отдельный модуль внутри DX12 renderer/standalone
harness с общим интерфейсом cloud pass. Зависимости вводить через параметры
камеры, солнца, ветра, погоды, цели HDR и глубины (последние два входа нужны
только на соответствующем интеграционном этапе). Не подключать модуль к
игровому frame loop на ранних V0–V2; не копировать игровой renderer внутрь
облачного модуля. Реализация ray marching — compute shaders D3D12, **без
обязательной зависимости от DXR**.

| Подэтап | Работа | Гейт / проверяемый результат | Зависимости |
|---|---|---|---|
| **V0 — module bootstrap и noise** | Изолированный DX12 cloud harness; compute PSO, SRV/UAV, 3D Perlin-Worley/base noise, detail noise и debug-визуализация. | Воспроизводимая генерация/чтение 3D-поля, работающая отладочная визуализация; Debug Layer без ошибок; DX11 baseline неизменен. | DX12 device/queue и минимальные compute primitives; **параллельно F4.0**. |
| **V1 — ray marching** | Облачный высотный слой, density sampling, светопропускание, освещение солнцем, движение от тестового ветра, корректное ограничение шагов. | Видимые объёмные облака в standalone DX12; управляемые параметры, captures и GPU pass timing; нет обязательных игровых зависимостей. | V0; **параллельно F4.0**. |
| **V2 — standalone quality gate** | Карта покрытия/погоды с mock-данными, базовый self-shadowing, debug modes, тесты крайних параметров, оптимизация шагов и профилирование. | Зафиксированы A/B captures, GPU ms/VRAM на доступных GPU и известные ограничения; автономный cloud renderer не меняет F4 runtime. | V1; **параллельно F4.0**. |
| **V3 — DX12 sky integration** | Подключить облачный выход к игровым camera/depth/HDR/sky-проходам, согласовать цветовое пространство и порядок композиции; тест на реальной локации. | Облака отображаются внутри игрового DX12 кадра без нарушения depth, exposure, horizon и DX11 fallback. | Нужны соответствующие проходы **полного F4**, не часть F4.0 PASS. |
| **V4 — Classic/Volumetric switch** | Адаптировать оригинальные 2D-облака в DX12, реализовать cloud mode в настройках графики и конфиге; два взаимоисключающих render paths, safe fallback. | Classic 2D визуально сверены с DX11; выбор сохраняется и не нарушает reload/resize; отсутствие 3D не ломает игру. | V3 и legacy DX12 sky path в F4. |
| **V5 — temporal, weather и shadows** | Temporal reprojection/history reset, upscale и spatial filtering, интеграция с `CEnvironment` (ветер, солнце, осадки/циклы), опциональная карта теней облаков и performance tuning. | Стабильное изображение в движении, day/night/weather transition без критичных артефактов, A/B Classic/Volumetric, документированные GPU ms, VRAM и ограничения. | V4; соответствующие temporal/lighting возможности **F4/F5**. |

### V-Q — ближайший приоритет: стабильное качество и интеграция существующих облаков (решение 2026-11-07)

**Решение / приоритет:** прекратить серию новых визуально-морфологических
экспериментов ради самих экспериментов. Довести уже существующий **DX12
volumetric cloud pass** до **стабильного, производительного и визуально
приемлемого** состояния, сохранив художественную идентичность Зоны.
Новые архитектуры/поля плотности, FOMS, parameter sweeps и очередные
V-Visual-итерации **не запускать по инерции**; возвращаться к ним лишь
при конкретном подтверждённом блокере после отдельного решения.
Не требовать идеальной симуляции всех типов облаков для первых игровых кадров.

**Закреплённая художественная база и доказанные границы:**

- **Original V-SF Rain** — основной неизменяемый художественный кандидат
  **локальных плотных дождевых облаков**: Gate A `PROMISING`,
  Gate B (8°/18°/30°) `VISUAL PASS WITH NOTES`. Нравящуюся мягкую форму,
  боковую глубину и локальный просвет сохранить; небольшая плоскость
  основания — известный визуальный компромисс на текущем этапе.
- **V-SF Rain Gate C** (локальная вариация нижнего fade/baseY) —
  `NO IMPROVEMENT`; патч не переносить в основной вариант.
  **V-03** остаётся независимым визуальным/техническим контролем.
- **Storm/Cumulonimbus** не считать решённым: V-Visual-04–07 и
  V-SF-GPU-01 как грозовой фронт не приняты; не возвращать V-04 с
  угловатыми формами в качестве художественного default.
- **V2/V3 = NOT ACCEPTED**. V-Q1 / Gate D: `VISUAL PASS — NO HIGH-RESOLUTION DEGRADATION` (1600×900); V-Q2 / Gate E: `REPORT COMPLETE WITH NOTES` (standalone GPU, unequal cloud coverage/clocks, **не equal-cloud claim**). V-Q3: standalone extraction `PASS WITH NOTES`, game-side integration `BLOCKED` до наличия game-owned DX12 camera/HDR/depth/descriptor/frame. Игровой cloud runtime `NOT INTEGRATED`.

**Ближайший порядок без повторного морфологического исследования:**

1. **V-Q1 — закрепить baseline:** original V-SF Rain, исходники, команды,
   seed/камеры, PNG, shader hashes, 800×450 и 1600×900 A/B;
   проверить сохранение внешнего вида на высоком разрешении.
2. **V-Q2 — измерить стоимость:** same-session GPU timestamp timings,
   median/p95, частоты/мощность/температуру и долю покрытия кадра;
   отдельно сравнить фиксированные 128 шагов и сопоставимую физическую
   длину шага при разных bounds V-SF/V-03. Не выдавать разницу покрытия
   облаками за ускорение равного объёма работы.
3. **V-Q3 — подготовить перенос существующего cloud pass:** контракт
   camera/sun/weather/wind, HDR sky color, scene depth, cloud output
   (scattered RGB + transmittance, не обычная alpha opacity),
   compositing, SRV/UAV barriers, resource lifetime и resize/reload.
   Не переписывать шейдер и не переносить отложенные экспериментальные
   патчи без обоснования.
4. **V-Q4 — ранний in-game proof:** **после появления пригодного стабильного
   игрового DX12 color/depth/камеры в F4.0** подключить original
   V-SF Rain и получить реальные игровые кадры; сначала узкий opt-in
   preview, затем тесты камеры, горизонта, экспозиции, GPU time,
   level reload и DX11/R4 fallback. Это **не** production V3/V2 PASS;
   полноценная V3-интеграция по таблице выше остаётся отдельным гейтом.

**Синхронизация с F4.0:** подготовку V-Q1–V-Q3 выполнять параллельно
развитию игрового DX12. Ориентир «базовый DX12 за ~две недели» является
планом команды, **не гарантией и не доказательством готовности**.
Не задерживать ранний игровой cloud proof до полного DXR/PBR,
но и не подключать облака до корректных camera/target/depth/barriers.
Не менять DX11/R4 и production без отдельной приёмки/разрешения;
любые Git-изменения — отдельным согласованным scope.


### V-WEATHER — погодные режимы, переходы и настройки облаков (решение 2026-11-08)

**Актуальная задача параллельного облачного трека:** развивать уже работающую standalone DX12 cloud system, не дожидаясь полного F4.0, и затем перенести её в игровой DX12. Новых V-Visual/FOMS/Storm-morphology экспериментов без доказанного блокера не проводить. **Original V-SF Rain — неизменяемый контроль**; Gate C не применять, V-03 оставить контрольным вариантом.

**Режимы первой версии:** `clear` (малооблачно), `partly` (переменная облачность), `overcast` (пасмурно), `rain_sf` (локальная дождевая масса оригинального V-SF Rain); `storm_preview` — только экспериментальный developer preview, визуально **NOT ACCEPTED**. `sunset` считать пресетом освещения/времени суток, а не новой морфологией. Сохранять legacy CLI `--preset=rain`, `--preset=storm` и исходные hashes/PNG при статических endpoints.

**Переходы:** переиспользовать существующие `StartCloudTransition()` и `LerpCloudParams()` для совместимых численных полей. Между обычным полем и V-SF Rain `stormFront` — дискретный bool, поэтому простой toggle вызывает скачок: требуется непрерывный `modelMix` density/extinction **в world-space**, учитывающий то же поле в light/shadow sampling; без screen-space crossfade, пересоздания noise или внезапной смены seed/time. При `mix=0/1` неизменный исходный быстрый path, на mid-transition измерить GPU cost. Контролировать bounds, повторное переключение из текущего состояния, pause/resize/reset и сохранение направления ветра/солнца.

**Release UI / безопасность пользовательских параметров — строгое разграничение:**

- **В обычном игровом Release ручная настройка погоды СКРЫТА И НЕДОСТУПНА.** Игрок не выбирает `clear/partly/overcast/rain_sf/storm_preview`, не меняет длительность погодного перехода, weather seed, density/weather debug values и не получает dev-хоткеев. Недостаточно спрятать кнопку: не регистрировать debug weather CLI/console commands, debug-панель и ручные override пути в shipping build. Игровое состояние погоды формируется штатной системой `CEnvironment`/сценариями. Developer weather override не должен попадать в release user config.
- **Пользовательские настройки ГРАФИКИ в Release доступны:** выбор Classic 2D / Volumetric 3D после V4, проверенные профили качества облаков (Performance / Balanced / Quality / Reference либо безопасный сокращённый набор), on/off при наличии поддержанного fallback. Они управляют только качеством и GPU-ценой рендеринга, **не игровой погодой**. DX11/R4 сохраняется.
- **Standalone и явно включённая developer/test build:** разрешены ручные погодные пресеты, scripted sequences, CLI, хоткеи, `storm_preview`, debug overlay и настройка длительности перехода для visual/GPU validation. Разделить development-only features явным build/config guard с тестом shipping-off; не путать Release-бинарник standalone runner с игровым shipping Release.

**Ближайшие гейты, выполнять последовательно:**

1. **V-WEATHER-01A — статические режимы (ПЕРВЫЙ):** включить существующие `clear/partly/overcast`, отдельно именованный `rain_sf` (immutable original V-SF Rain), `storm_preview` только как debug. 800×450 Front/Ground/Oblique, fixed seed/time/camera/sun; `rain_sf` при равных условиях **byte-identical** Gate B/Gate D; legacy `--preset`/feature-off без регрессий. Build/PNG/GBV/InfoQueue/patch evidence. Без нового density HLSL.
2. **V-WEATHER-01B — плавные модели:** `clear→partly→overcast→rain_sf→partly`, `rain_sf→overcast→rain_sf`, кадры 0/25/50/75/100%, плавность в world-space, независимый контроль endpoints, прерывания перехода, смещение камеры, замеры GPU median/p95 в mid-blend.
3. **V-WEATHER-01C — настройки и release-gating:** развести quality vs weather, реализовать standalone settings persistence и validation/restore defaults, profiles и clouds-off, tests restart/resize/feature-off. Shipping build/CLI tests доказывают **отсутствие** ручных weather controls, а качество и cloud mode остаются настраиваемыми. Не изменять production игрового UI до отдельного разрешения.
4. **V-Q4/V3 позже:** после game-owned DX12 camera/HDR/depth/queue и нормального frame lifecycle — адаптер к `CEnvironment`, HDR compositing, depth, fallback, GPU timings, погодные сценарии. GameDx12Bridge diagnostic device **не** использовать как game-owned renderer. Для первого opt-in preview допустим fixed Rain; полноценная V3 приемка только после погодных и игровых тестов.

**Текущий статус на 2026-11-11 (последние независимые аудиты по evidence ZIP; Windows GPU не запускался повторно аудитором):**

| Подэтап | Текущий результат | Ограничение / следующий гейт |
|---|---|---|
| **V-WEATHER-01A** — static modes | **PASS WITH NOTES**: `clear`, `partly`, `overcast`, immutable original `rain_sf`, developer-only `storm_preview`; контрольные PNG byte-identical. | Storm визуально **NOT ACCEPTED**, никакой новой морфологии. |
| **V-WEATHER-01B / B1-R1** — переходы | **TECHNICAL PASS WITH NOTES**: world-space density blending, forward/reverse symmetry и ε-endpoints исправлены; source/target sampling корректный. | Длинные вертикальные формы в промежуточном Overcast — известное художественное ограничение; release visual gate не принят. |
| **V-WEATHER-01B / B2A-R1** — автоматический timeline | **LIVE INTERRUPT COMPLETION PASS WITH NOTES**: `Clear → Partly → Overcast → Rain SF → Partly`, динамическое прерывание 35%/65% и позднее прерывание с доведением до нового endpoint. | Float-time примечание в обычной 120-frame последовательности не мешает static-exact endpoint. |
| **V-WEATHER-01B / B2B-P0/P1** — стоимость GPU | P0 **ATTRIBUTION PASS WITH NOTES** (тройная оценка density в shadow loop — основной hotspot); P1 **EXPERIMENTAL PASS WITH NOTES**: conservative `shadow OD early-out 1%` уменьшает стоимость примерно на 14–20% в проверенных случаях при ≤1 LSB визуальных различий. | **OD 1% opt-in developer candidate, не default.** OD 5% и inner-only shadows **NOT ACCEPTED**; standalone 1600×900 и three-state всё ещё дороги, raw telemetry/process outlier; **GPU PERFORMANCE NOT ACCEPTED**. |
| **V-WEATHER-01C-A** — конфиг/профили | **CONTRACT PASS WITH NOTES**: schema v1 (`schema_version`, `clouds_enabled`, `cloud_render_mode`, `cloud_quality`), persistence, on/off, Performance 64/2 half, Balanced 96/4 half, Quality 128/6 half, Reference 128/6 full. | Classic 2D DX12 path ещё отсутствует; корректный fallback обязателен. |
| **V-WEATHER-01C-A-R1** — строгая developer/shipping изоляция | **SHIPPING-CONTRACT PROXY PASS WITH NOTES**: закрыты legacy `--seed`, `--size`, `--format`, device/slices overrides, noise hotkeys; 102/102 CLI/config tests и 16/16 static PNG regression по evidence. | **НЕ GAME SHIPPING PASS:** game `CEnvironment` adapter, console/UI, config parser и shipping executable ещё не проверены в OGSR. |
| **V-WEATHER-01C-B** — runtime graphics settings | **NEXT / NOT RUN**: безопасное переключение quality/profile и Clouds On/Off на живом DX12 standalone, удержание weather state/time/seed/wind, GPU fences, resize/reload, сохранение конфига. | Следующий непосредственный cloud checkpoint, не начинать интеграцию в production автоматически. |
| **V-WEATHER-01C-C / final standalone qualification** | **NOT RUN**: повторяемая проверка GPU p50/p95, clocks/thermal/coverage, GPU/VRAM lifetime, настройка безопасного quality default, regression и документация экспорта. | Без общего production/performance PASS и без ложной гарантии 60 FPS. |

**Release-грань подтверждена как требование, не как готовность игровой сборки:** обычный игрок может менять **качество облаков и поддерживаемый render mode**; вручную задавать погоду, длительность transitions, cloud density/seed и debug CLI/hotkeys — **не может**. Действительную погоду для игры задаёт `CEnvironment`. Проверка standalone shipping-controls-OFF **не заменяет** проверку игрового Release.

**V-Q3 / V-Q4 готовность:** cloud pass/extraction и contract к будущему renderer подготовлены, но **in-game composite BLOCKED** до появления у F4.0 **game-owned D3D12 device/queue/frame**, корректной игровой камеры, доступного HDR linear sky/scene target, depth/depth SRV по проверенной convention, descriptors/CB/fences и ресурсного lifecycle. Нынешний `GameDx12Bridge` — диагностический отдельный device/queue и RGBA8 readback, не готовый игровой HDR renderer. Первый opt-in preview с фиксированным Rain может предшествовать полной weather/Classic интеграции; полные V3/V4 требуют больше работы. От готовности требуемых игровых DX12 ресурсов до первого ограниченного кадра с V-SF Rain **ориентир 2–5 рабочих дней при отсутствии новых блокеров, не обещание от текущей даты**.

**В целом:** V-WEATHER standalone функционально продвинут; **V2/V3 NOT ACCEPTED**, полнофункциональная игровая погода и GPU efficiency не приняты. До готовности игрового DX12 продолжаем V-WEATHER-01C-B и квалификацию GPU отдельно от F4.0; DX11/R4 и production не затрагивать без отдельного гейта.

### V2-O — оптимизация без потери уникальности облаков (решение 2026-10-27)

**Неприкосновенный принцип: `Cloud uniqueness first — reuse computation, not cloud identity`.**
Оптимизация ray marching должна **переиспользовать только те данные и
вычисления, которые уже совпадали бы без оптимизации**, и не должна
искусственно увеличивать количество одинаковых облаков, повторять готовые
силуэты или превращать небо в равномерно заполненный клонами тайл.
**План / NOT IMPLEMENTED:** запись в roadmap не означает наличия кеша,
пропуска пустого пространства или принятого V2 visual gate.

**Разделение естественного повторения и тайлинга:**

- **Допустимо:** метеорологически обусловленные волны, ряды и ячейки
  (*undulatus* / слоистые поля), где повторяется **закономерность**,
  но отдельные элементы имеют естественные различия размера, высоты,
  плотности, промежутков и формы. Их ритм задаёт погодная морфология,
  а не необходимость многократно использовать один и тот же рендер-результат.
- **Недопустимо:** очевидное клонирование одной облачной массы по границам
  NoiseVolume/WeatherMap, одинаковые силуэты через фиксированное расстояние,
  искусственная синхронность отдельных облаков и упрощение weather/type
  распределения ради высокого cache hit rate.
- Периодический 3D noise tile с `WRAP` **может оставаться общим входом**,
  но не должен быть единственным источником уникальности окончательной
  облачной геометрии. Крупномасштабные world-space weather/shape поля,
  локальные параметры и развитие во времени сохраняют разнообразие
  облаков. Никаких новых крупных повторений ради оптимизации.

**Допустимые кандидаты на ускорение (после принятой базовой морфологии):**

1. **Conservative empty-space skipping / occupancy hierarchy:** пропускать
   только области с доказанной нулевой итоговой плотностью; границы
   должны учитывать coverage, type/height profile, warp, erosion,
   анимацию и используемые пороги. Дешёвая проба без доказанной
   верхней оценки плотности **не даёт права** удалять тонкие края и
   слабые облачные элементы.
2. **Adaptive/coarse-to-fine ray marching:** увеличивать шаг там,
   где это не искажает структуру, и уменьшать возле видимых границ;
   измерять пропущенные тонкие детали, banding и temporal popping.
3. **Переиспользование существующих noise/density данных:** повторять
   результат только при совпадении **всех влияющих входов** (world-space
   координаты, seed, форма, погодный тип, coverage, высота, ветер/время,
   параметры модели). При изменении входов — пересчёт либо корректная
   инвалидация. Совпадение периодических координат базового шума
   **не означает** совпадения итоговой плотности.
4. **Lighting/temporal caches — отдельный гейт:** конечное освещение
   дополнительно зависит от солнца, затенения соседними массами,
   атмосферы и вида камеры; нельзя переиспользовать его только потому,
   что совпал базовый noise. Temporal reuse требует корректной
   reprojection, rejection и history reset.

**Гейт качества и доказательства до включения оптимизации по умолчанию:**

- A/B **optimization OFF vs ON** при одинаковых камере, seed, мировых
  координатах, погоде, времени, ветре, освещении и пресете; заранее
  фиксировать допустимые погрешности изображения и плотности.
- Многокилометровые camera sweeps и разные погодные циклы: проверять
  соседние и удалённые области на **искусственные совпадения** силуэтов,
  повтор тайла, утрату локального разнообразия, исчезновение тонких
  просветов/волокон и чрезмерно однородное заполнение неба.
- Отдельно проверять ожидаемые **естественные волновые серии** и
  нежелательные идентичные клоны: регулярность ритма сама по себе
  не является дефектом; точная повторяемость готовой массы — кандидат
  на визуальную регрессию.
- Зафиксировать GPU median/p95, число фактических primary/shadow
  samples, ранние выходы и VRAM; проверять стабильность в движении
  (ghosting, popping, shimmer) и DX12 Debug Layer/GBV.
- **Если оптимизация ускоряет GPU ценой утраты облачной уникальности,
  её visual gate — FAIL независимо от выигрыша в миллисекундах.**

**Порядок:** сначала закрыть визуальные дефекты и принять базовую
3D-морфологию V2; затем испытывать V2-O отдельными переключаемыми
кандидатами. Не задерживать F4.0 и не подключать V2-O к игровому
DX12, V3–V5, молниям или выбросам преждевременно.

**Правила параллельной работы и слияния:**

1. Работы V0–V2 вести отдельно от критического пути F4.0 в
   `feature/dx12-volumetric-clouds` (ветка создана; рабочие изменения V0/V1
   не считаются опубликованными без отдельной проверки коммита и push).
   Повторно использовать общие DX12-инструменты, но не изменять без
   согласования ownership, frame scheduling и базовые ресурсы F4.0.
2. Интерфейс cloud pass и соглашения по shader compiler, root signatures,
   ресурсным состояниям, descriptor lifetime и fences документировать до
   интеграции; проверять соответствие
   [Microsoft Direct3D 12 Programming Guide](https://learn.microsoft.com/en-us/windows/win32/direct3d12/directx-12-programming-guide).
3. Интеграцию V3–V5 делать отдельными проверяемыми изменениями **после**
   появления необходимых F4/F5 data paths; прототип не считать production
   готовым по факту отдельного окна или успешной сборки.
4. **Classic 2D остаётся вариантом по умолчанию**, в том числе для игроков,
   предпочитающих оригинальный стиль. Новый режим должен быть **опцией**, а
   не принудительным визуальным изменением всего проекта.
5. Каждому PASS нужны исходный commit, воспроизводимые build/runtime steps,
   GPU captures/тайминги, визуальные сравнения, тесты init/shutdown,
   resize/reload и явные известные ограничения. Не объявлять GPU performance
   без измерений.

**Статус V на 2026-10-23 (раздельно подтверждение и слова разработчика):**

- **V0 — PASS WITH NOTES по независимому source/delta audit** предоставленного
  финального пакета: 3D-шумы, самостоятельный EXE, negative validation tests.
  Подтверждение Windows GPU-испытаний основано на приложенных логах разработчика,
  а не на повторном запуске аудитором. Локальная Git-фиксация/публикация исходников
  V0 не подтверждена; решение об интеграции в игровой DX12 не принималось.
- **V1 — IN PROGRESS / NOT YET ACCEPTED:** разработчик тестирует ray marching;
  пользователь сообщил, что увидел **небольшие фрагменты облаков** в тестовом
  приложении. Это не доказывает завершения V1.1, пригодности освещения,
  непрерывности облачного слоя, производительности или корректного поведения
  камеры. **Нет предоставленного завершённого V1 audit package, GPU timings
  и независимого V1 PASS**. До получения отчёта и исходников не объявлять
  ни V1.1, ни V1 завершёнными.
- **V2 — PLANNED / NOT ACCEPTED:** визуальная связность, крупномасштабные
  структуры, морфология, погодные пресеты, стабильность в движении,
  GPU-производительность и устранение артефактов ещё предстоят.
- **V3–V5 — PLANNED:** игровая интеграция, настройка Classic 2D / Volumetric 3D,
  подключение реальных погодных циклов и окружения отсутствуют.
- **V-L — DEFERRED / NOT STARTED:** молнии являются опциональным направлением
  внутри V; реализация запрещена до cloud quality gate ниже.

### V2.3h-A03b-R02 — независимый аудит и следующий гейт (2026-11-01)

**Источник/пределы доказательств:** полученный отдельно от репозитория
`OGSR_V2_3h_A03b_R02_Independent_Audit_2026-11-01.md` и CSV с независимыми
метриками (24 строки). Аудит — offline-инспекция предоставленного пакета,
его CPU-геометрии и evidence. **R02 HLSL, DX12/GPU, weather/Storm runtime и
temporal GPU tests не выполнялись.** Ни новые GPU PASS, ни публикация
исходников R02 этим обновлением не подтверждаются. Сообщения разработчика
о Legacy V2.3 / Storm S2new pixel identity 9/9 не являются независимым
Windows replay.

**Решение: R02 BLOCKED на CPU geometry gate, STOP до GPU/HLSL; V2 NOT
ACCEPTED.** Это корректно остановленный исследовательский эксперимент,
а не успешная реализация новой облачной морфологии.

| Гейт R02 | Итог независимого аудита |
|---|---|
| Целостность и воспроизводимость | PASS: ZIP CRC, manifest 345/345; R01→R02 patch, 136/136 source snapshot |
| D — diagnostics | PASS WITH NOTES: 10/10 unit tests |
| G — CPU 3D geometry | BLOCKED |
| V — vertical morphology | BLOCKED |
| U — spatial uniqueness / morphology | BLOCKED |
| K — computational feasibility | BLOCKED как риск по CPU, **не** GPU benchmark |
| C — weather; S — Storm | NOT RUN |
| R02 HLSL/DX12/GPU/temporal | NOT RUN |

**Числовые результаты, не смешивать каналы:** в HCS1 при seed 1337,
threshold 0.2, 16 км occupancy XZ = 30.154%, крупнейшая компонента
occupancy = 46.515%; на 60 км occupancy XZ = 42.703%, крупнейшая компонента
occupancy = 97.581%, но **по final density > 0.2 — 84.045%**.
Среди шести локальных seed HCS1 occupancy XZ при cut 0.30 варьирует
от 0 до 69.195%. HCS2 сохраняет однотипную округлую морфологию;
заявленные 129 3D-компонент HCS2 независимым пересчётом не подтверждены,
поскольку полный поддерживающий 3D binary volume отсутствовал.

**Evidence gap:** независимая проверка охватила **41/41 приложенных Float32
полей, 6 549 184 значений, 0 NaN/Inf**. Производитель заявлял 53 поля и
7 540 416 значений; **12 полей / 991 232 значения отсутствовали в
переданном ZIP**. Публиковать 53/53 как независимо подтверждённые нельзя.
Статистику components, рассчитанную по промежуточному `occupancy > 0.2`,
нельзя подменять статистикой `final density > 0.2`.

**Цена модели (сведения из CPU/Python producer environment):** HCS1 —
55.8 с/млн evaluations, 92 hash evaluations/sample; HCS2 —
26.7 с/млн, 18 site evaluations/sample. **Это не GPU ms и не прогноз для
RTX 5070.** Большая связность сама по себе не дефект Overcast/Storm;
BLOCKED основан на совокупности морфологических проблем, нестабильности
между seed/регионами, слабого вертикального развития и риска стоимости.

**Сохранить:** Legacy V2.3 — default; Storm S2new — независимая
контрольная модель. Не заменять рабочие варианты HCS1/HCS2.
Отдельные прежние PASS не повышаются до нового V2/GPU PASS.

**Следующее действие — R03A: Cloud Morphology Reference & Architecture
Decision (PLANNED / READ-ONLY, NOT STARTED).** Сначала выбрать
геометрически осмысленный подход по WMO/визуальным референсам и сравнению
архитектур; зафиксировать матрицу нескольких seed, world regions,
16/60 км, XZ/XY/YZ и occupancy/final-density, отдельные целевые погодные
статистики и предварительный work-per-sample budget. **Не начинать
очередную крупную шумовую систему, HLSL-port или R03B автоматически.**
R03B — только малый CPU reference после отдельного R03A review.
Никаких изменений DX11/R4, F4.0 runtime, существующего облачного освещения
или игрового weather manager.

**Git provenance (сверка 2026-11-01):** опубликованная ветка
`feature/dx12-volumetric-clouds` указывала на `b38ff438` (2026-10-22);
публикация R02 source в этой ветке не подтверждена. Этот roadmap-коммит
фиксирует только документарное решение, без переноса источников или
выполнения тестов.

### V-L — Lightning in Volumetric Clouds (отложенное расширение)

**Решение 2026-10-23:** планируем красивые грозовые молнии: внутриоблачные
вспышки, разряды между различными облачными массами, впоследствии
облако–земля. Они должны восприниматься частью облачного объёма, освещать
его изнутри и соответствовать S.T.A.L.K.E.R. погоде. Это **не текущее
задание DeepSeek**, не часть V1 PASS и не повод замедлять F4.0.

**Жёсткий гейт перед первым V-L кодом:** как минимум **V1 PASS** и **V2 PASS
(самостоятельный DX12 EXE)** после независимого ревью кода, captures, GPU
timings и ресурсоёмкости. Нужны крупные непрерывные облачные массы, рабочая
камера/параллакс, корректное освещение/плотность, устойчивое изображение
в движении, рабочие погодные пресеты и отсутствие блокирующих ошибок
D3D12 Debug Layer/GBV, resize и resource lifetime. **Несколько видимых
фрагментов облаков не выполняют этот гейт.** Если V2 пройден частично,
работы V-L не запускать до отдельного решения о готовности.

| Подэтап | Отложенная задача | Зависимость / критерий |
|---|---|---|
| **V-L0 — lightning design** | Контракт грозовых ячеек/облачной плотности; отдельная visual lightning subsystem; типы intra-cloud, inter-cloud, cloud-to-ground; seed, частота, визуальные ограничения и GPU budget. | Только после V1 + V2 PASS; согласованный ADR, никакой обязательной симуляции реального электрического поля. |
| **V-L1 — intra-cloud flashes** | Кратковременные объёмные вспышки и светорассеяние внутри грозовых облаков; без геометрии разряда и без игровой сцены. | После V-L0; standalone captures, стабильность, reproducible seed, GPU ms и безопасные flash limits. |
| **V-L2 — inter-cloud discharges** | Процедурные ветвящиеся каналы между **пространственно различными** плотными облачными областями; подсветка обоих объёмов, а не случайные линии в пустом небе. | После V-L1; привязка к пространственной структуре плотности, камера и движение, performance/visual tests. |
| **V-L3 — world lightning & thunder** | Опционально: разряды облако–земля, короткое освещение геометрии, туман/осадки, согласование с существующим X-Ray thunder/weather timing; безопасный fallback. | Только после наличия необходимых **V3–V5 и F4/F5** игровых проходов; DX11 и Classic 2D не ломать. |

**Единый источник погодных событий:** `CEnvironment` / существующая система
X-Ray задаёт погодный цикл, ветер, грозу, дождь и игровые события. Cloud
renderer отвечает за форму/освещение облаков, V-L — за **визуальное**
проявление разрядов; не создавать параллельный игровой weather manager.
Подключение к реальным циклам — после V3–V5. Для Classic 2D сохраняется
исходное погодное поведение; Volumetric 3D + lightning — **опционально**.

**Названия:** `V-L0…V-L3` — внутренние подэтапы V, не путать с занятым
самостоятельным направлением `L — DX12/DXR portability / IX-Ray`.

**Приоритет сейчас:** закончить V1, получить полный отчёт + исходники,
независимо проверить, затем стабилизировать V2. **Не начинать молнии сейчас.**

### V-S — Weather Cycle & Surge Visual System (отложенное расширение)

**Решение 2026-10-23:** выброс — важный самостоятельный аномальный
визуальный сценарий S.T.A.L.K.E.R. В будущем используем **ту же технологию
Volumetric 3D + V-L молний** для красно-багрового неба, массивного
аномального облачного ядра, внутренних вспышек и межоблачных разрядов,
согласованных с оригинальными звуком, пси-эффектами и игровыми стадиями.

**Полный контракт, источники кода, подробная матрица обычных погодных
циклов и фаз выброса, приёмочные тесты:** [X-Ray Weather & Surge Visual Contract](dx12-v-weather-surge-visual-contract.md).

**Важно не смешивать:**

- **`CEnvironment::WeatherCycles`** — *обычные* погодные циклы: ясно,
  переменная облачность, пасмурно, дождь, ветер, туман, гроза, смена
  дня/ночи и другие фактически загруженные `.ltx`. Это категории
  визуального отображения, **не выдуманный список имён циклов**. Берём
  интерполированные `CurrentEnv` (sun/sky/clouds/wind/rain/fog) и
  отображаем **все реальные циклы**, включая дополнительные модовые,
  через собственный DX12 cloud pass.
- **`CEnvironment::WeatherFXs`** — временные FX, которые могут подменить
  погодные параметры. Наличие WFX не означает автоматический выброс.
- **Игровой `surge_manager.script`** — источник авторитетных событий
  выброса: начало, предупреждение, пик, завершение и игровая логика
  (фактические названия/тайминги ещё требуют изучения конкретной
  геймдаты). **Не путать с C++ `CALifeSurgeManager`**, который обслуживает
  ALife spawning.

**Как рисуем самостоятельно (проект):**
в обычную погоду — 3D-морфология облаков, солнечное рассеяние, самозатенение,
world-space дрейф от ветра, масштабируемая плотность и покрытие; при
выбросе — гладкий переход к багровой палитре **на основе исходных
`CurrentEnv`**, объёмные грозовые фронты, локальное внутреннее
аномальное свечение и V-L межоблачные молнии. Возвращение к погоде
происходит по сигналам исходной игровой системы, без дополнительного
управления погодой со стороны рендерера.

**Визуальные фазы выброса (проект, не названия игровых скриптов):**
S0 обычное небо → S1 предвестники → S2 нарастание/покраснение →
S3 активный выброс/облачное ядро → S4 затухание → S5 восстановление
обычной погоды. Длительность, реальные WFX IDs, момент предупреждения,
пику и завершения **не придумывать**: их нужно считать из
игрового `surge_manager.script` и актуальных погодных `.ltx`.

| Подэтап | Что делаем | Условие запуска / приёмка |
|---|---|---|
| **V-S0 — source inventory** | Собрать фактическую карту `WeatherCycles`/`WeatherFXs`, Lua-событий выброса, фаз, погодных `.ltx`, звука, постэффектов и camera FX из установленной геймдаты. | Исследование только при наличии файлов; не влияет на текущий V1. |
| **V-S1 — standalone surge sky** | Пресеты погодных циклов, красная объёмная атмосфера, облачное ядро, плавная смена визуальных фаз в DX12 standalone. | **V1 PASS + V2 PASS** и независимые baseline/captures/тайминги. |
| **V-S2 — surge lightning** | Переиспользование **V-L1/V-L2** для электрических разрядов между облаками, объёмной подсветки и аномального свечения. | V-S1 и принятые V-L этапы, без двойного legacy-освещения. |
| **V-S3 — in-game surge adapter** | Связь с настоящими Lua-событиями и `CEnvironment`, sky/depth/HDR/fog/scene lighting, сохранение исходных игровых событий и Classic 2D. | Соответствующие V3–V5/F4/F5 игровые проходы + независимые игровые тесты. |

**Жёсткий запрет:** пока не работает и не принят полноценный облачный
рендерер (V1 + V2), **DeepSeek не начинает молнии, аномальное небо или
интеграцию выброса**. Сейчас пользователь видел только небольшие
фрагменты V1 облаков; текущий прогресс неизвестен без полного
отчёта, исходников, GPU timings и captures.

**Game-data gap:** в доступной копии репозитория отсутствует полный
актуальный `surge_manager.script` и соответствующие
`weather_effects/*.ltx` для используемой игры. Названия
`fx_surge_day_3`, `fx_blowout_day` и т.п. встречаются во внешних
CoP/модовых материалах, **не подтверждены в нашей установленной
геймдате**. До V-S0 не объявлять полный перечень/тайминг погодных циклов
установленным.

**Главное правило:** *одна оригинальная погода X-Ray → два отображения
(Classic 2D по умолчанию / Volumetric 3D опционально)*.
Новый Surge Visual Adapter — только потребитель игровых данных, не второй
игровой weather/surge manager.

---

## Этап P — Portable PhysX Ragdoll: OGSR DX11 → IX-Ray (G4.2-R1 experimental review accepted; G5 planned)

**Первый приоритет направления P (решение 2026-10-22): ragdoll-физика персонажа.** Самый первый игровой результат — **один NPC-сталкер, у которого анимированный скелет переключается на PhysX CPU ragdoll и сталкивается со статической геометрией настоящего игрового уровня на OGSR DX11/R4**. Оригинальное передвижение и AI остаются на ODE. Дополнительные PhysX-ящики — только инструмент тестирования, не самостоятельный игровой milestone. Полная замена character movement и GPU PhysX отложены.

### Актуальный checkpoint P3.3 — G4.2-R1 → G5 (2026-11-06)

**Ранее принятый milestone:** `P3.3-G4.2-R1` — **EXPERIMENTAL PASS WITH NOTES** по результатам предыдущей независимой проверки `p33g42r1-review.zip`. Из переданного текста review: 22 ZIP-записи (CRC PASS); source diff 5 файлов (+489/−79); Release x64 `XR_3DA` сборка успешно по журналу; CTest 10/10; `git diff --check` exit 0 по отчёту. При трёх загрузках уровня подтверждены три регистрации/снятия diagnostic callback и три успешных visual debug draws (`shapes=21 joints=10`); после unload `ReleaseAllV2 remaining=0 live=0`, DLL lease refs возвращаются к 0. В all-human v2 устранены несинхронизированные обращения к registry/lastBodyWorld; snapshot-by-value отрисовывается после освобождения mutex, callback снимается до уничтожения scene/level. **Эти свидетельства не перепроверялись здесь по оригинальному ZIP или новому игровому запуску.**

**Git provenance:** SHA `a02eca549b05e057a9fe6c1542bd0d5d9918a7d8` указан в принятом отчёте, но не найден через GitHub commit API для `rafaelisraelyan/OGSR-Engine-rtx` в ходе текущей сверки. Не считать R1 **опубликованным / INTEGRATED**, пока не проверены фактический remote HEAD, ancestry и Git blobs. Roadmap обновляется как учёт достигнутого *по evidence*, а не подтверждение наличия этого исходного кода в `prypiat`.

**G5.0 remote-source audit (2026-11-06):** в текущем `prypiat` каталоги `ogsr_engine/Layers/PhysicsPortable`, `PhysicsPhysX`, `PhysicsAdapterOGSR` **не обнаружены**. Проверена резервная ветка [`backup/physx-p31c-20261029`](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/tree/backup/physx-p31c-20261029) (`2253acd743725d1799b2759a8ed6462a099d694f`): код и документация соответствуют историческому **P3.1-C-R3**, не принятому **G4.2-R1**. Ветки разошлись (backup относительно `prypiat`: +6/−48 commits); перенос backup целиком запрещён без отдельного source/ABI review. **G5.0 = BLOCKED — R1 source provenance**, clean Windows build/CTest в рамках текущей сверки NOT RUN; G5.1 NOT ACCEPTED. Подробное read-only задание: [PhysX G5.0 provenance audit](physx-p3-3-g5-0-provenance.md). GitHub Issues в этом репозитории отключены; задача отслеживается документацией/roadmap.

**G5.0 независимая проверка evidence (2026-11-06): `READY FOR INTEGRATION REVIEW — CONDITIONAL`, не `G5.0 PASS`.** Принят архив `G5.0-Provenance-Review.zip`: внешний ZIP 10 записей, CRC PASS; `ARCHIVE-MANIFEST` 9/9; вложенный R1 ZIP 22 записи, CRC PASS; `G5.0-Evidence-Manifest` 19/19 предоставленных файлов совпали, один внешний game-derived fixture **не предоставлен**; R1 patch 29 450 bytes, diff 5 файлов (+489/−79); восстановлены 3/3/3 collider registration/unregistration/draw и исторические CTest 10/10 по логам. Командный отчёт подтверждает **локальное** наличие коммита `a02eca5`, parent `7778170d`, tree `bd235c15`, но напрямую проверить локальные Git objects по данному ZIP невозможно: предоставлен R1 delta patch, а не полный R1 source tree. Legacy callback остаётся отдельным fix; внешний fixture — обязательный clean-CTest gate; no-vis crash — UNRESOLVED; fresh build вместе с DX12 — NOT RUN. **Следующее действие:** review branch от актуального `origin/prypiat`, только whitelist интеграции и отдельная независимая проверка, **не** push старого PhysX целиком в `prypiat`. [Независимый G5.0 review](physx-p3-3-g5-0-independent-review.md); [G5.0 audit plan](physx-p3-3-g5-0-provenance.md).

**G5.0-I1 — Source Integration Review (2026-11-06): `CONDITIONAL PASS / MERGE HOLD`.** По предоставленному `G5.0-I1-Review.zip` SHA-256 `64C5984733AE17543B3A830D8E6E3C2E85D77B7D0C455F5FA89DA79EA44924CD`: 36 ZIP entries, CRC PASS, evidence SHA 35/35; patch 110 file sections (109/110 воспроизведено через `git apply --check` на реконструированной базе, один ADR не проверялся из-за отсутствия файла в старом локальном ZIP); 16/16 engine old Git blobs match; PhysX R1 runtime blob и узкий v1→v2 callback fix сопоставлены с original R1 Git blobs. По журналам CTest 11/11 с внешним fixture, **10 PASS + 1 SKIPPED** без него; feature-on/off/diagnostic/feature-off-workaround builds succeed; v2 3 register/3 unregister/3 draw, 9 ragdolls, 3 successful `ReleaseAllV2`, DLL leases→0; v1 callback не регистрирует; DX12 standalone smoke `failures=0`. **Runtime blocker:** нормальный запуск без diagnostic workaround падает `0xC0000005` в `CDialogHolder::OnFrame` → `CMainMenu::OnFrame` и на чистом `prypiat` feature-off baseline; 5 MiniDumps/логи подтверждают одинаковую логическую точку, точная root cause неизвестна. Внешние EXE/DLL не представлены; remote integration commit `16b88226b96315f00a1cd098f8dcbd189619b75e` не опубликован, локальный commit reviewer не читал напрямую. **Гейт на merge: HOLD**, без утверждения normal gameplay. Следующее действие `G5.0-I2`: отдельный baseline UI startup fix + обычные feature-on/off gameplay startup без workaround + повторная независимая регрессия PhysX/ODE/DX12. [Полный независимый G5.0-I1 review](p3.3g5.0i1-independent-review.md). **G5.0 overall NOT PASSED; G5.1 NOT STARTED.**

**G5.0-I2 execution task (2026-11-06):** опубликовано [техническое задание на исследование baseline UI crash](p3.3g5.0i2-ui-startup-recovery.md). Ветка baseline fix создаётся **от актуального `origin/prypiat`**, а не от исторической I1 базы; fix должен доказать root cause по dump/PDB и пройти обычный feature-off startup до переноса в PhysX integration. Минимум 5 холодных прогонов, source/binary SHA, полноценная feature-on/off матрица без `OgsrDiagnosticRuntimeWorkaround`, повтор CTest и DX12 smoke. **Задание опубликовано, реализация/тесты не запускались; merge HOLD, G5.1 NOT RUN.**

**G5.0-I2 independent review (2026-11-07):** архив `G5.0-I2-Review.zip` (SHA-256 `16B810388DD6E587F17CA613BE07C36850A45C25A6E67720B7A850D2486037AC`) — **39 ZIP entries, CRC PASS, 38/38 manifest PASS**, 3 валидных minidump `0xC0000005`; исходный startup crash — доказанный **use-after-free**: `CMainMenu::DestroyInternal(true)` удаляет `m_startDialog`, оставляя raw pointer в `CDialogHolder::m_input_receivers`. Диагностические логи показывают одинаковый адрес уничтоженного диалога в receiver на следующем кадре. UI patch применяется к оригинальному Git blob `MainMenu.cpp`, исправленная последовательность `HideDialog`/`CleanInternals` очищает receiver; 5 baseline cold startups и normal integration feature-on/off без workaround прошли **по представленным evidence**, однако подтверждён только startup, не полноценный gameplay. Отдельный `CGamePersistent` guard устраняет наблюдавшийся null-level `Level().name()` crash на disconnect. **I2-A PASS; I2-B startup PASS (evidence-limited); I2-C UI fix CONDITIONAL PASS; I2-B reload/exit BLOCKED; I2-D collider/lease/reload NOT RUN; CTest 10 PASS + 1 SKIPPED; DX12 standalone CPU/jobs smoke PASS.** Новый crash в `CUISequenceSimpleItem::Update` при `load` подтверждён dump, но воспроизведён из **временного `pureFrame::OnFrame` harness**, поэтому «pre-existing tutorial/reload root cause» **NOT PROVEN** без обычного replay и dump/PDB triage. Дополнительно проверить `m_dialogsToRender_new` (не очищается `CleanInternals()`) и reentrant cleanup. Локальные I2 Git commits `74400fa...`/`281cdab...` не опубликованы; старый I2 target `dc80a3...` требует revalidation против нового DX12 `prypiat`. **G5.0-I2 overall BLOCKED; MERGE HOLD; G5.1 NOT STARTED.** [Полный независимый I2 review](p3.3g5.0i2-independent-review.md).

**G5.0-I2-R1 independent review (2026-11-07):** архив `G5.0-I2-R1-Review.zip` SHA-256 `874333699EE9FCF0F77075269AA6479000135C3BAD521A3F663D64FC62D98FBA` — **31 ZIP entries, CRC PASS, 30/30 manifest PASS**. Доказательства подтвердили tutorial/HUD crash: `CGamePersistent::m_intro` продолжал обновляться после `disconnect` при `g_hud == nullptr`; queued-event driver без прямого `Console->Execute("load")` из `pureFrame` успешно выполнил **2 disconnect / 2 start / normal quit**, нормальная разгрузка в raw log; OS exit code 0 указан в отчёте, не отдельно в raw game log. По raw evidence PhysX v2 3 draws, 9 ragdolls, 3 `ReleaseAllV2 complete=1`/`lease_refs=0`; CTest **10 PASS + 1 SKIPPED**, DX12 standalone smoke `failures=0`. **Но найден новый блокер F1 в R1 source:** `CGamePersistent::Disconnect()` вызывает `m_intro->Stop(); xr_delete(m_intro);`, при этом `CUISequencer::Stop()` может завершиться через `etsPlayEachItem → Next()` без `Destroy()`/снятия `Device.seqFrame`, а обычный `Destroy()` вызывает `m_on_destroy_event`, чьи `CGamePersistent::update_game_loaded()/update_logo_intro()` сами удаляют `m_intro`. В R1 log при disconnect 3 раза сработал `intro_delete ::update_game_loaded`; отсутствие crash **не доказывает безопасный single-owner teardown**. R1 evidence/observed reload — PASS, **R1 production lifetime — BLOCKED / MERGE HOLD**, требуется узкий **G5.0-I2-R2**: гарантировать один путь удаления, отсутствие callback self-delete/reentrant destruction, seqFrame/seqRender deregistration и проверить обе ветви `etsPlayEachItem`. Pending dialog queue требует детерминированного теста. Remote `prypiat` продвинулся на DX12, локальная интеграция не опубликована. [Независимый I2-R1 review](p3.3g5.0i2r1-independent-review.md). **G5.0 overall NOT PASSED, G5.1 NOT STARTED.**

**G5.0-I2-R2 independent review (2026-11-08):** `G5.0-I2-R2-Review.zip` 318 481 bytes, SHA-256 `249C04F82C5CC6C12345163C98A5EF5475E63C2125DB6C50E0DBE8A2697DAEF6`; **38 ZIP entries/CRC PASS, manifest 37/37 PASS**. Новая forced-teardown архитектура `m_intro`: один владелец `CGamePersistent`, callback больше не удаляет сам объект, `StopForced()` обходит `etsPlayEachItem → Next`, `Destroy(false)` снимает seqFrame/seqRender/input, item/sequencer Lua stop callbacks на forced path подавлены; обычный путь сохраняет side effects. **F1 PASS WITH NOTES** по исходникам и тестам. Детерминированные тесты **48/48 PASS** на baseline и integration; 5 baseline cold runs, 2 queued-event reload + shutdown, PhysX V1-only/V2 3/3/3 с `ReleaseAllV2` и lease zero; CTest **10 PASS + 1 SKIPPED**, DX12 standalone CPU `857/0`, jobs `130/130` и 80 frames без ошибок по raw logs. **Minor F2:** обычный `CUISequencer::Stop()` не проверяет `m_bDestroyed` на входе и при повторном вызове может затронуть pause; это требует narrow hardening/contract proof перед merge. Патч охватывает шесть production paths; **5/6** восстановлены `git apply --check` и совпадающими post Git blob SHA, а `GamePersistent.cpp` на старом OGSR ZIP полностью не воспроизведён из-за отсутствующего DX12 OnEvent context. R2 в двух рабочих деревьях **uncommitted**, EXE/PDB/DLL bytes не предоставлены, локальный R2 source commit отсутствует, актуальный удалённый `prypiat` продвинулся на DX12. **G5.0-I2-R2 targeted CONDITIONAL PASS; G5.0 overall NOT PASSED / MERGE HOLD; G5.1 NOT STARTED.** Дальше **G5.0-I3**: фиксация immutable code, проверка 6/6 на точной базе, fresh integration на актуальный `prypiat`, build/CTest/ODE/PhysX/DX12 runtime evidence, independent final review. [Независимый аудит G5.0-I2-R2](p3.3g5.0i2r2-independent-review.md).

**G5.0-I3 execution directive (2026-11-08):** утверждено [точное задание на immutable source integration](p3.3g5.0i3-immutable-integration-gate.md). Актуальный remote HEAD на момент публикации: `7620b98672919c26e4f7d6fd349cc04b4750ccc6` (сверить заново при начале). Требуется локально зафиксировать R2 и отдельный F2 normal `Stop()` regression, подтвердить 6/6 production files на **точной** I2-R1 базе, перенести принятую PhysX + UI source integration на новый worktree от свежего `origin/prypiat` **без перезаписи DX12 J1 R2B и R4**. После controlled local commits — clean Release feature-on/off, UI/ODE/PhysX lifecycle, 2 queued reload + clean OS exit, synthetic CTest, текущий DX12 CPU/jobs и актуальные J1 R2B compatibility gates; проверить hashes Git blob/EXE/PDB/DLL и, по возможности, приложить git bundle для независимого аудита неопубликованных commits. **Это только опубликованное задание: выполнение NOT RUN; full G5.0 NOT PASSED; merge HOLD; G5.1 NOT STARTED.**

**G5.0-I3 independent review (2026-11-08):** загруженный `G5.0-I3-Review.zip` — **965 985 bytes, SHA-256 `0FF389EF30FAEAA7A3C90872ADA91A89829F75819DEDFAA347867891CF25A78E`, ZIP 46/CRC PASS, SHA256SUMS 45/45 PASS**. Git bundle независимо разобран: commit SHA **`760f4872584137d2db822d027420d735f09e4f2f`**, parent `5cf20ada3`, root tree **`872118f256d10d234f64802546f6fcae5487bd98`** совпали. Для 91 путей (68 новых, 23 изменённых) Git postimage blobs проверены: 90/91 через `git apply` на старом OGSR архиве и точные blob hashes; для `GamePersistent.cpp` старый архив отличается по DX12, но old blob актуального GitHub совпадает с patch index, а новый root tree пересчитан по GitHub base + manifest — **EXACT MATCH**. Поддеревья `Layers`, `xrGame`, `xr_3da` и root SHA в точности совпадают с bundle. F2/UI selftest **70/70**, 5 cold starts, 2 queued reload/exit feature-off/on по логам PASS; PhysX V1/V2 callback Python validator повторно исполнен reviewer (exit 0), 3 draws/3 releases/3 lease0; CTest **10 PASS + 1 SKIPPED**; DX12 CPU **857 checks / 0 failures**, jobs **130/130, rendered=80, failures=0**. Изменения current `prypiat` после I3 базы — три **docs-only** коммита. **I3 SOURCE/EVIDENCE PASS WITH NOTES**; **J1 R2B integrated GPU readback/reset NOT RUN**, EXE/PDB/DLL SHA source-backed only (binary bytes/CI not provided), Windows tests не запускались reviewer. **G5.0 overall READY FOR PRE-MERGE VALIDATION / MERGE HOLD; G5.1 NOT STARTED**. [Независимый I3 review](p3.3g5.0i3-independent-review.md). Следующий узкий этап **G5.0-M0**: review branch/CI source & binary provenance + integrated J1 in-game GPU A/B, затем отдельное решение о merge.

**G5.0 fast-track directive / H0 all-human prep (2026-11-08):** по прямому запросу ускорена дорога к **PhysX CPU ragdoll для всех подходящих человеческих NPC после смерти** (живое передвижение/AI на ODE; мутанты отдельным этапом). Код I3 уже содержит `-physx_all_humans`, V2 multi-instance и `-physx_max_ragdolls` (диапазон **2–40**, default 2), eligibility в `CCharacterPhysicsSupport::TryActivatePhysXRagdoll()` и fallback ODE при лимите/отсутствии static coverage/неподдержанной модели. **Наличие кода ≠ принятый массовый gameplay.** Утверждён [M0 Fast Merge + H0 all-human rollout task](p3.3-g5-m0-fast-merge-all-human-rollout.md): M0 закрывает **только** проверку точных исходников/бинарников и integrated J1 R2B GPU A/B без переписывания PhysX; H0 *параллельно, read-only* готовит реальную human-rig coverage, fallback metrics, матрицу 1→2→4→8→16 (32/40 только после performance review), DLC/quest NPC, save/load/loot и rollback. Тестовый H0 код в отдельной ветке, не менять замороженный I3. **M0 NOT RUN, H0 TASK DEFINED/NOT ACCEPTED, G5.0 MERGE HOLD, G5.1 NOT STARTED.**

**G5.0-M0 independent review (2026-11-09): `M0 BLOCKED / integrated J1 R2B GPU NOT RUN`.** Архив `G5.0-M0-Review.zip`: **22 870 294 bytes**, SHA-256 `8CC42F9704CB730D362F76CC61B2D0B838467784C13A8465BA5D5B17523B2232`; ZIP **55 / CRC PASS**, `SHA256SUMS` **54/54 PASS**. Frozen I3 commit/tree **`760f487...`/`872118f...`** unchanged; 91/91 replay from exact `5cf20ada3` and `GamePersistent.cpp 08ec5cd→2bfddb` PASS **по replay logs** (I3 root Git tree independently verified previously). **Впервые reviewer независимо пересчитал SHA-256 из реальных байтов** обоих Release EXE, `ogsr_physx_runtime.dll` и четырёх PhysX DLL: **7/7 MATCH**. PE RSDS обоих EXE GUID/age **MATCH**, однако PDB bytes отсутствуют и PDB SHA report-backed; OS exit 0 дан в summary PowerShell receipt, не независимо replayed процессом. Feature-on/off startup/reload, 70 UI tests, PhysX V1/V2 3 collider draws + 3 `ReleaseAllV2` и 3 `lease_refs=0`, CTest **10 PASS + 1 SKIPPED**, DX12 standalone CPU 857/0 + jobs 130/130 failures=0 по первичным логам; callback Python validator reviewer повторно выполнил, exit 0. **GPU blocker independently verified:** `m0-j1-jupiter-bridge.log` падает на **отсутствии `jupiter.spawn` в `CALifeSpawnRegistry::load()`** до реального DX12 Draw; альтернативная сохранённая игра не найдена/не загружена, reviewed **test-only** `j1_test_look_at` camera/reset harness отсутствует в среде. **GPU A/B = NOT RUN (test-data/harness unavailable, не доказанный regression)**. H0 CSV: **223** stalker sections, **414** profiles, но source `configs.db` в ZIP отсутствует; V2 diagnostic подтверждает лишь две человеческие NPC-секции и **cap=2 → 2 PhysX + 1 ODE fallback** (3 cycles); 4/8/16 NOT RUN. **Next: M0-GPU1 — восстановить имеющиеся легальные CoP Jupiter game/spawn assets и ранее проверенный test-only J1 harness, исполнить GPU readback/reset A/B на неизменном I3 source, R4 Present/GBV/InfoQueue/shutdown. Не переписывать PhysX; G5.0 MERGE HOLD; G5.1 NOT STARTED.** [Полный независимый M0 review](p3.3g5.0m0-independent-review.md).

**G5.0-M0-GPU1 independent review (2026-11-09): `GPU1 PASS WITH NOTES`, cumulative `M0 PASS WITH NOTES`, PhysX SOURCE INTEGRATION READY FOR CONTROLLED MERGE (NOT YET MERGED).** Archive `G5.0-M0-GPU1-Review.zip` **31 174 117 bytes**, SHA-256 `3B064113B942646FC06A91C2CE719DD9FF79EF967A1202E37003515F25CF731E`; ZIP **48/CRC PASS**, SHA256SUMS **47/47 PASS**. Independently recomputed SHA-256 of both GPU test-only EXEs and parsed their PE RSDS GUID/age (off/on same GUID, ages 12/13); actual PDB bytes absent. All **14 GPU logs** inspected: 7 scenarios per PhysX off/on, correct one-shot Draw vs skip, reset-before Draw rebinding epoch 3→4, reset-after consumed attempt no-repeat, zero-coverage and negative PNG expected FAIL, InfoQueue Debug Layer/GBV verdict PASS, shutdown complete in all runs (OS exit 0 report-backed). Independently decoded **12 PNGs**: 2560×1600 readback no-reset **10 623** non-clear pixels (bbox 1129,1099–2108,1599), reset-before **7430** (703,454–1617,1599), zero-coverage **0**. PhysX off/on **byte-identical** readback PNG for all relevant scenarios, matching prior R2B PNG SHA. **Two distinct** R4 Present screenshots (1707×1067) visually inspected, contain actual game scene + HUD. Test-only `j1_test_look_at`/`CJ1Harness` touches only `console_commands.cpp` and `x_ray.cpp`, absent from accepted frozen production commit `760f4872584137d2db822d027420d735f09e4f2f`. A/B means **same frozen integrated source PhysX toggle off/on**, not working preintegration `5cf20ada3` baseline: that separately reproduced old UI `0xC0000005` before GPU. Asset/save hashes report-backed, not included. Real TDR/long soak/clean Debug NOT RUN and not conflated with passed GPU1 gate. **G5.0-M0 functional last blocker CLOSED**; approved **local source-only merge-candidate** subject to review of exactly 91 approved files and no camera harness/binaries/assets. Actual push/merge into `prypiat` requires explicit owner authorization. G5.1 normal human NPC ragdoll stress **NOT STARTED**, default PhysX stays opt-in and ODE remains fallback. [Full independent GPU1 review](p3.3g5.0m0gpu1-independent-review.md).

**G5.0-M1 independent review (2026-11-09): `PASS WITH NOTES / OWNER MERGE DECISION PENDING`.** Package `G5.0-M1-Merge-Candidate.zip` **233 009 bytes**, SHA-256 `2407CCEC72605D763B847B17448CC2CD232ADA133F68F57C9B97059BFA867E14`; ZIP **13/CRC PASS**, `SHA256SUMS` **12/12 PASS**. Full production patch **byte-for-byte identical to independently accepted G5.0-I3**, SHA `BCC95F1C...`; independently parsed **91 paths = 68 added + 23 modified, 26 038 insertions/61 deletions**, whitelist+Git postimage manifest **91/91** agree with patch; no GPU test-only camera/temporary hooks, no file additions outside `ogsr_engine/`. GitHub public first parent `9aa93fc50eeaaaba64f527a83a62106243a8a3ea`, tree `faf9e434cfd1f2827cd1d8a185370b7fb7eb14c3` independently confirmed. Replacing only its `ogsr_engine` subtree with accepted I3 engine subtree `61f6403a...` produces exactly **M1 root tree `1b19e19a1dba8f7e09f9cdc60cffe6a125098388`**. Independently reconstructed canonical Git commit hash from supplied metadata, parents/tree and exact commit message → **`fe0f7347d2dbbf3dc9b75d5f3ca2b1bf12b9535e`**, MATCH. Raw M1 Git object not packaged and should be checked on published review branch; local worktree clean and source-only claims additionally supported by submitted logs. No new Windows/GPU runs on M1 (source equivalent to tested frozen I3; prior M0+GPU1 accepted with notes). **M1 PASSED WITH NOTES: controlled source-only merge accepted for explicit owner decision, not yet published/merged.** Since audit docs commit advances `prypiat`, refresh and bring in docs-only commits before actual PR merge; stop if engine/DX12 differs. PhysX default OFF/ODE remains fallback; G5.1 all-human stress NOT STARTED. [Independent review M1](p3.3g5.0m1-independent-review.md).

**G5.0 production source merge COMPLETED (2026-11-09):** владелец явно разрешил публикацию review branch и controlled source-only merge. В GitHub создан [PR #1](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/pull/1), merged=true, **merge commit `4e97ba9f6b4af5c419498de32cef0b82ba77e002`**, PR source commit `91bd1248368d31f2d696b40ebdc73c963f9e7f2b`. Подтверждено GitHub: **ровно 91 file path, 68 added/23 modified/0 deleted; только `ogsr_engine/`**. После merge дерево `ogsr_engine` **`61f6403ae8997121085c8a602bb11117822ccb7a` EXACT MATCH** независимо принятому frozen I3; `GamePersistent.cpp` blob `2bfddb749542ddc5ea6a32b18e6201cbd4385051`, `console_commands.cpp` `c1811931...`, `xrGame.vcxproj` `9cbe1f8...` и defaults `OgsrPhysXRuntime=false`, `OgsrPhysXRagdoll=false` подтверждены. Никаких GPU1 camera/test-only hooks, binaries, DB/game assets. Современные DX12 J1 R2B, R4 renderer и ODE baseline сохранены. **Source merge DONE; производственные Windows post-merge smoke/build/soak на новом GitHub HEAD всё ещё NOT RUN** (I3/M0/GPU1 ранее приняли источник-побайтово идентичного движка; не выдавать за свежие прогоны). **G5.1-HUMAN task теперь определён** в [postmerge acceptance spec](p3.3g5.1-human-npc-ragdoll-stress.md), но **1→2→4→8→16 реальных человеческих NPC ragdoll gameplay NOT RUN**; all-human flag не включён по умолчанию, движение живых NPC на ODE, мутанты отдельно.

**G5.1 start directive (2026-11-09):** После owner-approved G5.0 source merge подготовлен узкий [S0–S2 postmerge execution gate](p3.3g5.1-s0-s2-postmerge-human-ragdoll-validation.md) с конкретными условиями: fresh normal Release feature-off/on без workaround, legacy ODE и две reload + clean exit, UI 70/70, CTest 10 PASS + 1 SKIPPED при отсутствии fixture, затем настоящий `CAI_Stalker` 1→2 PhysX и 3-й ODE capacity fallback при cap=2, rig/pose/static tiles, save/load/loot, DLL lease=0 и CPU/frame p50/p95/p99 относительно ODE. Код уже автоматически включает V2/multi/free при `-physx_all_humans`, `-physx_ragdoll_multi` конфликтует с V2; compile/runtime flags должны быть сверены. Это **только ТЗ: S0–S2 NOT RUN, G5.1 stress NOT ACCEPTED**, никакого default-on или мутантов.

**G5.1 S0–S2 independent review (2026-11-09):** uploaded `G5.1-S0-S2-Review.zip` verified **114 255 054 bytes**, SHA-256 `A03BF097FCF515053E898C5CFAA62694BC451E85EAB0021ECFE94B57F6C25796`; ZIP **81 entries/CRC PASS**, `SHA256SUMS` **80/80 PASS**. Reviewer independently recalculated actual SHA-256 of four supplied EXEs, `ogsr_physx_runtime.dll`, all four PhysX SDK DLLs and included S2 save `g51_s2_after.scop`; EXE PE RSDS ages **1/2/12/13**, PDB SHA remains report-backed. Git source `48e50bd9915f7db3a2540d14257edddfc11487e9`, engine subtree `61f6403a...` — unchanged; newer `prypiat` docs only. S0: ten cold startups, UI **70/70**, CTest **10 PASS+1 SKIPPED**, V1-only callback 0, V2 **3 register/3 unregister/3 draw**, 9 instances, 3 ReleaseAll/lease0; DX12 CPU **857/0**, jobs **130/130 zero fails**, R4 startup PASS within raw evidence. **S0 normal reload matrix PARTIAL:** единственный S0 reload log использует test-only `bin_g51_ui` с diagnostic workaround=true, а не два отдельных обычных Release feature-on/off reload теста. S1 реальный `CAI_Stalker`: PhysX ownership committed **11 bodies/10 joints**, bone continuity `0.00015m`, 47 callbacks, ODE shell null, loot/inventory functioning, V2 lease zero, ODE comparison; **PASS WITH NOTES** (сырой S1 PhysX журнал имеет 5 игровых событий активации вместо 6 в отчёте, ODE показывает 6). S2: два V2 активных одновременно, третий **ODE capacity fallback at 2/2**, две разные sections, все 3 inventory interactions, скриншоты реальной сцены; at disconnect **two live V2 instances destroyed** before V2 scene lease0. **S2 core PASS WITH NOTES**, но **нет same-process disconnect→new level load**, сохранение загружается в другом процессе без post-load NPC owner/pose evidence (**save load PASS, ragdoll persistence NOT VERIFIED**), visual-model diversity unresolved, coverage-negative NOT RUN. S2 p99 **39.9911ms vs ODE 33.4027ms (+6.5884ms)** на ~30FPS cap и неодинаковых frame windows; per-frame raw samples/CPU physics timing отсутствуют, причинность не доказана. **G5.1 S0–S2 CONDITIONAL PASS; S3/S4/S5 (4/8/16) NOT ACCEPTED**. Required narrow [S2R1 evidence closure](p3.3g5.1-s2r1-lifecycle-perf-closure.md): normal no-workaround reload both modes, same-process active-ragdoll reload, post-save NPC verification and uncapped repeat p99/CPU physics benchmark. [Independent review](p3.3g5.1-s0s2-independent-review.md). No rewriting PhysX; defaults remain OFF.

**G5.1-S2R1 independent review (2026-11-10): BLOCKED on same-process live-2 V2 ragdolls → deferred disconnect → new level load.** `G5.1-S2R1-Review.zip`: **21 310 439 bytes**, SHA-256 `62DFBFDE81867BFA6D6496C3F538CC4DB5BF187F0A922A8D5EDBF720AAE92553`, **48 ZIP entries CRC PASS**, `SHA256SUMS` **47/47 PASS**. Feature-off/on EXE + five runtime/SDK DLL SHA recomputed independently, EXE RSDS **`{22997a6e-916d-413b-bdde-f01d7470f33a}` age 7 off / 6 on**; PDB bytes not provided, final feature-on PDB hash unavailable. R1-A **four separate test-only UI driver runs** (two per build with `OgsrDiagnosticRuntimeWorkaround=false` by report): each 2 load/2 disconnect, OS exit 0 by runner JSON. R1-B saved `g51_s2_after.scop` loads, NPCs 7198/7213/7225 dead ODE owner/shell, 47 bones finite, inventories 11/9/8; **PhysX rigid state is not serialized**, ODE corpse restoration is expected. In the valid live-2 hang run, `live=2 scene=(0,1) lease_refs=3`, then V2 teardown remaining/live 0, lease refs 0, both wrappers released and last `S2R1_TEARDOWN: after hud` at 13:01:34.376; **no level down/start**. This marker is **before optional camera teardown callback and destructor return**, so root call is NOT proven; no thread stacks attached; existing 4.6GB full dump is local only. **NEW evidence F1:** build log compiles `ogsr_s2r1_harness.cpp` and test-only patch references it, but implementation source is **missing from ZIP and patch** (patch UTF-16LE); test driver not reproducible, possible lifecycle cause not auditable. R1-C six raw CSV independently recalculated: 2401 samples per CSV (incl markers); frame p99 median **PhysX 33.4894 vs ODE 33.4718ms**; **PhysX-3 p99 60.8378ms, 217 frames >50ms, PhysX CPU step max 35.1611ms** (also 32.7122/31.6157), so no blanket claim that all hitches are physics-unrelated. Real visual both `sim_default_killer_0/1` = `stalker_merc_2`, 47 bones; diversity still untested. **S2R1 BLOCKED, 4/8/16 S3–S5 HOLD**. Next [G5.1-S2R2 narrow root-cause task](p3.3g5.1-s2r2-live2-disconnect-hang.md): recover missing test CPP, WinDbg text thread stacks from existing dump, bracket final destructor/Console/menu/persistent/EventAPI, 0/1/2-ragdoll A/B and only then minimal fix; never commit harness to production. [Full independent S2R1 review](p3.3g5.1-s2r1-independent-review.md). Source engine unchanged; PhysX remains default OFF.

**G5.1-S2R2 independent review (2026-11-10): `PASS WITH NOTES` — S2R1 hang = TEST-ONLY harness early-return bug, не production PhysX deadlock.** Evidence `G5.1-S2R2-Review.zip` **73 861 417 bytes**, SHA-256 `27C09FB9D00EBA3AADCD24D661423E345A4E85022336E0813ED397E59E7EE037`; 121 entries CRC PASS, `SHA256SUMS` **120/120 PASS**. Независимо реконструированы **старый и новый test-only `ogsr_s2r1_harness.cpp`** из UTF-8 patches: 373/498 lines and exact Git blob SHA. В S2R1 глобальный `if (!g_pGameLevel || !...bReady) return;` расположен **перед** `phaseDisconnectWait`, поэтому после уничтожения уровня никогда не ставился `KERNEL:start`; в S2R2 эта фаза вынесена выше guard. Новый valid mini-dump имеет `MDMP` + module RSDS dump-build age 1, WinDbg text shows `CMainMenu::OnRender`/Theora normal menu rendering, не PhysX wait; **dump-build PDB не приложен**, old 4.6GB dump был невалиден **по текстовому отчёту разработчика**, его bytes reviewer не видел. Final feature-on EXE `8CB1F481...` and included 175MB PDB `4BA72B60...` **independently SHA-256 MATCH + PE/MSF7 PDB GUID `D557CBDA...` age 5 exact match**; feature-off EXE age 2 PASS, feature-off PDB bytes absent. Контроли real-game event reload **0/1/2 live, released V2 scene, ODE off ×2 runs ×2 cycles**, normal menu, callback/destructor/end-of-event markers, new-level ready, exit=0 по runner JSON; additionally final feature-on live-2 ×2 cycles PASS. Два live перед каждым disconnect, V2 teardown `lease_refs=0`; **production fix patch EMPTY (0 bytes)**, все изменения instrumentation/harness test-only, source `ogsr_engine` `61f6403a...` unchanged. Шесть новых raw CSV независимо пересчитаны: frame p99 ODE **33.404–33.464 ms**, PhysX **33.404–33.460 ms**, PhysX wall step mean **0.312–0.327 ms**, CPU mean **0.049–0.060 ms**, CPU p99 **0.087–0.106 ms**, max **0.572 ms**, **zero steps >5ms**; прежние 31–35ms outliers в новых прогонах не повторились, но FPS ~30 pacing и тестовый WPO/LTCG off, definitive uncapped production perf **NOT VERIFIED**. **S2R2 PASS WITH NOTES; S3 4-real-human-ragdoll opt-in TESTING AUTHORIZED, S3 NOT RUN**; S4/S5 8/16 и PhysX default-on HOLD. [S2R2 independent review](p3.3g5.1-s2r2-independent-review.md), [S3 task](p3.3g5.1-s3-four-human-ragdolls.md).

**Historical high-count PhysX rediscovered (2026-11-10):** В P3.3 экспериментальном [all-human smoke 4/8/32/40](p3.3-historical-all-human-32-40-smoke.md) уже сообщалось о **4, 8, 32, 40 одновременно активных PhysX ragdolls**, capacity ODE fallback, повторном использовании слота, 3 сессиях/2 reload и lease_refs=0. Для 32 записано **55 dropped physics steps**, для 40 **57**, FPS 53.9–111.2. Исторический исходный документ `docs/p3.3-experimental-all-human-ragdolls.md` (отдельно отсутствует в текущем prypiat) восстановлен из `G5.0-I1-Review.zip` → `G5.0-I1-Source.patch`; его Git blob `6fc48fbc22653be68ed14803ce007c47515b5410` независимо пересчитан. **Сырые 32/40 логи в доступном I1 review ZIP отсутствуют; предыдущая G4.2-R1 review отдельно исключала эти stress runs из своего объёма.** Это historical reported diagnostic smoke, не независимая production G5.1-приёмка разных visual rigs, static collisions и performance p99. **S3/S4/S5 NOT RUN означает «ещё не принято на нынешней mainline», а не «никогда не тестировали свыше 2 NPC».** Повторный 32/40 smoke без новой диагностической цели не требуется.

**Tech Lead / owner decision — unified human-ragdoll G5.1 testing (2026-11-11):** по прямому предложению владельца проекта **убраны отдельные approval gates на 4 и 8 NPC перед тестом на 16**. Исторические P3.3 smoke 4/8/32/40 уже сообщали о high-count capacity, а незакрытые риски относятся к postmerge разным actual visual rigs, владельцу ODE/PhysX, static collisions, loot, lifecycle и измеримой производительности. Утверждён [G5.1-S3R: ONE direct 16-real-human campaign](p3.3g5.1-s3-direct-16-human-validation.md): при 4 и 8 **только checkpoints/early-stop внутри одного испытания**, затем 16 одновременно реально PhysX-owned NPC, matched ODE feature-off vs PhysX feature-on (минимум 3+3 прогона), 16-live unload/reload, разные validated runtime visual paths, CPU/wall/frame p99 и память, source/binary hashes и **одно независимое ревью**. Старое [S3(4) задание](p3.3g5.1-s3-four-human-ragdolls.md) сохраняется как superseded, прежние исторические вердикты неизменны. **Статус: TASK AUTHORIZED FOR TESTING / NOT RUN; S4/S5 per-count approval gates RETIRED, not retroactive PASS.** Остановка при первом критическом сбое; PhysX default OFF и ODE fallback, никаких production patches/merge, мутантов, живого PhysX locomotion или дополнительных 32/40 trials без нового решения владельца.

**Исторические наблюдения/мониторинг:** (1) legacy v1 registration исправлен в I1, V1-only/V2 валидатор повторно PASS на I3, но mixed transitions отдельно не проверены; (2) исторический no-vis `0xC0000005` в `CLevel::IR_OnMouseMove` не воспроизведён в поздних коротких reload, однако root cause остаётся **UNRESOLVED/MONITOR**. Не приписывать автоматически PhysX.

**P3.3-G5 — Real Gameplay Readiness.** Scope freeze: не добавлять новые физические возможности. Цель — доказать пригодность существующего PhysX ragdoll для обычной игры OGSR DX11/R4 при ODE movement/AI, ODE fallback и отсутствии регрессий.

| Гейт | Требуемые доказательства | Статус |
|---|---|---|
| G5.0 — provenance/build | I3/M0/GPU1 independently accepted source/binary/UI/PhysX/DX12 GPU evidence; **PR #1 MERGED** with 91 source paths and exact accepted engine tree; DX12/R4/ODE kept, feature default OFF; fresh Windows postmerge smoke NOT RUN | **SOURCE MERGED / G5.0 CLOSED AS SOURCE INTEGRATION, postmerge smoke PENDING** |
| G5.0-I2 — baseline UI startup | [Независимый review](p3.3g5.0i2-independent-review.md): UAF root cause доказан; UI fix + 5× cold baseline + feature-on/off startup; reload/exit crash in frame-callback harness требует независимого воспроизведения | **I2-A PASS, I2-B startup PASS (limited), reload/exit BLOCKED; I2 overall BLOCKED** |
| G5.0-I2-R1 — reload/exit isolation | [Независимый review](p3.3g5.0i2r1-independent-review.md): 2 queued-event reload, shutdown, PhysX v1/v2 lease/callback, CTest и DX12 smoke; **новый F1: m_intro Stop→callback self-delete / etsPlayEachItem early return** | **EVIDENCE PASS; SOURCE LIFETIME BLOCKED / MERGE HOLD** |
| G5.0-I2-R2 — intro teardown ownership | [Независимый review](p3.3g5.0i2r2-independent-review.md): F1 forced teardown принят, 48/48 selftests ×2, reload/exit, PhysX V1/V2 и DX12 smoke; обычный Stop idempotence F2 note, 5/6 patch replay | **F1 PASS WITH NOTES; R2 CONDITIONAL PASS, MERGE HOLD** |
| G5.0-I3 — immutable source integration | [Independent review](p3.3g5.0i3-independent-review.md): 91-file source, Git commit/tree exact SHA, F2, builds, 2 reload+exit, PhysX CTest and V1/V2, DX12 CPU/jobs; in-game GPU NOT RUN | **SOURCE/EVIDENCE PASS WITH NOTES** |
| G5.0-M0 — premerge compatibility | [M0 audit](p3.3g5.0m0-independent-review.md) + [GPU1 acceptance](p3.3g5.0m0gpu1-independent-review.md): exact 91-file source replay, independent real EXE/DLL PE SHA, UI/PhysX CTest logs and successfully executed Jupiter J1 in-game GPU readback/reset A/B | **PASS WITH NOTES / READY FOR OWNER-APPROVED MERGE** |
| G5.0-M0-GPU1 — in-game GPU A/B | [Independent GPU1 review](p3.3g5.0m0gpu1-independent-review.md): 14 raw GPU logs, 12 image pixel oracle, off/on byte-identical readbacks, reset-before/after, negative cases, Debug Layer/GBV, R4 Present | **PASS WITH NOTES** |
| G5.0-M1 — controlled PhysX merge candidate | [PR #1](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/pull/1) successfully **merged** after explicit owner consent. Mainline merge commit `4e97ba9f6b4af5c419498de32cef0b82ba77e002`; 91/91 reviewed paths, resulting `ogsr_engine` tree matches accepted I3. No camera harness, SDK binaries or game assets | **MERGED / SOURCE PASS; new Windows smoke pending** |
| H0 — all-human NPC rollout preparation (parallel) | [Independent M0 review](p3.3g5.0m0-independent-review.md): CSV 223 stalker sections/414 profiles, cap=2 diagnostic 2 PhysX + 1 ODE fallback ×3; only two NPC sections runtime-tested. 4/8/16 and model coverage pending | **COVERAGE MAP COMPLETE AS REPORT; WIDE GAMEPLAY NOT ACCEPTED** |
| G5.1 — normal gameplay | [Consolidated G5.1-S3R direct-16 campaign](p3.3g5.1-s3-direct-16-human-validation.md): S1/S2 and S2R2 accepted narrow evidence; postmerge 16 unique real PhysX-owned human NPCs with varied visual rigs, collisions, 16-live reload, same-save ODE vs PhysX A/B and raw p99/CPU/memory. Intermediate 4/8 counts are **in-run fail-fast checkpoints, NOT separate approval gates** | **S2R2 PASS WITH NOTES; OWNER AUTHORIZED S3R DIRECT-16 TESTING (2026-11-11); S3R NOT RUN; FULL G5.1 NOT ACCEPTED** |
| G5.1-S0/S1/S2 — postmerge rollout gate | [Independent source/log review](p3.3g5.1-s0s2-independent-review.md): S1 1 real PhysX 11 bodies/10 joints, S2 2 simultaneous PhysX + 3rd ODE at capacity, teardown/lease0; 80/80 manifest, real binaries; S0 normal reload workaround-only, no same-process S2 reload, post-load ragdoll state/perf unresolved | **CONDITIONAL PASS; lifecycle/perf closure before S3 acceptance** |
| G5.1-S2R1 — historical blocked test-only driver | [Historical independent review](p3.3g5.1-s2r1-independent-review.md): reported hang after teardown, missing CPP and 31–35ms CPU step tail; **root cause now identified** as test-only phase/level-null early return, resolved for subsequent tests in S2R2; no production fix | **HISTORICAL BLOCKED, superseded by S2R2** |
| G5.1-S2R2 — live2 lifecycle source/hang root-cause | [Independent S2R2 review](p3.3g5.1-s2r2-independent-review.md): reconstructed old/new test-only harness, matched final EXE/PDB, mini-dump menu render, 0/1/2/release/ODE ×2 runs ×2 cycles; V2 leases=0; 6 CSV new perf recomputed, no recurring spike; production unchanged | **PASS WITH NOTES; S3 TESTING UNBLOCKED** |
| G5.1-S3R — direct 16 concurrent real human ragdolls | [Single 16-human acceptance specification](p3.3g5.1-s3-direct-16-human-validation.md) supersedes [historical S3 4-only plan](p3.3g5.1-s3-four-human-ragdolls.md). Real 16 PhysX-owned unique IDs, multiple real visual/rig families, ownership/pose/static collision/loot, 17th ODE fallback, 16-live reload+ODE corpse restoration, ≥3 matched ODE/PhysX perf CSV sets and independent review; 4/8 checkpoints inside the same run | **AUTHORIZED FOR CONTROLLED TESTING ONLY / NOT RUN; independent review pending; default-on, production merge, mutants and 32/40 expansion HOLD** |
| G5.2 — save/load/lifecycle | Повторные сохранения/загрузки и level reload с ragdolls, выход из игры; до/после counts registry/callbacks/scene leases; нет stale snapshots, двойной симуляции, UAF | NOT RUN |
| G5.3 — stability | Overlay on/off, повторные запуски и длительная игровая сессия, раздельная диагностика legacy callback и `IR_OnMouseMove` no-vis crash; fail-closed при ошибках | NOT RUN |
| G5.4 — measured performance | На одном save/железе ODE baseline vs PhysX feature-on: physics CPU p50/p95/p99, кадр p50/p95/p99, память и рост live bodies; без подмены игровых замеров smoke/harness | NOT RUN |
| G5.5 — independent review | Raw evidence manifest, commit hashes, воспроизводимые команды, source diff, runtime-логи, визуальная проверка, независимый verdict | NOT RUN |

**Приёмка G5:** PASS только если реальный gameplay, save/load/reload, CPU/memory budget (согласованный по baseline), provenance и независимый review проходят все критичные гейты. Любой необъяснённый crash/lifetime violation — блокер соответствующего гейта. G4.2-R1 PASS не равен G5 PASS. Данный трек не блокирует F4.0/DX12.

### P-S — адаптация PhysX к скелету модели (решение 2026-10-25; PLANNED)

**Требование:** PhysX ragdoll должен строиться по фактической иерархии костей и физическим метаданным загруженной модели X-Ray, а не по жёстко зашитому списку костей одного сталкера. Существующие `CCharacterPhysicsSupport::CreateSkeleton/CreateShell`, `PHGeometryOwner`, `PHElement` использовать как исходный материал для аудита и переноса данных. **Это требование к будущему адаптеру, не подтверждение уже работающего PhysX auto-rig.**

- Считывать bone hierarchy, parent-child, bind/current transforms, доступные collision shapes, массы, joint types/limits; проверять валидность и единицы измерения. Дополнительные визуальные/декоративные кости не обязаны становиться отдельными rigid bodies.
- Строить PhysicsRig из пригодных физических костей, сохраняя animation-only кости; для моделей без достаточных физических метаданных требовать явный профиль/маппинг либо безопасный ODE fallback. **Не обещать** корректный ragdoll для произвольной модели только из-за наличия костей.
- Поддерживать замену модели и новые качественные скелеты без правки C++ для каждого заранее известного bone name **при совместимых данных и валидном профиле**; изменение топологии, дополнительные конечности, IK и joints требуют отдельных проверок.
- Учитывать отдельные rigs мутантов после NPC ragdoll P2/P3; не считать humanoid rig универсальным. Контролировать animation→PhysX pose/velocity handoff, распределение масс, коллизии, lifetime, save/load и отсутствие двойной симуляции.
- Гейты: P-S0 read-only аудит текущего model-driven ODE shell; P-S1 один реальный NPC с auto-built PhysX shell по его физическим данным (совместно с P2); P-S2 замена на совместимую модель с иной детализацией костей; P-S3 разные скелеты/мутанты только после стабилизации P3 и профильных тестов. Classic ODE fallback и DX11 остаются обязательными.

**Приёмка:** тестовый набор минимум из стандартной модели NPC, совместимой модели с дополнительными animation-only костями, модели с изменённой физической иерархией и модели с неполными данными. Для каждого случая записать результат (автосборка / нужен профиль / fallback), логи причин отказа, визуальные и collision evidence, регрессии DX11/DX12. **PLANNED / NOT IMPLEMENTED.**

**Переносимость с первого дня:** `PhysicsCore` и `PhysicsPhysX` не зависят от OGSR, IX-Ray, ODE и DirectX. `PhysicsAdapterOGSR` подключает данные костей/коллизий/игровой цикл/анимацию OGSR; после доказанного игрового результата создаётся `PhysicsAdapterIXRay` для того же ядра. Это планируемая вторая интеграция, не заявленная готовая совместимость. Никакого согласованного сотрудничества с IX-Ray Team пока нет.

**Сохранность:** ODE остаётся стандартным backend и fallback; ни одна физическая оболочка не симулируется одновременно ODE и PhysX. Для первого ragdoll PhysX получает статический collision mesh уровня, без обещания полноценных контактов с динамическими ODE-объектами. Не менять глобальные `CPHWorld`/`CPHIsland`, не ломать DX11 и не блокировать DX12 F4.0. Специальные пути save/load, сеть, анимационные переходы, визуальные кости, удаление объектов и смена уровня требуют тестов до production-включения.

| Подэтап | Реализация | Гейт |
|---|---|---|
| **P0 — аудит ragdoll и baseline ODE** | Проверить `CCharacterPhysicsSupport::CreateSkeleton/CreateShell/EndActivateFreeShell`, `CPHShell`, `CPHJoint`, игровые shape/joint data, save/load и pose callbacks. Pin PhysX SDK/лицензии и определить contract. | Статический аудит с путями/функциями и воспроизводимые ODE тесты; без массового рефакторинга. |
| **P1 — переносимый CPU ragdoll harness** | Собрать минимальное `PhysicsCore/PhysicsPhysX` вне OGSR, поднять физический скелет, суставы и столкновение со статической поверхностью. Сравнить reduced-coordinate articulation и D6 joints для X-Ray rig. | Стабильные pose/velocities, лимиты суставов, fixed-step, init/shutdown и lifetime; тестовый ящик не заменяет этот гейт. |
| **P2 — первый PhysX ragdoll в OGSR DX11** | Опционально переключить одного сталкера с анимации на PhysX shell, скопировать начальную позу/скорость и вернуть bone transforms в OGSR; импортировать статический collision mesh уровня. | Воспроизводимое видео/лог реального DX11 runtime; ODE fallback, отсутствие двойной симуляции, отсутствие крашей. |
| **P3 — стабилизация игрового ragdoll** | Настройка масс, суставов, контактов, коллизионных фильтров, корректная очистка, load/reload, save/load и производительность. | Независимая проверка кода и матрица тестов, обнаруженные ограничения записаны; режим off работает как прежде. |
| **P-C0 — аудит существующей физики мутантов** | После подтверждённого P2/P3 NPC ragdoll изучить фактические CBaseMonster, movement/animation controllers, ODE character support, IKLimbsController, видовые анимации, конфигурации и игровые модели. Определить, где реальное проскальзывание лап, ошибки опоры, рельефа и инерции, а где намеренная неестественная пластика. | Матрица по видам с исходными анимациями, видео baseline, кодовыми ссылками и списком подтверждённых дефектов; ничего не переписывать с нуля. |
| **P-C1 — аккуратное улучшение опор и сцепления** | Расширить существующие IK/ODE/animation механизмы только где они применимы: постановка лап, контакт с грунтом, склоны, повороты, синхронизация скорости и анимации. Сохранить оригинальные походки, атаки, ритм и лор каждого вида; начать с кабана, затем проверить слепых псов. | Сравнение Classic/Enhanced в одинаковых сценах; нет проскальзывания, неверных опор, повреждения AI-path, attack timing и hitboxes; feature flag и rollback. |
| **P-C2 — видовая инерция и реакции** | Настроить разные профили массы, баланса, контактов, прыжков и приземлений без универсальной процедурной походки. Физика поддерживает авторские анимации, не заменяет их. | Игровые тесты на рельефе, препятствиях и в бою для кабана, пса, кровососа, снорка, псевдогиганта; измеримые улучшения без потери характерной пластики. |
| **P-C3 — PhysX ragdoll мутантов (позже)** | После стабилизации NPC ragdoll и P-C0–P-C2 адаптировать PhysX shell для подходящих скелетов мутантов; отдельно проверить кости, суставы, массы, контакты и ODE fallback. | Реальный игровой runtime-test по каждому rig, корректный animation→ragdoll handoff, отсутствие двойной симуляции и регрессий DX11/DX12. |
| **P4 — перенос ragdoll в IX-Ray** | Изучить фактический IX-Ray, создать отдельный adapter и собрать ту же версию portable core. | Отдельный build и реальный IX-Ray runtime-test; лишь после них portability PASS. |
| **P5 — расширение ragdoll** | Другие скелеты человека, потом мутанты и особые оболочки; адресные контакты с legacy объектами. | Матрица игровых/визуальных регрессий для каждого rig. |
| **P6 — перенос physics character movement (позже)** | Игрок, затем гибридные NPC, прыжки/лестницы/приседания/склоны. | Независимые gameplay/AI baseline tests и fallback. |


**После NPC ragdoll — направление P-C: Enhanced Creature Physics (PLANNED).** Улучшать уже существующие механизмы X-Ray, а не заменять оригинальную анимацию мутантов новой физической походкой. Сохранять авторскую неестественность, устрашающий характер и лор. Начинать **после игрового NPC ragdoll P2 и его стабилизации P3**; P-C не блокирует DX12 F4.0 и не подменяет текущие P0–P6.

**Первый сквозной критерий успеха:** один физический скелет NPC в OGSR DX11, созданный из исходной модели и игровой позы, симулируется PhysX и правильно отображается в мире; весь остальной gameplay остаётся на ODE. Производственные гарантии P3 не объявлять выполненными после P2.

**Ссылка:** [Portable PhysX ADR](physics-portability-adr.md). **Статус P (2026-11-11):** G5.0 owner-approved PhysX source-only PR #1 MERGED; unchanged engine tree `61f6403ae8997121085c8a602bb11117822ccb7a`. S1 one and S2 two real human PhysX ragdolls + third ODE fallback PASS WITH NOTES. **S2R1 apparent live-2 disconnect hang traced to a test-only harness early-return before `phaseDisconnectWait`; S2R2 independent PASS WITH NOTES**, 0/1/2 live & release/off 2×2 queued level transitions in source-equivalent Windows logs, lease0, no production fix. Final feature-on PDB and binary independently matched; six raw perf CSV independently recomputed, ~30 FPS pacing and true uncapped production perf unverified. **Owner decision 2026-11-11: [single postmerge direct-16 real-human S3R test](p3.3g5.1-s3-direct-16-human-validation.md) AUTHORIZED / NOT RUN; 4/8 now internal checkpoints, not sequential independent acceptances.** PhysX default-on, new production implementation/merge, mutants, living locomotion and 32/40 repeat NOT AUTHORIZED. Test-only changes remain outside production.

### P-M — Индивидуальная масса NPC и подвижность экипировки (решение 2026-10-25; PLANNED)

**Принцип:** *масса определяет реакцию персонажа на физические воздействия, а экипировка и её механизмы — насколько хорошо он может эту массу перемещать*. Не связывать скорость ходьбы напрямую с общей физической массой.

- **Индивидуальная масса тела NPC:** при создании сталкера назначать устойчивое значение в ориентировочном диапазоне **65–80 кг** (проектный пример; уточнять по балансу). Не выбирать случайную массу заново каждый кадр или при загрузке сохранения.
- **Экипировка:** физическая масса = масса тела + физически учитываемая масса надетой брони/снаряжения. Пересчитывать при экипировке/снятии; согласовать с inventory, исключить двойной учёт. Массы костюмов, груз и конкретные игровые коэффициенты определить после проверки баланса.
- **Раздельные параметры:** `physical_mass` отвечает за инерцию, контакты, внешние импульсы и ragdoll; `mobility_profile` — за желаемую скорость, ускорение, торможение и манёвренность. Сама большая масса **не обязана** снижать скорость NPC.
- **Обычная тяжёлая броня:** может *слегка* замедлять ходьбу/ускорение и менять манёвренность как отдельный настраиваемый игровой эффект.
- **Исправный экзоскелет:** собственная масса **увеличивает физическую инерцию**, но приводы **компенсируют нагрузку при передвижении**: обычная скорость ходьбы **не ниже** базовой скорости того же NPC без брони. Ускорение/стабилизацию настраивать отдельно. Износ приводов — необязательное позднее расширение.
- **Толчки и отдача:** при одинаковом реально приложенном импульсе тяжёлый NPC получает меньшее изменение скорости (`Δv = J / m`). Раздельно исследовать удар по живому NPC, его анимационную реакцию, отдачу собственного оружия и расчёт урона. **Не уменьшать урон автоматически пропорционально массе** и не переводить живых NPC безусловно в ragdoll.
- **Ragdoll:** суммарная масса тел скелета согласуется с массой персонажа и экипировкой; отдельно настраиваются массы костей, моменты инерции и суставы. Не симулировать одну оболочку одновременно ODE и PhysX.
- **Совместимость:** по умолчанию сохранять исходное поведение при выключенном feature flag. Проверять AI-навигацию, лестницы, прыжки, приседание, анимации, save/load и сеть; не затрагивать DX11/R4 и DX12 renderer ради механики.

| Подэтап | Реализация | Гейт |
|---|---|---|
| **P-M0 — ODE mass/movement baseline (READ-ONLY)** | Аудит `CPHMovementControl`, `CPHSimpleCharacter`, гибридного AI movement, контактов/импульсов, `CCharacterPhysicsSupport`, shell и конфигураций брони. Установить влияние массы на силу, торможение, hit и состояния. | Карта зависимостей и воспроизводимые измерения исходной ODE; не считать hit reaction NPC реализованной без проверки. |
| **P-M1 — opt-in профиль массы на ODE** | Устойчивый `CharacterMassProfile` (рабочее название): индивидуальная масса, экипировка, отдельная мобильность/компенсация; один тестовый NPC без изменения остальных. | Скорость и управляемость там, где требуется, сохранены; проверены смена брони, save/load и AI. |
| **P-M2 — контролируемые физические реакции** | Проверить/реализовать передачу внешних импульсов живым NPC без смешивания импульса, анимации, урона и ragdoll; сравнить лёгкую/тяжёлую броню и экзоскелет. | Измеряемая разница реакции при одинаковом импульсе, корректные контакты, отсутствие непреднамеренных рывков/падений. |
| **P-M3 — согласование с PhysX ragdoll** | Передавать профиль при переходе к PhysX shell; проверять распределение массы по костям, инерцию, импульсы и pose/velocity handoff. | Реальный NPC в OGSR DX11, корректная масса ragdoll, ODE baseline и fallback; после необходимых гейтов P2/P3. |

**Тест-матрица:** базовый NPC ~70 кг и тяжёлый NPC/экзоскелет ~110–120 кг при одинаковом импульсе; базовая ходьба/ускорение без брони vs исправный экзоскелет (скорость ходьбы не снижается); отдельно обычная тяжёлая броня (умеренный штраф); рельеф/лестницы/AI path, экипировка в runtime, сохранение/загрузка, animation → ragdoll. Значения масс — **тестовые примеры**, не утверждённый баланс. Измерять fixed timestep и фактическую передачу импульсов.

**Порядок и статус:** P-M0 можно исследовать параллельно как независимый ODE baseline; P-M1/P-M2 — только после отдельных тестов; P-M3 не подменяет первый P2 ragdoll. **PLANNED / NOT IMPLEMENTED.** Не блокировать F4.0, DX11/R4 и исходные P0–P6.



### P-PA — Physical Animation System / RDR2 reference (2026-12-03; RESEARCH BACKLOG)

**OWNER REQUESTED — закрепить новые наблюдения и источники.** RDR2 (RAGE / NaturalMotion) — дополнительный функциональный ориентир для физически обусловленной анимации, реакций персонажей, IK и взаимодействия с окружением. Это долгосрочное исследовательское направление внутри P, согласованное с P-S, P-M, P-C и поздним P6, **не разрешение на реализацию или изменение текущего порядка работ**. Control/Northlight (hybrid DXR), Metro Exodus Enhanced Edition (dynamic GI), Horizon/Nubis (clouds) и X-Ray/OGSR (игровая семантика, совместимость и атмосфера) сохраняют свои роли. RDR3-каталог не является источником алгоритмов DX12/DXR, V-ENV, облачного ray marching или атмосферного рассеяния.

#### Проверенные источники и границы выводов

[Halen84/RDR3-Native-Flags-And-Enums](https://github.com/Halen84/RDR3-Native-Flags-And-Enums/tree/1049e650690e3eff085988285df310a71af587f3), immutable commit `1049e650690e3eff085988285df310a71af587f3`, tree `1b94192932b1b6cceb615ee765a4805ac3160c85`, reviewed 2026-12-03: полный инвентарь 63 README-файлов; целевое чтение перечислений ниже. Это community reverse-engineered Native API reference, а не исходники RAGE, официальный SDK, реализация NaturalMotion/Euphoria или доказательство внутренней машины состояний. Имена позволяют формулировать гипотезы о возможностях; точная семантика, активность в конкретной версии игры, алгоритмы, lifetime и стоимость не доказаны. В метаданных license=null, в проверенном дереве нет LICENSE: только ссылочный/концептуальный анализ, **без копирования таблиц, числовых ID, кода или игровых assets**, пока не установлены права. Независимая реализация по собственным контрактам OGSR.

| Источник (pinned revision) | Наблюдение / возможное применение |
|---|---|
| [eTaskType](https://github.com/Halen84/RDR3-Native-Flags-And-Enums/blob/1049e650690e3eff085988285df310a71af587f3/eTaskType/README.md) | Имена задач balance, fall/get up, ragdoll, injured-on-ground, slope scramble и animated alignment; NM-префикс предположительно связан с NaturalMotion. Исследовать раздельные режимы физических реакций и восстановления. |
| [CPedMotionStates](https://github.com/Halen84/RDR3-Native-Flags-And-Enums/blob/1049e650690e3eff085988285df310a71af587f3/CPedMotionStates__eMotionState/README.md) | Отдельные start/loop/stop locomotion, crouch, stealth и hit reaction; ориентир для плавных переходов, не готовый motion graph. |
| [eScriptedAnimFlags](https://github.com/Halen84/RDR3-Native-Flags-And-Enums/blob/1049e650690e3eff085988285df310a71af587f3/eScriptedAnimFlags/README.md), [eAnimSceneFlag](https://github.com/Halen84/RDR3-Native-Flags-And-Enums/blob/1049e650690e3eff085988285df310a71af587f3/eAnimSceneFlag/README.md) | Управление приоритетом анимации/физики, kinematic movement, mover extraction, blend-out, collision-triggered ragdoll, terrain adaptation; точные контракты требуют самостоятельного проектирования. |
| [eIkControlFlags](https://github.com/Halen84/RDR3-Native-Flags-And-Enums/blob/1049e650690e3eff085988285df310a71af587f3/eIkControlFlags/README.md), [eAnimBoneTag](https://github.com/Halen84/RDR3-Native-Flags-And-Enums/blob/1049e650690e3eff085988285df310a71af587f3/eAnimBoneTag/README.md) | Отдельные IK ног, рук, головы, корпуса, weapon grip и two-bone IK; скелетные и PH-теги. Ориентир для model-driven semantic bone mapping, без привязки к чужим ID. |
| [ePedScriptConfigFlags](https://github.com/Halen84/RDR3-Native-Flags-And-Enums/blob/1049e650690e3eff085988285df310a71af587f3/ePedScriptConfigFlags/README.md), [ePedScriptResetFlags](https://github.com/Halen84/RDR3-Native-Flags-And-Enums/blob/1049e650690e3eff085988285df310a71af587f3/ePedScriptResetFlags/README.md) | Флаги источников активации ragdoll, повторной активации, corpse LOD, kinematic physics и slope/stairs probes; разделять постоянную конфигурацию, временное управление и события. Не считать lifetime reset flags установленным. Weather perception flag относится к персонажу, не к рендереру. |
| [Combat attributes](https://github.com/Halen84/RDR3-Native-Flags-And-Enums/blob/1049e650690e3eff085988285df310a71af587f3/Combat__Attribute__Enum/README.md), [Combat floats](https://github.com/Halen84/RDR3-Native-Flags-And-Enums/blob/1049e650690e3eff085988285df310a71af587f3/eCombatAttributeFloats/README.md), [Event types](https://github.com/Halen84/RDR3-Native-Flags-And-Enums/blob/1049e650690e3eff085988285df310a71af587f3/eEventType/README.md), [AI memory](https://github.com/Halen84/RDR3-Native-Flags-And-Enums/blob/1049e650690e3eff085988285df310a71af587f3/_CREATE_AI_MEMORY/README.md), [Scenario flags](https://github.com/Halen84/RDR3-Native-Flags-And-Enums/blob/1049e650690e3eff085988285df310a71af587f3/CScenarioPointFlags__Flags/README.md) | Справочные категории укрытий, обхода, дистанций, событий, памяти и сценариев. Только отдельный future A-Life/AI backlog, не реконструкция алгоритмов и не расширение текущего P. |
| [Animal tuning floats](https://github.com/Halen84/RDR3-Native-Flags-And-Enums/blob/1049e650690e3eff085988285df310a71af587f3/eAnimalTuningFloats/README.md), [Animal tuning bools](https://github.com/Halen84/RDR3-Native-Flags-And-Enums/blob/1049e650690e3eff085988285df310a71af587f3/eAnimalTuningBools/README.md) | Категории страха, преследования и группового поведения; идеи для позднего видового P-C/AI анализа, с сохранением авторской пластики мутантов. |

#### Предлагаемая архитектура OGSR (не утверждение об устройстве RAGE)

- Сохранить существующие `CPHMovementControl`, `CPHSimpleCharacter`, `CPHAICharacter`, `CCharacterPhysicsSupport`, `animation_movement_controller`, `CPHShell` как точки будущего source audit; проверить реальные классы, включая IKLimbsController, skeleton/pose callbacks, material/contact semantics и гибридное перемещение NPC. Не создавать второй movement manager или animation engine без доказанной необходимости.
- Разделять intent/AI, желаемую анимационную позу, IK/контактные цели, физическую симуляцию и итоговый visual pose. PhysX может решать динамику тел/суставов/контактов, но не предоставляет готовую Euphoria: balance controller, выбор реакции, drive targets, blending и recovery — отдельная собственная логика, а не следствие подключения SDK.
- Концептуальные состояния: Animated Locomotion; Physical Hit Reaction; Active Ragdoll/Balance; Full Ragdoll; Recovery/Get Up. Это возможный граф OGSR, не обязательная линейная последовательность: разрешены пропуск стадий и прямые переходы; смерть исключает обычное восстановление. Один авторитетный владелец физического состояния, согласованные поза и скорости, однозначный handoff без двойной симуляции ODE/PhysX одной оболочки. Разделять игровые damage/AI events, импульс и визуальную реакцию.
- IK — независимые leg/foot placement, hand/weapon/interaction targets, head/look-at и torso; сначала исследовать уже имеющиеся механизмы и реально доступные rig/animation assets. Не требовать RDR2-скелеты или массовую конвертацию X-Ray assets. P-S model-driven shell/semantic mapping и P-M масса/мобильность остаются основой. P-C сохраняет видовые движения, attack timing, hitboxes и лор.

#### Возможные исследовательские пакеты (рабочие названия, не новые обязательные milestones)

| Пакет | Условие и цель |
|---|---|
| PA-01 | Read-only аудит существующей skeleton/animation/IK/ODE архитектуры, baseline и реальные rig/animation coverage; отдельное разрешение на запуск. |
| PA-02 | Согласование анимационного handoff с принятым PhysX ragdoll, pose/velocity continuity и fallback; использовать P-S/P3, не дублировать текущий G5. |
| PA-03 | Адресные IK улучшения опоры, рук, головы, корпуса и weapon grip; переиспользовать существующие IK, P-C где применимо. |
| PA-04 | Опциональные частичные физические реакции тела, не менять damage semantics и не переводить живого NPC безусловно в ragdoll; согласовать P-M. |
| PA-05 | Исследование Active Ragdoll: управляемые суставы, ограниченные drive targets, устойчивость, бюджет и безопасный handoff; только отдельное решение после базовой физики. |
| PA-06 | Балансирование, падение, выбор подходящей recovery/get-up анимации с проверкой земли/препятствий. |
| PA-07 | Анимационное взаимодействие с дверями, лестницами, предметами и рельефом на существующих игровых контрактах. |
| PA-08 | Physics/animation LOD, sleep/wake и масштабирование на реальных группах NPC с измерениями CPU и плавности. |

**Гейты будущей приёмки:** baseline Classic/Enhanced, feature-off parity и rollback; model/rig fallback; ground/foot contact, уклоны/ступени/лестницы, непрерывность позы/скорости и hitboxes; отсутствие двойной симуляции, NaN, нестабильных суставов и опасных повторных переходов; save/load, network semantics по применимости, spawn/despawn, unload/reload, animation cancellation и single-owner teardown; измеренный CPU fixed-step/animation budget и визуальная проверка владельцем на настоящих NPC. Пороговые значения и порядок реализации определить отдельным design review, не заимствовать из RDR2. Никаких новых результатов тестов или PASS этим решением не заявляется.

**Текущие ограничения неизменны:** ODE primary и Classic fallback, существующий opt-in PhysX ragdoll и текущие P/G5/EH-5 gates, без замены физики живых персонажей, без нового default-on, массового rollout или mutant implementation по этому разделу. Не блокировать F4.4/F4.5, F4-PBR/V-ENV, ARCH/EH и G/DXR; не менять shipping defaults, бюджеты, текущие задания, статусы или HOLD. PA-01–08 — PROPOSED / NOT STARTED / NOT AUTHORIZED FOR IMPLEMENTATION. Отдельная приёмка и решение владельца обязательны перед каждым новым implementation scope.


## Направление VFX — базовая физика среды → улучшение аномалий (решение 2026-10-25; PLANNED)

**Порядок обязателен:** сначала модернизировать родные эффекты X-Ray (огонь, дым, искры, вода, лужи и реакции на ветер/геометрию), сохраняя игровые события и оригинальные эффекты; **только затем** использовать общую систему для электрических, огненных и гравитационных аномалий. Не писать второй независимый particle engine для аномалий. Это отдельный трек, не блокирующий DX12 F4.0 и PhysX NPC ragdoll.

**Платформенная стратегия:** NVIDIA Advanced — исследовать NVIDIA Flow для локального объёмного огня/дыма и PhysX GPU/PBD там, где он действительно применим и поддерживается SDK/GPU; не считать Flow частью PhysX и не обещать автоматическую совместимость. AMD/другие GPU — **временно** сохранять исходные огонь/воду/частицы и доступные универсальные улучшения без CUDA; DX11 Classic — обязательный рабочий fallback. После NVIDIA-пути отдельно разработать vendor-neutral DX12 compute-альтернативу для AMD и других GPU. Возможности определять по фактическим feature checks, а не только по названию производителя. Все пути должны сохранять одинаковую игровую механику и урон.

**Лужи:** дешёвый отдельный класс водных эффектов — отражение, рябь и локальные брызги при необходимости; **не** запускать полноценную жидкостную симуляцию для каждой лужи, в том числе на NVIDIA. Для больших водоёмов и локальных всплесков предусмотреть разные уровни детализации и бюджеты GPU/VRAM.

| Этап | Работы | Приёмка |
|---|---|---|
| **VFX0 — аудит родных эффектов** | Проверить particle engine, конфиги/геймдату, ZoneCampfire, wind API, огонь, дым, воду, лужи, взаимодействия с объектами, освещение и DX11/DX12 render paths. | Карта кода и эффектов, видео baseline, измерения CPU/GPU/VRAM, список совместимых API и лицензий; не объявлять функции SDK реализованными. |
| **VFX1 — базовый огонь/дым/искры** | Улучшить существующие emitters и реакции на ветер/геометрию. Изолированный NVIDIA Flow DX12 prototype для объёмного огня и дыма; лёгкий исходный/универсальный fallback. | Костёр в игровом окружении, ветер меняет дым/искры; нет регрессий тайминга, света, звука и gameplay, сравнение Classic/Enhanced/Advanced. |
| **VFX2 — вода и упрощённые лужи** | Сохранить базовую воду X-Ray, добавить недорогие рябь/брызги/контакты; исследовать PhysX GPU/PBD только для ограниченных локальных жидкостных эффектов на поддерживаемых NVIDIA. | Раздельные профили луж/водоёмов/всплесков, отсутствие массовой дорогой симуляции, измеренные GPU/VRAM бюджеты и fallback. |
| **VFX3 — универсальная альтернатива AMD** | После первого рабочего NVIDIA Advanced исследовать и внедрить vendor-neutral DX12 compute-эффекты огня/дыма/частиц и локальной воды без CUDA. Старые функции AMD — временное решение, не целевое качество. | Тесты на AMD и NVIDIA, feature detection, сравнение качества/производительности; отсутствие NVIDIA-зависимости в общем API эффектов. |
| **A-VFX0 — аудит аномалий** | Только после доказанного базового VFX1/VFX2 изучить CustomZone, FryupZone, TorridZone, GraviZone, ParticlesObject, idle/awake/blowout/bolt события и реальные игровые ассеты. | Матрица оригинальных аномалий, привязка визуальных эффектов к существующим gameplay событиям и эталонные видео. |
| **A-VFX1 — электрические аномалии** | Процедурные DX12 молнии, ветвления, вспышки и свет; не симулировать дуги как rigid bodies PhysX и не менять игровую зону поражения. | Сохранены тайминги урона/звука/болта, Classic fallback, нет ложных игровых коллизий. |
| **A-VFX2 — огненные/гравитационные аномалии** | Переиспользовать VFX огонь/дым/искры/ветер для огненных; локальные поля частиц/пыли и визуальные вихри для гравитационных. | Оригинальные механики, характер и ритм аномалий сохранены, сравнение Classic/Enhanced/Advanced и замеры производительности. |


### VFX-AMD — предварительная оценка NVIDIA vs AMD, временный режим и риски (2026-10-25; PLANNED)

**Граница подтверждения:** это вводная инженерная оценка, **не измерение** на реальных GPU и не обещание совместимости. До выбора конкретных версий SDK, тестовых видеокарт и прототипов нельзя утверждать точные FPS, миллисекунды, расход VRAM или сроки. Flow и PhysX GPU — разные технологии; поддержку Flow на AMD проверять по выбранному backend/SDK и реальным тестам, а не выводить из наличия DX12.

| Компонент | NVIDIA: первый этап | AMD: первый этап | Целевое состояние |
|---|---|---|---|
| CPU PhysX rigid bodies / ragdoll | Доступен без CUDA при корректной интеграции | Тот же CPU PhysX без CUDA | Единая игровая физика независимо от GPU |
| PhysX GPU / CUDA PBD fluid | Исследовательский прототип только на поддерживаемых NVIDIA | CUDA backend недоступен напрямую; исходная вода/локальные эффекты | Универсальная DX12 compute альтернатива для локальных жидкостей либо упрощённая визуальная симуляция |
| NVIDIA Flow fire/smoke | Проверить DX12 backend, SDK, совместимость и производительность | **Не объявлять неподдерживаемым без проверки:** возможная переносимость DX12 пути зависит от версии и backend | Предпочесть переносимый backend, если доказан; иначе независимая DX12 compute реализация |
| Частицы, искры, ветер, электрические дуги | Универсальные DX12 shaders плюс опциональные advanced эффекты | На старте старые эффекты + безопасные общие DX12 улучшения | Единый GPU particle/lightning pipeline с профилями качества |
| Лужи | Упрощённые рябь/отражения/брызги | Та же облегчённая система | Не симулировать каждую лужу как PBD-жидкость |

**Вводный расчёт нагрузки (гипотезы для бюджетирования, не бенчмарки):**
- Для 60 FPS весь кадр имеет **16,67 мс**, для 30 FPS — **33,33 мс**. Дополнительный VFX-pass конкурирует с DX12/DXR освещением, тенями, прозрачностью и постобработкой; он не получает весь бюджет кадра.
- Пример проектного лимита **+1,0 мс GPU** на один локальный advanced эффект при 60 FPS составляет **около 6%** от бюджета кадра; **+2,0 мс** — около **12%**. Это **предлагаемые пороги исследования**, а не измеренная стоимость Flow/PhysX. При нескольких эффектах учитывать их суммарную стоимость и пики.
- Для объёмной сетки удвоение разрешения **по каждой из трёх осей** даёт до **8× больше ячеек** при равной плотности и без учёта sparse-оптимизаций; реальные время/память зависят от solver, активных блоков, формата данных и числа итераций. Нельзя напрямую переносить этот коэффициент на FPS.
- Прототипировать уровни качества с фиксированными ограничениями на активные источники, частицы, объёмные области, разрешение, iterations, GPU memory; отключать/упрощать дорогие эффекты при перегрузке, не изменяя игровую логику.

**Временная политика AMD:** на первых этапах сохранять рабочие классические огонь, дым и воду и добавлять лишь общие эффекты, которые реально прошли AMD GPU тест. Отсутствие CUDA означает отсутствие **CUDA backend**, а не отсутствие вычислительных блоков или невозможность GPU симуляции на AMD. Это **временный компромисс**, с отдельным обязательным этапом VFX3 и последующим повышением качества; не обещать сроки до профилирования.

**Возможные последствия и меры:** (1) визуальный разрыв NVIDIA/AMD — показывать режимы Classic/Enhanced/Advanced, документировать ограничения и план сокращения разрыва; (2) рост GPU/VRAM, особенно в сценах с несколькими кострами и аномалиями — per-frame budgets, LOD, culling и лимит одновременных симуляций; (3) vendor lock-in и обслуживание двух backend — единый Environmental VFX API и тесты одинаковых событий; (4) DX12↔CUDA interop, синхронизация ресурсов и драйверные различия — изолированный прототип, измерение копирований/барьеров, отказ от недоказанных предположений; (5) расхождение визуальной и игровой физики — authoritative gameplay на старых системах, advanced VFX только визуальные; (6) поломка DX11 fallback — отдельная regression matrix.

**Гейт перед обещаниями:** зафиксировать версии NVIDIA Flow/PhysX, лицензии, список NVIDIA/AMD GPU, проверить runtime capability detection; замерить p50/p95 GPU ms, VRAM, CPU overhead, стабильность и качество на одинаковых сценах (один костёр, несколько костров, вода/лужи, затем аномалии). Только после этих измерений оценивать реальные преимущества и стоимость универсального AMD пути.

**Статус:** PLANNED / NOT IMPLEMENTED. Реализация, приёмка и независимое GPU evidence потребуются отдельно.


## Направление AUDIO — Enhanced X-Ray Audio (решение 2026-10-25; PLANNED)

**Цель:** улучшить существующий звуковой движок OGSR/X-Ray, **не переписывая его с нуля**. Сохранить OpenAL/OpenAL Soft, оригинальные звуковые события, пространственное позиционирование, звуковую память AI, акустическую геометрию SOM и EAX/EFX, если соответствующие пути подтверждены аудитом. Улучшения звука не должны зависеть от DX12, PhysX, CUDA или производителя GPU и не блокируют DX12 F4.0.

**Основание для планирования:** предварительный статический аудит `xrSound/SoundRender_Core.cpp`, `SoundRender_CoreA.cpp`, `SoundRender_TargetA.cpp`, `SoundRender_Core_Processor.cpp`, `SoundRender_Emitter.cpp`, `SoundRender_Source_loader.cpp`, `SoundRender_Environment.cpp`, а также точек интеграции в `xrGame`. В коде присутствуют OpenAL-источники и параметры затухания, `geom_DB.ray_query` / `geom_SOM` для окклюзии, обработка звуковых целей и потоковая OGG-загрузка. **Наличие кода не является runtime PASS**: поведение, конфигурация и фактическое включение функций требуют проверки.

| Этап | Реализация | Критерий приёмки |
|---|---|---|
| **AUDIO0 — read-only аудит и baseline** | Проследить `xrSound` → OpenAL backend → `xrGame` и AI sound memory, приоритеты emitters/targets, `geom_SOM`, EAX/EFX, OGG streaming, параметры `psSoundTargets` и буферов; сверить конфиги, реальные ассеты и версии библиотек. | Карта вызовов с путями/функциями; воспроизводимые тестовые сцены (коридор, улица, дверь/стена, много NPC, дождь/аномалии), CPU/память/latency/voice counts и аудиозаписи Classic baseline. |
| **AUDIO1 — надёжность и численная устойчивость** | Проверить нулевую/малую дистанцию в `get_occlusion_to/get_occlusion`, контракты `Fvector::div`, некорректные OGG/seek/read, lifetime звуков, device reopen при активных потоках и EFX; исправлять только доказанные ошибки. | Unit/integration тесты совпадающих позиций, испорченных файлов, переключения аудиоустройства и остановки/рестарта потоков; без падений и регрессий. |
| **AUDIO2 — улучшенная окклюзия и материалы** | Расширить текущие `geom_SOM`/ray-query механизмы частотно-зависимым ослаблением (например, low-pass через препятствия), с совместимостью со старыми SOM и сохранением legacy scale при отсутствии данных. | A/B тесты бетон/лёгкая преграда/открытая линия видимости; контролируемая разница спектра и громкости, стабильность при перемещении, ограниченный CPU budget. |
| **AUDIO3 — окружения и реверберация** | Исследовать существующие EAX/EFX environment transitions, зоны помещений/тоннелей/подвалов, отражения и плавные переходы; не обещать полноценную wave acoustics без отдельного прототипа. | Сравнение Classic/Enhanced в помещениях и на улице, тесты устройств/OpenAL Soft, без резких скачков и с корректным fallback при отсутствии расширений. |
| **AUDIO4 — масштабирование и профилирование** | Измерить фактическую систему `priority()`, `psSoundTargets`, OGG buffering и стоимость acoustic ray queries; внедрять voice budgeting, query caching и LOD только по профилю. | Сцены с множеством NPC/выстрелов/аномалий/дождём, p50/p95 CPU time, количество активных/виртуальных voices, underruns, отсутствие потерь критичных звуков. |
| **AUDIO5 — расширенное распространение (исследование)** | Оценить ограниченные отражения, дифракцию за углами и акустические материалы, используя существующую геометрию уровня; API не связывать с DX12. | Изолированный прототип, бюджет CPU/памяти, проверка слышимости и AI; решение о внедрении только после сравнения с AUDIO2–AUDIO4. |

**Инварианты:** звук и AI должны получать согласованные игровые события, но визуальная/акустическая детализация не должна скрытно менять поведение NPC; DX11 и Classic fallback обязательны; исходные аудиоресурсы и узнаваемая атмосфера Зоны сохраняются. Использовать feature flags и сравнение Classic/Enhanced. Нельзя считать `psSoundTargets = 256` доказательством 256 одновременно слышимых звуков, а номинальные три блока по 400 мс — задержкой старта 1,2 с без runtime измерений.

**Статус:** PLANNED / NOT IMPLEMENTED. Первый следующий шаг — AUDIO0, без преждевременной замены OpenAL backend.


### F4.5 — Native DX12 HUD / UI (production design)

> Историческое архитектурное дополнение; текущий статус по A–D — в актуальной матрице F выше.

[Architecture and source investigation](dx12-f45-hud-ui-architecture.md), pinned to 36fd6a4670fc79d8daa837860db56631d390be3b. **IMPLEMENTATION STARTED (A command core, not native UI rendering).** A: native menu/loading/game UI frame modes, actual UI and font backend; B: animated first-person HUD with correct transforms/depth/skin and required HUD Contact Shadows (IX-Ray-inspired screen-space ray marching using HUD depth/projection; sun and relevant local-light visibility, stable filtering, no 2D UI occlusion; DXR optional later); C: scopes, 3D item UI, dynamic textures/video and composition; D: runtime parity/lifecycle/performance. No new prototype scene quotas, no second swapchain, no R4 UI framebuffer copy. Retain XML/LTX/Lua and input behavior. Native frame must support no-level menu/loading, preserve single owner and fence/descriptor lifetimes, and stop relying on forced startup menu close once native UI exists. Existing R4 and prypiat remain unchanged. Windows/GPU NOT RUN.

**F4.5-B contact-shadow gate:** required alongside animated hands/weapon, not postponed to DXR. See [HUD Contact Shadows design and acceptance](dx12-f45-hud-ui-architecture.md#f45-b--hud-contact-shadows-required). Reference IX-Ray `7b74303e`; tune quality and sampling against actual OGSR assets, without copying hard-coded reference parameters. PLANNED / NOT IMPLEMENTED; Windows/GPU NOT RUN.


### F4.3 — Hybrid shadow evolution (IX-Ray comparison, production)

> Исторические incremental checkpoints, сохранены для provenance. Текущий порядок B3c2/B3d и baseline — в актуальной матрице F выше.

[Implementation plan and current PCF delta](dx12-f43-hybrid-shadow-evolution.md). Preserve 1–4 CSM, receiver-plane mode, immutable GR preparation and ordered per-view DX12 recording. P0: paired comparison-sampler box PCF3/5 and new PCF7 (source implemented; CPU math PASS; GPU pending). P0-B1 adaptive logical admission/resolution planner implemented and CPU-tested (2048 synthetic candidates; GPU/runtime still banked). P0 next: physical adaptive local shadow allocation (resolution/coverage/hysteresis, budgeted pages, point groups atomic, eliminate fixed candidate and bank topology quotas; no silent fail-open), scalable light admission and per-view metadata/recording. P1: caster visibility, guard bands, vegetation/LOD and depth reuse only when proven safe. F4.5-B retains HUD contact shadows; DXR contact/soft shadows later. No replacement of existing CSM/GR architecture. Windows/GPU acceptance pending.


**F4.3-P0-B2a:** CPU frame-slot placement implemented: resolution-tiered array pages, complete spot/point groups, stable ranges, whole-page budget and explicit create/retire/denied results, completed-fence gate. [Details and limitations](dx12-f43-hybrid-shadow-evolution.md#p0-b2a-frame-slot-shadow-page-placement-cpu-implemented). Native D3D12 resource manager/descriptor binding, global budget reconciliation and scalable GPU light/view metadata still pending; existing banked runtime unchanged. No new Windows/GPU validation.


**F4.3-P0-B2b:** real D3D12 shadow page resource owner source implemented: adapter-specific allocation sizes, DXGI budget observation, committed depth arrays, per-slice DSV/page SRV, transactional staging, completed-fence protection and terminal quarantine. [Implementation contract and WARP fixture](dx12-f43-hybrid-shadow-evolution.md#p0-b2b-physical-d3d12-shadow-page-owner-source-implemented-gpu-validation-pending). Windows/WARP NOT RUN; not yet wired to the native scene; next global budget/descriptor and variable GPU metadata/view scheduling integration. Existing banked fallback and R4 unchanged.


**F4.3-P0-B3a:** native local light/projection arrays migrated out of FrameCB into growable per-slot structured upload SRVs t13/t14. CBV stride 3328 -> 768 bytes; unchanged CSM and legacy banked shadow mapping. [ABI and validation](dx12-f43-hybrid-shadow-evolution.md#p0-b3a-native-structured-light-and-projection-buffers-source-integrated). CPU reference PASS 84834; MSVC/FXC/WARP/runtime NOT RUN. CPU capture cap 16 and shadow recording cap 28 remain; next dynamic capture/admission, page-aware GPU metadata, scalable GR views and clustered lighting research. Do not label this full removal of runtime limits.


**F4.3-P0-B3b:** native capture changed from top-16 to all eligible supported world point/spot lights from frustum/near queries; dynamic ID-sorted snapshots and unbounded-by-prototype legacy-bank candidate list replace fixed arrays and 32-bit eligibility mask. CPU PASS (690739 allocator assertions; 8192 synthetic capture records), [scope and pressure caveats](dx12-f43-hybrid-shadow-evolution.md#p0-b3b-dynamic-native-light-capture-and-legacy-bank-candidate-admission-source-integrated). Windows/FXC/WARP/game runtime NOT RUN. Legacy physical banks/28 projection IDs remain; default unassigned shading may leak, existing suppression A/B available. Next page-aware GPU metadata/descriptor/global budget and scalable GR views, then clustered light lists for dense scenes.


**F4.3-P0-B3c1:** native projection ABI now carries physical page/slice/resolution/group metadata (t14 stride 80 bytes). Staged physical page manager exposes deterministic mapping and CPU SRV handles. CPU address test PASS (256 pages, 2048 projections, 100 shuffled layouts); Windows/FXC/WARP NOT RUN. Legacy single-page rendering remains active; adaptive multi-page descriptor heap/lifetime, actual page allocation in native frames and scalable GR/timing still pending. [Contract](dx12-f43-hybrid-shadow-evolution.md#p0-b3c1-logical-projection--physical-page-address-abi-source-integrated-multi-page-rendering-pending). Clustered Lighting follows correct multi-page integration, not yet implemented.

### Cross-cutting DX12 architecture — modularity (owner approved 2026-11-27)

**ACCEPTED / MANDATORY FOR FUTURE NATIVE DX12 CHANGES.** See [Modular production architecture ADR](dx12-modular-production-adr.md) and [AGENTS.md](../AGENTS.md). Bridge and StaticScene retain orchestration/integration responsibilities; substantial feature implementation moves incrementally into focused modules with explicit ownership, dependency direction, frame/fence lifetime, immutable GR inputs and independently reviewable regression evidence. Reuse shared infrastructure, preserve R4/DX11 and Production First; no arbitrary file-size or scene-content quotas. B3c2 starts with focused descriptor management coordinated with existing material bindings and native frame owner. No blanket rewrite, no implementation or new test result claimed by this decision.
