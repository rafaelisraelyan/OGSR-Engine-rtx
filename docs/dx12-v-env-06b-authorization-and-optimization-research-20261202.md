# V-ENV-06 — разрешение продолжить на B0 и исследование оптимизаций

Дата решения владельца: 2026-12-02. Проверенный remote parent: `3d879945099612ff7a3f0ce41b018926d420eab4`.

## 1. Решение владельца и границы исключения

Владелец явно разрешил продолжить standalone-квалификацию V-ENV-06 на B0 под флагом с ранее предложенным ограниченным исключением и попросил изучить внешние реализации оптимизаций.

**OWNER AUTHORIZED: V-ENV-06B-01 — Primary Transport Qualification & One Conservative Experiment.** Это разрешение на следующий ограниченный шаг, а не приёмка 06A, всего 06B или production renderer. Документ дополняет [центральную дорожную карту](08-roadmap.md); прежний HOLD на продолжение заменяется только в указанном объёме. Сам `08-roadmap.md` в этом коммите не изменяется. Исторические результаты и параллельные ARCH/SUN-направления сохраняются.

Исключение `EX-06A-01`: известные нарушения A0-parity в шести сценах `disk_half_horizon`, `disk_hidden`, `two_zero_96`, `two_after_zero_96`, `three_zero_96`, `three_after_zero_96` не блокируют дальнейшие standalone-испытания неизменённого B0. Первоначальный FAIL 4.477798e-5 при пределе 3.1e-5 остаётся FAIL. Это не новый численный допуск и не утверждение об эквивалентности. REF-01 завершён с D — INCONCLUSIVE; конечный разброс CPU-моделей не является доказанной полосой ошибки GPU. См. [независимое ревью REF-01](dx12-v-env-06a-ref-01-independent-review-20261202.md).

A0/FIX-01 остаётся default; unset/0 выбирает A0, 1 — B0. Новый primary experiment требует отдельного выключенного по умолчанию переключателя и не заменяет ни A0, ни B0. Изменение default, автоматический merge, 07/08 и игровая интеграция не разрешены. Full view GBV INCOMPLETE, weak-L FAIL, визуальная непрерывность LUT publication и production performance остаются открытыми.

Исключение не распространяется на новые сцены, новые ошибки или дополнительные расхождения следующих патчей. Неизменённый B0 — baseline для измерения нового delta, но не математическая истина. A0 сохраняется как исторический контроль. Известные маски и величины нарушений должны оставаться видимыми в отчётах. Не повторять REF-02 или compiler flag sweep без новой доказательной гипотезы.

## 2. Зафиксированные исходники нашего кандидата

- Pinned standalone source: `9247612b6a8d483cc178c314b6a1423f4b830f4f`.
- V-ENV-05 cumulative SHA-256: `6418ff6ff5e242a03c4b623611176a296612866f8a7f456ebbc9afa34aeb2114`.
- FIX-01 sampling patch SHA-256: `93a7e9e57b8b85a5ba9db9d2c1a2775860030917305fd5b7b80ce7e3f0177844`.
- V-ENV-06A patch SHA-256: `9e2c274c31649a6cf722ff56969a6226e3ff4c17351028416618012231e650b8`.
- Switch correction SHA-256: `8f731a6be1619224e7755b34c48eb6fe4d1e4fe661ed49132dbb613523fc2868`.

В текущем исследовании заново прочитан `candidate/shaders/SharedAtmosphereCloud.hlsl` из `V-ENV-06A-review.zip`, SHA-256 `ff053351f845148864e56bb2e55511ade4bcb6cf892794b7d95933bd373eb8af`.

В этом snapshot `CloudDirect` уже отвергает источник с нулевой облучённостью, а `SharedCloudAt` не освещает ячейку с нулевой sigma. Не выдавать эти существующие проверки за новую оптимизацию. В `SharedAirAt` и `SharedSkyIncident` нет явного раннего обхода вычислений для источника с точно нулевыми тремя каналами irradiance. Это кандидат на измерение, не доказательство лишних инструкций в готовом DXBC: compiler может уже упростить часть работы. `IntegrateSharedRay` формирует воздушную сетку с геометрией обоих источников; удаление её границ даже для выключенного источника запрещено в первом эксперименте, поскольку меняет quadrature и T.

## 3. Внешнее исследование — что действительно прочитано

Это адресное исследование выбранных функций и официальных материалов, не полный аудит сторонних движков и не запуск их GPU benchmarks. Чужие цифры производительности не переносятся в OGSR.

### Wicked Engine — история, глубина и разреженная трассировка

Зафиксирован `turanszkij/WickedEngine` commit `accaa68f838f95ec4b381f877cc86fcee9f4b60b`.

Прочитан [volumetricCloud_reprojectCS.hlsl](https://github.com/turanszkij/WickedEngine/blob/accaa68f838f95ec4b381f877cc86fcee9f4b60b/WickedEngine/shaders/volumetricCloud_reprojectCS.hlsl), строки 1–240, blob `5c0c107f5f4baac766f1b6dd4672d38057e1b3f6`. Код использует cloud depth, previous view-projection, четырёхфазный checkerboard, scene-depth rejection, ограничение истории по соседним значениям и отдельный fallback при disocclusion. Начальная часть render shader также показывает отдельные secondary light marches и более грубый LOD по мере удаления световых выборок.

Для OGSR полезен контракт валидности истории, а не копирование коэффициентов фильтра. Нужны wind-aware reprojection из принятой FP64 advection, согласованные session/epoch/medium generation, reset на seek/resize и проверка быстрого изменения света. Общая глубина облака не даёт точного движения всех слоёв. Temporal reconstruction не должна скрывать исторический FAIL.

### Unity HDRP — coarse/fine, reprojection, bilateral reconstruction

Зафиксирован `Unity-Technologies/Graphics` commit `09e812d2cbd497aa507fe67c07319cd9e384388c`; это inspected master snapshot, не заявление о конкретном стабильном релизе.

Прочитаны [VolumetricCloudsUtilities.hlsl](https://github.com/Unity-Technologies/Graphics/blob/09e812d2cbd497aa507fe67c07319cd9e384388c/Packages/com.unity.render-pipelines.high-definition/Runtime/Lighting/VolumetricClouds/VolumetricCloudsUtilities.hlsl), строки 460–конец, blob `478a1af5caab997b15470814ba56d175cf965b1f`, и [VolumetricClouds.compute](https://github.com/Unity-Technologies/Graphics/blob/09e812d2cbd497aa507fe67c07319cd9e384388c/Packages/com.unity.render-pipelines.high-definition/Runtime/Lighting/VolumetricClouds/VolumetricClouds.compute), строки 1–240, blob `9e44c083f7cddaccfb8b8a9832f2650c44e13c29`.

Наблюдения: active/coarse density evaluation, возврат назад при обнаружении облака, увеличение шага в пустом пространстве, distance-based erosion LOD; отдельный reprojection pass с checkerboard, depth/history validity, учётом предыдущей экспозиции и bilateral fallback. Это практические образцы организации, не доказательство корректности для наших thin/transition fixtures.

В прочитанном ray marcher при T < 0.003 результат принудительно становится нулевым; есть density threshold. Эти политики НЕ принимаются для OGSR автоматически. Нельзя переносить их поверх наших tau/stable loss и слабых сигналов. [LICENSE.md](https://github.com/Unity-Technologies/Graphics/blob/09e812d2cbd497aa507fe67c07319cd9e384388c/LICENSE.md) указывает Unity Companion License for Unity-dependent projects: сейчас использовать алгоритмические идеи и собственную реализацию, не копировать код в OGSR. Перед любым заимствованием отдельно проверить условия конкретного файла.

### gd-clouds — компактный coarse/fine и depth-aware upsample

Зафиксирован `xfractalino/gd-clouds` commit `525d150d3a099edd1f88c1f1025faae7c87d73c5`.

Полностью прочитаны [cloud_march.gdshaderinc](https://github.com/xfractalino/gd-clouds/blob/525d150d3a099edd1f88c1f1025faae7c87d73c5/project/addons/gd_clouds/shaders/lib/cloud_march.gdshaderinc), blob `cb44ed33f5770e8c265f02e66a5c72d501100c98`, и [upsampler.glsl](https://github.com/xfractalino/gd-clouds/blob/525d150d3a099edd1f88c1f1025faae7c87d73c5/project/addons/gd_clouds/shaders/upsampler.glsl), blob `1d93b449e90ed2a9fbe97fd9c76a419c267ded7d`.

Coarse step имеет множитель 3, cheap density вызывает возврат к fine step; detail LOD зависит от шага; upsample взвешивает четыре соседних значения по depth. У этого marcher есть отсечение T < 0.01, а composite отдельно привязан к цветовому пути Godot. Для OGSR заимствовать идеи отбора работы и восстановления, не чужие light tints, spherical shell, threshold, post-tone-map composite или новую формулу плотности.

### Unreal Engine — масштабируемое восстановление и стоимость теней

Изучена [официальная документация Volumetric Cloud Component](https://dev.epicgames.com/documentation/en-us/unreal-engine/volumetric-cloud-component-in-unreal-engine), разделы Ray Marching Quality Modes и Volume Ray Marching and Shadow Maps. Документация разделяет tracing, reconstruction, upsampling, а также secondary shadow marches и более быстрые, менее точные Beer shadow maps. Закрытый исходный код Unreal не изучался.

Для OGSR это обоснование будущих отдельных экспериментов resolution/history и light-transport reuse. Ground cloud shadow map не заменяет произвольный путь от точки внутри облака к свету без отдельного depth/transport контракта. V-ENV-07 не начинается этим разрешением.

### Guerrilla Nubis — перспективное ускорение воксельных облаков

Изучены официальные описания [Nubis, Evolved](https://www.guerrilla-games.com/read/nubis-evolved) (2022) и [Nubis Cubed](https://www.guerrilla-games.com/read/nubis-cubed) (2023). Cubed описывает compressed signed-distance acceleration, воксельное представление и light-sampling acceleration. Evolved отдельно обсуждает ограничения temporal upscaling для быстро движущихся облаков. PDF слайдов через доступный web fetch не открылся; детали их формул и параметры здесь не заявляются проверенными.

SDF/occupancy acceleration — будущий кандидат, не повод заменить принятую процедурную модель. Для динамических two/three-state облаков нужно доказать консервативность пустых областей и учесть стоимость rebuild/invalidation. Выборка среднего mip или одной пустой точки не доказывает пустоту всего отрезка.

### Инструменты и DX12

[Microsoft PIX timing captures](https://devblogs.microsoft.com/pix/timing-captures/) и [NVIDIA Shader Profiler](https://docs.nvidia.com/nsight-graphics/UserGuide/shader-profiler.html) позволяют отделить длительность прохода от конкретных texture/latency/register ограничений. Использовать установленный и доступный инструмент; не предполагать наличие Pro disassembly или требовать установки SDK без разрешения. Сохранить собственные timestamps без GBV для performance и отдельные validation/counter captures. [D3D12 resource barriers](https://learn.microsoft.com/en-us/windows/win32/direct3d12/using-resource-barriers-to-synchronize-resource-states-in-direct3d-12) и существующий fenced resource owner остаются обязательными.

## 4. Приоритеты и совместимость

1. Сейчас: неизменённый B0, измерение primary work при реальной проекции и нескольких разрешениях, короткая temporal/lighting baseline sequence, затем один математически консервативный эксперимент.
2. После независимого результата: history/reprojection и depth-aware reconstruction с отдельным контрактом совместных air/cloud полей, wind, disocclusion и medium generation. Полный linear reference сохраняется, history выключается для численных gate.
3. При доказанной стоимости secondary rays: отдельное исследование светового cache с Sun/Moon раздельно, per-point planet visibility, корректными units и generation. Не подменять его surface cloud shadow map.
4. Позднее: conservative empty-space hierarchy/SDF, только после доказательства безопасных bounds для действительной density и всех transition states.

В нашем overlapping transport пустое облако не означает пустой воздух. Пропуск cloud density/light work должен сохранять atmospheric extinction/scattering и порядок интегрирования. Низкое T само по себе не ограничивает radiance от ярких дисков: для будущего early termination требуется оценка остаточного вклада, а не чужая константа. Нельзя независимо фильтровать sky/cloud alpha и повторно накладывать воздух.

## 5. Ограниченное задание 06B-01

Сначала создать неизменённый B0 baseline с точными hashes, затем снять normal non-audit timestamps, workload counts отдельно и доступный profiler capture. Использовать небольшие существующие fixtures и постепенно увеличивать разрешение при неизменной проекции. Один кадр для предварительной оценки перед длительными сериями; не экстраполировать 64x28 в 1080p FPS и не создавать новый игровой camera/renderer ради теста.

Первый предпочтительный candidate: exact-zero source elimination только для вычисления источников в `SharedAirAt`/`SharedSkyIncident`, если disassembly/counters подтверждают оставшуюся работу. Сохранять extinction, обе геометрические границы источников, сетку и порядок суммирования, zero/epsilon controls. Не считать Солнце выключенным только по горизонту наблюдателя. Не менять плотность, spectrum, shadow steps, дисковые PSO и LUT publisher. Если работа уже устранена compiler или экономия не подтверждена, вернуть NO BENEFIT и не выдумывать ускорение.

Новый delta сравнивать с неизменённым B0; существующие A0/B0 failures учитывать отдельно. Историческое исключение не разрешает новые failing pixels/channels. Зафиксировать локальные критерии до запуска; failure не лечить изменением tolerance. Контроль B0 без нового флага должен сохранять прежние продукты. Использовать один дополнительный выключенный флаг; запретить его случайную активацию в A0.

Пройти только затронутые CPU/raw GPU тесты, четыре FIX-01 пары, источник с нулевой и малой положительной облучённостью, per-point twilight/high-cloud controls и несколько wind/weather кадров. Полный GBV не объявлять пройденным по сокращённому PSO. Старые 22/43/111-frame матрицы без технической причины не повторять.

До нового build измерить storage: последний известный scan около 98 GB не является текущим. Лимит 100 GB, без новых больших worktrees/build roots и без удаления исторических доказательств. Readback больших кадров ограничить; timestamps/counters и несколько raw samples упаковать проверяемо. Один self-contained delta ZIP с manifest, precise preimages/patch, loaded bytecode hashes, baseline/candidate results и измеренной стоимостью всех новых passes/allocations.

**STOP после 06B-01 или blocker.** История/reprojection, LUT cache, SDF, 07/08, сторонние зависимости и production merge не запускаются автоматически. Никакого нового Windows/RTX исполнения и никаких результатов ускорения этим исследованием Tech Lead не заявлено; выполнены чтение документов, выбранного исходного кода и публикация решения.