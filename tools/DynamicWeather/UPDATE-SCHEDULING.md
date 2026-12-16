# Частота обновления Q3b

[Ограничения](V-DYNAMIC-WEATHER-MASTER-FIX-03/src/Branch.cpp#L179) требуют scale=1, Flags & 512, отсутствие истории и прогрева, grid=6. [Планировщик](V-DYNAMIC-WEATHER-MASTER-FIX-03/src/Branch.cpp#L213) выполняется в каждом кадре. [Параметры](V-DYNAMIC-WEATHER-MASTER-FIX-03/src/Branch.cpp#L45) формируются из задания. LUT копируется один раз на экземпляр Lab.

П означает непустую погоду и сброс поля. Сброс происходит в первом кадре, при смене seconds, inner, outer, idA/B/C, при Flags & 1048576 либо в кадре 3 с Options & 1024. Иначе повторно используются данные поля. Ветер и seed постоянны внутри задания. Отдельной проверки смены ветра нет. Влияние ветра идёт через адвекцию во времени. При dt=0,08 и route=0 все активные проходы П пересчитываются каждый кадр. При route=8 время равно нулю. Light дополнительно пересчитывается при изменении XYZ камеры, FOV или высоты солнца. Поворот сам по себе не сбрасывает Light.

К — камера, Т — время, В — ветер, С — солнце, Пг — погода, включая влияние через поля. Время в мс для [одного Sparse](V-DYNAMIC-WEATHER-MASTER-FIX-03/phaseB/hdsparse/sparse.csv). Ссылки ведут к входам шейдера.

|Проход|Назначение и ресурсы|Когда выполняется|Зависимости|мс|
|---|---|---|---|---:|
|[Noise](V-DYNAMIC-WEATHER-MASTER-FIX-03/src/q3b.hlsl#L141)|seed → периодический шум t0|fi=0, один раз на задание|seed|0,211264|
|[Atmosphere](V-DYNAMIC-WEATHER-MASTER-FIX-03/src/q3b.hlsl#L605)|параметры неба → SkyTex t4|каждый кадр|К (высота), С, атмосфера|0,021504|
|[Weather](V-DYNAMIC-WEATHER-MASTER-FIX-03/src/q3b.hlsl#L95)|t0 → карта фронтов t1|П|Т В Пг|0,003232|
|[Density](V-DYNAMIC-WEATHER-MASTER-FIX-03/src/q3b.hlsl#L374)|t0 t1 → базовая Mass t2|П|Т В Пг|0,077728|
|[Nested](V-DYNAMIC-WEATHER-MASTER-FIX-03/src/q3b.hlsl#L401)|локальное уточнение Mass → t9|П и Options & 32|Т В Пг|0,188832|
|[Occupancy](V-DYNAMIC-WEATHER-MASTER-FIX-03/src/q3b.hlsl#L336)|t2 и t9 → границы t5|П без Flags & 2048|Т В Пг|0,094112|
|[Light](V-DYNAMIC-WEATHER-MASTER-FIX-03/src/q3b.hlsl#L901)|плотность → световые столбы t3|П или смена света/камеры при облаках|К Т В С Пг|1,157632|
|[Prefilter](V-DYNAMIC-WEATHER-MASTER-FIX-03/src/q3b.hlsl#L435)|t2 и шум → дальняя плотность t6|П и Options & 1|Т В Пг|0,115168|
|[Interior](V-DYNAMIC-WEATHER-MASTER-FIX-03/src/q3b.hlsl#L386)|форма вне основной сетки → t7|П и Options & 2|Т В Пг|0,098496|
|[Trace](V-DYNAMIC-WEATHER-MASTER-FIX-03/src/q3b.hlsl#L1133)|march → Raw u4|недостижим в Branch|К Т В С Пг|нет|
|[TraceDirect](V-DYNAMIC-WEATHER-MASTER-FIX-03/src/q3b.hlsl#L1135)|поля, свет, t8 → L,T в u6|каждый непустой кадр|К Т В С Пг|27,846016|
|[Resolve](V-DYNAMIC-WEATHER-MASTER-FIX-03/src/q3b.hlsl#L1137)|Raw → u6|недостижим в Branch|пространственные направляющие|нет|
|[Composite](V-DYNAMIC-WEATHER-MASTER-FIX-03/src/q3b.hlsl#L1185)|u6, небо и тени → Result u7|каждый кадр, при ясном небе L=0 и T=1|К Т В С Пг|0,402528|

При ясном небе поле пропускается. Atmosphere, TraceDirect и Composite не переиспользуют предыдущий результат. Пустой интервал q5→q6 занимает 0,000448 мс без Dispatch. [Разложение](V-DYNAMIC-WEATHER-MASTER-FIX-03/data/phaseB-timing.csv) исключает двойной учёт вложенных интервалов.
