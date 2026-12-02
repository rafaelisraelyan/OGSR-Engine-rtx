# V-ENV-06B-02A — разрешение: Reconstruction Contract & Frozen-B0 Prototype

Дата решения владельца: 2026-12-02. Проверенный remote parent: `71acc4084d67513841f753a7dc45dd9d22788c8b`. `AGENTS.md` перечитан, blob `a89a135925e98899e215a5bffb1da7c7b5791564`.

## Решение и границы

**OWNER AUTHORIZED: V-ENV-06B-02A — контракт и ограниченный CPU/offline prototype восстановления по неизменённым данным B0.** Владелец подтвердил предложение из [независимого ревью 06B-01](dx12-v-env-06b-01-independent-review-20261202.md). Дополнительное разрешение для выполнения этого ограниченного задания не требуется.

Это документационное дополнение к [центральной дорожной карте](08-roadmap.md), а не GPU-реализация, приёмка качества или разрешение на production. `08-roadmap.md` и исходники движка этим коммитом не меняются. Исторические HOLD снимаются только для указанного CPU/offline объёма.

B1 из 06B-01 REJECTED; не переносить его patch, view DXBC или новые source hashes в baseline. A0/FIX-01 остаётся default. Замороженный B0 с принятым switch correction остаётся opt-in; EX-06A-01 покрывает только известные шесть A0/B0 отклонений, не новые ошибки. Исторический FAIL 4.477798e-5 при 3.1e-5, weak-L FAIL, REF-01 D — INCONCLUSIVE и full view GBV INCOMPLETE сохраняются. Не повторять REF-02/compiler flag sweep.

## Проверяемая исходная точка

- Source baseline: `9247612b6a8d483cc178c314b6a1423f4b830f4f`.
- V-ENV-05 cumulative SHA-256: `6418ff6ff5e242a03c4b623611176a296612866f8a7f456ebbc9afa34aeb2114`.
- FIX-01 sampling patch SHA-256: `93a7e9e57b8b85a5ba9db9d2c1a2775860030917305fd5b7b80ce7e3f0177844`.
- V-ENV-06A patch SHA-256: `9e2c274c31649a6cf722ff56969a6226e3ff4c17351028416618012231e650b8`.
- Switch correction SHA-256: `8f731a6be1619224e7755b34c48eb6fe4d1e4fe661ed49132dbb613523fc2868`.
- Evidence `V-ENV-06B-01-review.zip` SHA-256: `cf7941c0e46833e527cd6cd51038207d0616bfe932fe4ef69efb58323c2e8c5d`.

Использовать `runtime-b0/`, `runs/B0-accuracy/` и выбранные `runs/B0-sequence/`. Каталоги `postimages/` и `runs/B1-accuracy/` относятся к отклонённому эксперименту, не к новой основе. Точно фиксировать hashes входов, metadata и фактически используемого декодера. Не пересобирать Windows/HLSL ради этого исследования.

## Контракт полей: установленное по исходникам и предлагаемое

Повторно прочитаны `runtime-b0/shaders/SharedAtmosphereCloud.hlsl` (RenderSharedCloud/ComposeSharedCloud), `CelestialSky.hlsl` (CelestialDirection/PixelSolidAngle) и `check-delta.cjs` непосредственно из указанного архива. Это чтение формата, не новый GPU-прогон.

В сохранённых normal-pass кадрах запись OutputRay — четыре float4 / 64 байта, little-endian FP32. Порядок слоёв: 0 view, 1 Sun disk, 2 Moon disk, 3 stars, 4 source diagnostics, 5 composed HDR. Для N=W*H смещение записи равно `64*(layer*N+pixel)`; конкретный размер и наличие trailers проверять по файлу, не считать любой остаток ещё одним изображением.

Layer0: radiance.xyz — result.air; transmission.xyz — total T; transmission.w — ground flag; solar.xyz — cloud L; solar.w — tau_cloud; interval.xyz — tau_air; interval.w — cloud-support flag. В ground rays result.air уже включает ослабленный вклад поверхности. Это не чистое атмосферное in-scattering. Layer4 содержит раздельные cloud solar/lunar/diffuse и counts, не дополнительное слагаемое к уже суммарному cloud L.

Предлагаемая цель prototype — совместный линейный трёхканальный L_joint и total T. Базис сохраняется как в B0; каналы 680/550/440 нм нельзя автоматически называть рабочим RGB. Раздельные L_air/L_cloud допустимы для диагностики, но независимое alpha-compositing заново запрещено. Формирование L_joint и порядок FP32-сложений зафиксировать отдельно.

ComposeSharedCloud добавляет уже ослабленные слои Sun/Moon/stars к air+cloud. Их оставить неизменными, вне истории prototype. **Не умножать celestial layers повторно на reconstructed T.** Изображения для просмотра строить только после raw comparisons, с документированной фиксированной display-процедурой.

Tau/stable loss — независимые диагностические reference. Не заменять linear-T reconstruction фильтрацией tau и последующей экспонентой; усреднение T и tau не взаимозаменяемо. Не восстанавливать малый loss через 1-T и не выдавать это за сохранённую высокоточную величину. Документировать отсутствие единственного точного tau после пространственного смешивания лучей.

## Прототип и защита от подглядывания в reference

До оценки freeze `RECONSTRUCTION_CONTRACT.md` и `QUALITY_PROTOCOL.md`: поля, единицы, проекция, layout, history keys, границы поддерживаемой динамики, метрики/критерии, fixed near-zero scales, development/holdout fixtures и STOP. Новый approximate контракт отделён от исторических точных gates; не переносить допуски для compiler refactor на пространственное восстановление и не ослаблять старые файлы.

1. Identity/bypass: exact copy сохранённых полей без фильтра; bitwise контроль дисков/звёзд и запрет лишних вкладов. Численный roundtrip композиции проверять отдельно от byte-copy, не скрывать его погрешность под approximate tolerance.
2. Неподвижные четырёхфазные выборки: одна фаза координат (x mod2,y mod2) за шаг. Повтор одного B0 кадра — static fixture, не настоящая динамическая GPU-последовательность. Сначала простое сохранение измеренных samples, без EMA/colour-clamp. После полного покрытия четырьмя фазами — exact recovery хранимых измеренных полей. Spatial fallback не должен помечаться настоящим измерением и блокировать последующую точную запись.
3. Cold start/reset: допустим один простой документированный spatial fallback только по доступным samples; без подбора многих фильтров. При невозможности — explicit invalid/needs-fresh-data. Допустимый dense fallback объявлять отдельным событием и считать N фактических samples, не 1/4. Coverage, confidence и age сохранять.
4. Separate oracle: reconstructor не получает full current frame, скрытые texels, будущие фазы, плотную tau/depth карту или готовое HDR. Только видимые samples, разрешённая metadata и валидная история. Score engine держит полный reference отдельно. Poison test: изменение скрытых/будущих значений не меняет текущий результат. Финальное добавление unchanged celestial layers допускается только после восстановления, не для подгонки фильтра.

## Проекция, история и ограниченная динамика

CelestialDirection — угловая панорама 360x135 градусов в текущих fixtures, не perspective camera. Восстановить точное соответствие pixel centres/directions и PixelSolidAngle из исходников и metadata. X периодичен; Y нельзя произвольно зацикливать. Проверить seam, верхнюю/нижнюю границы, odd dimensions и узкие synthetic fixtures. Ground/sky edges проверять без использования скрытого reference mask; отдельно известная аналитическая маска допустима только с явным происхождением и ценой.

History key включает session/epoch, разрешение/проекцию, medium generation, camera, physical time/lighting state, cloud/weather/advection state и shader/schema identity. Frame ordinal — средство контроля последовательности, не причина сбрасывать неподвижный кадр каждый раз; physical pause при неизменном состоянии должен сохранять историю. При неподдержанном camera/wind/time/light/weather change, seek, resize, generation change или разрыве последовательности — reject/invalidate, а не выдуманная reprojection.

На этом этапе не реализуется компенсация движения по одной cloud depth. Полного scene depth и volumetric motion в evidence нет. Synthetic disocclusion masks допускаются только как unit tests state machine, не как проверка реальной геометрии игры. Смена LUT требует invalidation; нельзя скрывать её физический скачок смешиванием несовместимых history.

Выбранные raw `sequence_29/sequence_30` — frame30/frame31 из 06B-01; это пара смены поколения при фиксированной сцене, не полный 40-frame raw фильм. Не придумывать недостающие промежуточные кадры. При нехватке реальной динамики тестировать reset на реальных доступных парах и маркированных synthetic transitions, не запускать новые GPU captures автоматически.

## Проверки, доставка и STOP

Базовый набор: zero-source, cloud-off, thin RainSF, Overcast, high-cloud sunset, interrupted transition, четыре старые exact/epsilon пары в identity/static режиме, pair LUT publication. Отдельные stress controls — seam, near-zero T/L, one-pixel signal, odd size, invalid history, unsupported state change, poison isolation. Phase cycling всех четырёх стартовых фаз должно покрывать каждый пиксель. Точный bypass не должен менять прежние failure masks; approximate spatial error измеряется отдельно.

Метрики: per-field absolute/relative errors с заранее определённым near-zero handling, max/RMS/p95 и координаты worst pixels; solid-angle-weighted energy; error versus phase/age, history validity и sample budget; weak signal и thin loss отдельно. Четырёхфазное exact static recovery — invariant, не доказательство качества холодного старта, динамики или ускорения GPU. Любой NaN/Inf, stale history, hidden oracle read, двойное attenuation или ложная маркировка результата — blocker. Approximate quality FAIL не скрывать исправлением порогов.

Разрешены только локальные CPU scripts/tests, документы и небольшие derived artifacts в существующем workspace. Использовать имеющийся Python/Node/C++ toolchain; не устанавливать зависимости, не пересобирать renderer/HLSL, не запускать A/B/GBV, не менять плотность/LUT или B0 bytecode. Перед записью — актуальный storage scan; 100 GB limit сохраняется, разрешения на cleanup нет. Свободное место SSD не подменяет бюджет intermediates.

Доставка: компактный self-contained ZIP с контрактами, CPU source/tests, минимальными raw inputs и hashes/offsets, loader schemas, frozen criteria, results/heatmaps/history-reset logs, MANIFEST.sha256 и CLOSEOUT. Не копировать прежний 20 MB пакет целиком и не сохранять полноразмерную копию каждой статической фазы. Никаких утверждений об ускорении GPU из CPU timing или доли sampled pixels.

**STOP после 06B-02A contract/offline gate или blocker.** Авторский PASS не запускает автоматически sparse GPU tracing. Никаких новых transport PSO, 06B-02B, V-ENV-07/08, игры, смены default, source commit/push/merge или закрытия issues. Следующий GPU-шаг — только после независимого design/reference review и отдельного решения владельца; его all-pixels transport path должен пройти собственное сравнение с frozen B0 до включения фильтра истории.
