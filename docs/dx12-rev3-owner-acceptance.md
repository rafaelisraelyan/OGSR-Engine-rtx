# OGSR RTX — Gameplay Recovery rev. 3: Owner Acceptance & Open Issues

**Текущий статус — PARTIAL / PUBLISHED FOR ARCHITECTURAL REVIEW.** Игровой кандидат [`8c37dbe66`](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/commit/8c37dbe66803d38801f4d27e16c63bc06f79aaf8), дерево `4b3f2d2bd2f0f4b00ed4a97e9ab19e1c64faf443`. Последняя оценка владельца и условия дальнейшего ревью приведены в разделах 8–10. [Матрица покрытия](dx12-rev3-recovery-coverage.json)

## Исторический протокол от 5 декабря 2026 года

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

## 5. Production follow-up после `60aab771e`

Выше зафиксирована историческая игровая приёмка `b0324a654` от 5 декабря 2026 года. Для нового исходного снимка результаты ниже относятся к техническим проверкам. Отдельная игровая оценка владельца предстоит.

- **Glass Forward и частицы.** В сохранении Jupiter объект `1926` соответствует `brkbl#28`, child 0, 65 вершин и 144 индекса. Следующий подтверждённый профиль `1937` соответствует `brkbl#39`. Оба используют `models/window` и `glas/glas_dirt`. Stock `shaders.xr` задаёт `CBlender_Model_EbB` с Alpha-Blend и `sky/sky_cube_weapons`. Отдельный штатный `models_xmonolith` сочетает цвет и distortion. Для записи стекла Native использует реальные привязки выбранного `SPass`. GPU-стенд на двух слотах проверяет Water/Glass/Particles и различает cubemap, направление отражения, alpha, туман и порядок. Mixed-order plan проверяет полноту particle ranges.
- **HUD.** Исправлены линейный домен ambient обычного HUD и допуск near receiver в CSM. Адресные GPU-проверки проходят на RTX с GBV. Точность полного набора штатных материалов оружия и временная стабильность теней остаются игровыми гейтами. Для штатного Detector 1 Native регистрация OGF, текстуры и геометрии подготовлена при загрузке уровня. Первое и повторное извлечение требуется измерить в новой сессии.
- **Вода.** Рефракция проверяет глубину всех текселей смещённого билинейного footprint. Утечка переднего плана в двух тестовых сценах снизилась до нуля. Строгий SSR ViewMode 49 и адресные проверки волн прошли. Для неустойчивых шагов, попаданий и основания пламени требуется привязанная к кадру трасса конкретного события и эмиттера.
- **CPU и pacing.** R4 переиспользует индекс статических visual ID до выгрузки уровня. Равенство lookup, смена уровня и относительный CPU эффект проверены отдельно. Анализ 44 041 gameplay Present подтверждает частоту около 30 FPS при нулевом лимитере движка. Для атрибуции остаются ETW на нужном swapchain, события display/drop и сопоставленные интервалы CPU и Present. GR Serial/Parallel/Verify прошли на синтетических World/HUD входах. Порядок TTAPI, затрагивающий live gameplay и simulation, сохранён.
- **Открытые гейты.** Combined WARP GBV остаётся FAIL/HOLD. Статический World Distortion требует фактического выбранного stock или modded E[4] writer для проверки полного входного контракта. `BODY-1` остаётся ASSET BLOCKED, `ARCH-8` остаётся HOLD, `F4.4/F4.5` остаются PARTIAL. Гейты нового снимка перечислены в [coverage](dx12-rev3-recovery-coverage.json).

## 6. Приёмка владельца от 6 декабря 2026 года, кандидат `9acf326d`

Ветка `integration/dx12-unified-hud-world`, дерево `47304df9a97e941fe61d704ae8229c330e4268b0`. Протокол закреплён в [parity tracker](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/issues/14#issuecomment-7447812916) и [дорожной карте](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/blob/66a1b1d075fcaeb80b3679b1da01108f558fbe85/docs/08-roadmap.md).

- Статус **PASS** получили костры отдельно, холодное и повторное извлечение Detector 1, реакция воды на шаги и попадания, волны, фонарь.
- Статус **PARTIAL** получили стекло, костры и горелки вместе, тени оружия, рефракция, FPS и плавность. Отмечены исчезновение пламени горелки при взгляде сверху и разрыв погружённых силуэтов при изменении ракурса.
- Освещение рук и оружия получило **FAIL**. Владелец отметил пересвет дерева и металла.
- Аномалии, артефакты и лампы получили **NOT RUN**.

Лог `rev3-native-a1/xray_gr_06-12-26_00-42-20.log`, SHA-256 `2fd985bd799dcc28975282063caf0d365eee5943e672a9c5dd3feb35603f2cda`. 504/504 выборок с eligible particle geometry полностью записаны, 466 083 quads, unresolved/truncated 0. Glass Forward выбран и записан 8 072/8 072 раз. Emissive записал 1 005/1 005 совместимых входов, World Distortion 3 450/3 450. Суммы относятся к периодическим выборкам. Combined WARP GBV остаётся **FAIL/HOLD**, F4.4/F4.5 **PARTIAL**, BODY-1 **ASSET BLOCKED**, ARCH-8 **HOLD**.

## 7. Visual Parity & Performance Completion

- **Вода.** Путь использует штатный DuDv ресурс, ограниченное экранное смещение, раздельную проверку допустимости воды и непрерывности толщины подводного участка. Адресный RTX GBV 2×2 разделил Water-only и независимый World Distortion. Water-only перестал пересекать границы ближнего и дальнего погружённых объектов во всех шести фазах стенда. Независимый World Distortion сохранил результат. Строгий SSR ViewMode 49 проходит. Новая оценка владельца ожидается.
- **HUD.** В production подключены реальные selected pass, tangent basis, карты bump/bumpX и отдельная погодная пара environment maps. Прежний домен ambient, отдельные projection/depth, геометрический shadow receiver и selflight сохраняются. Полная покомпонентная и игровая приёмка записывается отдельно, включая границу общего HDR/R4 combine.
- **Горелка.** Фактический `gas_light_flame` использует вертикальную ось AlignToPath. При равном состоянии production-генератор даёт одинаковые вершины, UV и цвет. Со штатным атласом CPU raster показал 5 700 видимых пикселей сбоку и 0 сверху в обоих путях. Свечение остаётся видимым. Поведение billboard сохранено.
- **Стекло, аномалии, артефакты и лампы.** Проверены штатные активные материалы и проходы. Конкретный остаточный визуальный дефект стекла требуется повторить на одном сохранении в двух сборках. Игровая оценка аномалий, артефактов и ламп предстоит.
- **TTAPI и первый доступ.** Порядок живых callbacks и joins проверен. Добавлены адресные Tracy scopes. У готового окна листвы удалён повторный обход weak references. GR Serial/Parallel/Verify прошли с 0, 2 и 3 workers. Для выбранного штатного артефакта Оазиса на Jupiter задействована ранняя подготовка ModelPool и Native Registry. Эффект на gameplay и загрузку требует холодного и тёплого прогона.
- **Pacing.** Лог перехода 30 → 70 FPS пересчитан. QPC и состояние окна встроены в CSV для корреляции Native/R4 с PresentMon/ETW. Причина перехода остаётся открытой до целевой записи swapchain. Состояние opt-in режимов производительности сохранено, CPU fixtures прошли.

Технические run logs, исходники стендов, заморозка исходников и парная поставка сопровождаются отдельным evidence bundle. Статус визуального и производительного паритета определяется последующей игровой приёмкой.

## 8. Последний Owner Test на `8c37dbe66`

Наблюдения владельца зафиксированы 7 декабря 2026 года. Разделы 1–7 сохраняют оценки предыдущих кандидатов и техническое покрытие.

- **HUD-LIGHT — PARTIAL.** Пересвет оружия значительно уменьшен. По оценке владельца оружие выглядит корректнее, местами слегка недосвечено. Нужен controlled R4 comparison в одинаковых условиях.
- **SHADOW-TEMP-01 — FAIL.** Владелец отметил временную нестабильность и мировых теней, и теней HUD/оружия.
- **WATER-REFRACT-02.** Техническое улучшение сохранено. **WATER-STEP — PARTIAL:** реакция на шаги редкая и запаздывающая. **WATER-IMPACT — PARTIAL:** искажение возникает и резко исчезает. **WATER-TEMP — FAIL** по наблюдаемому затуханию.
- **WATER-OPTICS-01 — OPEN.** В сравнительных видео Native и R4 отличаются блики, отражения и общий вид воды. Камера и игровое время совпадают частично. Для выводов об оптике нужен контролируемый повтор с совпадающими ракурсом, игровым временем и погодой.
- **Освещение и камера.** Владельцу освещение DX11 кажется более реалистичным и приятным. В Native отсутствует красный постпроцесс, наблюдаемый в R4 при воздействии жарки. Движение камеры при перезарядке нужно сопоставить с R4.

Оценки непроверенных направлений сохранены. Gameplay Recovery и F4.4/F4.5 остаются **PARTIAL**, ARCH-8 — **HOLD**, BODY-1 — **ASSET BLOCKED**, Combined WARP GBV — **FAIL/HOLD**. [Parity tracker](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/issues/14)

## 9. Открытые гейты архитектурного ревью

- **Shared HDR & Lighting Foundation — предложение Tech Lead по очередности.** Native `ToDisplay()` ограничивает цвет через `saturate(color)` до записи в `R8G8B8A8_UNORM`. Оригинальный OGSR R4 и закреплённый IX-Ray используют FP16 для промежуточного цвета и накопления света. Предложение — приоритизировать уже предусмотренную дорожной картой общую HDR/lighting основу перед дальнейшей массовой калибровкой материалов и воды. Очередность подлежит независимому ревью и отдельному согласованию реализации. [Дорожная карта](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/blob/66a1b1d075fcaeb80b3679b1da01108f558fbe85/docs/08-roadmap.md) · [IX-Ray render targets](https://github.com/ixray-team/ixray-1.6-stcop/blob/411442914a0d74b815a268dc8db2d849987faf20/src/Layers/xrRenderPC_R4/r4_rendertarget.cpp)
- **POST-PP-01 — OPEN.** Штатная цепочка `CCustomZone → CZoneEffector → CCameraManager → IRender_Target → phase_pp → postprocess.ps`. У проверенного Native dispatch отсутствует полноценный consumer общего PPE. Следующий согласованный срез должен восстановить общий контракт Camera PPE и порядок композиции, включая параметры, смешивание и жизненный цикл эффектора. Красный постпроцесс жарки служит сценарием проверки этого контракта.
- **CAM-EFFECTOR-01 — OPEN.** В `player_hud.cpp` штатные `camera_effects\weapon\*.anm` загружаются через `CAnimatorCamEffector`. Native захватывает матрицы `Device`. Для диагностики нужно сопоставить одну и ту же перезарядку и порядок `effector update → ApplyDevice → OnCameraUpdated → immutable camera snapshot`. Причина расхождения пока не установлена.
- **SHADOW-TEMP-01 — FAIL в World и HUD.** Для контролируемого сравнения проверить CSM fitting и snapping, состав caster set, projection, receiver и PCF при движении камеры и анимации. Подбор bias сам по себе гейт не закрывает.
- **WATER-OPTICS-01 и WATER-TEMP.** Различать геометрические волны, оптический shading, рефракцию и временные взаимодействия. Для изменений сохранять новый DuDv displacement и foreground/submerged depth protection. Для шагов и попаданий сопоставить начало реакции и затухание; для оптики использовать согласованные кадры R4 и Native.

## 10. Обязательная архитектура и интеграция GR

Требования действуют для всех последующих production-изменений Native DX12. Применяются [Unified Rendering Architecture](dx12-unified-rendering-architecture.md) и [Modular Production ADR](dx12-modular-production-adr.md). OGSR R4 задаёт эталон штатного игрового поведения. IX-Ray служит дополнительным математическим и архитектурным ориентиром. Решения по реализации принимаются в рамках собственной DX12-архитектуры OGSR RTX.

Переиспользовать единый `NativeFrame` owner, одно устройство D3D12, существующие очереди и fence timelines, Geometry Registry, Texture Registry, Shared Material System, дескрипторную инфраструктуру и GR Job System. Сохранять immutable frame snapshots, проверку session/epoch/generation, детерминированный порядок отправки и cancel/drain/quarantine. Feature-specific обязанности постепенно выделять из `GameDx12Bridge` и `GameDx12StaticScene` в целевые модули, сохраняя там оркестрацию и согласованные точки интеграции. Конкурирующие renderer, registries, resource managers и job systems исключены.

Для каждого нового production-компонента описать:

1. Операции, выполняемые только потоком владельца.
2. Состав и время публикации immutable snapshot.
3. Независимую подготовку, допустимую в GR.
4. Независимые command lists и исключительное владение allocator и list.
5. Зависимости, требующие join, barrier или фиксированного порядка отправки.
6. Ресурсы каждого frame slot и момент безопасного повторного использования.
7. Детерминизм результата, обработку отказов и время жизни ресурсов.

Требования распространяются на Shared HDR & Lighting Foundation, Material System, World/HUD lighting, CSM и local shadows, Water/Glass/Particles, Camera PPE, frame composition и F4-PBR. Доступ к live game objects, mutable camera state, VFS и незащищённой регистрации ресурсов остаётся на потоке владельца. Зависимые GPU-проходы сохраняют порядок, установленный их барьерами и контрактами данных.

В приёмке GR проверить применимые Serial, Parallel, Verify, zero-worker fallback, scaling, детерминированное равенство пакетов, исключительное владение allocator и command list, ordered GPU submission, frame-slot reuse, resize, cancellation, retry и shutdown. Измерять CPU preparation, command recording, GR submit/wait и критический путь кадра. Количество workers и command lists служит контекстом этих измерений.

TTAPI сохраняет планирование игровой работы, GR обслуживает допустимые рендер-задачи. Перекрытие TTAPI с Native rendering допускается после доказательства независимости задач, владения данными и времени жизни snapshot. Игровые подсистемы продолжают работать при замерах производительности.

## 11. Shared HDR & Frame Composition от 7 декабря 2026 года

Текущий статус **PARTIAL**. `FULL-HDR` подключает линейный FP16 SceneColor, локальные планы PassGraph для воды, distortion и финальной композиции, фиксированную экспозицию и штатные Camera PPE inputs. `FULL` является сравнительным LDR-профилем. Исторические результаты разделов 1–10 применяются к указанным там кандидатам. [ADR Shared HDR](dx12-shared-hdr-frame-composition-adr.md)

- **HDR и PPE.** Адресный readback DisplayPass и цветового PPE прошёл на RTX и WARP отдельно с Debug Layer и GBV, в обоих слотах. Полная совместимость всех материалов по цвету, штатная экспозиция, bloom и actual PPE «Жарки» требуют проверки.
- **Камера и GR.** Native capture обновляет производные матрицы при поздней публикации камеры после guard. GR готовит статические geometry/material packets в существующих cull ranges. Результат штатной `.anm` перезарядки, покадровое production равенство и выигрыш в CPU time остаются открытыми.
- **Вода и тени.** Профиль HDR использует штатный R4 вес отражения поверхности, сохраняя прежние критерии SSR, DuDv и глубинную защиту. **SHADOW-TEMP-02**, **WATER-TEMP** и полная **WATER-OPTICS-01** остаются открытыми. GPU-проверки дисплейного прохода не заменяют эти сценарии.
- **Ограничения релиза.** Игра агентом не запускалась. ARCH-8 **HOLD**, BODY-1 **ASSET BLOCKED**, F4.4/F4.5 **PARTIAL**, исторический Combined WARP GBV **FAIL/HOLD**.

## 12. Owner Checkpoint от 11 декабря 2026 года

**PARTIAL / PUBLISHED FOR INDEPENDENT MULTI-AGENT REVIEW.** Игровая оценка относится к [кандидату `4fa7c7aa927428270b419ca7b8b8cd64b9708476`](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/commit/4fa7c7aa927428270b419ca7b8b8cd64b9708476) с деревом `e769a9ed71400fa9e3d91fd00991d39dfc213ef0`. Этот раздел фиксирует игровой отзыв. Прежние оценки и технические доказательства привязаны к своим ревизиям и условиям.

### Наблюдения владельца

- **Тени, главный блокирующий дефект.** На отдельных крупных статических объектах тени выглядят устойчивее. Тени мелких деталей, оружия и HUD по-прежнему нестабильны. Наблюдались пикселизация, лесенки, зубчатые границы, мерцание и полосатое самозатенение. Нестабильность видна непосредственно в SunVisibility (ViewMode 19). При движущемся солнце наблюдалось однонаправленное смещение теней. При диагностически зафиксированном солнце это смещение прекратилось, а мерцание, зубчатость и отдельные скачки сохранились. Effective sun direction в этом прогоне предстоит подтвердить по runtime logs. **SHADOW-TEMP-01 — PARTIAL / P0. HUD-SHADOW-TEMP — FAIL / P0. Sun shadow spatial quality — FAIL / P0. FixedSun temporal stability — FAIL / P0.**
- **HDR и decals.** Владелец наблюдает большие прямоугольные области затемнения на полу помещений, под бочками и другими объектами, а также на наружных поверхностях. Внутри областей сохраняется текстура исходной поверхности. **DECAL-BLEND-01 — FAIL / P0.**
- **Вода.** По сравнению с R4 вода выглядит чрезмерно прозрачной и чистой, с недостаточной мутностью, менее убедительными отражениями и бликами и более слабой связью освещения с окружением и тенями. Структура волн слишком мелкая, заметная реакция поверхности на ветер отсутствует. Ранее отмечены редкие или запаздывающие реакции на шаги и резкое исчезновение локального distortion после попаданий. Сохраняются bounded DuDv refraction, foreground/submerged depth protection и строгий SSR oracle. При сравнении необходимо раздельно оценить direct specular, reflected radiance и sky visibility. **WATER-OPTICS-01 — OPEN.** Исторические WATER-STEP и WATER-IMPACT остаются PARTIAL, WATER-TEMP — FAIL.
- **Атмосфера и аномалии.** В R4 владелец видит более плотный дальний туман, более плавное растворение удалённой геометрии и более выраженные свечение аномалий и его взаимодействие с изображением окружения. Паритет этих компонентов остаётся **OPEN**.
- **Производительность.** По наблюдению владельца Native DX12 даёт примерно 70–80 FPS, OGSR R4 — 120+ FPS. Это предварительное наблюдение без контролируемого A/B. Нужна сверка фактических конфигураций и CPU/GPU critical path. Модель потоков R4 и эффективность GR из этих чисел не выводятся. **PERFORMANCE — OPEN.** Новые игровые логи Tech Lead предоставит отдельно.

### Технические доказательства и открытые причины

- **Technical test PASS.** К прежней проверке относятся адресные GPU-readbacks DisplayPass и Camera PPE, тесты NativeFrame lifecycle на RTX и WARP, строгий SSR ViewMode 49 и адресный RTX GBV Water/World Distortion 2×2, а также стенд GR World/HUD Serial, Parallel и Verify. Эти результаты сохраняют исходный scope. [ADR Shared HDR](dx12-shared-hdr-frame-composition-adr.md)
- **Подтверждённый дефект исходника.** Для новых наблюдений о тенях, затемнении и атмосфере локализация до конкретного нарушения в коде пока отсутствует. Статусы FAIL относятся к наблюдаемому поведению кандидата.
- **Непроверенные гипотезы.** Для прямоугольников Tech Lead предложил проверить neutral blend, alpha и цветовой домен overlay/decal после HDR migration. Требуется сравнить R4, FULL и FULL-HDR в одинаковой сцене и изолировать проходы. Для теней требуется сопоставить effective sun direction, CSM fitting и stabilization, caster preparation, PCF и receiver depth. Источник нестабильности пока не установлен. Для тумана и аномалий сопоставить фактические данные и проходы исходного кода и runtime.
- **Ожидает независимого ревью.** Camera PPE и reload effector, HDR exposure/tonemapping и композиция реальных материалов сохраняют собственные открытые статусы. ARCH-8 остаётся HOLD, Combined WARP GBV — FAIL/HOLD, BODY-1 — ASSET BLOCKED, F4.4/F4.5 — PARTIAL.

### Исходники для независимого ревью

- **Солнце, CSM и caster preparation.** Сверить effective direction и fixed-sun override, fitting, snapping и подготовку caster packets с порядком записи. [SolarState](../ogsr_engine/xr_3da/GameDx12SolarState.h) · [CaptureLighting и публикация кадра](../ogsr_engine/xr_3da/GameDx12Bridge.cpp) · [SunCascades](../ogsr_engine/xr_3da/GameDx12SunCascades.h) · [ShadowBasis](../ogsr_engine/xr_3da/GameDx12ShadowBasis.h) · [ShadowViewPreparation](../ogsr_engine/xr_3da/GameDx12ShadowViewPreparation.h) · [ShadowRecording](../ogsr_engine/xr_3da/GameDx12ShadowRecording.h) · [R4 sun pass](../ogsr_engine/Layers/xrRenderPC_R4/render_phase_sun.cpp)
- **PCF, receiver depth и HUD.** Разобрать bias, координаты и глубину сравнения, ViewMode 19 и отдельные пути world/HUD receiver. [ShadowFilterHlsl](../ogsr_engine/xr_3da/GameDx12ShadowFilterHlsl.h) · [StaticScene](../ogsr_engine/xr_3da/GameDx12StaticScene.cpp) · [HUD lighting](../ogsr_engine/xr_3da/GameDx12HudLightingHlsl.h) · [HUD contact](../ogsr_engine/xr_3da/GameDx12HudContact.h) · [HUD recording](../ogsr_engine/xr_3da/GameDx12HudRecord.inl)
- **HDR, overlay и decals.** Проследить от классификации материала до blend state и итогового цвета, включая нейтральное значение и alpha. [Surface](../ogsr_engine/xr_3da/GameDx12Surface.h) · [StaticScene](../ogsr_engine/xr_3da/GameDx12StaticScene.cpp) · [Stock Forward PSO](../ogsr_engine/xr_3da/GameDx12StockForwardPipelines.h) · [FrameComposition](../ogsr_engine/xr_3da/GameDx12FrameComposition.cpp) · [R4 WallmarksEngine](../ogsr_engine/Layers/xrRender/WallmarksEngine.cpp)
- **Вода, ветер и distortion.** Сверить входы окружения, масштаб волн, составляющие оптики, независимый distortion и события шагов. [Water HLSL](../ogsr_engine/xr_3da/GameDx12WaterHlsl.h) · [WaterSurface HLSL](../ogsr_engine/xr_3da/GameDx12WaterSurfaceHlsl.h) · [WaterRecording](../ogsr_engine/xr_3da/GameDx12WaterRecording.h) · [Distortion](../ogsr_engine/xr_3da/GameDx12Distortion.cpp) · [Шаги](../ogsr_engine/xrGame/step_manager.cpp) · [R4 water shader](../Game/Resources_CoP_1.6.02/gamedata/shaders/r3/water.ps)
- **Туман, anomaly emissive и bloom.** Проследить входы и цветовой домен fog, захват и запись emissive и порядок композиции. [Environment](../ogsr_engine/xr_3da/Environment.cpp) · [EnvironmentInput](../ogsr_engine/xr_3da/GameDx12EnvironmentInput.h) · [StaticScene](../ogsr_engine/xr_3da/GameDx12StaticScene.cpp) · [WorldEmissive recording](../ogsr_engine/xr_3da/GameDx12WorldEmissiveRecord.inl) · [R4 combine](../ogsr_engine/Layers/xrRenderPC_R4/r4_rendertarget_phase_combine.cpp) · [R4 bloom](../ogsr_engine/Layers/xrRenderPC_R4/r4_rendertarget_phase_bloom.cpp)
- **GR, TTAPI, NativeFrame и PassGraph.** Проверить разделение owner и worker, подготовку диапазонов, запись и отправку команд, ресурсные зависимости и критический путь. [GR ranges](../ogsr_engine/xr_3da/GameDx12J2APreparation.cpp) · [JobSystem](../ogsr_engine/Layers/JobSystem/src/JobSystem.cpp) · [StaticScene recording](../ogsr_engine/xr_3da/GameDx12StaticScene.cpp) · [Device frame и TTAPI wait](../ogsr_engine/xr_3da/device.cpp) · [EngineFrameTelemetry](../ogsr_engine/xr_3da/EngineFrameTelemetry.cpp) · [NativeFrame](../ogsr_engine/xr_3da/GameDx12NativeFrame.cpp) · [PassGraph](../ogsr_engine/xr_3da/GameDx12PassGraph.h)

Обязательные границы ревью — NativeFrame, Unified Rendering Architecture и Modular Production ADR, GameDx12PassGraph, Geometry/Texture Registry, Shared Material System, GR Job System и TTAPI ownership. Проверить immutable snapshots, frame-slot lifetime, queue/fence synchronization и cancel/drain/quarantine. [Unified Rendering Architecture](dx12-unified-rendering-architecture.md) · [Modular Production ADR](dx12-modular-production-adr.md) · [Актуальная coverage matrix](dx12-rev3-recovery-coverage.json)
