# V-ENV-06B-03A–03D — независимое ревью

Дата: 2026-12-03. Проверенный remote parent: `9b951282294abd1641057be7d9e08b7372983e53`. Прочитаны AGENTS.md и точное задание `OGSR_V_ENV_06B_03A_03D_Codex_Batch.md` из вложений. Новых Windows/RTX/GBV-прогонов ревьюером не выполнялось.

## Решение

**03A: targeted source / CPU projection / recorded raw GPU primary transport PASS WITH NOTES. Последний пригодный checkpoint нового пакета — 03A. 03B: REJECTED как кандидат динамического reuse, development quality FAIL. 03C: BLOCKED_DEPENDENCY. 03D: выбранные safety/fallback/timing evidence PASS WITH NOTES; весь этап не принят.**

Сохранить A0/default, frozen B0/opt-in и принятый 02E measured-history контроль. Весь cumulative patch 03A–03D не становится принятым baseline: он включает отклонённый rotation classifier. Исторические A0/B0 FAIL 4.477798e-5 при 3.1e-5, weak-L FAIL, REF-01 D — INCONCLUSIVE и full transition GBV INCOMPLETE сохраняются. EX-06A-01 не расширяется.

Документ дополняет центральную дорожную карту. Основной 08-roadmap.md и исходники движка этим коммитом не изменяются. Нового разрешения на следующий пакет, default promotion, source merge, 07/08 или игровую интеграцию нет.

## Целостность и воспроизводимость

- ZIP: 128483673 байта, SHA-256 `37af3b494372b2d5b0e107d927b9322e721a54ad55f12a8b44a3b321c1bbe9d8`; 2523 записи, CRC PASS, 2522/2522 SHA-256. Повторов имён и небезопасных путей нет.
- Вложенный 02E ZIP побайтно соответствует ранее предоставленному архиву `a0cf20a016bae89a5bd6dc92a1cc618c90e0cf253db5ea0f7bb0b0089db3addd`. Три preimages 03A соответствуют точным файлам 02E.
- Самостоятельный git apply 03A→03B→03D воспроизвёл соответственно 5/5, 7/7 и 2/2 postimages; отдельный cumulative replay дал тот же конечный набор 7/7.
- SHA-256: patch03A `93f7578e8443cb57c995ceff87e1deef214dabfa8c85436182391a16d91be739`, patch03B `11ec4b5fcc2ab782ccb9f560ad81ed1c97dab5333517c2df9286bdeaab1fcbfe`, patch03D `b024054340d19dfd5dad5154ad07b12cf60dc094b13f32b82dd4be4fbd8f650e`, cumulative `6882b87a4c79894e19075b0688d18a4f2c8f3e7a4e1d3efc31b450e3a2d3b5b6`.
- Повторно выполнены семь поставленных Node-команд: projection, transport, historical, rotation, witness, safety, timing. Все ожидаемые exit codes совпали, rotation exit1 означает ожидаемый FAIL. Отдельные Python/NumPy проверки написаны для transport/phase parity, paired L/T quality, footprint, GBV metadata и uint64 timings.
- Проверены10/10 packaged product hashes. 372 строки r1/alternatePoison/r2 совпадают; все r1 bytes сверены. Полные альтернативные повторы не приложены целиком: их равенство — таблица и выбранные captures, не независимое чтение всех трёх наборов. Полная историческая Windows-сборка не воспроизводилась.
- Первый неудачный03A, ошибочный mode4 раннего harness и initial-state warnings сохранены. Решение по качеству использует `raw-03B-r1/`, не ранний неверный перспективный reference.

## 03A — принятый объём

Повтор CPU-теста: 276664 round trips, max FP64 около1.14e-13px, модель FP32 forward/FP64 inverse около4.87e-5px. Это тест формул, не точная эмуляция GPU.

Независимо подтверждён исходный delta gate для18 native/common-world fixtures. Common-world проверка задаёт legacy forward центральному лучу нового PSO; реальная перспектива отдельно проверяется dense/phase. Это адресная проверка генератора лучей и сохранности integrator, не новый физический oracle всех направлений.

Все32429 selected samples четырёх GPU-фаз на18 fixtures побайтно совпадают с dense perspective view/diagnostic. Незаписанные pixels сохраняют poison0x7fc01234; empty phases,7x5/1x5/5x1 и границы проверены. Повтор historical evaluator:0/21504 total-T violations на каждую серию, новых weak-L masks нет.

Перспективные captures содержат primary L/T и диагностику, не перспективные Sun/Moon/stars и не полный игровой HDR. Старая панорамная композиция — отдельный контроль. FOVy60°, без jitter/roll.

## 03B — полный raw quality review

Прочитаны все62 последовательные пары,193876 pixels на вариант. Итоговые L/T и dense reference конечны. Намеренный NaN poison в reuse-only view slots отдельно проверен как отсутствие записи, не ошибка итогового изображения.

162985 действительно трассированных samples побайтно совпали со своим same-input dense. 30891 reused,15.93338% набора. Input/CBV и текущие basis согласованы, counts/ground class/validity/age0..3 проверены. Max/RMS/p95 L/T независимого Python совпадают с Node до3.91e-18; perspective-solid-angle energy пересчитана отдельно. Остальные gates, включая temporal metrics, повторены поставленным evaluator; второй независимый temporal-error solver не заявляется.

| Кадр | max abs L | max abs T |
|---|---:|---:|
| slow_1 | .002333786339 | .011847257614 |
| slow_2 | .002075087279 | .010814666748 |
| slow_3 | .002383816987 | .013143539429 |
| slow_7 | .002026382834 | .011868953705 |
| slow_9 | .005066178739 | .045387566090 |

Пять кадров нарушают limit L=.002; slow_9 дополнительно T=.035. Пороги не менялись. 57/62 проходов не дают общую приёмку, holdout не выполнялся.

FP64 footprint/gather replay на30710 внутренне расположенных accepted interpolated samples даёт max residual1.40754e-7. Ещё33 координаты у целых texel/edge границ исключены только из footprint replay из-за неоднозначности точных GPU FP32 weights; raw quality/flags/fresh проверены для всех pixels. Это не bitwise GPU projection emulation.

### Контрпример: свежие соседние лучи не ограничивают текущий

slow_9,(93,25),680нм. Все четыре taps имеют sky class и stamp59; current ordinal60, age1. Значения взяты из свежего предыдущего dense, не из накопленной цепочки интерполяций.

| Previous tap | T |
|---|---:|
| (93,24) | .451252907515 |
| (94,24) | .442662864923 |
| (93,25) | .450142830610 |
| (94,25) | .442442595959 |
| Bilinear candidate | .447426676750 |
| Current dense | .492814242840 |

Предыдущий spread=.008810311556 проходит cutoff.025; ошибка=.045387566090 нарушает quality.035. CPU weights/gather согласуются с GPU. Origin, medium, cloud state и свет не меняются.

**Любая выпуклая смесь этих taps <=.451252907515; минимальная ошибка T=.041561335325 уже больше.035.** Подбор весов или clamp к тем же соседям не устраняет witness. Ограничение возраста до1 также его не устраняет. slow_1 нарушает L уже на первом переносе из полного кадра, следовательно весь FAIL нельзя объяснить накопленным ghosting.

Это не невозможность temporal reconstruction вообще. Это недостаточность выбранных наблюдений и history-only spread gate. Не установлена отдельная доля continuous cloud structure и угловой чувствительности дискретного ray marching. Не объявлять ошибку компилятора или старое REF-01 объяснение причиной этого FAIL.

## 03D — безопасность и покрытие GBV

Исходник использует отдельные previous SRV/current UAV, одну очередь, barrier после classifier, output barrier после trace и переход current в SRV после resolve. Deferred consume удерживает оба history buffers и uploads до consumer fence; на resize старые allocations сохраняются. In-place cross-pixel race не обнаружена в проверенном пути.

Обе logical fault injections invalid validity/future stamp дали fresh view, побайтно равный dense на всех35 pixels. Это не invalid native handles/device-removal. Queue stress использует slots0/1/2 и три случая неподтверждённого previous fence, максимум один предыдущий inflight.

GBV fixed-path log: errors0, live-device warning1. Десять кадров7x5/1x5:230 output pixels — dense40, phase52, retraced128, exact10, **accepted interpolated0**. Classify/trace/resolve PSO исполнялись, но успешный bilinear-reuse output не покрыт этим GBV набором. Fresh/exact outputs проверены. Это scoped validation, не полная GBV-приёмка интерполяции. Transition view отсутствует.

Пауза/LUT publication нового перспективного режима, failed publication, device removal и invalid native handles NOT RUN. Cap57600 pixels — pilot scope, не production scene policy.

## Стоимость forced dense

Независимо пересчитаны две серии по384 uint64-timestamp rows,144 measured frames на arm, шесть блоков AB/BA после warmup. Финальный повтор128x72,9216 actual rays:

| Arm | p50, мс | p95, мс | max, мс |
|---|---:|---:|---:|
| Perspective dense | .527696 | 1.085744 | 1.180256 |
| Forced dense + history write | .538320 | 1.0675632 | 1.192768 |

Delta median+.010624ms(+2.01328%). Первый повтор+.011648ms(+2.36088%). **NO BENEFIT**. Это цена сохранения свежего полного кадра, без classifier/local-reject стоимости; moving reuse speedup не квалифицирован. Относительный знак p95 между сериями меняется. Present, CPU preparation, итоговые readback/query copy не входят в GPU interval. Перспективных дисков/звёзд здесь нет.

History payload128x72=589824Б, allocation655360Б; два32Б/pixel buffers. Диагностика отдельно, residency/hardware counters UNKNOWN. Recorded intermediates98079740066→98098731257Б; остаток до decimal100GB1901268743Б. NTFS ревьюером не сканировалась.

## Следующее решение

Принять03A и сохранить02E; не включать03B и не строить translation/wind поверх него. Не повторять compiler sweep или подбирать cutoff только по пяти failing frames.

Предложение для отдельного согласования: ограниченный corrective batch с проверкой достаточности углового sampling и дополнительной текущей информации для history validation. Обязательные controls slow_1/slow_9 включают age1 и одинаковый end class. Возможные направления — репрезентативная угловая плотность и заранее определённая policy fresh guard samples/adaptive refresh; их стоимость считается полностью. Один локальный probe не является доказанной границей ошибки всех скрытых rays. Если данных недостаточно, выполнять fresh trace и честно фиксировать NO BENEFIT.

Новый approximate contract требует предварительной фиксации; старые FAIL и same-input dense сохраняются. Dense oracle не может участвовать в runtime выборе. Ревью не запускает следующий пакет автоматически.

## Первичные внешние контракты

[Microsoft UAV barrier](https://learn.microsoft.com/en-us/windows/win32/api/d3d12/ns-d3d12-d3d12_resource_uav_barrier), [resource states](https://learn.microsoft.com/en-us/windows/win32/direct3d12/using-resource-barriers-to-synchronize-resource-states-in-direct3d-12), [ExecuteCommandLists](https://learn.microsoft.com/en-us/windows/win32/api/d3d12/nf-d3d12-id3d12commandqueue-executecommandlists). Эти источники подтверждают правила API, не точность реконструкции. Новое широкое исследование сторонних движков в данном ревью не проводилось.
