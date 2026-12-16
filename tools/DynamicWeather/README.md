# Dynamic Weather · FIX-03

**Production HOLD.** Рабочий алгоритмический контроль Q3b, визуальный R18. FINAL не выбран. [Маршрут ревью](REVIEW-HANDOFF.md) · [История](ALGORITHM-EVOLUTION.md) · [Архитектура](ARCHITECTURE.md) · [Обновления](UPDATE-SCHEDULING.md) · [Профиль](PERFORMANCE.md) · [Проблемы](KNOWN-ISSUES.md) · [Кадры](VISUALS.md).

База a1c098019f16b7a38e07f5ce4a99bc47b4768455. Сохранены соседние каталоги для относительных импортов. F далее обозначает V-DYNAMIC-WEATHER-MASTER-FIX-03. Полные исходники рендерера сохранены побайтно с оригинальными LF, CRLF и пробелами. [Реестр](SHA256SUMS) покрывает все файлы поставки, кроме самого списка. [Продукты](V-DYNAMIC-WEATHER-MASTER-FIX-03/data/products.csv) относятся к семи исходным сборкам. В отчётах и frames.csv локальные пути заменены, shape/hdr.py получает путь через OGSR_INTEGRATION. Исторические пороги в сценариях и документах описывают прежние опыты. Они не задают правила проекта.

## Автономная проверка

Из этого каталога, Windows, Python 3.12.14 с пакетами из requirements.txt и Node.

```powershell
python -B verify.py
if ($LASTEXITCODE) { throw 'SHA' }
Set-Location V-DYNAMIC-WEATHER-MASTER-FIX-03
$env:OPENBLAS_NUM_THREADS = '1'
foreach ($name in 'contract','structure','sphere','cache','slab_qa') {
    python -B "qa/$name.py"
    if ($LASTEXITCODE) { throw $name }
}
node scripts/check.cjs
```

Проверяются модель графа, поля, интеграл сферы, кэш столкновений и слой. Node проверяет логику [локальной галереи](V-DYNAMIC-WEATHER-MASTER-FIX-03/Watch.html). Генератор LUT из F — python -B light/table.py --out slab-test.bin с новым именем.

## Сборка

Скопировать из F каталоги src, scripts, light в отдельный пустой каталог, создать build, tmp, data. VS 2022 Build Tools x64 с C++20, SDK 10.0.26100.0 и D3DCompiler. Для Q3b запустить `scripts\compact.cmd q3b Branch`, затем `Copy-Item light/slab.bin build/q3b/slab.lut`. Для probe передать probe Compact. Архивная обёртка compile.py содержит прежние проверки места C и D. Полные HLSL самодостаточны. Генераторы рассчитаны на промежуточные состояния каталогов и могут записывать результаты. Использовать отдельные копии.

Интерфейс EXE из нового выходного каталога — `Weather.exe run jobs.txt normal 6 6`. Пример [Sparse](V-DYNAMIC-WEATHER-MASTER-FIX-03/phaseB/hdsparse/jobs.txt). Требуются аппаратный RTX и внешний контроль охлаждения. EXE сам не останавливает запуск по температуре. В этой публикации нет свежей сборки или GPU-прогона.

## Полный набор доказательств

SHA-256 исходного FIX-03 review ZIP — c799125cc74fea68a8e64dd6bf1e3aece24c852816cc0a3abfe83803439cd096. REPRODUCE.md, первичные .bin кадров, .params, .rgb, build, квитанции и мониторинг доступны в ZIP. Проверки verify из qa, probing, replay, visual, transfer, hull, phase_b, quality_b, imagery_b и verify_c требуют этого комплекта. Исторические пути в таблицах относятся к ZIP. Старые media, полные промежуточные эксперименты и рабочая копия игры для HDR отдельно. Архив не опубликован.
