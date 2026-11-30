# GPU evidence V‑ENV‑03A–04B

**EVIDENCE DELIVERY VERIFIED · INDEPENDENT GPU REVIEW PENDING.** Здесь опубликованы существующие GPU-байты для независимого анализа. Исходный checkpoint — `9247612b6a8d483cc178c314b6a1423f4b830f4f`. Статус source/CPU и выбранного twilight AP — SCOPED ACCEPTANCE WITH NOTES. Приёмка solar, lunar и stellar GPU остаётся открытой.

Выборка содержит **24 кадра, 51 исходный файл и 214 текстовых фрагмента**. Для каждого кадра сохранены целиком `.celestial.f32` и `.input.f32`. Включены три `celestial.csv`. Каждый файл сжат отдельно в gzip без потерь и разделён на base64-фрагменты в порядке из манифеста. Размеры, SHA‑256 и Git blob ID относятся к исходным байтам. [Манифест](MANIFEST.json) · [Форматы](../READBACK_FORMATS.md) · [Отчёт упаковки](PACKAGING_REPORT.md)

## Проверка

В каталоге `gpu-evidence-text` запустите в PowerShell с Python 3.10 или новее:

```powershell
(Get-FileHash -LiteralPath .\prepare_celestial_evidence.py -Algorithm SHA256).Hash
python -B .\prepare_celestial_evidence.py verify .
```

Ожидаемый SHA‑256 скрипта `fc00fd4f5faccb69801b6a646fbfba3aa37800bd8b27293cf835b7e35b928ae9`. `verify` проверяет фрагменты, декодирует base64 и gzip в памяти, сверяет длину, SHA‑256 и Git blob ID всех 51 исходных файлов. `PUBLICATION.sha256` относится к этому каталогу. [Журнал проверки](verify.log) · [Хэши публикации](PUBLICATION.sha256)

Использованы ранее записанные результаты. Новые сборки renderer и GPU-прогоны не выполнялись. V‑ENV‑05, V‑ENV‑08, Volumetric 3D и production integration остаются HOLD.
