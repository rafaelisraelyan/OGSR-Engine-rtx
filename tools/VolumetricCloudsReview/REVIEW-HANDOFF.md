# Передача на независимое ревью

## База и фактические статусы

Git parent этой публикации — удалённый облачный checkpoint `b38ff43897e3b0315b0630a62d8d2a051b0071e5`. Локальная идентичность исходной работы `a1c098019f16b7a38e07f5ce4a99bc47b4768455` сохранена в происхождении. Эти ветки разошлись. Код опубликован в отдельном `tools/VolumetricCloudsReview`. Рабочий checkout и его локальные изменения сохранены.

- **A0/FIX-01** остаётся глобальным default. FIX-01 — предпочтительная морфологическая основа. HYBRID — опциональный контроль качества с тем же полем плотности и двумя пробами внутри длинной low-ячейки.
- **V-DENOISE-01** — scoped stationary PASS WITH NOTES. **V-DENOISE-02** — PARTIAL. Экспериментальный кандидат **R1/H2/S1**. Динамическое качество относительно HYBRID — **FAIL**. R1 и R3 практически совпали в измеренной матрице, преимущество послойной компенсации R2/R3 не подтверждено.
- **FIX-02 R4** отдельно сохраняет Frontal Nimbostratus, Convective Storm и Broken Rain Field. Художественная приёмка принадлежит владельцу. Диагностический rain-polish хранится отдельно от алгоритма.
- **Half-resolution / upsampling** — NOT IMPLEMENTED. **Full transition GBV** — INCOMPLETE. Асинхронный lifetime NativeFrame — NOT QUALIFIED.
- Исторические **A0/B0 accuracy FAIL**, **weak-L FAIL**, **REF-01 D INCONCLUSIVE**, **CPU projection FAIL**, **strict transition radiance equivalence FAIL** сохранены. [Исходный отчёт r4](evidence/r4-CLOSEOUT.md) · [Матрица алгоритмов](evidence/algorithm-matrix.csv)

## Активный standalone

`source/host/AtmosphereTransportProbe.cpp` создаёт стенд DX12. `MakeSharedCloudPipelines` в `SharedCloudProbe.inl` разрешает DXBC по имени entry point, варианта и суффикса. Ветка `ProbeSharedCloud` подготавливает immutable frame data, включает свежую трассировку, записывает GPU-команды и считывает кадр. Атмосферные LUT создаются `BakeTransmittance` и `BakeMultiple` из `source/shaders/foundation` либо восстанавливаются как закреплённые текстуры контрольного `earth_ground`. `NoiseGenerate.hlsl` и `WeatherGenerate.hlsl` генерируют шум и карту погоды. Цепочка 03A поверх 02E поставляет исторические HLSL includes и платформенные модули. Direct96 происходит из V-ENV-07-FIX-01.

### Фактически загружаемые entry points

- **Fixed panorama** использует `RenderSharedCloud` из `SharedAtmosphereCloud.hlsl`. **Transition panorama** использует тот же entry в `SharedAtmosphereCloudTransition.hlsl`. Суффиксы продуктов `-diversity` для FIX/HYBRID и `-diversity-denoise` для resolve-кандидатов. `GatherSolarDisk`, `GatherLunarDisk`, `EvaluateDiskSamples`, `DrawStars`, `ComposeSharedCloud` обслуживают текущие celestial rays и композицию панорамы.
- **Fixed perspective** и **transition perspective** используют те же `RenderSharedCloud` entry points в каталоге `perspective` и вариант имени продукта `-v07`. В режиме Direct96 наземные лучи ослабляют прямую солнечную составляющую. `BuildGroundShadow` и `ProbeGroundShadow` сопровождают отдельные конфигурации карты и диагностики.
- **Stationary temporal** использует `ResolveTemporal`, `ResolveSpatial` и `ComposeResolved` из `CloudResolve.hlsl`. **Dynamic temporal** использует одноимённые entry points из `DynamicCloudResolve.hlsl`. `ResolveSpatial` исполняется только при соответствующем mode/флаге. В `fix`/`hybrid` путь dynamic history выключен. Для переходов фактические state count, weights и загруженный продукт проверялись отдельно от имени сцены.

### GPU-ресурсы и физическая граница

`Renderer` владеет device и очередью. `CloudHistory` владеет raw buffer, парой history, опциональной пространственной плоскостью, выходом и upload snapshot. Transport пишет совместное линейное L/T в `u5` и читает локально генерируемое STBN в `t8`. `b7` задаёт packed perspective, `b8` — sampling, индекс, seed и инъекцию. Resolve использует `b0` на 64 байта, dynamic snapshot `b1` на 144 байта, `t0` raw, `t1` past history, `t2` current frame, `u0` next history и `u1` result. Страйды raw, dynamic history и result равны 64, 144 и 128 байт. У stationary history и result 64 и 80 байт.

Одна очередь выполняет свежий transport, переход UAV → SRV, temporal, опциональный spatial, compose и readback. Публикация индекса history происходит после завершения fence и потребления readback. Spatial держится отдельно от history feedback. Разделение слоя по оптическим guides позволяет оценивать correspondence. В истории остаётся одна физическая пара совместных L/T. Композиция добавляет текущую радиацию фона с ослаблением по спектральному T. Отдельные лучи светил сохраняют собственный transport. R1 использует камеру, R2 дополнительно переносит доминирующий облачный слой, R3 сравнивает два переноса. При различии UV уменьшается общий вес истории. Дельты low/high вычисляются до обёртки, а depth spread в этом срезе оценивается по опоре слоя.

## Зависимости и проверка

- V-DENOISE-02 ZIP поставляет точный r4 EXE, transport/resolve DXBC и данные runtime из `build/r4/runtime`. V-DENOISE-01 ZIP поставляет точный r10 и бинарный контроль HYBRID из `controls/hybrid/`. `Restore-Runtime.ps1` сверяет SHA-256 и разворачивает сценарии из этой ветки.
- V-ENV-06B-02B-02E ZIP поставляет семь OBJ из `build-inputs/objects/` для исторической перелинковки. Имена и индивидуальные SHA-256 в `02e-objects.json`. Заголовки подложки находятся в `source/headers`.
- V-ENV-06A ZIP поставляет исходники семи translation units в `source/modules`. У `Renderer.cpp` выбран `candidate/src`, чей `Renderer.h` совпадает с 02E. У остальных шести выбраны `fix01/src` с совпадающими заголовками. Точный источник, хэш и архивный путь отмечены для каждого файла. Побайтовое соответствие новых OBJ историческим не доказано.
- FIX-01, HYBRID, FIX-02 и V-ENV-07-FIX-01 имеют свои архивные postimages. `source-layout.json` связывает общие файлы без дубликатов. LUT, EXE, DXBC и архивы остаются внешними входами. Из ПО нужны MSVC 14.44.35207, SDK 10.0.26100.0, FXC `cs_5_1` и Node.js 26.10. SDK используются на условиях поставщиков.

Проверены 150 логических записей и 120 уникальных исходных файлов, из них 137 записей совпали с архивными манифестами. Проверены 97 quoted HLSL includes и 76 quoted C++ includes. Фактически восстановлены 50 runtime-файлов r4, 47 r10, 64 записи HYBRID и семь OBJ. Пересчитаны хэши восстановленных продуктов и выполнена аналитическая CPU-проверка проекции. Компиляция и новый GPU-прогон в задаче публикации имеют статус **NOT RUN**. [Поимённое происхождение](SOURCE-PROVENANCE.json) · [Реестр архивов](evidence/archives.json) · [Объекты 02E](evidence/02e-objects.json)

Проектные исходники публикуются с сохранением существующего корневого `LICENSE.md`. STBN представлен собственным генератором V-DENOISE-01 на основе опубликованного метода и контрольным хэшем. Сторонний код и маски NVIDIA в ветку не включены. Проектная маска получается локально из `Stbn.cjs` либо из снабжённого хэшем review runtime. [Работа STBN](https://research.nvidia.com/publication/2022-07_spatiotemporal-blue-noise-masks) · [Лицензия стороннего STBN](https://github.com/NVIDIA-RTX/STBN/blob/main/License.txt)

## Файлы для первого прохода

1. `source/host/AtmosphereTransportProbe.cpp`, `SharedCloudProbe.inl`, `CloudHistory.inl`, `CloudMotion.inl`, `GroundShadowProbe.h`.
2. `source-layout.json` и `source/shaders/denoise` с `CloudSampling.hlsli`, двумя resolve и transport entry points перспективы и панорамы. Карту общих и вариантных файлов использовать вместе с `SOURCE-PROVENANCE.json`.
3. `source/headers/CloudTypes.h`, `WeatherTimeline.h`, `CloudAdvection.h` и `source/shaders/foundation`. Для дождевых fixtures проверить `source/experimental/rain` и карту `rain`.
4. `scripts/frozen/V-DENOISE-02/Verify.cjs`, `scripts/frozen/V-DENOISE-01/Physical.cjs`, `tests/Verify-Slab.cpp`, продуктовые хэши и отрицательные результаты r4.
