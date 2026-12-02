# V-ENV-06B-02B–02E — независимое ревью

Дата ревью: 2026-12-03. Авторские прогоны: 2026-12-02. Проверенный remote parent: `79ac2dfc863aac79ca80b76b8da9c42ebde57f0d`. Прочитаны AGENTS.md, blob `a89a135925e98899e215a5bffb1da7c7b5791564`, и [разрешение пакета](dx12-v-env-06b-02b-02e-batch-authorization-20261202.md).

## Решение

**02B — targeted SOURCE / CPU / recorded RAW GPU parity PASS WITH NOTES. 02C/02D — SOURCE / complete supplied logs / selected RAW history and invalidation PASS WITH NOTES. 02E — recorded timing and fixed-path GBV evidence PASS WITH NOTES.** Сохранить checkpoint 02E как проверенный standalone-прототип точной measured history. Это не завершённая оптимизация движущейся сцены и не production acceptance.

Неизменный A0/FIX-01 остаётся default. Frozen B0 и новый frontend/history — отдельные opt-in. B1 из 06B-01 и spatial fallback 02A остаются REJECTED. Исторический A0/B0 FAIL 4.477798e-5 при 3.1e-5, weak-L FAIL, REF-01 D — INCONCLUSIVE, full transition view GBV INCOMPLETE сохраняются. EX-06A-01 не расширяется.

Документ дополняет [центральную дорожную карту](08-roadmap.md). Единый разрешённый пакет завершён; нового автоматического задания, смены default, source merge, 07/08 или игровой интеграции нет. Центральный 08-roadmap.md и исходники движка этим коммитом не меняются.

## 1. Целостность, происхождение и replay

- ZIP `V-ENV-06B-02B-02E-review.zip`: 24 835 455 байт, SHA-256 `a0cf20a016bae89a5bd6dc92a1cc618c90e0cf253db5ea0f7bb0b0089db3addd`; 1122 файла, CRC PASS, 1121/1121 внутренних manifest hashes совпали. Дубликатов и небезопасных путей нет. Отдельный BATCH_REPORT.md побайтно совпал с архивом.
- Самостоятельный git apply последовательных 02B→02C→02D→02E воспроизвёл соответственно 5/5, 6/6, 6/6 и 6/6 переданных stage files. Независимое применение cumulative patch даёт тот же конечный набор 6/6. Пять preimages побайтно совпадают с preimages прежнего 06B-01 review; rejected B1 не включён. Cumulative SHA-256: `74b15abd6c01e9cfcfe22590dd05c37794f9179c72a40f244bda84123d1a4c48`.
- Все 74 retained runtime files совпали с runtime-b0 предыдущего 06B-01 ZIP. Проверены 60/60 полных reference copies и 32/32 проекции по 15 FP32 полей из полных предыдущих buffers. Повторно проверены 109/109 source-loaded entries и пять patch hashes. 210 записанных обращений к FXC products разрешаются в 18 packaged имён. Имена загрузки и последующие hashes — документальная provenance, не самостоятельное наблюдение исторического D3DReadFileToBlob.
- В отдельном каталоге повторно выполнены поставленные Node CPU-index, dense-parity, phases/legacy, GBV-readback и benchmark-summary scripts; все пять exit0. CPU-index охватывает 17420 комбинаций размеров/стартов. Исходные evidence не перезаписывались. Отдельный Python/NumPy анализ raw, фаз, history metadata, inputs и целочисленных timestamps написан независимо от этих scripts.
- Новых Windows/MSVC/HLSL/RTX/GBV прогонов ревьюером не выполнялось. Проверка exact historical build от полного pinned tree не заявляется.

## 2. 02B: transport и реальные sparse-фазы

Независимо проверены 15 исторических B0 fixtures и три дополнительные формы 7x5, 1x5, 5x1 с приложенным frozen control. Все проходят исходный delta criterion. Из 15 исторических normal кадров 11 побайтно совпадают; максимальная абсолютная разность проверенного L — 7.1054273576e-15, lunar interrupt_2. T/tau/geometry/counts совпадают численно, сохранённые disk/star layers — побайтно. Коэффициенты, длины, границы и вычисленный stable loss в 15 normal audits совпали.

Четыре captured GPU-фазы на 18 fixtures покрывают 32429 пикселей. Каждый записанный view/diagnostic sample побайтно совпадает с dense frontend; все незаписанные слова сохраняют poison 0x7fc01234. Начальные фазы, пустые фазы и крайние столбцы проверены. Source change транспорта ограничен преобразованием compact dispatch ID в прежний глобальный pixel; W/H и ray centres сохраняются.

Для обеих исторических reference series собственный пересчёт даёт 0/21504 T violations. Weak-L masks совпадают: cloud538, solar389, lunar698, diffuse1339, новых отказов нет. Это не отменяет их исторический FAIL.

## 3. 02C/02D: граница raw-доказательств

Полные таблицы содержат 96 stationary и 48 dynamic кадров. Независимо сверены phase/sample/generation/ordinal/fence/slot invariants всех строк. Для 02C: 12 dense starts, 39809 fresh и 75999 retained samples, 36 кадров с ещё не подтверждённым previous fence, slots0/1/2, максимум два inflight. Все 96 записанных raw hashes соответствуют приложенным dense reference кадрам; это сверка журнала, не получение отсутствующих raw.

В ZIP фактически есть 12 stationary и 19 dynamic full history captures с metadata: **31 кадр / 55738 пикселей**, а не все 144 кадра. Все 31 независимо декодированы, конечны, hashes совпадают с отчётами. Joint FP32 L, T bits, generation, stamp, age<=3, validity и measured/retained provenance совпадают с независимой state-machine моделью. Для 12 stationary и трёх dynamic кадров доступна прямая побайтовая пара с dense frontend; оставшиеся 16 dynamic captures проходят исходный delta gate относительно приложенного frozen B0. Для остальных кадров сохраняются авторские таблицы и hashes, а не новая независимая raw-приёмка.

02D log reconciliation: 48 кадров, 12 dense и 36 phased; pause/resume совместимы, observer/wind/time/light/weather/epoch/gap/resize вызывают соответствующие resets. Модель не делает motion reprojection. Подготовка предыдущего fence не завершена ещё в трёх dynamic строках; максимум один предыдущий inflight в этой последовательности.

### Один history UAV и незавершённый CPU fence

В проверенном source один буфер history используется на одной существующей direct queue. После view есть output UAV barrier; после ResolveMeasuredHistory — barriers history и output. Каждая invocation читает/пишет свой pixel. CPU не перезаписывает содержимое живого history. Следующий GPU consumer подчиняется ordering/barriers даже когда CPU ещё не дождался fence предыдущего кадра.

Это не нарушение само по себе: [UAV barrier](https://learn.microsoft.com/en-us/windows/win32/api/d3d12/ns-d3d12-d3d12_resource_uav_barrier) упорядочивает UAV accesses, а отдельные вызовы [ExecuteCommandLists](https://learn.microsoft.com/en-us/windows/win32/api/d3d12/nf-d3d12-id3d12commandqueue-executecommandlists) на очереди сохраняют соответствующий порядок workloads. CPU fence нужен для безопасного освобождения/reuse CPU-owned allocations, не для обязательного CPU wait перед каждым корректно упорядоченным GPU доступом.

При изменении размера старый frameHistory удерживается захватом deferred consume до подтверждённого consumer fence. Initial poison имеет явные COMMON→COPY_DEST→UAV переходы. Существующий fail-closed drain сохранён. Это source/observed-window qualification одной очереди, не доказательство для async compute, устройства после потери или чужих invalid handles. Штатный publisher проверен, fault injection публикации и invalid D3D12 handles NOT RUN. Полный fault/lifetime gate не закрывается.

Прототип хранит 160 байт на pixel, включая исходные view/diagnostic records; это точное хранение измерений, не denoiser, не spatial interpolation и не компенсация движения. Ключ включает реальные inputs/cloud state, FP64 wind, time/session/epoch, medium generation и fixed/transition choice; PSO/schema фиксированы на сессию. Диагностическое ограничение ordinal/generation 2^24 связано с exact FP32 metadata, не shipping policy.

## 4. Изолированная публикация LUT

Независимо прочитаны retained frame42/frame43: cloud CBV совпал; изменились только input bytes 66,67,178,179,290,291, то есть mie.x трёх source blocks. Gen2 опубликован после producer fence78, новый dense consumer80. History reset произошёл при смене поколения.

Max abs changes: L_air .0112744346261, L_cloud .00303231179714, HDR .0106430649757, T .0250206589699, tau_air .162415504456, tau_cloud 0. Физическая смена среды не сглажена старой историей. Для воспроизводимого момента публикации harness явно ждёт предыдущий fence; это отдельная последовательность и не timing benchmark.

## 5. 02E: измерения и практический результат

Собственный Python анализ вычитает 64-bit timestamp integers до преобразования в floating point. Проверены 1152 frame records, 144 measured на каждый arm и workload, 8 warmups +24 measured в блоке, шесть чередующихся ABC/CBA блоков.

A — frozen B0 dense, B — новый all-pixels frontend, C — history + phases. Неподвижная сцена 128x56, значения в мс:

| Arm | whole GPU p50 | p95 | max | view p50 | resolve p50 |
|---|---:|---:|---:|---:|---:|
| A | 1.206912 | 1.351912 | 1.496096 | .716512 | 0 |
| B | 1.195504 | 1.221907 | 1.365984 | .705520 | 0 |
| C | 1.144784 | 1.224968 | 1.335008 | .642880 | .010240 |

C/A median gain 5.14768%, абсолютная экономия .062128ms. Чистое сравнение C/B — 4.24256%, .050720ms. Во всех шести блоках stationary C/A быстрее на 4.83–5.99%; C/B на 3.97–4.77%. Следовательно, положительный результат не основан на одном случайном блоке. Дополнительного statistical/general hardware acceptance не заявляется.

Reset-heavy p50 A/B/C = 1.233952/1.229520/1.238960ms. C/A +.40585%, p95 C1.3867184 против A1.2833424ms. **NO BENEFIT**, а не ускорение динамики. Разброс отдельных блоков не скрывать.

За 32 stationary кадра C действительно вычисляет 62720 samples против 229376: уменьшение на 72.65625%. Это не 72.66% экономии времени: даже view p50 C/B быстрее лишь на 8.88%, а диски/звёзды и другая работа остаются. Hardware bottleneck не измерен; не объяснять ограниченный gain догадками об occupancy/регистрах. Reset-heavy вычисляет те же 229376 samples.

Benchmark идёт через ExecuteImmediate с ожиданием завершения каждого кадра, в отличие от отдельных queued correctness tests. GPU whole marker включает измеряемую последовательность passes и initial history poison, но заканчивается до финальной readback copy/query resolve; Present, CPU preparation и game frame не входят. Frozen LUT не обновляется в benchmark. Это не end-to-end frame latency и не gaming FPS. CPU preparation median около 3.48–3.58ms на статике — стоимость данного диагностического harness, не профилирование production engine.

History allocation128x56 =1179648 bytes; дополнительная diagnostic metadata =458752 bytes/frame. Прототип ещё не является компактным shipping layout. Residency, hardware counters и реальные peak allocations UNKNOWN. Статический выигрыш не следует экстраполировать на перспективный 1080p/1440p кадр или постоянно движущуюся погоду.

## 6. Validation и storage

Пять retained GBV readbacks7x5 побайтно совпали с normal dense reference; metadata подтверждает bootstrap35 и фазы12/9/8/6. Авторский аппаратный log содержит создание реального fixed view indexing и ResolveMeasuredHistory PSO, zero errors, один live ID3D12Device warning при завершении. Transition view не участвовал. **Scoped fixed-path hardware GBV evidence PASS; full transition view GBV INCOMPLETE.** Нового аппаратного запуска ревьюером нет.

Сохранён ранний неудачный 02C readback: диагностические биткасты малых uint в float заменены численно представимыми FP32 integers, внутренний stamp остался uint. Неудачный результат не вычищен. Invalid-history/native-handle fault injection не добавлялся.

Recorded inventory: 98067195546→98079737647 bytes, +12542101; остаток до decimal100GB 1920262353 bytes. NTFS пользователя ревьюером не сканировалась. Отдельно учтённое свободное место SSD не подменяет intermediates limit.

## Инженерное решение после всего пакета

Принять отдельные GPU-модули indexing, dense bootstrap/reset и measured history как экспериментальную инфраструктуру. Не возвращаться к spatial filter tuning 02A и rejected B1. Не требовать нового прогона всей исторической матрицы только ради повторной упаковки.

Приоритет следующего решения — польза на движущемся изображении и репрезентативной проекции, а не дальнейшая полировка неподвижного кэша. Для реального temporal reconstruction нужен отдельный контракт observer/wind/lighting validity, нужных глубин и непрерывной динамики, с same-input dense reference и dense fallback. Одна cloud depth не считается доказанным движением всех joint air/cloud contributions; известный одноклассовый sky контрпример .790355 T остаётся контролем.

Новый пакет, default promotion и игровая интеграция этим ревью не разрешены. Результат 02B–02E — корректная ограниченная GPU-инфраструктура и небольшой измеренный stationary gain, не завершённый V-ENV-06.
