# OGSR RTX · контрольный срез облаков и атмосферы

Исходный срез для независимого ревью. Текущий standalone соответствует `V-DENOISE-02/build/r4/runtime`. Морфологическая основа FIX-01, динамический эксперимент R1/H2/S1. Статус **PARTIAL**. [Передача на ревью](REVIEW-HANDOFF.md)

## Воспроизведение

Нужны Windows, PowerShell 7 и Node.js 26.10. Ревьюер получает два канонических архива V-DENOISE-02 и V-DENOISE-01 у владельца проекта. Имена, исходные пути и SHA-256 приведены в [реестре архивов](evidence/archives.json). Команды выполняются из этого каталога.

```powershell
node ./scripts/Verify-Source.cjs
./scripts/Restore-Runtime.ps1 -Denoise02Zip <review-r4.zip> -Denoise01Zip <review-r10.zip> -Output <new-runtime-dir>
node <new-runtime-dir>/V-DENOISE-02/Verify.cjs analytic
node <new-runtime-dir>/V-DENOISE-02/Run.cjs check-r4 r1h2 partly_a 7 96x54 12 perspective capture r4 60
node <new-runtime-dir>/V-DENOISE-02/Verify.cjs run check-r4
```

Для `Run.cjs` доступны `fix`, `hybrid`, `legacy`, `r1h0`, `r1h1`, `r1h2`, `r2h2`, `r3h2`, `r1h2s2` и `r1h2f`. Для двух состояний используйте `two_state 9`, для трёх `three_state 10`. `perspective` и `panorama` выбирают проекцию. Исходный хост r10 запускается командой `V-DENOISE-01/Run.cjs ID s1d1 partly_a 160x90 32 perspective capture r10`. [Протокол r4](evidence/r4-PROTOCOL.md)

## Пересборка

Для исторической перелинковки добавьте к восстановлению runtime `-Baseline02EZip <review-02E.zip>`, затем откройте x64 Developer PowerShell для VS 2022 с MSVC 14.44.35207 и SDK 10.0.26100.0.

```powershell
./scripts/Build-Review.ps1 -RuntimeRoot <new-runtime-dir> -Version r5 -Fxc <path-to-fxc.exe>
node <new-runtime-dir>/V-DENOISE-02/Run.cjs check-r5 r1h2 partly_a 7 96x54 12 perspective capture r5 60
```

Рецепт собирает хост, четыре PSO `RenderSharedCloud` с экспортом L/T и шесть resolve PSO. Остальные DXBC и LUT берутся из восстановленного runtime r4. `-FromSource` пробует собрать семь унаследованных translation units из опубликованных исходников V-ENV-06A вместо объектов 02E. Этот вариант и сама пересборка из чистого checkout имеют статус **NOT RUN**. Проверенный маршрут этого среза — восстановление канонических продуктов с проверкой SHA-256 и запуск аналитического CPU-контроля. [Зависимости и границы](REVIEW-HANDOFF.md#зависимости-и-проверка)
