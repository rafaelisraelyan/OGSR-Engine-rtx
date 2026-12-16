# Снимки D3D12

Исходные PNG 1920×1080. Seed 71, экспозиция 0,72, камера (0,65,0) м, время 0, маршрут 0, ветер 16 м/с, масштаб 1. Углы камеры в радианах, высота солнца в градусах. Flags и Options указаны в jobs.txt рядом с измерениями. R18 и P7 взяты из контрольных материалов, Q — из FIX-03. Шаг R18/P7 по строкам сопоставления 320, 288, 224. Q использует 320.

|Сцена|Pitch / yaw / FOV / солнце|R18|P7|Q3b|Другие|
|---|---|---|---|---|---|
|Боковой свет|0,38 / −0,48 / 0,68 / 34|[PNG](V-DYNAMIC-WEATHER-MASTER-FIX-03/media/r18side.png)|[PNG](V-DYNAMIC-WEATHER-MASTER-FIX-03/media/p7matchside.png)|[PNG](V-DYNAMIC-WEATHER-MASTER-FIX-03/media/q3bside.png)|[Q2](V-DYNAMIC-WEATHER-MASTER-FIX-03/media/q2hdside.png)|
|Редкие Cu и горизонт|0,42 / −0,48 / 1,04 / 37|[PNG](V-DYNAMIC-WEATHER-MASTER-FIX-03/media/r18sparse.png)|[PNG](V-DYNAMIC-WEATHER-MASTER-FIX-03/media/p7matchsparse.png)|[PNG](V-DYNAMIC-WEATHER-MASTER-FIX-03/media/q3bsparse.png)|[Q4](V-DYNAMIC-WEATHER-MASTER-FIX-03/media/q4sparse.png) · [Q4b](V-DYNAMIC-WEATHER-MASTER-FIX-03/media/q4bsparse.png)|
|Два фронта, контровой свет и дождь|0,235 / 0,02 / 1,04 / 19|[PNG](V-DYNAMIC-WEATHER-MASTER-FIX-03/media/r18storms.png)|[PNG](V-DYNAMIC-WEATHER-MASTER-FIX-03/media/p7matchstorms.png)|[PNG](V-DYNAMIC-WEATHER-MASTER-FIX-03/media/q3bstorms.png)|[Q2](V-DYNAMIC-WEATHER-MASTER-FIX-03/media/q2hdstorms.png)|
|Ясно|0,3 / 0 / 1,04 / 28|—|—|[PNG](V-DYNAMIC-WEATHER-MASTER-FIX-03/media/q3bclear.png)|—|
|Переменная|0,3 / 0 / 1,04 / 28|—|—|[PNG](V-DYNAMIC-WEATHER-MASTER-FIX-03/media/q3bpartly.png)|—|
|Смешанная|0,3 / 0 / 1,04 / 28|—|—|[PNG](V-DYNAMIC-WEATHER-MASTER-FIX-03/media/q3bmixed.png)|—|

[Кадры A](V-DYNAMIC-WEATHER-MASTER-FIX-03/data/frames.csv) · [B](V-DYNAMIC-WEATHER-MASTER-FIX-03/data/frames-b.csv) · [C](V-DYNAMIC-WEATHER-MASTER-FIX-03/data/frames-c.csv). Окна 640×360 вырезаны без ресемплинга. APNG и AVI — диагностика 160×90, восемь кадров, seed 601. 720p панорамы предыдущего этапа не публикуются. Отдельный Full HD тест многослойности и полёт Q4b не заявлены.
