# V-ENV-06B-02B–02E — единый автономный пакет GPU history qualification

Дата решения владельца: 2026-12-02. Проверенный remote parent: `3692ff09778bdfd4f2f0c8ef64399b0928b39d77`. Прочитаны AGENTS.md (blob `a89a135925e98899e215a5bffb1da7c7b5791564`), центральная матрица V-ENV и [независимое ревью 02A](dx12-v-env-06b-02a-independent-review-20261202.md).

## Решение владельца

**OWNER AUTHORIZED: один пакет V-ENV-06B-02B → 02C → 02D → 02E с внутренними авторскими гейтами и единственным независимым решением по всему результату.** Владелец попросил выполнить несколько этапов сразу, а решение принять после получения результатов. Дополнительное разрешение между указанными этапами не требуется. Нумерация 02C–02E вводится этим документом для ограниченных частей пакета, а не обозначает уже реализованные компоненты.

Этот документ дополняет [центральную дорожную карту](08-roadmap.md). Прежние требования отдельного разрешения перед 02B и промежуточного независимого ревью заменяются только для этого пакета. Авторский PASS разрешает переход внутри пакета, но не означает независимую приёмку. Основной 08-roadmap.md и исходники движка в этом документационном коммите не изменяются.

Объём: GPU parity, точная measured history, dense cold/reset, stationary phase reuse, динамические invalidation tests и итоговая измерительная квалификация. **Не включены:** полноценная camera/wind reprojection, spatial filter tuning, новые аппроксимации переноса, перспектива/game depth, V-ENV-07/08 или production merge. Поворот панорамных texels не выдавать за доказательство репроекции игровой камеры.

## Сохраняемое состояние

A0/FIX-01 остаётся default, frozen B0 со switch correction — opt-in. B1 из 06B-01 и spatial cold/reset fallback из 02A отклонены; не переносить их в baseline. Исходный FAIL A0/B0 4.477798e-5 при 3.1e-5, weak-L FAIL, REF-01 D — INCONCLUSIVE, full view GBV INCOMPLETE сохраняются. EX-06A-01 покрывает только ранее перечисленные A0/B0 отклонения, не новые ошибки.

Pinned source `9247612b6a8d483cc178c314b6a1423f4b830f4f`. SHA-256 цепочки:

- V-ENV-05 cumulative: `6418ff6ff5e242a03c4b623611176a296612866f8a7f456ebbc9afa34aeb2114`.
- FIX-01 sampling: `93a7e9e57b8b85a5ba9db9d2c1a2775860030917305fd5b7b80ce7e3f0177844`.
- V-ENV-06A: `9e2c274c31649a6cf722ff56969a6226e3ff4c17351028416618012231e650b8`.
- Switch correction: `8f731a6be1619224e7755b34c48eb6fe4d1e4fe661ed49132dbb613523fc2868`.

Evidence: 06B-01 ZIP `cf7941c0e46833e527cd6cd51038207d0616bfe932fe4ef69efb58323c2e8c5d`; 02A ZIP `72df5a0dd6c5b380152a1d09229330a3db194461d02468ab1cb1c2f22d8a563c`. Использовать runtime-b0 и B0 captures; postimages отклонённого B1 не являются основой. Последнее принятое 02A exact поведение — контракт и CPU reference, не разрешение переносить провалившийся fallback.

## 02B — GPU transport parity и выбор фаз

До новых результатов зафиксировать BATCH_PROTOCOL.md: scope, исходные численные допуски, byte-exact invariants, stage dependencies, fixtures, performance methodology и STOP. Не менять ACCURACY.md или допуски задним числом.

Сначала проверяется новый all-pixels frontend без истории относительно фактически сохранённого frozen B0 DXBC. Затем каждый выбранный sample sparse-dispatch проверяется против соответствующего full-frame B0 при тех же inputs. Сохранять глобальные pixel coordinates, полное W/H, направления лучей, quadrature и порядок интегрирования; не заменять фазу пониженным разрешением с другими ray centres. Минимальные indexing/dispatch изменения допускаются, математические функции density/light/transport не переписывать. Путь default и retained disk/star products неизменны.

Все четыре фазы и starting phases, odd/узкие размеры, angular seam, no out-of-range access, B0 radiance/tau/T/stable loss, прежние exact/epsilon и weak-L controls. Identity/copy должен быть exact; пересчитанный transport оценивается по исходному заранее закреплённому delta gate, без нового исключения. Новые расхождения — blocker зависимого sparse пути. Не объявлять full dispatch с отбрасыванием outputs реальным уменьшением tracing work.

## 02C — GPU measured history, полный старт и сброс

После 02B реализовать отдельный opt-in history mode, выключенный по умолчанию. Полный свежий view при холодном старте или invalidation, затем обновление одной фазы при неизменном совместимом состоянии. После dense bootstrap в неподвижной сцене каждый выход должен быть корректен сразу, без ожидания четырёх фаз. Пространственный fallback, EMA и colour clamp не использовать.

История хранит измеренные joint L и T, явные validity/age/provenance. Не переносить скрытый reference или будущие кадры; проверить GPU poison/uninitialized controls. Tau/stable loss остаются диагностическими reference, не вычислять малый loss как 1-T. Спектральный базис и FP32 composition сохраняются; ground уже входит в air, celestial background уже ослаблен, не применять T второй раз. Sun/Moon/stars вне этой history и не считаются сэкономленными view samples.

Использовать существующие device, queue и frame/fence owners. Вывести history generation, read/write roles, states, last-use fences и checked capacities; не перезаписывать ресурс, пока его читают предыдущие кадры. Нужны явные ordering/barriers и retirement, а не утверждение, что двух buffers всегда достаточно. Несколько кадров в полёте, resize/teardown, failed publication и invalid handles проверять по доступному bounded harness; не создавать новую очередь/renderer/clock.

## 02D — реальная динамика и безопасная invalidation

Без camera/wind reprojection. Проверить pause/resume, изменение observer position, FP64 wind, lighting, двух-/трёхсостоянийной погоды, seek, resize, frame gap и фактическую публикацию LUT. При неподдержанной динамике history сбрасывается и выполняется свежий dense view. Сравнивать с dense reference с точно такими же inputs каждого кадра, а не с предыдущим изображением.

Frame ordinal не должен сбрасывать физически неизменный pause; изменение семантических ключей не скрывать ради history hit rate. Сравнивать actual medium/source/observer generations, а не один номер. Запрет смешивания поколений сохраняется. Изолированную публикацию проверить с фиксированными camera/time/cloud/wind/light и изменением только Mie/medium generation. Скачок физической среды не скрывать temporal blend.

Разрешены адресные новые standalone captures в существующем build, включая компактные непрерывные последовательности; synthetic tests помечать. Исходный angular atlas 360x135 градусов не переименовывать в перспективный game frame. Отсутствие динамического ускорения при постоянных resets — допустимый итог NO BENEFIT, не повод уменьшать correctness key.

## 02E — итоговое качество, стоимость и validation

Сравнить frozen B0 dense, новый all-pixels/history bypass и кандидат history+phase. Same-session inputs/adapter, warmup, чередование порядка, достаточные повторные измерения; точное количество и raw timestamps сохранить. Timing без counters/GBV. Раздельно показать cold/reset стоимость, stationary steady-state, dynamic reset-heavy и полный measured pass sum, включая history copy/read/write/resolve, unchanged disks/stars и LUT work. CPU preparation/recording/submission отдельно от ожиданий/readback.

Посчитать реальные новые samples и dense fallback. При чётной неподвижной сетке за F кадров dense bootstrap + phase updates дают N+(F-1)N/4, а при постоянных resets FN; это счёт samples, не обещание 4x. Показать reset/reuse rate, history age, дополнительные allocations и реальную память при доступности; недоступные hardware counters/residency UNKNOWN. Не экстраполировать диагностическое разрешение на игровой FPS.

Визуальные кадры/короткие последовательности с фиксированным display path, raw L/T errors и worst-pixel maps; tiny diagnostic grids не являются полной visual acceptance. Обычный Debug Layer и адресный GBV новых history/resolve/indexing passes; scope каждого результата явный. Старый full view GBV INCOMPLETE не переименовывать. При повторной задержке создания старого PSO локализовать, не делать бесконечных повторов. Новый lifetime/validation error блокирует затронутый кандидат.

## Правила автономного продолжения и STOP

После успешного внутреннего гейта Codex сам переходит к следующей части, сохраняет incremental patch + hashes + compact evidence, не ждёт отдельного сообщения владельца. На первом существенном дефекте не начинать бессистемную серию вариантов: разрешено адресное исправление при установленной причине, без изменения scope/thresholds.

Если базовая accuracy, ресурсы, provenance или storage блокируют зависимую часть, не продолжать её на заведомо неверном основании. Сохранить last-good checkpoint, отметить downstream BLOCKED_DEPENDENCY; безопасные независимые проверки и итоговый отчёт завершить. Полезный неполный результат допустим. NO BENEFIT не останавливает безопасную оценку уже корректного пути. Старые weak-L, A0/B0 exception и full-view GBV notes сами по себе не требуют повторного исследования.

Одно итоговое независимое ревью после 02E либо блокирующего завершения. Решение владельца: принимать конкретный кандидат/отдельные части, доработать или отклонить. Запрещены автоматическое принятие, default promotion и merge.

## Ресурсы и доставка

Проверить actual remote HEAD, dirty state и storage до работ. 100 GB intermediates limit сохраняется, последний recorded 98.060838086 GB не считать свежим. Планировать reserve по ожидаемой сборке и регулярно проверять остаток. Свободное место SSD — отдельная величина. Не создавать новые крупные build roots/worktrees, не устанавливать SDK и не удалять historical files без разрешения.

Один self-contained ZIP: BATCH_REPORT.md со статусами четырёх частей и last-good checkpoint, frozen protocol, отдельные incremental patches и cumulative patch, необходимые preimages, loaded shader/source hashes, compact raw/inputs, CPU/GPU tests, timings, history/fence/validation logs, один скрипт воспроизведения и MANIFEST.sha256. Не копировать всю историческую матрицу или full readback каждого timing repeat. Failed evidence сохраняется.

STOP после пакета. Не начинать V-ENV-07/08, новую approximation/reprojection серию, REF-02/compiler sweep, SDF/light-cache или изменение default. Не менять DX11/R4, native game renderer, ARCH/SUN и параллельные направления; source commit/push, merge, issue closure и cleanup не разрешены.