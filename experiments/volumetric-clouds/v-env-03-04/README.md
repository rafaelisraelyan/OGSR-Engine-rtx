# V‑ENV‑03A–04B · Standalone review checkpoint

**AUTHOR PASS WITH NOTES · INDEPENDENT REVIEW PENDING.** Это передача исходников на независимую проверку Tech Lead. V‑ENV‑05, V‑ENV‑08, Volumetric 3D и production integration остаются HOLD.

[Исходники](source/) · [Сводный отчёт](review/V_ENV_CELESTIAL_BATCH_REPORT.md) · [Манифест публикации](review/MANIFEST.md) · [GPU evidence](review/GPU_EVIDENCE.json) · [Неопубликованные данные](review/NOT_PUBLISHED.tsv)

## Сборка и проверка CPU

Команды выполняются из этой папки в Windows x64 и PowerShell 7. Авторская конфигурация использовала MSVC 14.44.35207, Windows SDK 10.0.26100.0, Release, FXC `cs_5_1` и DXC `cs_6_0`. GPU runtime компилирует FXC-путь. Для GPU нужен D3D12 Debug Layer (Windows Graphics Tools) и `DoublePrecisionFloatShaderOps`. Анализаторы используют Node.js, в отчёте зафиксирован Node.js 26.10.0. Исторические коды и журналы получены на исходном экспорте с теми же байтами, а команды ниже используют новый путь публикации.

```powershell
cmake -S .\source -B .\build\cmake-verify -G 'Visual Studio 17 2022' -A x64 -DCMAKE_SYSTEM_VERSION=10.0.26100.0
cmake --build .\build\cmake-verify --config Release --target OGSRAtmosphereTransportProbe OGSRCelestialContractTests OGSRAtmosphereTwilightTests OGSRLunarEphemerisTests OGSRStarFieldTests
ctest --test-dir .\build\cmake-verify -C Release -R '^(OGSRCelestialContractTests|OGSRLunarEphemerisTests|OGSRStarFieldTests)$' --output-on-failure
.\build\cmake-verify\Release\OGSRAtmosphereTwilightTests.exe .\review\runs\final-twilight\raw\twilight-inputs.f32 .\review\runs\final-twilight\raw\twilight-rays.f32
```

В последней команде используются выбранные исходные readbacks. Она проверяет их на CPU FP64 без GPU-прогона. [Журнал авторской сборки](review/cmake-build.log) · [Авторский CTest](review/ctest.log)

## Новые прогоны и анализ

Следующая последовательность запускает reviewer-owned captures. Используйте свободные ID `reviewer-*`. Скрипт сборки использует стандартную установку VS 2022 Build Tools и указанные выше версии. Пути в скриптах можно адаптировать к локальной установке. Выходы создаются в `build/<id>` и `review/runs/<id>`. В `review/runs/` уже есть исторические отчёты и выборочные данные, поэтому для пересчёта используйте свежие каталоги.

```powershell
pwsh -NoProfile -File .\review\build-probe.ps1 -Run reviewer-build
pwsh -NoProfile -File .\review\run-probe.ps1 -Run reviewer-twilight -BuildFrom reviewer-build -Twilight
pwsh -NoProfile -File .\review\run-cpu.ps1 -Run reviewer-build -All -ReadFrom reviewer-twilight
node .\review\check-ephemeris.cjs reviewer-build

pwsh -NoProfile -File .\review\run-probe.ps1 -Run reviewer-solar -BuildFrom reviewer-build -Celestial
node .\review\check-celestial.cjs reviewer-solar
pwsh -NoProfile -File .\review\run-probe.ps1 -Run reviewer-lunar -BuildFrom reviewer-build -Lunar
node .\review\check-lunar-gpu.cjs reviewer-lunar
pwsh -NoProfile -File .\review\run-probe.ps1 -Run reviewer-unified -BuildFrom reviewer-build -Unified
node .\review\check-unified.cjs reviewer-unified
```

Для проверки прежних путей транспорта `run-probe.ps1` без переключателя запускает MS. `-Sky` и `-Ap` выбирают отдельные гейты. `check-multiple.cjs` ожидает `cpu-reference.csv` из `OGSRAtmosphereTransportTests.exe`, а `check-ap.cjs` — `cpu-ap-reference.csv` из того же EXE с `--ap`. Сохраните CSV через stdout в соответствующем каталоге прогона. `check-sky.cjs` сравнивает τ/Ψ с верифицированными SHA‑256 принятого 02B.2. Исторический контроль V‑ENV‑02B.1 потребовал предыдущий авторский EXE и отдельный комплект readbacks. В Git доступны его журнал и 51 строка сверки. [Итоговые коды](review/runs/final-regression/exit-codes.log) · [Сверка 02B.1](review/runs/final-regression/control-bitwise.csv) · [Форматы readback](review/READBACK_FORMATS.md)

Звёздное поле процедурное. Фаза Луны при рендеринге привязана к SUN‑01, а сравнение с JPL использует отдельно физическую оценку фазы. Исходы GPU ограничены RTX 5070 Laptop с драйвером 621.24. Выборочный пакет не содержит полного набора для повтора прежнего GPU evidence. [Время и координаты](review/CELESTIAL_TIME_COORDINATE_CONTRACT.md) · [Радиометрия](review/SOLAR_LUNAR_RADIOMETRIC_CONTRACT.md) · [Рабочий цвет](review/SPECTRAL_WORKING_COLOR_CONTRACT.md)
