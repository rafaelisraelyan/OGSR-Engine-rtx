# V-ENV-06B-02A — независимое ревью

Дата: 2026-12-02. Проверенный remote parent: `02b474cc88c111f6fefa28a942c0d9ed05965e28`. `AGENTS.md` перечитан, blob `a89a135925e98899e215a5bffb1da7c7b5791564`.

## Решение

**Exact contract / selected CPU identity, history and provenance tests: PASS WITH NOTES. Spatial cold-start/reset fallback: REJECTED, 72/72 quality cases FAIL.** Ограниченный offline-этап завершён. Не объявлять успешным весь reconstruction path и не переносить отклонённый spatial fallback в renderer. Это не отказ от temporal reconstruction как класса методов.

Документ дополняет [центральную дорожную карту](08-roadmap.md) и [разрешение 02A](dx12-v-env-06b-02a-reconstruction-authorization-20261202.md). Основной `08-roadmap.md` и исходники движка этим коммитом не изменяются. A0/FIX-01 default, B0 opt-in, B1 из 06B-01 REJECTED. Исторический A0/B0 FAIL 4.477798e-5 при 3.1e-5, weak-L FAIL, REF-01 D — INCONCLUSIVE и full view GBV INCOMPLETE сохраняются. Нет автоматического разрешения на 02B, sparse GPU tracing, смену default, 07/08 или production merge.

## 1. Целостность и воспроизводимость

- `V-ENV-06B-02A-review.zip`: 5 663 933 байта, SHA-256 `72df5a0dd6c5b380152a1d09229330a3db194461d02468ab1cb1c2f22d8a563c`; 158 файлов, CRC PASS, 157/157 внутренних SHA-256, без дубликатов и выходов путей из архива.
- Все 112 entries из input-map сопоставлены непосредственно с прежним `V-ENV-06B-01-review.zip`: 80 полных копий и 32 проекции по 15 FP32 полей. Исходные SHA-256, размеры и выбранные байты совпали; проверены все шесть runtimeIdentity hashes. Это не пересборка исторического renderer.
- `REFERENCE_CONTRACT` фактически называется `RECONSTRUCTION_CONTRACT.md`, SHA-256 `69eddf0be2fdd5b7c50190fbac594e90e1ff6ce747e9cc7df688cdbb8b595d9f`; `QUALITY_PROTOCOL.md`, SHA-256 `781c1dad1f885723f3fe3f358492fbd5aad0a2c4d08b2b08838df34ab4f6ca86`. Хэши freeze совпали. Записанное время фиксации само по себе не является независимым доказательством хронологии.
- Повторно запущен поставленный `node run.cjs` на Node.js v22.16.0/Linux. Ожидаемый exit1: exact PASS, approximate FAIL. Восемь детерминированных файлов совпали побайтно: scores, worst-pixels, sample-budget, identity, legacy-masks, poison, reset, synthetic. Timings и timestamps не объявляются идентичными.
- Отдельный Python/NumPy decoder, angular interpolator и evaluator написан независимо от Node score. Прочитаны 17 кадров, 35 968 лучей, 3 452 928 конечных FP32 значений. Воспроизведены все 72 verdict/failure lists. Межреализационные различия max/RMS/p95 не превышают 5.453e-10; первоначальные quality thresholds не менялись. Node replay byte-exact, независимый Python interpolation не заявляется побайтово идентичным во всех значениях.
- Новый GPU-прогон, HLSL/Windows-сборка и изменение transport source не выполнялись. Записанный intermediate scan 98 060 838 086 байт до/после одинаков; recorded Git status одинаков. Свободное место SSD не заменяет лимит intermediates. Ревьюер NTFS пользователя не сканировал.

## 2. Принятый точный объём

Повтор Node tests и независимая декодировка подтверждают FP32-композицию `f32(f32(air+cloud)+f32(f32(Sun+Moon)+stars))`, перенос T и неизменность celestial bytes. Ground contribution уже находится в air. При дополнительном attenuation celestial возникли бы 8085 отличающихся каналов: проверка действительно различает двойное затухание.

68 статических четырёхфазных циклов покрывают каждый пиксель ровно один раз; после покрытия measured L/T и HDR совпадают точно. 272 шага Node replay детерминированы. История хранит только measured samples, spatial fallback туда не записывается. Poison tests и чтение source подтверждают границу reconstructor/oracle в проверенной реализации: reconstructor получает разрешённые samples и metadata, не скрытые reference texels или будущие кадры.

В паре frame30/frame31 (sequence_29/sequence_30) cloud CBV побайтно совпадает, packed input отличается только mie.x. Ключ различается generation; старая история сбрасывается до новой фазы. Во всех четырёх стартах 448 новых samples и 1344 spatial fallback, ноль старых measured samples. Предварительный dense frame30 учитывается отдельно как 1792 измерения. Это реальная пара публикации, не полный динамический фильм.

Независимый Python пересчёт сохранил точные legacy masks обеих reference-серий: total T 0/21504, cloud538, solar389, lunar698, diffuse1339. Они относятся к исходным/bypass данным, не превращают approximate output в PASS. Synthetic near-zero loss, invalid input, odd/узкие размеры, seam, reset/disocclusion и pause прошли поставленные тесты; реальная игровая окклюзия и motion compensation не проверялись.

## 3. Два разных контрпримера spatial fallback

Все 72 cold/reset случая (17 кадров × 4 старта + 4 generation reset) не проходят заранее заданный gate. T max превышает 0.25 в каждом канале каждого случая. Zero-source L остаётся нулевым, но T ошибается. Отказ не сводится к яркости Солнца или старому weak-L compiler-parity.

### Смешивание через горизонт

`high_cloud_after_sunset`, phase1, (31,19), 680 нм:

- Измеренный reference joint L = 1.1848626400e-6, ground flag 1.
- Верхний доступный луч (31,18): L = .17963859439, ground flag 0.
- Нижний луч (31,20): L = 5.4030181218e-7, ground flag 1.
- Почти равные угловые веса дают .089819565415 вместо 1.1848626400e-6.
- Weak-band RMS = .0078567317998 при пороге .000025, 314.26927x. Ошибка solid-angle-weighted энергии канала около 30.814%.

Ground flags прочитаны только независимым анализатором после результата, не передавались в реконструктор. Это измеренный дефект смешивания лучей с разным типом конечной границы.

### Самая большая ошибка T находится целиком в небе

`high_cloud_after_sunset`, phase0, (55,12), 680 нм:

| Луч | Ground flag | T |
|---|---:|---:|
| Целевой (55,12) | 0 | .814373672009 |
| Доступный (54,12) | 0 | .036984957755 |
| Доступный (56,12) | 0 | .011051691137 |
| Fallback | — | .024018324912 |

Абсолютная ошибка = .790355347097. Все три луча имеют один ground/sky класс. Поэтому одна маска горизонта этот контрпример не исправит. Любая выпуклая комбинация тех же двух соседей остаётся не выше .036984957755, то есть ошибка относительно целевого луча не меньше .777388714254. Это аргумент для данного neighbourhood, не теорема о невозможности всех методов reconstruction.

Входы имеют грубую угловую сетку 360x135 градусов (для 64x28 шаг около 5.625x4.8214 градуса). Результат не переносится автоматически на качество перспективного 1080p/1440p renderer. Но выбранный fallback в этих фиксированных tests неприемлем. Не менять thresholds и не подбирать новые веса на holdout, чтобы скрыть контрпример.

## 4. Reviewer-only проверка уже существующего dense режима

Разрешение 02A уже допускало отдельный dense запрос. Не изменяя поставленный reconstructor, ревьюер вызвал его существующий dense-input API на всех 17 frozen fixtures для четырёх стартовых фаз, затем по четыре stationary sparse updates: 68 последовательностей, 340 выходов. Все L/T и FP32 HDR точны, spatial fallback и invalid outputs отсутствуют.

Дополнительно выполнена реальная generation pair: dense frame30 → dense frame31. В frame31 reset reason generation, 1792 текущих измерения, ноль старых history и fallback. Это точная offline-демонстрация и проверка state machine, не новая реализация алгоритма и не изменение исходного 72/72 FAIL.

Инженерная рекомендация: полный fresh view на холодном старте и invalidation; measured history использовать только при доказанно совместимом состоянии. При отсутствии нужных данных — запросить свежий расчёт или явно вернуть invalid, не выдавать непроверенный spatial estimate за качественный full frame.

Стоимость dense refresh — N новых view samples, не N/4. Для чётной неподвижной сетки при dense bootstrap и последующем обновлении четверти pixels за F кадров: N+(F-1)N/4, не FN/4. Это подсчёт samples, не GPU speedup. Для odd размеров считать фактическую фазу. Диски/звёзды считаются своим прежним путём, не входят в эту оценку экономии.

При текущем консервативном history key изменение физического времени, камеры, ветра или освещения может сбрасывать историю каждый кадр. В таком динамическом случае dense policy даст N samples каждый кадр и не обеспечит sparse-tracing экономии. Реальное ускорение динамики требует отдельной проверенной reprojection/validity модели; не убирать поля ключа только ради увеличения hit rate.

## 5. Предлагаемый следующий scope

Не повторять серию spatial filter tuning. Принятый результат 02A — точное хранение/композиция и граница доступа к данным; rejected часть — восстановление свежего полного кадра из четверти samples без достаточной информации.

Предлагается отдельное разрешение владельца на ограниченный GPU prototype 06B-02B: сначала all-pixels transport parity с frozen B0 без history filter, затем dense cold/reset и stationary phase reuse под отдельным opt-in. Sparse dispatch, layout и frame/fence lifetime требуют собственного теста; точность CPU history не доказывает правильность новой GPU-перестановки. Не переносить old B1, не менять физику/плотность, disk path и publisher. Новые расхождения с B0 не покрываются EX-06A-01.

Качество движения, wind/depth-aware reconstruction, скрытые облачные края, перспектива и настоящая scene occlusion остаются отдельными открытыми контрактами. Пока динамика не поддержана, правильный fallback — свежий dense расчёт с честным бюджетом, а не temporal smear. All-pixels accuracy blocker останавливает следующий GPU-этап до оценки скорости; никаких заранее обещанных 4x.

Этот документ не разрешает автоматически 02B, 07/08, изменение default, merge или модификацию ARCH/SUN/R4. Следующее действие требует решения владельца. Исторические и новые неудачные результаты сохранены.
