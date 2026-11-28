# H1 — итоговый отчёт: Core/VFS Correctness + AI Graph Safety

## Базовая точка

- Базовый SHA: `87e2aa6df7703becde5dbaadca4e9d27baba9db5`
- Рабочий репозиторий: `D:\OGSR_H1_Core_87e2aa6`
- Сборочный каталог: `D:\OGSR_H1_Core_build_87e2aa6`
- Ветка: `feature/h1-core-vfs-hardening`

## Выполненные коммиты

1. `fda06fd54` — test(xrcore): add initial standalone VFS baseline probe
2. `3b433c1b3` — test(xrcore): add fault and concurrency baseline probes
3. `21922553f` — test(xrcore): cover reentrant VFS diagnostics
4. `ca7b4e1c2` — fix(xrcore): synchronize file activity tracking (H1a)
5. `11a3a5c53` — fix(xrcore): H1c fault injection rollback and production exception handling
6. `c8946b5fa` — fix(xrcore): H1b unified reader lifecycle and physical fallback
7. `377fda336` — fix(xrgame): H1d AI graph safety guards and invalid vertex handling

## H1c — fault injection и production exception handling

- Добавлена поддержка persistent fault injection (`SetFailure(stage, persistent)`).
- `find_free_item` переведён на `push_back` + rollback при исключении (stage 1/2/3).
- `r_open_impl` оборачивает `_register_open_file` в `try/catch` с освобождением reader/stream.
- `/EHsc` сохранён для `LocatorAPI.cpp` (`<ExceptionHandling>Sync</ExceptionHandling>`).
- Сборки Debug/Release проходят без C2712.
- Persistent fault tests проходят в Debug и Release.

## H1b — unified reader lifecycle и physical fallback

- Устранён null-dereference в ветке физического fallback (`desc == nullptr`).
- Физически существующий, но не индексированный файл открывается через тот же жизненный цикл, что и индексированный: `file_from_cache`, учёт активности, rollback при исключении.
- Оба AV `KNOWN_FAILURE` (`fallback-reader-on`, `fallback-stream-on`) устранены.

## H1d — AI Graph Safety

- `CRASH_ON_INVALID_VERTEX_ID` оставлен выключенным, чтобы не превращать штатные невалидные id в фатальный выход; вместо этого добавлены null-проверки в `valid_vertex_id`.
- `CLevelGraph`: `CHECK_OR_EXIT` для отсутствующего и усечённого `level.ai`.
- `CGameGraph`: `CHECK_OR_EXIT` для усечённого game graph.
- ALife `Level_ID`: `CHECK_OR_EXIT` вместо assert при отсутствии уровня в game graph.
- `valid_vertex_id` для `CLevelGraph` и `CGameGraph` дополнительно проверяет валидность указателей на узлы/заголовок.

## Регрессионная матрица H1

Конфигурации: Debug, Release.  
Набор: 13 case × 2 reader type × 2 activity flag = 52 запуска на конфигурацию.

| Конфигурация | PASS | MUTATION_DETECTED (ожидаемо) | KNOWN_FAILURE | FAIL | Итого |
|---|---:|---:|---:|---:|---:|
| Debug | 48 | 4 | 0 | 0 | 52 |
| Release | 48 | 4 | 0 | 0 | 52 |

`MUTATION_DETECTED` — ожидаемое поведение кейса `mutation`, подтверждающее обнаружение изменения данных.

## Сборка затронутых компонентов

- `xrCore` — Debug/Release: PASS.
- `xrGame` — Debug/Release: PASS.
- Зависимости (`lzo`, `mimalloc`, `lz4`, `zstd`, `libsquashfs`) — PASS.

## Артефакты

- Debug report: `D:\OGSR_H1_Core_build_87e2aa6\runs\Debug-2a32b16ae29942a8867dd714e0afd374\results.json`
- Release report: `D:\OGSR_H1_Core_build_87e2aa6\runs\Release-a26b469b803f4064a0148624f3ebe860\results.json`

## H1-REV-05..08 corrections (final closure)

- H1-REV-05: unified stream reader destruction; `_unregister_open_file(CStreamReader*)` wrapper; `CMapStreamReader::close()` unregisters before destroy; `default_delete<CStreamReader>` unregisters then closes.
- H1-REV-06: fatal termination uses `CHECK_OR_EXIT` + `std::abort()` (non-zero) in AI graph paths.
- H1-REV-07: complete payload validation for `CGameGraph` and `CLevelGraph`, including overflow checks.
- H1-REV-08: restored configurable timeout in `h1_run.ps1` (default 10s, process tree kill, TIMEOUT status, non-zero exit); added hanging timeout mutation test.

## H1-REV corrections (independent review)

- H1-REV-01: `r_close` now unregisters by pointer regardless of `flDumpFileActivity`; `_unregister_open_file` is null/miss-safe; stream `r_close` nulls pointer after `close()`.
- H1-REV-02: `CALifeGraphRegistry::setup_current_level()` checks `pApp->Level_ID` result in Release (`R_ASSERT3`).
- H1-REV-03: AI graph constructors and level lookup use `CHECK_OR_EXIT` + `std::abort()` to guarantee termination even after debugger continue; payload/header boundaries checked.
- H1-REV-04: `h1_run.ps1` supports `-Strict`; strict regression passed in Debug and Release.

## Ограничения соблюдены

- Merge не выполнялся.
- Игра не запускалась.
- Основной репозиторий, Q:, R3, clouds, PhysX, DX12 renderer не затрагивались.
- Новые worktree не создавались.