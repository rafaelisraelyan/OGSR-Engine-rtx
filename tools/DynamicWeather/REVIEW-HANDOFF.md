# Маршрут независимого ревью

1. [Статус](README.md), [эволюция](ALGORITHM-EVOLUTION.md), [архитектура](ARCHITECTURE.md).
2. [Lab::execute](V-DYNAMIC-WEATHER-MASTER-FIX-03/src/Branch.cpp#L179) и [параметры](V-DYNAMIC-WEATHER-MASTER-FIX-03/src/WeatherVisualAdapter.h).
3. [Фронты](V-DYNAMIC-WEATHER-MASTER-FIX-03/src/q3b.hlsl#L95), [continuousMass](V-DYNAMIC-WEATHER-MASTER-FIX-03/src/q3b.hlsl#L374), [refine](V-DYNAMIC-WEATHER-MASTER-FIX-03/src/q3b.hlsl#L862).
4. [Light](V-DYNAMIC-WEATHER-MASTER-FIX-03/src/q3b.hlsl#L901) и [таблица](V-DYNAMIC-WEATHER-MASTER-FIX-03/light/table.py).
5. [march и закон шага](V-DYNAMIC-WEATHER-MASTER-FIX-03/src/q3b.hlsl#L1014).
6. [Occupancy](V-DYNAMIC-WEATHER-MASTER-FIX-03/src/q3b.hlsl#L336), [prefilter](V-DYNAMIC-WEATHER-MASTER-FIX-03/src/q3b.hlsl#L435), [контрпримеры](V-DYNAMIC-WEATHER-MASTER-FIX-03/qa/hull.py).
7. [Условия обновления](UPDATE-SCHEDULING.md).
8. [История P4](V-DYNAMIC-WEATHER-MASTER-FIX-02/src/Weather.cpp), [репроекция](V-DYNAMIC-WEATHER-MASTER-FIX-03/src/p4.hlsl), [варианты отказа](V-DYNAMIC-WEATHER-MASTER-FIX-03/scripts/history.py). В Branch используется history[0] для текущего кадра.
9. [Первичные измерения](PERFORMANCE.md).
10. [Изображения](VISUALS.md).
11. Перепроверить независимость эталонов слоя и сферы, консервативность маски на границах, стоимость полного обновления света и диагноз тепловых остановок. [QA](V-DYNAMIC-WEATHER-MASTER-FIX-03/qa/INDEPENDENT-QA.md) · [B](V-DYNAMIC-WEATHER-MASTER-FIX-03/qa/PHASE-B.md) · [C](V-DYNAMIC-WEATHER-MASTER-FIX-03/qa/PHASE-C.md).
12. Перенос сферического кэша на неоднородные формы и экономия при редком обновлении полей остаются гипотезами. Выбор FINAL открыт.
