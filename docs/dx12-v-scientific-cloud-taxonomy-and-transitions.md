# OGSR RTX — Scientific Cloud Taxonomy & Transitions
Дата решения: 2026-10-23  
Статус: **ART-DIRECTION / ARCHITECTURAL TARGET — NOT IMPLEMENTED**  
Трек: **V — Volumetric Clouds**, отдельный DX12 standalone до V3.

## Решение

Разрабатываем не один «красивый» тип облака, а **систему разнообразной облачности**: научно мотивированные типы и формы, одновременное существование нескольких высотных слоёв, эволюция облачных масс и плавные переходы погодных режимов. При этом сохраняем холодную, влажную атмосферу Зоны; *Red Dead Redemption 2* — визуальная планка, а не алгоритм для копирования.

**Важная корректировка после скриншотов V2.1:** разреженные, волокнистые, полосовые облака **реальны**. Не пытаться превращать всю облачность в округлые Cumulus; сохранять пригодные тонкие формы как кандидатов на Cirrus/Altocumulus, **но только после проверки геометрии, высоты, освещения и движения**. Наличие похожего шума само по себе не доказывает физическую правдоподобность.

## V-CLOUD-DIVERSITY — owner decision 2026-12-03

**Статус:** согласованное владельцем направление и план из трёх крупных пакетов. 01 — следующий ограниченный standalone scope для задания Codex; 02/03 после промежуточного review и решения. Это документационное решение, не готовая реализация, не V2/V3 PASS и не разрешение на native source push/merge.

### Исходная точка и архитектурный диагноз

V-ENV-05/FIX-01 transport, 03A over 02E, V-ENV-07-FIX-01 solar ground transmission — приняты только в документированном standalone scope. V-CLOUD-FORM-01 Y-scale 0.75→1.0 дал частичное уменьшение вертикальных кромок (~15% в двух выбранных панорамах, ~1.4% в перспективе), без устранения горизонтальных полос/штор Overcast; A0/FIX-01 остаётся default, Y-scale1 opt-in. Данные и ограничения: [roadmap review](08-roadmap.md#v-track-owner-decision--2026-12-03-cloud-diversity--multi-layer-weather).

В проверенном snapshot `V-CLOUD-FORM-01-review.zip` функция CloudTypeWeights уже использует локальные веса Cumulus/Stratocumulus/Overcast; Cumulus и Overcast имеют одинаковое исходное смешивание macro.r*0.70 + macro.b*0.20 + mid.g*0.10, Stratocumulus — близкое (0.70/0.15/0.15). Последующая форма различается, однако общие шумовые сигналы и высотный диапазон ограничивают разнообразие; это обоснованная архитектурная гипотеза, не доказанная единственная причина дефектов. Проверить фактический исполняемый baseline и все static/transition/lighting density paths перед реализацией.

Разделять **weather state** (игровой режим/переход), **cloud genus/morphology** (форма, отдельная от покрытия и оптической толщины), **spatial organization** (группы, волны, поля, фронты, размер и неоднородность), **altitude band** (возможные пересечения, не жёсткая классификация рода). Clear/Partly/Overcast/RainSF — композиции полей, не единственные формы на всём небе. Sunset — освещение, не новый род. Не заменять текущую погоду большим набором ручных глобальных пресетов.

### Три крупных пакета

| Пакет | Scope | Deliverable / STOP |
|---|---|---|
| **01 — Mixed Cloud Types & High Layer** | Переиспользовать weather map/CloudTypeWeights; локально варьировать крупный масштаб, толщину, высоту и геометрию Cumulus/Stratocumulus/Overcast; не ограничиваться opacity. Добавить независимый тонкий Cirrus-like высокий слой с направленными волокнами, отдельным устойчивым world-space field/seed и адвекцией. Подключить к текущему shared transport и погодным endpoints, не переписывать lighting. | Один opt-in candidate, старый путь при feature-off exact; fixed-seed, фиксированные время/экспозиция/камера A/B Clear/Partly/Overcast, одновременно low + high, horizon/zenith/perspective и короткое движение; Original RainSF exact в старом control. Evidence и owner visual review. Не начинать 02 до решения. |
| **02 — Multi-Layer Morphology & Cloud Families** | Поверх принятого 01: независимый middle (Altocumulus wave/group и Altostratus sheet), high Cirrostratus/Cirrocumulus, low Stratus и расширение отличимых Cumulus/Stratocumulus, Nimbostratus-like дождевой покров. Локальный Cumulonimbus/deep storm candidate оценивать отдельно внутри пакета, только если совместимый объём оправдан; не выдавать сохранённый RainSF за Cb. Использовать типоспецифичные высотные профили, форму, анизотропию, spatial patterns (wave/patch/field/front) и неоднородные масштабы, reuse existing noise если пригоден. Не заставлять все 10 родов проходить через одинаковую функцию формы или одинаково дорогой march. | Компактная галерея distinct morphology по доступным родам и mixed 2/3-layer scene (реальные кадры и world slices при необходимости), проверка overlap/occlusion/shadows, local height/wind и horizon, matched coverage/optical-thickness comparisons где применимо, GPU p50/p95/VRAM и cost attribution. Непринятые роды остаются planned/experimental; не расширять до бесконечной морфологии. Owner/reviewer выбирают пригодный набор для 03. |
| **03 — Living Weather & Game Readiness** | Weather compositions на основе существующего CEnvironment-derived state/snapshot; visual-only continuous world-space advection/formation/dissipation, устойчивые seeds, независимые скорости/направления по высоте с явно документированной моделью, разрывы покрова и пространственные фронты. Clear→Partly→Overcast→RainSF→Clear, interrupt, pause/seek/time-wrap, deterministic restart/snapshot; согласование общего L/T, Sun/Moon, shadow и sky HDR. Подготовить bounded native handoff с точками reuse согласно ADR. | Один сводный day/weather smoke, разные дни/seed и ракурсы с одинаковыми physical inputs для A/B, стабильность в движении, no popping, full transition evidence (или явно зафиксированный blocker), measured cost and safe fallback. V-ENV-08 readiness separately; native code только по отдельному разрешению после его гейтов. Не требовать всех десяти родов для ранней демонстрации. |

### Общий контракт реализации (для всех пакетов)

- **Ownership:** CEnvironment — единственный владелец game time, WeatherCycles/WeatherFX и игровых дождя/выброса. Визуальная модель получает immutable snapshot, stable layer identity, world-space origin, actual units, time/wind, generation; не создаёт независимый weather clock, gameplay mixer или RNG, меняющий погоду. Standalone fixtures — не game authority. Сохранять текущий A0/FIX-01, Original RainSF, B0/Y-scale1 opt-in и feature-off identity. Не менять lighting/phase, atmospheric LUT/transport или exposure ради маскировки формы.
- **Transport:** для активных сред локальная суммарная extinction равна сумме их extinction (в согласованных единицах и цветовой базе), source terms складываются с общим световым полем; T = exp(-integral sigma_t ds). Упорядоченное конечное segment L/T composition допустимо для непересекающихся диапазонов; пересечения должны учитывать суммарные локальные коэффициенты, не двойное поглощение/рассеяние. Не использовать обычный alpha-over в LDR или отдельный screen-space overlay вместо согласованного transport. Для высокого слоя допустим более дешёвый finite-layer/analytic approximation с собственными проверками grazing/horizon, occlusion и direct transmission; выбор реализации по качеству и измерениям, не автоматически три полноэкранных ray marches. Поддержать общую геометрию, bounded intersections, camera/depth clip, sky/sun/moon occlusion, air/cloud overlap, no duplicate fog/tonemap.
- **Density consistency / shadows:** те же world fields, layer state, density/extinction и wind/time должны использовать primary, internal light/shadow и solar ground-shadow evaluation. Сохранять прежние шесть internal steps и direct96 для контрольного low-only пути; для добавленных интервалов явно обосновать распределение выборок и convergence, не скрывать стоимость или просто умножать шаги. Cloud T применяется один раз только к соответствующей direct solar contribution, не ко всему HDR, ambient/hemi или CSM; geometry visibility отдельно. Lunar ground shadows остаются отдельным незакрытым scope. Новая геометрия вправе менять T, но не физический контракт.
- **DX12:** follow [AGENTS.md](../AGENTS.md) and [modular production ADR](dx12-modular-production-adr.md); native uses existing NativeFrame/GR/Render Graph/resource registry, game device/queue/descriptor allocator/fences, immutable snapshot and safe epoch/slot lifetime; no second device/renderer, no premature native integration, no R4/DX11 changes. Retain Classic 2D as shipping default and safe fallback. D3D12 compute, no DXR dependency. Reference: [Microsoft Direct3D 12 programming guide](https://learn.microsoft.com/en-us/windows/win32/direct3d12/directx-12-programming-guide).
- **Review:** freeze exact source/input/seed/time/viewport and thresholds before comparisons, include compact patch/preimages and source/shader build/load provenance (actual bytecode or independently verifiable products), raw FP32 L/T/tau with finite/nonnegative/range/analytic controls, one or two negative controls relevant to changed paths, horizon and mixed-layer continuity, no duplicate energy. Targeted Windows build, hardware GPU timestamps (same-session paired p50/p95, resolution and per-pass totals, memory, no game FPS inference), Debug Layer/GBV for actual changed static and transition paths; report skipped/incomplete runs without treating as PASS. Avoid repeating full historical matrix for every patch; preserve old FAIL/INCONCLUSIVE/INCOMPLETE, incl A0/B0 accuracy, weak-L, REF-01 D, full transition GBV. No tolerance relaxation or default promotion. One review ZIP per package and independent evidence/visual review; no automatic continuation on blocker.
- **Integration ordering:** scoped opt-in 01–03 is explicit exception to historical wait-for-V2-PASS prototype scheduling only. It does not waive V2/V3/production acceptance or SKY-0/1 (#15), V-Q4, F4/F5/ARCH-3, actual game camera/HDR/depth/fence and owner gates for V-ENV-08. First preview can proceed on a separately accepted baseline before 02/03/ten genera, if own readiness and owner authorization satisfied. An unaccepted diversity candidate must not enter production automatically. Do not mix with other concurrent tracks or authorize cleanup/new storage exceptions; review current storage policy. No changes to production code/branch/default or issue closure from this docs decision.

### Reference mapping and visual criteria

RDR2 is visual benchmark (not inferred proprietary implementation). [Guerrilla Nubis 2015](https://www.guerrilla-games.com/read/the-real-time-volumetric-cloudscapes-of-horizon-zero-dawn) and [Nubis 2017](https://www.guerrilla-games.com/read/nubis-authoring-real-time-volumetric-cloudscapes-with-the-decima-engine) are technical references for shape hierarchy/weather authoring; [Unity HDRP cloud utilities](https://github.com/Unity-Technologies/Graphics/blob/master/Packages/com.unity.render-pipelines.high-definition/Runtime/Lighting/VolumetricClouds/VolumetricCloudsUtilities.hlsl) for spatial type/height profile and separate shape/erosion motion. WMO and the research below constrain visual targets, not a meteorological CFD simulation. Use Sugar/Gravel/Fish/Flowers as examples of spatial organization, not WMO genera, not universal atmospheric patterns. In each scene judge distribution, shape silhouette, scale and thickness, depth, transparent boundaries, distinct heights and movement, not merely brightness/contrast or number of presets. Thin natural fibres/waves must not be confused with numerical banding. See [visual target](dx12-v-cloud-visual-target.md).

## Классификация WMO — визуальные режимы для поддержки

Всемирная метеорологическая организация выделяет десять родов облаков. Эти режимы — долгосрочный целевой перечень, а не утверждение, что они уже реализованы или все должны рендериться одинаковым дорогим 3D ray marching.

| Род WMO | Визуальные свойства | Возможная архитектура |
|---|---|---|
| Cirrus (Ci) | Тонкие полупрозрачные перистые/ледяные волокна | Высокий, малоплотный слой; направленная волокнистая структура; относительно дешёвый путь |
| Cirrostratus (Cs) | Высокая полупрозрачная пелена | Тонкий широкий слой с малой оптической толщиной |
| Cirrocumulus (Cc) | Высокие мелкие ячеистые облачные поля | Повторение облачных элементов без заметного тайлинга |
| Altocumulus (Ac) | Средняя высота, гряды/волны/группы | Пространственные 3D-группы с wave/undulatus организацией |
| Altostratus (As) | Средневысотный обширный покров | Широкий полупрозрачный/серый слой |
| Nimbostratus (Ns) | Толстые обширные дождевые слои | Оптически плотный, неоднородный, низкоконтрастный объём |
| Stratus (St) | Низкая пелена, иногда туманоподобная | Низкий слой, согласованный с fog |
| Stratocumulus (Sc) | Крупные гряды/поля с объёмной нижней поверхностью | 3D-облака с неоднородной толщиной и просветами |
| Cumulus (Cu) | Отдельные выпуклые массы с основанием и вертикальным развитием | Локальные объёмы, сохраняющие крупный силуэт при эрозии |
| Cumulonimbus (Cb) | Высокие мощные грозовые системы и наковальня | Глубокие локальные объёмы, будущая lightning система |

**Это роды, не исчерпывающая классификация видов, разновидностей и дополнительных признаков WMO.** Точная реализация каждого рода и высотные диапазоны зависят от погодного сценария, географии и масштаба движка. Несколько родов могут занимать пересекающиеся высоты.

Справка по классификации: https://cloudatlas.wmo.int/en/cloud-classification-summary.html

## Field Reference — Cirrus / Undulatus Morphology (2026-10-27)

**Reference:** `REF_CLOUD_HIGH_UNDULATUS_2026_10_27`, две фотографии облачного неба, предоставленные участником проекта 2026-10-27. См. наблюдательное описание в [Volumetric Clouds — Visual Target](dx12-v-cloud-visual-target.md). Сами фотографии не опубликованы в репозитории.

**Предварительная интерпретация:** первое изображение напоминает *Cirrus fibratus* с возможными участками *Cirrostratus*, второе — облака с организацией типа *undulatus* (возможны *Cirrus* или *Altocumulus*). По фотографии невозможно надёжно определить высоту и подтвердить род облаков. *Undulatus* — характеристика волнообразной организации, а не отдельный род WMO.

### Морфологические ориентиры

- Низкая видимая оптическая плотность, тонкие полупрозрачные края и отсутствие массивных выпуклых объёмов.
- Направленные волокна, вытянутые ленты и плавные участки рассеивания.
- Крупномасштабная волновая организация с нерегулярной длиной, шириной и кривизной полос.
- Разделение **рода облаков**, **пространственного рисунка** и **высотного режима**: нельзя объявлять *Cirrus* лишь по сходству фрактального шума.

### Предложения для будущего рендерера (HYPOTHESIS / NOT IMPLEMENTED)

1. **Anisotropic noise:** исследовать анизотропное поле для вытянутых волокон вместо типичной изотропной структуры Cumulus.
2. **Directional domain warp:** проверять направленное и плавное искажение координат без заметного периодического тайлинга.
3. **Wave modulation:** вводить крупномасштабные нерегулярные волны отдельно от мелкого detail noise.
4. **Low optical density:** отдельно проверять transmittance и мягкое растворение краёв.
5. **Altitude-dependent wind:** в последующем multi-layer этапе тестировать независимую адвекцию высоких/средних слоёв и их эволюцию.
6. **Separate morphology presets:** не применять плотный Cumulus/Storm профиль ко всем перистым и волнообразным формам.

**Валидация:** будущий прототип сравнивать с референсом в нескольких ракурсах и во временной последовательности, фиксировать параметры генерации/камеры, проверять морфологию отдельно от оптической плотности и GPU-стоимости. Это не расширяет текущий V2 checkpoint и не меняет обязательные PASS-гейты.

## Модель атмосферы (целевая, без имитации полного атмосферного CFD)

1. **High:** Cirrus/Cirrostratus/Cirrocumulus — ледяная, волокнистая, сравнительно прозрачная облачность, переносимая высотным ветром.
2. **Middle:** Altocumulus/Altostratus — волновые/слоистые и разрозненные поля.
3. **Low + Vertically Developed:** Stratus/Stratocumulus/Nimbostratus/Cumulus/Cumulonimbus — плотные, объёмные, дождевые и грозовые образования.

**Это логические режимы/слои, не обязательно три постоянных тяжёлых полноэкранных ray-march pass.** Выбирать сочетание ray marching, недорогих облачных слоёв, LOD, quality scaling и skip по фактической GPU-стоимости. Обеспечить пространственную согласованность, правильное смешивание цветов и transmittance в линейном HDR, горизонт, глубину и возможность наблюдения снизу/сбоку/сверху. Дальние облака не должны неизменно иметь ту же детализацию, что ближние.

## Погодная динамика

**Источником игры остаётся X-Ray:** `CEnvironment` и фактические `WeatherCycles`/`WeatherFXs`, а события выброса — авторитетная игровая логика. Наш DX12 renderer получает immutable weather snapshot и интерпретирует его в формы; не управляет дождём, предупреждениями, игровыми эффектами или таймингом выброса.

Заранее предусмотренные визуальные параметры (не заявленные готовыми):
- покрытие и spatial distribution через Weather Map;
- облачная морфология, тип, высотный диапазон, local thickness, оптическая плотность;
- модель влажности/конденсации как **художественный параметр** формирования/испарения облаков, не новая игровая физика;
- вертикальное развитие и широкомасштабная организация фронтов;
- ветер для каждого слоя/высоты (исходный `wind_direction`/`wind_velocity` X-Ray + согласованное допущение о высотном ветре);
- солнце, ambient, fog, rain, night/day;
- непрерывное фазовое время, pause/save/load/time skip, reset при дискретных скачках.

**Возможные (не обязательные!) эволюции:**
- Clear + Cirrus → Cs/As → Ns при прохождении некоторых тёплых фронтов;
- Sc → разреженные Cu при изменении устойчивости/нагрева нижнего слоя;
- дневной рост Cu → более развитые Cu/в отдельных условиях Cb;
- Cb → облачный покров + последующее прояснение после грозового события;
- Overcast → breaks/clear, сохраняя независимый высокий слой;
- тонкие перистые облака могут оставаться наверху одновременно с низкими массивами и далёкими грозовыми фронтами.

**Это библиотека возможных переходов, а не универсальный обязательный порядок; род облаков не обязан превращаться в следующий род по расписанию.** Рекомендуется пространственная адвекция/эволюция масок, сохранение крупных world-space структур и плавные изменения плотности/высоты, а не замена 3D noise seed каждый тик. Учитывать, что смена погодного цикла может потребовать одновременного существования старой и новой облачности.

## Исследовательские ориентиры

- World Meteorological Organization — International Cloud Atlas: https://cloudatlas.wmo.int/en/cloud-classification-summary.html
- Robert Wood (2012), *Stratocumulus Clouds*: https://doi.org/10.1175/MWR-D-11-00121.1
- Sandu, Stevens & Pincus (2010), *On the Transitions in Marine Boundary Layer Cloudiness*: https://doi.org/10.5194/acp-10-2377-2010
- Cziczo et al. (2013), *Clarifying the Dominant Sources and Mechanisms of Cirrus Cloud Formation*: https://doi.org/10.1126/science.1234145
- Stevens et al. (2020), *Sugar, Gravel, Fish and Flowers: Mesoscale Cloud Patterns in the Trade Winds*: https://doi.org/10.1002/qj.3662
- Bony et al. (2020), *Sugar, Gravel, Fish, and Flowers: Dependence of Mesoscale Patterns of Trade-Wind Clouds on Environmental Conditions*: https://doi.org/10.1029/2019GL085988

Научные статьи служат **описанием механизмов/организации**; они не являются прямой спецификацией шейдера, и наличие их в документации не доказывает реализации.

## Историческая этапность (23.10.2026) и сохраняемые строгие гейты

**Актуальная последовательность — 03.12.2026, V-CLOUD-DIVERSITY-01–03 выше.** Исторические указания «Сейчас V2.2» и ожидание полного V2 PASS перед прототипом не являются текущей задачей. Ограниченный opt-in multi-layer разрешён новым решением; все original V2/V3/production acceptance gates остаются открыты до доказательств.

- **Сейчас V2.2:** исправить геометрию slab/height warp, периодичность всех Weather Map каналов, проверить Cumulus/Stratocumulus/Overcast, морфологию и производительность. Сохранить наблюдаемые тонкие формы как **экспериментальный вариант**, но не выдавать их за завершённый Cirrus. **Не расширять текущую задачу DeepSeek** до всех десяти родов.
- **V2 continuation (после V2.2 checkpoint):** разобраться с устойчивой погодной картой, плавными переходами, шумовыми масштабами, фронтами; принимать только после captures, GBV и GPU profiling. Объём V2 ограничить реальной стоимостью.
- **Отдельный следующий cloud architecture milestone:** multi-layer support, high/middle/low stratification и поэтапное расширение рода WMO; назначить номер/объём только после V2 PASS и архитектурного review.
- **V3–V5:** подключить `CEnvironment`, фактические game-data и исходные циклы X-Ray; Classic 2D — исходный вариант по умолчанию, Volumetric 3D — опциональная замена с fallback.
- **V-L/V-S:** молнии и выброс — только после cloud quality gate и совместимости игровых систем; объёмная подсветка отдельного грозового/аномального облака не должна менять геймплей.

## Проверки будущей системы

Приёмка не сводится к эстетике одного скриншота. Требуются:
- по одному воспроизводимому набору horizon/upward/side/top для каждого поддерживаемого рода; каждый тип должен отличаться по **морфологии**, а не только контрасту;
- одновременно два/три слоя в одном кадре с правильной глубиной, transmittance и освещением;
- A/B clear/partly/overcast/storm, пространственный фронт до/после, разных высот ветра;
- последовательности кадров (seed/time/camera фиксируются), плавный wind advection и проверка отсутствия boils, camera-locked noise, popping, швов, временного мерцания;
- Debug Layer + GPU-based validation на настоящем compute+composite, resize, shutdown, fallback/negative tests;
- GPU avg/median/p95, VRAM, сравнения качества/скорости half/full resolution и разных ray steps;
- точное соответствие состояниям реальных погодных циклов при интеграции; исходный DX11 и Classic 2D визуально и функционально не сломаны.

**Решение о PASS — за независимым аудитором. До явного решения роды/слои считаются planned, а не implemented.**
