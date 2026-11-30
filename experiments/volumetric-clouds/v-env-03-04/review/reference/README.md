# Эфемериды JPL Horizons

Три JSON содержат точные ответы Horizons, сохранённые автором. Запросы используют `EPHEM_TYPE=OBSERVER`, `CENTER=coord@399`, WGS84, долготу 30,4° E, широту 50,27° N, высоту 0 км, `ICRF`, `APPARENT=AIRLESS`, `RANGE_UNITS=KM`. Для 2012 года колонка `UT` выдаёт UTC по правилам Horizons. В тестовой модели UTC приближает UT1 и TT. Эпоха модели Schlyter — 1999‑12‑31 00:00, см. временной контракт и отчёт Луны. [Точные запросы](REQUESTS.txt) · [Отчёт 04A](../V_ENV_04A_REPORT.md)

`moon-cycle.json` и `sun-cycle.json` охватывают 03.08–03.09.2012 с суточным шагом, `moon-day.json` — 03–04.08.2012 через 10 минут. Азимут, высота и углы `S-O-T` и `S-T-O` в градусах, `Illu%` в процентах, `delta` в км, `delta-dot` в км/с. Анализ выполняет `check-ephemeris.cjs`, проверенные численные результаты лежат в соответствующем receipt. [CPU reference и сравнение](../runs/c-ephemeris/lunar-reference-metrics.json)
