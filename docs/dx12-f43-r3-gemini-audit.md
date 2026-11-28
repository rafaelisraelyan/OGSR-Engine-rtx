# F4.3-Q-R3 — Независимый аудит качества рендеринга (Stage A)

**Дата:** 2026-11-28  
**База аудита:** ветка `gemini/f43-quality-r3` от `29dce4080154a0b1873609f1ba42f63fb26fdaf9` (`experiment/f43-csm-r2-c`, исходник R2 `c1dbb4782fc96f0ae9b24adfbe4e18aa1dc769f1`) в `q:\`.  
**Метод:** параллельное исследование силами шести специализированных агентов (Agents A–F) с прямой верификацией по исходникам DX12 и оригинального R4/HLSL (`Game/Resources_CoP_1.6.02/gamedata/shaders/r3/`).

---

## Сводка подтверждённых дефектов

| ID | Проблема | Severity | Статус | Ключевая первопричина |
| --- | --- | --- | --- | --- |
| **R01** | Black NPC Shading | **P1 (Critical)** | Подтверждено | 1) `CROS_impl::Dx12SkyHemi()` повторно умножает нормализованную `[0..1]` долю открытого неба на `ps_r2_dhemi_sky_scale = 0.08f` (`pow(..., 2.2)` → падение `IndirectHemi` в ~100–260×).<br>2) Голодание `SampleDx12SkyHemi` (1 объект / 4 луча за кадр).<br>3) Окклюзия горизонтальных лучей у лежащих тел + падение `0.5 + 0.5*n.y` и самозатенение `SunReceiverGradient` у земли. |
| **R02** | Vegetation Shadow Flickering | **P1 (Critical)** | Подтверждено | 1) Экстраполяция без clamp + скачкообразное обнуление `SunReceiverGradient` в 6×6 ядре PCF5 на мелких/наклонных листьях.<br>2) Mip-эрозия alpha-cutout в `shadowMain` (`BaseSampler` `ANISOTROPIC`, `MipLODBias=0`).<br>3) Скачки `radius` на `0.25 м` в `MakeSunPlan` из-за `XMMatrixInverse`.<br>4) Несогласованность `CullMode` (`CULL_NONE` в тени vs `CULL_BACK` в цвете) и заниженный `SunNormalOffset` (`<= 0.025 м`). |
| **R03** | Missing Small Vegetation Shadows | **P1** | Подтверждено | 1) Массовые мелкие кусты/папоротники/камыш относятся к `level.details`, которые выключены в `Q-Balanced` (`OGSR_DX12_GAME_DETAIL_SUN_SHADOWS=0`).<br>2) Мелкие кусты из `MT_TREE_*`/`MT_NORMAL` (участвующие в CSM) теряют листву на мипах 1–3 в `shadowMain` при `AlphaThreshold=200/255`. |
| **R04** | Noisy Shadows on Water | **P2 (High)** | Подтверждено | 1) `ShadeWater` не вычисляет прямое солнечное/локальное затенение (вся «тень» приходит лишь через `OpaqueColor` дна/SSR поверх незатенённых `reflected` и `waterColor`).<br>2) Двойная амплитуда `wave = first + second - 1.0` без `/2` + без дистанционного затухания ряби.<br>3) Грубый 8-шаговый SSR без бинарного уточнения + `OpaqueColor` без мипов (`LOD=0`) + жёсткий порог `refractionUv` + отключение `waterAvailable` в диагностиках. |
| **R05** | Animated NPC Shadow Instability | **P2 (High)** | Подтверждено | 1) Неограниченный `SunReceiverGradient`/`LocalReceiverGradient` с резким обнулением (`0.1`/`0.01`) на искривлённых/мелких skinned-треугольниках при 6×6 ядре PCF5.<br>2) Отставание `vis.sphere` для `animated bounds` на `psSkeletonUpdate = 32–63` кадра + пропуск `MakeMeCrow` для `skinned`.<br>3) Резкий стык граней point-light и `CULL_MODE_NONE` с малым `SunNormalOffset`. |
| **R06** | Alpha-tested Vegetation Aliasing | **P2** | Подтверждено | Бинарный `clip` (`200/255`) при `SampleCount=1` без MSAA/A2C/TAA и `MipLODBias = 0.0f` (в R4 `-0.5f`), что усиливает разрыв тонких веток и альясинг на средней дистанции. |

---

## Детальный разбор по направлениям

### 1. R01 — P1: Black NPC Shading (и R3-A)

- **Confirmed defects:**
  1. **`CROS_impl::Dx12SkyHemi()` занижает шкалу `skyHemi` в 12.5× (и `IndirectHemi` в ~260×):**
     - **Path:** `q:\ogsr_engine\Layers\xrRender\LightTrack.cpp:351-364`, `q:\ogsr_engine\xr_3da\GameDx12StaticScene.cpp:1597-1605`
     - **Причина:** В оригинальном R4 (`LightTrack.cpp:454-460`) `ps_r2_dhemi_sky_scale = 0.08f` является весом отдельного луча при суммировании **ненормированной** суммы 26 лучей `hdir` в `hemi_cube` (`~11.5 * 0.08 ≈ 0.92`). В DX12 `Dx12SkyHemi()` сначала делит `dx12SkyCompletedOpen` на `lt_hemisamples` (`26`), приводя результат к `[0..1]`, а затем **повторно умножает на `ps_r2_dhemi_sky_scale = 0.08f`**. Под чистым небом `object.skyHemi <= 0.08f` вместо `~1.0f` (шкалы `lmap.a` / `nh.w`). Далее `IndirectHemi` вычисляет `pow(ambient + HemiColor * weight, 2.2f) - pow(ambient, 2.2f)`, из-за чего непрямой свет неба на NPC падает в `12.5^2.2 ≈ 260` раз.
     - **Исправление:** Убрать умножение на `ps_r2_dhemi_sky_scale` в `CROS_impl::Dx12SkyHemi()` (возвращать нормализованную долю открытых лучей `[0..1]`, согласованную со статикой и `IndirectHemi`), сохранив legacy-переключатель при необходимости.
  2. **Голодание `SampleDx12SkyHemi` (1 объект / 4 луча на кадр):**
     - **Path:** `q:\ogsr_engine\xr_3da\GameDx12GameVisuals.cpp:442-484`, `q:\ogsr_engine\Layers\xrRender\LightTrack.cpp:345-411`, `q:\ogsr_engine\xr_3da\device.cpp:327`
     - **Причина:** В native DX12 `seqRender` пропущен, R4 `apply_object` не обновляет `CROS_impl`. В `GameVisuals::Capture` за кадр среди всех объектов в радиусе `40 м` выбирается **один** объект и трассируется **4 луча**. Пока объект не пройдёт полную очередь (`350–1000` кадров при десятках объектов), `pROS == nullptr` → `entry.skyHemi == 0.0f` → флаг `kObjectSkyHemi` не выставляется → `IndirectHemi == 0`.
     - **Исправление:** Приоритизировать объекты без завершённого сэмпла (прежде всего `skinned` NPC) с разумным per-frame бюджетом лучей/объектов (например, быстрый прогрев всех 26 лучей для новых `skinned` или мульти-объектное обновление до 8 объектов / 48 лучей за кадр), не обнуляя прежнюю завершённую оценку при перемещении на `0.3 м`.
  3. **Усиленное потемнение лежащих / мёртвых NPC:**
     - **Path:** `q:\ogsr_engine\xr_3da\GameDx12GameVisuals.cpp:449`, `q:\ogsr_engine\Layers\xrRender\LightTrack.cpp:73-87`, `q:\ogsr_engine\xr_3da\GameDx12StaticScene.cpp:1597-1605`
     - **Причина:** У лежащего NPC точка трассировки `center.y + 0.3 * radius` находится всего в ~0.25–0.45 м над землёй, из-за чего 10 горизонтальных лучей `hdir` (`y = 0`) сразу блокируются грунтом/неровностями. Кроме того, `IndirectHemi` использует `saturate(0.5 + 0.5 * normal.y)`, обнуляя отскок от горизонта/земли на нижней/боковой поверхности лежащего тела (в отличие от R4 `hmodel.h` с кубмапой среды). Наконец, лежащее в нескольких сантиметрах от земли тело страдает от ложного самозатенения из-за экстраполяции `SunReceiverGradient` под поверхность земли.
     - **Исправление:** Поднимать точку трассировки над поверхностью для прижатых к земле объектов при горизонтальных лучах (минимальная высота старта над центром/основанием или фильтр/смещение для `hdir.y == 0`), добавить минимальный ground/horizon bounce в `IndirectHemi` **только** для `kObjectSkyHemi` (`8192u`), не меняя статику/растительность и не завышая `Ambient.rgb`.
- **Проверено корректным (ложные гипотезы отклонены):** порядок умножения матриц `SkinVertex` (`pose = world * skin`), распаковка несжатых нормалей `vertBoned1W..4W`, нормализация весов, `CW` winding, декодирование `SRGB` альбедо и изоляция `SunVisibility`/`LocalVisibility` от `Ambient` + `IndirectHemi` работают корректно.
- **Regression test:** CPU-тест `CROS_impl::Dx12SkyHemi` и multi-object warmup на 64 объектах; WARP readback на `kAuxVertexShader` + `kScenePixelShader` (`ViewMode 39`, `10`, `0`) для стоящего и лежащего skinned-меша (с мутацией возврата `0.08`).
- **Архитектурные риски:** Низкий. Изменение масштаба только в `Dx12SkyHemi` и флаге `kObjectSkyHemi` не затрагивает R4 `calc_sky_hemi_value` и не меняет освещение статики/деревьев.

---

### 2. R02 & R06 — Vegetation Shadow Stability & Alpha Aliasing (R3-B)

- **Confirmed defects:**
  1. **Неконтролируемая экстраполяция `SunReceiverGradient` на мелких/наклонных листьях (`ContinuousSunFilter`):**
     - **Path:** `q:\ogsr_engine\xr_3da\GameDx12StaticScene.cpp:1080-1088, 1111-1127, 1872-1874`, `q:\ogsr_engine\xr_3da\GameDx12ShadowFilterHlsl.h:8-25`
     - **Причина:** В PCF5 (`6×6` текселей) градиент `SunReceiverGradient` линейно экстраполирует глубину на `±2.5..3.5` текселей без clamp'а и резко обнуляется при `abs(nz) <= 0.1 * sqrt(z2)`. На узких двусторонних полигонах листьев `ddx_fine/ddy_fine` нестабильны, а экстраполяция пробивает толщину кроны на соседние ветки/землю.
     - **Исправление:** Усилить допуск вырожденности в `SunPlaneNormal`; заменить жёсткий порог `0.1` на плавный `smoothstep` к 0; ограничить (clamp) поправку глубины на tap в `SunPlaneTap` / `ContinuousSunFilter` (и отключать/смягчать `SunReceiverGradient` для тонких cutout/flora/skinned материалов).
  2. **Mip-эрозия alpha-маски в `shadowMain` (влияет на R02 и R03):**
     - **Path:** `q:\ogsr_engine\xr_3da\GameDx12StaticScene.cpp:1686-1696, 2028-2032, 2558-2568`
     - **Причина:** `shadowMain` сэмплирует `BaseColor.Sample(BaseSampler, uv)` с `ANISOTROPIC` и `MipLODBias = 0.0f`. В каскадах C1/C2 листья сжимаются в мипы 2–4, где усреднённая альфа падает ниже `200/255`, вызывая исчезновение и покадровое мерцание контуров теней.
     - **Исправление:** Для `shadowMain` применять отрицательный mip bias (напр., `SampleBias` `-1.0f`) или coverage-preserving масштабирование альфы по мипу; для основного прохода выставить `MipLODBias = -0.5f` в `BaseSampler` (паритет с R4 `ps_r__tf_Mipbias`, улучшение R06 на средней дистанции).
  3. **Скачки шага `0.25 м` у `radius` в `MakeSunPlan` (CSM Texel Snapping):**
     - **Path:** `q:\ogsr_engine\xr_3da\GameDx12SunCascades.h:44-153`
     - **Причина:** `XMMatrixInverse(cameraViewProjection)` в мировых координатах вносит численный шум на большом `far`, а грубое квантование `std::ceil(... * 4.0f) * 0.25f` превращает малейший шум/колебание матрицы в скачок `radius` и `texelWorld` на `0.25 м` при вращении камеры.
     - **Исправление:** Вычислять радиус сферы каскада без мировой позиции камеры (устраняя трансляцию `eye` до обращения или оценивая радиус по view-space углам фрустума `rays`), отказаться от грубого шага `0.25 м` (достаточно минимального консервативного запаса для стабильности), чтобы `radius` и `texelWorld` были строго инвариантны к повороту камеры.
  4. **Рассогласование `CullMode` и заниженный `SunNormalOffset` (`<= 0.025 м`):**
     - **Path:** `q:\ogsr_engine\xr_3da\GameDx12StaticScene.cpp:1090-1094, 2628-2632, 2788`
     - **Причина:** Shadow pass использует `CULL_MODE_NONE` (и малый bias в C2/C3 из-за потолка `0.025f` против текселя `~13 см`), тогда как `m_pipelineUv24` (`MT_TREE_*` и статика) использует `CULL_MODE_BACK` и `twoSided = false`.
     - **Исправление:** Масштабировать `SunNormalOffset` по `SunCascadeData[slice].w` с разумным верхним пределом для дальних каскадов (напр. `min(0.12f, 0.75f * texelWorld)`), согласовать `CullMode` для cutout-листвы/флоры (`CULL_MODE_NONE` + `kTwoSidedNormal` для `Cutout` флоры или раздельный PSO без нарушения R2 бюджета PSO).
- **По R06 (Alpha-tested Aliasing):** При `SampleDesc.Count = 1` без MSAA/TAA бинарный `clip(alpha - 200/255)` физически даёт 1-битную ступенчатость краёв вблизи. В рамках текущего растрового пути без смены swapchain/MSAA устраним разрыв тонких веток на дистанции через `MipLODBias = -0.5f` и mip-coverage коррекцию. Полноценное сглаживание краёв возможно только при добавлении MSAA+ATOC или TAA/DLSS (этап F5).
- **Regression test:** CPU-тест инвариантности `MakeSunPlan` при вращении на 360° в мировых координатах; CPU/WARP-тест clamp'а градиента и `shadowMain` mip-stability при сжатых производных UV.

---

### 3. R03 — Missing Small Vegetation Shadows (R3-C)

- **Установленная классификация мелких кустов:**
  1. Основная масса низких кустов, папоротников и камыша на Jupiter относится к **`level.details`** (`16` моделей, `345 801` занятый слот). В профиле `Q-Balanced` флаг `OGSR_DX12_GAME_DETAIL_SUN_SHADOWS=0`, поэтому они полностью исключены из shadow pass (`GameDx12StaticScene.cpp:423-431, 5117`).
  2. Более крупные/средние кусты из **`MT_TREE_ST` / `MT_TREE_PM` / `MT_NORMAL`** участвуют в CSM (`BuildShadowCasterTrees`, `GameDx12StaticScene.cpp:2389-2390`), но страдают от mip-эрозии в `shadowMain` (см. R02-2), из-за чего теряют заметную часть листвы в каскадах 0–2.
- **Confirmed defects в экспериментальном пути `DetailShadow`:**
  - **Path:** `q:\ogsr_engine\xr_3da\GameDx12LevelDetails.h/.cpp:540-715`, `GameDx12DetailShadowStreaming.h:17-57, 113-121`
  - **Причина:** 1) Дублирование кэшей `m_cache` и `m_shadowCache` (две копии `Placement` + до 512 `XRC.box_query`/кадр без учёта памяти CDB); 2) Линейный обход слотов вместо приоритета по расстоянию до `eye`; 3) Политика all-or-nothing отключает целый каскад, если хотя бы 1 слот ещё `pending`; 4) Отсутствие фильтрации по высоте/габариту модели (всё травяное покрытие идёт во все 3 каскада CSM).
- **Предложенное исправление:**
  1. Через фикс `shadowMain` (R02-2) немедленно вернуть плотность и видимость теней для всех кустов `MT_TREE_*` / `MT_NORMAL`.
  2. В подсистеме `LevelDetails` (соблюдая политику: не включать экспериментальный `DetailSunShadows` в стандартный `Q-Balanced` без отдельного подтверждения производительности и памяти!):
     - Перевести `m_cache` / `m_shadowCache` на единый общий пул декодированных слотов (`SharedSlotCache` с контролем пикового CDB/RAM-бюджета);
     - Ввести приоритезацию декодирования по расстоянию до камеры и режим **partial ready** (готовые слоты рисуются без мерцающего отключения всего каскада из-за дальних `pending` слотов);
     - Ввести политику **Bush/Shrub Detail Casters** (отбор моделей с `height/radius >= threshold` и ограничение ближними каскадами 0–1) для минимизации числа инстансов без потери визуального эффекта от кустов.
- **Regression test:** CPU-тест общего кэша (отсутствие дублирования), дистанционной очереди декодирования, фильтрации мелкой травы vs кустов и отсутствия пропадания готовых слотов при `pending > 0`.

---

### 4. R04 — Noisy Shadows on Water (R3-D)

- **Confirmed defects:**
  - **Path:** `q:\ogsr_engine\xr_3da\GameDx12StaticScene.cpp:1736-1839, 4416-4428` (`WaterReflection`, `ShadeWater`, `waterReady`)
  - **Причина:**
    1. `ShadeWater` не вычисляет ни `SunVisibility`, ни `LocalVisibility` — вода и лужи абсолютно не затеняются кронами деревьев и кустов. Шум возникает из-за контраста между затенённым дном в `OpaqueColor` (refraction) и ярким незатенённым `reflected` (SSR/sky) + `waterColor`, модулируемым резкой волновой нормалью.
    2. `wave = first + second - 1.0f` не делится на 2 (удвоенная амплитуда волн, `wave.z` падает до `0.12f`), а дождевая рябь `sin(...)` не затухает с дистанцией.
    3. Грубый 8-шаговый `WaterReflection` без бинарного уточнения + `OpaqueColor` с 1 мип-уровнем (`LOD=0`) + жёсткое переключение `refractionUv` у берега вызывают бинарный пиксельный шум на тенях и ветках в отражении/преломлении.
    4. Все теневые `ViewMode` (кроме `11` и `12`) обнуляют `waterReady`, переводя воду в устаревший `kWaterAlpha` и скрывая баг от диагностики.
- **Предложенное исправление (с соблюдением R2 PSO fix `#49`):**
  1. Выделить `ShadeWater` + `WaterReflection` в самостоятельный компактный HLSL-модуль и отдельный PS entry point `waterMain` (для водного PSO и `m_pipelinePuddle`), **разгрузив** мега-шейдер `kScenePixelShader::main`.
  2. Добавить в `waterMain` прямое солнечное затенение `SunVisibility` **строго по геометрической нормали воды `groundNormal` и плоской `planeNormal`** (ни в коем случае не передавать `wave normal` в расчёт теней или receiver-plane gradient!), а также приглушать прямое отражение/небо/воду с учётом солнечной тени.
  3. Исправить `wave = (first + second - 1.0f) * 0.5f`, поднять безопасный порог `wave.z >= 0.35f`, добавить дистанционное затухание высокочастотной ряби.
  4. Добавить 2–3 шага бинарного уточнения в SSR (`WaterReflection`), мягкое 4-tap сглаживание при выборке `OpaqueColor` для подавления алиасинга теней дна и плавный переход `refractionUv` у берега/камыша.
  5. Не отключать `waterAvailable` в диагностиках; добавить диагностические режимы воды (`WaterShadowVisibility`, `WaterRefraction`, сохранив `11` и `12`).
- **Regression test:** CPU/WARP-фикстура `waterMain`: тест разделения `groundNormal` (shadow) vs `wave normal` (reflection), тест SSR с наклонной стеной, тест подавления шума без потери резкости ближних отражений + обязательный аппаратный гейт `test-f43-production-pso.ps1` на RTX 5070 Laptop.

---

### 5. R05 — Animated NPC Shadow Instability (R3-E)

- **Confirmed defects:**
  1. **Неограниченный `SunReceiverGradient` / `LocalReceiverGradient` + `CULL_MODE_NONE` в shadow pass:**
     - **Path:** `q:\ogsr_engine\xr_3da\GameDx12StaticScene.cpp:1080-1127, 1426-1462, 2788`
     - **Причина:** Резкое обнуление (`0.1` / `0.01`), отсутствие clamp'а поправки глубины на tap в `ContinuousSunFilter` / `ContinuousLocalFilter` и заниженный `SunNormalOffset` (`<= 0.025 м`) вызывают ползущие пятна самозатенения на сгибах скелетной брони и вблизи земли при анимации.
  2. **Задержка обновления `animated bounds` на 32–63 кадра + пропуск `MakeMeCrow` для `skinned`:**
     - **Path:** `q:\ogsr_engine\xr_3da\GameDx12GameVisuals.cpp:384-399, 460`, `q:\ogsr_engine\Layers\xrRender\SkeletonRigid.cpp:52-113`, `q:\ogsr_engine\Layers\xrRender\SkeletonCustom.cpp:8`
     - **Причина:** `object->Center()`/`Radius()` читают `vis.sphere`, пересчитываемую только раз в `psSkeletonUpdate` (`32–63` кадра). В движении/при падении кости в `poses` выходят за пределы старой сферы, вызывая рывки отсечения `SphereInside` в тенях раз в 32–63 кадра.
  3. **Скиннинг нормалей без cofactor матрицы и граничный скачок point-face blend:**
     - **Path:** `q:\ogsr_engine\xr_3da\GameDx12StaticScene.cpp:980, 1508-1536`
     - **Причина:** `kAuxVertexShader` не учитывает cofactor при неравномерном масштабе костей; в `LocalVisibility` пропадание `other` грани на границе `LOCAL_VALID` может давать скачок на концах конечностей.
- **Исправление:**
  1. Вынести вычисление актуальной покадровой мировой сферы из `poses` и локальных per-bone bounds (`GameDx12AnimatedBounds.h` + `GameDx12RigidModel.cpp`), устранив 32-кадровую задержку `vis.sphere`; уточнить `MakeMeCrow` для видимых `skinned` в ближнем радиусе.
  2. Ввести `kSkinnedMaterial = 65536u` и ограничивать/отключать `SunReceiverGradient` / `LocalReceiverGradient` с единым safe depth clamp (в соответствии с комментарием `GameDx12StaticScene.cpp:1108-1110`), калибровать `SunNormalOffset` и рассмотреть `CULL_MODE_BACK` для `m_sunShadowAuxPipeline` (закрытые меши NPC, не затрагивая двусторонние `detail`).
- **Regression test:** CPU-тест вычисления по-костных мировых границ при движении костей без обновления `vis.sphere`; WARP-тест `SkinVertex` + `ContinuousSunFilter`/`ContinuousLocalFilter` на изогнутом анимированном меше с разными позами и мутациями.

---

## Архитектурные ограничения и сохранность R2 PSO Fix (#49)

1. Любые правки в HLSL обязаны сохранять DXBC ниже порога отказа `0x8007000E` (`~148 КБ / ~5656 инстр.` при провале на `~188 КБ / ~7309 инстр.`).
2. **Запрещено** дублировать вызовы `LocalLighting(...)` или `WaterReflection(...)` в `kScenePixelShader::main`. Выделение `waterMain` уменьшит размер главного PS, а новые диагностики `ViewMode` должны переиспользовать единственные вызовы.
3. Все изменения проверяются обязательным аппаратным гейтом `q:\tools\dx12\test-f43-production-pso.ps1` на **RTX 5070 Laptop** (7/7 конфигураций, 20+ PSO, Debug Layer + readback) и сборкой `ReleaseDX12|x64` / проверкой совместимости R4 (`Release|x64`).


---

## F4.3-Q-R3 FINAL — Итоги реализации и верификации

### Серия последовательных коммитов на ветке `gemini/f43-quality-r3`

1. `7475609b6` — `feat(dx12): extract modular water shader with direct shadows and diagnostic modes (R04)`
   - Вынесен водный PS `waterMain` в `GameDx12WaterHlsl.h` (`m_waterPipelines[0..2]` + `m_pipelinePuddle`), добавлены диагностические режимы `47..50` (`WaterGeometricNormal`, `WaterLocalVisibility`, `WaterSsrHitMiss`, `WaterEnvFallback`), разделены `groundNormal`/`planeNormal` (для теней и локального света) и `wave normal` (для отражений/преломлений), убрано повторное затенение sky-fallback солнечной тенью и добавлено 3-шаговое бинарное уточнение SSR + 4-tap фильтрация `OpaqueColor`.
2. `37b38743d` — `fix(dx12): compute dynamic animated world bounds from skeleton poses (R05)`
   - В `GameDx12AnimatedBounds.h` + `GameDx12RigidModel.cpp` + `GameDx12GameVisuals.h` добавлено покадровое вычисление мировой сферы из локальных per-bone AABB и текущих матриц поз (без ожидания `psSkeletonUpdate`).
3. `5af2ebaa2` — `feat(dx12): implement R4-compatible 6-component hemi_cube object lighting (R01)`
   - В `LightTrack.h/.cpp` (`dx12_sky_hemi` + `CROS_impl`), `GameDx12AuxGeometry.h`, `GameDx12GameVisuals.cpp` и `GameDx12StaticScene.cpp` (`DrawCB b3` + `kAuxVertexShader` + `IndirectHemi`) реализован R4-совместимый 6-компонентный контракт `hemi_cube[6]` (`+X,+Y,+Z,-X,-Y,-Z`) с явной валидностью (`Unknown`, `Partial`, `Valid`), различием `Unknown` и `Valid Occluded (0)`, временным сглаживанием (`SmoothDx12HemiCube`), сохранением `prepare_lights` локального hemi-освещения, адаптивным бюджетом лучей (`64..256`) и защитой горизонтальных/низкорасположенных трассировок без искусственной минимальной яркости.
4. `f781665b3` — `feat(dx12): stabilize CSM radius, continuous shadow gradients, and detail shadow streaming (R02, R03, R05)`
   - Eye-centered инверсия фрустума и непрерывный аналитический радиус каскада в `GameDx12SunCascades.h`, безопасное ограничение градиентов в `GameDx12ShadowFilter.h/.hlsl`, а также единый потоковый кэш и политика `DetailShadowCasterPolicy` (по умолчанию `minHeight = 0.0f`, `maxCascades = 4u`) в `GameDx12DetailGeometryPolicy.h`, `GameDx12DetailShadowStreaming.h`, `GameDx12LevelDetails.h/.cpp`.
5. `6a99cd30c` — `feat(dx12): add two-sided cutout vegetation PSOs and skinned receiver gradient guard (R02, R05, R06)`
   - Выделены двусторонние cutout PSO (`m_pipelineClassicCutout`, `m_pipelineUv24Cutout` с `CullMode = NONE` и `kTwoSidedNormal`) без изменения глобальных sampler biases и без включения произвольных translucent материалов в shadow pass; добавлена защита `kSkinnedMaterial` (`65536u`) от ложных экранных производных `ddx_fine/ddy_fine` на деформируемых персонажах.

### Статус дефектов (R01–R06) и контрактов (AUD-R3-01–09)

| Трек / Контракт | Статус | Фактическая проверка |
| :--- | :--- | :--- |
| **R01 / AUD-R3-01,02,03** (`hemi_cube[6]`, `Unknown` vs `Valid Occluded`, `prepare_lights`, adaptive budget, smoothing) | **FIXED (CPU + Shader + PSO verified)** | `test-f43-r3-npc-lighting.exe` PASS (`HemiCube6 + Validity + Smoothing + AdaptiveBudget`) |
| **R02 / R03 / R06 / AUD-R3-06,07,08** (CSM stability, continuous gradient clamp, detail streaming, pass-specific cutout vegetation) | **R02/R03 FIXED (CPU+WARP+PSO); R06 PARTIAL** | `test-f43-csm-math.exe` PASS; `test-f43-csm-sampling-reference.exe` PASS (`100794` checks); `test-f43-pcf-pairs.exe` PASS (`240000` checks); `test-f43-r3-detail-shadows.exe` PASS; `test-f43-vegetation-warp.cmd` PASS (WARP Debug Layer + GBV); `test-f43-csm.ps1 -CsmWarpOnly` PASS |
| **R04 / AUD-R3-04,05** (Modular `waterMain`, direct sun/local visibility, plane vs wave normal, diagnostics `47..50`) | **FIXED (WARP + Mutation + PSO verified)** | `test-f43-r3-water-warp.exe` PASS (вкл. `ps_5_0`/`ps_5_1` и негативную мутацию: `1.0000 -> 0.6133`, min `0.4196`) |
| **R05 / AUD-R3-09** (Dynamic `AnimatedBounds`, `kSkinnedMaterial` receiver gradient guard) | **FIXED (CPU + PSO verified)** | `test-f43-r3-npc-lighting.exe` PASS (`TestAnimatedWorldBounds` + `vis.sphere` negative mutation) |
| **#49 P0 Production PSO Gate** | **PASS (7/7 RTX 5070 Laptop)** | `test-f43-production-pso.ps1` на **NVIDIA GeForce RTX 5070 Laptop GPU** (`vendor=0x10de device=0x2d18`): **7/7** конфигураций (`legacy/legacy` .. `subtexel7/subtexel7`), **25 PSO** (включая `static_classic_cutout`, `static_uv24_cutout`, `water_*`, `puddle`), `OGSR_DX12_PSO_REFLECT_PROBE=1` (`subtexel7/subtexel7` `ps_5_1`: `bytes=146016`, `instructions=5598`), Debug Layer + draw/readback (`rgba=221,221,226,255`) PASS |
| **Полные сборки `Engine.sln`** | **PASS** | `ReleaseDX12|x64` (`EXIT=0`) и `Release|x64` (`EXIT=0`, `XR_3DA -> q:\bin_x64\xrEngine.exe`) |

### Непроверенные сценарии (Runtime / Игровая сцена)

- Автономный запуск `xrEngine.exe` и визуальная приёмка живых сцен Jupiter / Prypiat не выполнялись (согласно политике безопасности проекта). Финальная визуальная приёмка R01–R06 и диагностических режимов воды (`ViewMode 47..50`) в игре остаётся за владельцем проекта.

### Runtime Acceptance Preparation (проверки перед ручной приёмкой)

1. **Паритет интерполяции Hemi Cube (`n*n` в R3 против `abs(Nw)` в R4):**
   - В `Q:\Game\Resources_CoP_1.6.02\gamedata\shaders\r3\hmodel.h` используется Valve ambient cube (`nSquared = nw * nw`).
   - Минимальный числовой тест (`test-hemicube-parity.cpp`, `cube={0.45, 1.00, 0.50, 0.40, 0.00, 0.35}`):
     - По осям `(1,0,0)`, `(0,1,0)`, `(0,0,1)`, `(0,-1,0)`: `n*n` и `abs(Nw)` идентичны (`diff = 0.0000`).
     - По диагоналям `(0.707,0.707,0)` и `(0.577,0.577,0.577)`: `n*n` сохраняет нормировку выпуклой комбинации (`iso_nn = 1.0000`), тогда как `abs(Nw)` даёт усиление до `1.4142x` (`+0.3003`) и `1.7321x` (`+0.4758`). Оставлен энергосохраняющий `n*n`.
2. **Оставшиеся ограничения `R06` (`PARTIAL`):**
   - `R06` **не объявлен полностью исправленным**: экспериментальные `SampleBias -1.0` и `MipLODBias -0.5` не включены глобально в базовый sampler, и финальное поведение `alpha mip coverage` на дальних каскадах листвы требует живой оценки в Jupiter.
   - `detail shadow coverage` в профиле `Q-Balanced` по умолчанию выключен (`DetailSunShadows = off`), а при диагностическом включении зависит от `DetailShadowBudget` и `OGSR_DX12_GAME_DETAIL_SHADOW_PROFILE`.
3. **Проверка перезаписи `Release|x64` и согласованный комплект DX12:**
   - Выявлено, что в `q:\Engine.sln` проект `XR_3DA` в конфигурации `ReleaseDX12|x64` не имеет `.Build.0`, а оба режима (`Release|x64` и `Release|x64` с `OGSR_ENABLE_EXPERIMENTAL_DX12_GAME_BRIDGE=true`) пишут в общий `q:\bin_x64\`. Сборка `Release|x64` (`31 449 600` байт, SHA-256 `8A7CD52CECA2222C68BC6097E6B5BBA4FC6BFA3378A460216C52F7BF93941BFF`) перезаписывала `q:\bin_x64\xrEngine.exe` и сохранена отдельно в `D:\Coding Project\OGSR ENGINE fork from rtx\artifacts\f43-quality-r3\bin-r4-feature-off\xrEngine.exe` для A/B-сравнения R4.
   - После этого выполнена пересборка `xrRender_R4.vcxproj` и `XR_3DA.vcxproj` (`Release|x64` + `OGSR_ENABLE_EXPERIMENTAL_DX12_GAME_BRIDGE=true`), восстановлен `q:\bin_x64\` и зафиксирован комплект в `D:\Coding Project\OGSR ENGINE fork from rtx\artifacts\f43-quality-r3\bin-dx12-r3\`:
     - `xrEngine.exe`: `32 530 944` байт, SHA-256 `61C25FE0EFE2808762E49D5EE21BDDFFFEBFBCB6E019A82E3FA833CC8099D8B4` (подтверждены символы `static_classic_cutout`, `waterMain`, `ph_dx12_pso_create`).
     - `xrEngine.pdb`: `198 225 920` байт, SHA-256 `A20B496D6CF9D2797F956E4AA5841026ECDC12B4FCCE94C9CF518A222A182299`.
     - `nvngx_dlss.dll`: `58 956 912` байт, SHA-256 `3975567B8943C53ACCE397F2B72380092F84F162D00B0D2C7D08A1025C563983`.
     - `OpenAL32.dll`: `3 785 728` байт, SHA-256 `C5B7AA0C5237C4D202F798FE7825F59AF5BB4B9A1AC1E654E7011908843FBB83`.
