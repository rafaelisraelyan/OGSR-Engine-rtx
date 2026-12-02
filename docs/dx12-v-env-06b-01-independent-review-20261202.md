# V-ENV-06B-01 — независимое ревью

Дата: 2026-12-02. Проверенный документационный parent: `994491f909730b807ee8deb9131e697cc4067db1`. Применимые правила `AGENTS.md` прочитаны, blob `a89a135925e98899e215a5bffb1da7c7b5791564`.

## Решение

**B1: REJECTED — новый radiance accuracy FAIL.** Ограниченный эксперимент 06B-01 завершён отрицательно. Не переносить его shader patch в следующий baseline и не расширять на него EX-06A-01. Это не отклонение B0 или принятой математики V-ENV-05/FIX-01.

**B0 profile / isolated LUT-publication evidence: targeted independent review PASS WITH NOTES.** Сохранить замороженный B0 opt-in и A0/FIX-01 default. Исторический A0/B0 FAIL 4.477798e-5 при 3.1e-5, weak-L FAIL, REF-01 D — INCONCLUSIVE и full view GBV INCOMPLETE остаются. Производительность B1 и его GBV NOT RUN по accuracy STOP; никакого ускорения B1 не доказано.

Этот документ дополняет центральную дорожную карту и [ограниченное разрешение 06B-01](dx12-v-env-06b-authorization-and-optimization-research-20261202.md). `docs/08-roadmap.md` и исходники движка этим коммитом не изменяются. Предложение 06B-02A ниже не означает автоматически разрешённую реализацию.

## Целостность и воспроизводимость

- Архив `V-ENV-06B-01-review.zip`: 19 948 178 байт, SHA-256 `cf7941c0e46833e527cd6cd51038207d0616bfe932fe4ef69efb58323c2e8c5d`. 493 файловых записи, ZIP CRC PASS, 492/492 внутренних SHA-256 совпали, нет дубликатов путей или внешних записей манифеста.
- Incremental patch SHA-256 `e7cc45c4dd2e62fe8cc4ea80f2cd8362418a5e009e54ccc652673f6fd57cbd26`. Самостоятельный `git apply` воспроизвёл 5/5 переданных postimages; собственно diff изменяет три файла. Применение прежнего switch patch к точному 06A snapshot подтвердило четыре preimages побайтно; пятый, SharedCloudProbe.inl, отличается только ранее документированным fixture-selection overlay.
- Все 32 packaged historical reference файла совпали с прежними архивами. Повторно проверены списки 74/74 frozen-runtime, 87/87 source-and-bytecode и 5/5 preimages. Сохранённые tau/Psi и CloudRayMath.hlsli также соответствуют прежним архивам. Это targeted provenance, не новое воспроизведение всей Windows-сборки.
- Авторский `node check-delta.cjs --read-only` повторно запущен, ожидаемый exit 1 с 25 scene/field failure entries. Отдельный Python/NumPy анализ написан и исполнен независимо от его вычислений. Новый Windows/RTX/GBV-прогон ревьюером не выполнялся.

## Accuracy: независимый пересчёт

18 обычных B0/B1 пар, по 32 256 лучей на вариант, всего 7 249 920 FP32 значений в полных кадрах. Все конечны. Packed input и cloud CBV побайтно одинаковы внутри пар; transfer/geometry/counts совпадают по объявленному контракту с допустимым знаком нуля. Три disk/star слоя побайтно совпадают.

| Поле | Новых нарушений |
|---|---:|
| Air L | 0 |
| Cloud L | 787 |
| Solar L | 1491 |
| Lunar L | 751 |
| Diffuse L | 0 |
| Unified HDR | 102 |
| Всего | 3131 |

Нарушения — сочетания поля, пикселя и спектрального канала, не 3131 уникальных пикселей. Некоторые неотказавшие поля L всё же различаются в последних разрядах; отсутствие нарушений не означает их побайтовую идентичность.

Худший нормированный witness: `high_cloud_after_sunset`, pixel (38,17), 550 нм, Solar L: B0=5.9330897784093395e-5, B1=5.8161695051239803e-5; delta=1.1692027328535914e-6 при limit=4.97258045850657e-9, то есть 235.12998x порога. Относительно B0 это 1.9706473%, а не 235% изменения света. Наибольшая абсолютная разность cloud/solar в других сценах достигает 1.2114644050598145e-4.

Новое уточнение независимого ревью: все восемь failing scenes имеют `transition=0`: disk_overcast, two_zero_96, three_one_96, day_both, solar_only, lunar_only, small_positive, high_cloud_after_sunset. Все шесть `transition=1` сцен проходят новый delta criterion, хотя не все их L-поля побайтно одинаковы. Среди 12 fixed scenes отказали 8, четыре контроля прошли. Это локализация проверенной матрицы, не доказательство корректности любых transition inputs.

Разность Solar L для day_both и solar_only совпадает точно; для small_positive она точно масштабируется на 2^-24. Разность Lunar L в day_both и lunar_only тоже совпадает. Новые ошибки возникают не только на реально выключенной ветви. Прямые CloudDirect/SharedCloudAt и IntegrateSharedRay не изменены в source diff, но их присутствие в перекомпилированном целом shader не гарантирует прежнего машинного вычисления. Конкретный первый расходящийся instruction/sample не установлен. Нельзя объявлять доказанным ни дефект FXC, ни только rounding, ни прежнюю REF-01 причину.

## Интегрирование и прежние endpoints

36 сохранённых normal-pass audit-лучей; 34 непустых, 7104 ячейки. Два cloud-off контроля идут отдельным TraceSky и не содержат полного cell audit воздуха. В непустых трассах проверены порядок и покрытие; sigma/длины/границы и вычисленный stable loss совпадают B0/B1. В ряде сохранённых трасс отличаются уже локальные cloud direct source coefficients, то есть последующее суммирование не объясняет весь эффект.

Отдельный FP64 replay предоставленных коэффициентов даёт max abs residual: T 9.24898e-8, tau_air 5.58193e-7, tau_cloud 1.32294e-6, cloud L 5.86832e-8, solar L 2.41565e-8, lunar L 1.17377e-15, diffuse L 4.10466e-8; air L на негрунтовых лучах 5.26451e-8. Это проверка накопления GPU-источников, не независимое доказательство физической правильности самих источников или shadow tau.

Для обеих исторических reference series повторно получено 0/21504 total-T violations по четырём exact/epsilon парам. Weak-L masks B0/B1 совпали: cloud538, solar389, lunar698, diffuse1339, всего2964 на серию; новых отказов нет. Этот старый endpoint gate не отменяет нового прямого сравнения B0/B1.

## Профиль B0 и ограничения измерений

Целочисленные 64-bit timestamps независимо вычтены до преобразования в floating point.

| Fixture | Primary view, мс | Сумма шести измеренных проходов, мс | Доля view |
|---|---:|---:|---:|
| three_before_one_96, 64x28 | 4.358208 | 5.910080 | 73.74% |
| interrupt_2, 128x57 | 3.729376 | 4.534880 | 82.24% |

Это выбранные отдельные записи B0, не same-session B0/B1 benchmark. CPU preparation не входит в GPU pass sum. Ни pass sum, ни подготовка диагностического harness не являются измерением полного игрового кадра.

Масштабирование: для 64x28/128x56/256x112 view p50 = .689056/.737216/1.353376 мс; p95 = .7100512/.7599104/1.372672 мс; maxima = .712384/.762432/1.374816 мс. На размер только три measured samples после двух warmups. Эти percentile описывают данную малую выборку, не статистически квалифицированный хвост распределения.

Фактический CelestialDirection использует угловую панораму 360x135 градусов, не обычную игровую perspective projection. Нельзя переносить эти результаты прямо на 1080p/1440p или на перспективный temporal pass.

Из приложенного raw zero-source контроля независимо восстановлены 1105920 air и cloud cells и нулевые shadow samples; 2211840 MS source evaluations — вывод из числа cells и проверенного DXBC с двумя MS выборками на air cell, не hardware counter. Полные raw некоторых профильных кадров, включая профильный interrupt_2, в компактном архиве не приложены; соответствующие workload counts остаются таблицей поставщика и предыдущими контрольными материалами. Hardware registers/occupancy/divergence/stalls, residency и allocation peak UNKNOWN; dcl_temps не является аппаратным register pressure.

## Изолированная публикация LUT

Сопоставлены 40 строк кадров и 40 событий publisher: frame и generation согласованы. Полные raw сохранены для выбранных кадров, включая четыре начальных и пару вокруг публикации. Запрос Mie 1x→2x — frame5; финальная строка Psi — frame29, producer fence39; публикация gen2 — frame31, consumer41. 25 work portions: min .205088, p50 .393824, p95 .4435008, max .448800 мс; no-work passes исключены из этих квантилей.

В паре frame30→31 cloud CBV совпал побайтно; в Input[3] изменился только mie.x у каждого источника. Время, ветер, погода, camera и направления/irradiance фиксированы. Независимые max abs изменения: air L .011274434626102448; cloud L .003032311797142029; HDR .010643064975738525; T .02502065896987915; tau_air .1624155044555664; tau_cloud 0.

Это наконец изолированное измерение дискретной смены физической среды, но не доказательство неправильного publisher и не визуальная приёмка плавной погоды. Для последующего temporal решения необходима согласованная invalidation на смене medium generation; не прятать физическое переключение произвольным смешиванием несовместимых history ресурсов.

## Validation и storage

Обычные аппаратные прогоны завершены с exit0 и zero Debug Layer errors; live ID3D12Device warning сохранён. B1 accuracy analysis exit1 ожидаем. Новый B1 GBV и performance A/B не выполнены. Прежний disk-only GBV имеет прежний scope; full view GBV INCOMPLETE не изменён.

Записанные inventory totals: 98058393373→98060838086 байт, рост 2444713 байт, один OBJ. Остаток до decimal100GB = 1939161914 байт. Свободное место на дисках и лимит intermediates — разные бюджеты. Это аудит предоставленных scan/logs, не самостоятельное сканирование NTFS ревьюером.

## Следующий шаг — предложение, не автоматическая реализация

Не повторять compiler flag sweep и не выдавать B1 новое исключение. Вернуться к точным сохранённым B0 products. Предлагается **V-ENV-06B-02A — Reconstruction Contract & Frozen-B0 Prototype**: сначала определить контракт восстанавливаемых joint L/T, истории и угловой проекции, выполнить ограниченный CPU/offline prototype на frozen B0 raw. Это проверка идеи и представления, не заявление об ускорении GPU.

Не начинать сразу wind-aware reprojection по единственной cloud depth: air и cloud sources интегрируются на разных глубинах; текущий probe не содержит полного scene depth и volumetric motion data. Определить недостающие данные явно. Диски/звёзды и их уже применённое затухание оставить отдельным неизменённым путём; не накладывать T повторно. Исторические tau/stable loss сохранять как диагностические reference; фильтрация T и tau не взаимозаменяема.

Первый identity/static-phase prototype должен проверять bypass, cold start, stationary four-phase sampling, reset на seek/resize/medium epoch и угловой seam; synthetic masks не считать реальной окклюзией игры. Динамические camera/wind/lighting cases на начальном ограниченном этапе могут отвергать историю, а не заявлять неподтверждённую коррекцию. Новый approximate quality contract нужен до оценки, отдельно от неизменённого точного B0 и исторических FAIL. Только после design/reference review и разрешения владельца переходить к sparse GPU tracing; его all-pixels path отдельно сравнить с frozen B0 до включения temporal filters.

V-ENV-07/08, смена default, production merge и изменения ARCH/SUN/R4 не разрешены этим отчётом.

## Внешний технический источник

[Microsoft HLSL precise](https://learn.microsoft.com/en-us/windows/win32/direct3dhlsl/precise): контракт разрешённого arithmetic refactoring объясняет, почему эквивалентный source-level rewrite не является гарантией идентичного shader result. Он не устанавливает причину конкретного B1 расхождения. Нового широкого аудита сторонних движков в этом ревью не проводилось.
