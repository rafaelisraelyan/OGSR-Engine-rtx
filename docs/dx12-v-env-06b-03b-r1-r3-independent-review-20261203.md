# V-ENV-06B-03B-R1–R3 — независимое ревью

Дата: 2026-12-03. Проверенный документационный parent: `541983967b9d1eb28334811885193685e3cf9c13`. Прочитан актуальный AGENTS.md, blob `a89a135925e98899e215a5bffb1da7c7b5791564`.

## Решение

**R2-qualification: targeted source / supplied paired RAW quality PASS WITH NOTES. R3: recorded performance NO BENEFIT; targeted fixed-path hardware GBV evidence PASS WITH NOTES.** Сохранить guard-кандидат как ограниченный исследовательский эталон качества при чистом повороте камеры. Не внедрять его как оптимизацию: на измеренном workload полное GPU-время выше dense на 81.90%.

Принятая эксплуатационная основа остаётся 03A поверх 02E; A0/default, frozen B0 и прежняя measured history сохраняются. Исторический A0/B0 FAIL, weak-L FAIL, REF-01 D — INCONCLUSIVE и full transition GBV INCOMPLETE не меняются. EX-06A-01 не расширяется. Новый source merge, default promotion, translation/wind, V-ENV-07/08 или следующий пакет этим ревью не разрешены.

Документ дополняет центральную дорожную карту. Основной docs/08-roadmap.md и исходники движка этим коммитом не изменяются.

## 1. Целостность и воспроизведение

- `V-ENV-06B-03B-R1-R3-review.zip`: 181591232 байта, SHA-256 `301720e71301253e251f022383f49a6f7405e607c6811dfd071857c9ab9734d2`. 2229 файловых записей, ZIP CRC PASS, 2228/2228 внутренних hashes совпали; дубликатов и небезопасных путей нет. Отдельный BATCH_REPORT.md совпадает побайтно.
- Самостоятельный git apply R1→R2→R3 дал 2/2, 7/7 и 2/2 stage postimages. Отдельный cumulative replay воспроизвёл те же 7/7 затронутых конечных файлов. Это проверка семи предоставленных cumulative postimages, не всего build closure. Пять исходных preimages совпали с точными 03A postimages из прежнего ZIP.
- Cumulative SHA-256 `3890471ec4a5909264a638a235c4155e01cde8f1fca4d1481f012e08ca88b326`; R1 `ab793353bf1b3bc14bf767c66032511ee9f481c93e2e288540e5b76d0c8813e8`; R2 `4a3d273aa6d1073b78716e237176a05f7f22824723d1d9a59f6da28b6facebd7`; R3 `5b2e335e86a4ce05ff36d5af8b250790fc8f1ea95446d929db59bef858f538c4`.
- Проверены 10/10 packaged product hashes и совпадение protocol/policy с freeze hash-файлами. Хэш не является независимым доказательством времени фиксации. Новый historical Windows build не воспроизводился.
- Повторены 13 предоставленных Node-команд на Node.js 22.16.0/Linux: R1, два fresh controls, три quality набора, четыре phase набора, synthetic, timing, safety; все exit0. Это replay авторских программ, а не новый GPU-run.
- Дополнительно написан независимый Python/NumPy decoder/evaluator для всех пар L/T, пространственных/нормализованных/energy/compensated-temporal метрик, validity/age/phase, доступных guard masks и uint64 timestamps. Новый Windows/RTX/GBV-прогон ревьюером не выполнялся.

## 2. Независимая quality-проверка

Прочитаны все 183 compact paired кадра: 42 development, 41 additional, 48 holdout, 52 phase. Это 3370723 пар пикселей и 53931568 конечных FP32 значений в 16 физических полях записей; последние три слова каждой записи — uint metadata. Проверены hashes всех .pair.

| Набор | Кадры | Пиксели | Fresh | Reuse | Max abs L | Max abs T |
|---|---:|---:|---:|---:|---:|---:|
| Development | 42 | 1451520 | 1128901 | 322619 | .000513378531 | .006926894188 |
| Additional | 41 | 258503 | 188286 | 70217 | .000197947025 | .000585556030 |
| Holdout | 48 | 1658880 | 1032086 | 626794 | .000310689211 | .008664935827 |

Holdout reuse =37.78417%. Исходные L/T max=.002/.035 и остальные нормализованные, RMS/p95, perspective-solid-angle energy и temporal gates проходят. Независимые max/RMS/p95 отличаются от повторного Node evaluator не более 1.80412e-16. Temporal метрика воспроизведена по определению протокола через перенос предыдущей ошибки, не как доказательство отсутствия всех визуальных шлейфов.

В каждой паре фактически измеренные compact L/T совпадают с reference побайтно. Validity, ground/end class, age0..3, measured/retraced/reused source bits и phase membership согласованы. Для каждого reuse независимо подтверждено наличие trusted current guard и отсутствие rejected guard в радиусе2. Это проверка исполненной политики, не её универсальная гарантия.

Граница доказательств: большие quality серии переданы как compact .pair, содержащие reference/candidate L/T, reference tau и metadata. Полные исходные 64-byte view/diagnostic planes для всех 183 кадров не включены. Записанные freshMismatches=0 и original poison/full-record parity для этих серий остаются авторским provenance. Независимо проверена точность предоставленных fresh L/T; полного optical replay всех исходных ячеек нет.

52 phase frames — это четыре старта по 13 кадров на 7x5, а не все большие development сцены для каждой стартовой фазы. Там независимо проверены полные view records 1505 fresh pixels и 315 poison pixels. Accepted interpolated pixels в этих четырёх малых сериях отсутствуют; interpolation coverage дают большие quality серии и GBV, не сам phase test.

All-fresh cone/common controls повторены из реальных buffers; семь fixtures включают 166 cone rays и 1792 common-world rays. Это адресная проверка, не новая полная историческая матрица.

## 3. Ограничения качества и R1

В holdout есть 2764800 near-zero L channels. Класс `0 < stable total loss <= 1e-3` не встретился ни в одном из 183 scored frames: **NOT COVERED**, а не vacuous PASS thin gate. Синтетический 7x5 контрпример подтверждён: все guards совпадают, скрытая деталь всё же даёт ошибку .1. Поэтому даже успешный holdout не даёт верхней границы ошибки для произвольных subpixel clouds.

14 новых R1 компактных L/T/tauAir 128x72 independently reconstructed из прежних полных dense view records и совпали побайтно. Повторный check R1 подтверждает выбранные nearest-world centres, cones и cloud-only sweep. Higher-resolution centres не идентичны исходному мировому лучу; angular miss остаётся частью сравнения.

Для фиксированного slow_9 direction T680 при 96/192/384 cloud steps =.492814242840/.443026453257/.458977550268 при прежних air96. Это чувствительность along-ray quadrature; она не выделяет долю ошибки angular interpolation и не доказывает, что 384 шага — точное решение. Базовые runtime steps не увеличены. Старые five-frame FAIL предыдущего classifier остаются историческими отказами.

## 4. Производительность: независимый пересчёт

Проверены 384 целочисленные timestamp-записи, по96 measured кадров на D/F/G после8 warmups в каждом из четырёх чередующихся блоков. Разности uint64 вычислены до преобразования в floating point. Benchmark: один adapter/process, 128x72. 37.8% holdout reuse относится к другому quality workload, не автоматически к этому timing-набору.

| Режим | GPU p50 ms | p95 ms | max ms |
|---|---:|---:|---:|
| D: 03A dense | .519168 | .703240 | .881440 |
| F: fresh + history | .522752 | .671968 | .860832 |
| G: guard reuse | .944352 | 1.244936 | 1.504288 |

F/D +.003584ms(+.69%); G/D +.425184ms(+81.89719%). Overhead G/D положителен во всех четырёх блоках:79.96%,80.93%,88.66%,81.83%. Static subset median даёт небольшой выигрыш, но p95 заметно хуже; общего perf PASS нет.

Раздельные p50 G: prediction .006096ms, guard trace .470912ms, mask/test .003472ms, adaptive trace .459840ms, publish .002016ms. Сумма отдельных медиан не объявляется медианой кадра. Независимо для каждого measured G кадра рассчитана доля (guard+adaptive)/whole; её медиана **98.47628%**. Таким образом, непосредственно измеренная проблема — стоимость двух tracing sections, не преимущественно небольших mask/publish passes. Установленная причина на уровне hardware stalls/occupancy не доказана.

Source: guard phase использует compact index mapping и count порядкаN/4. Дополнительный pass dispatch охватывает count=N и выполняет early return для пикселей, не имеющих GuardRetraced. Это не compaction списка adaptive work. Два последовательных trace dispatch используют один guarded PSO. Факт full-grid запуска не означает, что повторно интегрируются всеN лучей: исходник и masks разделяют guards/adaptive. Время skip threads, register pressure, wave divergence и memory stalls без аппаратных счётчиков не разложены.

Timestamp marker включает prediction/guards/masks/adaptive/publish, необходимые barriers и initial poison. Present, CPU preparation, image readback/query operations вне scope. Это perspective primary path, не полный игровой кадр с перспективными дисками/звёздами. Только128x72 performance; качество256/320 не доказывает их timing. Hardware counters, VRAM residency и игровая производительность UNKNOWN.

## 5. GPU validation, lifetime и storage

Независимо сравнены22 final GBV frames с normal:145 пар файлов,7634124 байта совпали. В46555 output pixels реально есть **7529 accepted bilinear outputs**. Предыдущий coverage miss без интерполяции сохранён. Лог включает actual fixed transport/prediction/test/mask/publish PSO; errors0, live-device warning1. Это recorded fixed-path GBV evidence, не новый аппаратный запуск и не full transition coverage.

Повторены две logical injections (invalid flag/future stamp), каждая35 fresh pixels с exact dense result, и synthetic medium generation reset. Native invalid handles, device removal, новый штатный LUT-publication цикл и translation/wind не квалифицированы. Предыдущий исторический full transition GBV INCOMPLETE сохраняется.

Source сохраняет separate previous SRV/current UAV, ordered one-queue passes, barriers перед зависимыми чтениями и удержание owners до consumer fence. Рассмотрены основные record/submit/lifetime единицы; это не полный fault-proof всех ошибок API.

Recorded storage до/после:98297980784→98344739827 байт, +46759043; остаток до decimal100GB=1655260173 байта. Это предоставленные scans, не независимое сканирование NTFS. На128x72 history pair allocation655360Б, mask allocation65536Б; residency не измерена.

## 6. Инженерное решение и предложение

Сохранить R2-qualification как scoped quality/reference implementation при pure rotation. Не делать G default, не включать его в production и не переходить к translation/wind только на основании quality PASS. Численные пороги и выбор guards не ослаблять ради выигрыша.

Следующий возможный ограниченный эксперимент — эффективность исполнения уже выбранной работы, а не новый reconstruction filter: профиль dense/compact phase/adaptive при одинаковых inputs и истинных workload counters; затем только при подтверждённом основании проверить compact/tile-local список дополнительных pixel IDs с сохранением того же набора лучей, их глобальных координат, guards и mathematics. Профиль должен охватить хотя бы текущий128x72 и один больший проверенный размер; tiny workload overhead не экстраполировать на game resolution.

D3D12 позволяет GPU-generated indirect Dispatch, но compaction/ExecuteIndirect имеет собственную стоимость и не гарантирует ускорения. All-fresh parity и independent quality gates обязательны для любого нового index mapping. Не обещать, что compaction исправит почти полную стоимость guard phase; аппаратная причина ещё неизвестна. Стоимость построения списка и синхронизации считается полностью. Новый пакет этим ревью не запускается.

Если execution-only вариант не даёт выигрыша, оставить dense и закрыть этот guard path как quality-positive/performance-negative. Не бесконечно расширять scope и не ослаблять допуски. Основная физика и принятый03A остаются работоспособными.

## Первичные внешние источники

- Microsoft, [Indirect Drawing / compute command signatures](https://learn.microsoft.com/en-us/windows/win32/direct3d12/indirect-drawing): API допускает indirect Dispatch и generation аргументов на GPU; не утверждает speedup нашего алгоритма.
- NVIDIA, [Shader Profiler](https://docs.nvidia.com/nsight-graphics/UserGuide/shader-profiler.html): регистры, stalls, active threads per warp — измерения для локализации затрат, не данные уже полученного OGSR capture.
- Microsoft, [UAV barrier](https://learn.microsoft.com/en-us/windows/win32/api/d3d12/ns-d3d12-d3d12_resource_uav_barrier): контракт упорядочивания, не доказательство качества history.
