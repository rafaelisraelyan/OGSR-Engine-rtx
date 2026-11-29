# F4.3-Q-R5 — проверка теней и расписания кадра

Контрольная сборка R4 соответствует `e4cb090cecd780a3a7132719db08a0af7f8a27d4`. В прогонах Jupiter захват вне GameVisuals занимал 0,09 мс в Q-Balanced и 7,42 мс в Q-Details. Среднее ожидание TTAPI составило 5,60 и 5,72 мс. Маршруты и погода различались. Эти интервалы не позволяют вычислить время исполнения потоков или простой очереди GPU. [Отчёт R4](https://github.com/rafaelisraelyan/OGSR-Engine-rtx/blob/706d5fdf6da87cc817052b3ff63cee4d61282c53/docs/dx12-f43-q-r4-owner-jupiter-baseline.md)

## Ручная проверка Jupiter

Запускайте по одной команде. Используйте один save, профиль, погоду, время суток и разрешение. Для сравнения фильтра и bias держите камеру неподвижной и сначала выберите непрозрачную геометрию, затем дверь и растительность. Для замеров кадра повторите одинаковый маршрут после прогрева. Стартовый фрагмент и редкие всплески сохраняйте отдельно.

```powershell
$launcher = 'Q:\tools\dx12\run-f43f-jupiter.ps1'
$common = @{
    GameRoot = 'D:\OGSR_F4B1B5_Round2_Runtime'
    Exe = $r5Exe # Полный путь к проверяемому xrEngine.exe
    RunDirectory = $r5RunDirectory # Отдельный каталог результатов R5
    PerformanceMode = 'F'
    LocalFilterQuality = 'Balanced'
    FrameTelemetryCsv = $true
}
& $launcher @common -SunFilterQuality Balanced -Preflight
& $launcher @common -SunFilterQuality Balanced
& $launcher @common -SunFilterQuality Balanced -DetailShadowValidation

& $launcher @common -SunFilterQuality Balanced -View SunVisibility -SceneLog
& $launcher @common -SunShadowFilter Point -View SunStoredDepth -SceneLog
& $launcher @common -SunShadowFilter Point -View SunVisibility -SceneLog
```

В последнем режиме проверьте по одному `-NoSunNormalBias`, `-NoSunConstantBias`, `-NoSunRasterBias` и `-NoSunSlopeBias`. В `ph_dx12_shadow_pso_bias` сверяйте реальные `depth_bias`, `slope_scaled_depth_bias` и `depth_bias_clamp` для `scope=sun` и `scope=local`. В `ph_dx12_csm` сверяйте маску receiver-side, предел сдвига по нормали и нормализованное смещение по глубине. Для локализации дефекта используйте `SunDepthDelta`, `SunReceiverDepth`, `SunBias`, `SunSlope`, `CascadeIndex`, `CascadeBlend`, `CascadeTexelSize` и `ShadowCasterCount`. `-GeometryObjectId` позволяет связать дверь с цветовым проходом, для доказательства её участия в тенях нужен захват соответствующего каскада. [Microsoft CSM](https://learn.microsoft.com/en-us/windows/win32/dxtecharts/cascaded-shadow-maps) · [D3D12 rasterizer state](https://learn.microsoft.com/en-us/windows/win32/api/d3d12/ns-d3d12-d3d12_rasterizer_desc)

Для травы сравните `SunStoredDepth` и `SunVisibility` после того, как `ph_dx12_shadow_details` покажет завершённое покрытие. В R4 оба прохода используют alpha test исходного материала. В DX12 оба используют Cutout, но проекции камеры и света дают разные производные для mip. На исходных трёх каскадах ширина Subtexel5 в мире составляет примерно 8, 21 и 84 см. Проверяйте размер каскада и фильтр отдельно от изменения силуэта и начала загрузки слотов.

## Расписание кадра и GR

`FrameMove → камера → DX12 Capture → DX12 Render → submit/Present` выполняются на потоке владельца до постановки основной задачи TTAPI. Её интервалы включают звук, `seqParallel` и `seqFrameMT`. В режиме Lua timeout вложенная задача GC может пересекаться с `seqFrameMT`. Основная и вложенные задачи ожидаются до следующего кадра. GR делит проверки видимости по диапазонам и назначает каждому теневому виду отдельное задание. Поток владельца может исполнять задания при `Wait`.

```powershell
& $launcher @common -SunFilterQuality Balanced -DetailShadowValidation -GR serial -CommandLists legacy
foreach ($workers in '0', '1', '2', '4', 'auto') {
    & $launcher @common -SunFilterQuality Balanced -DetailShadowValidation `
        -GR parallel -GRWorkers $workers -GRGrain 256 -CommandLists legacy
}
```

Введите нужную строку или один вариант цикла на каждый сопоставимый ручной прогон. При фиксированном пресете F `serial` выполняет подготовку пакетов последовательно. `parallel/0` оставляет тот же GR-путь с одним участником, владельцем. Фоновые workers считаются отдельно. Сверяйте `Requested` в `launch.json` и фактические workers, participants, submitted/completed и grain в `ph_dx12_mt`. Измеряйте масштабирование записи команд отдельной серией с фиксированным GR. `verify` используйте отдельно для равенства плана, поскольку он выполняет также эталонный проход.

Для Tracy используйте существующую конфигурацию `Release|x64` с `CONFIGURATION_GA=ReleaseTracyProfiler`. Новые зоны разделяют основные стадии кадра, работу и join TTAPI, GR submit и range work, подготовку отдельных shadow views, а также перечисление слотов, сортировку, cache admission, decode, prefetch, оценку покрытия, подготовку матриц, membership, группировку и upload растительности. Сопоставляйте время зон с Running/Ready/Waiting по TID. Для запуска до первого кадра удобно включить WPR CPU/GPU и File I/O либо PIX Timing Capture перед ручным запуском движка. В GPU timeline измеряйте интервалы между фактическим окончанием и началом работы очереди и сопоставляйте их с CPU submit той же очереди. Низкое суммарное использование CPU и среднее время GPU одного кадра этих интервалов не определяют. [WPA CPU Analysis](https://learn.microsoft.com/en-us/windows-hardware/test/wpt/cpu-analysis) · [PIX Timing Capture](https://learn.microsoft.com/en-us/windows/pix/timing-captures/timing-captures-overview)

`Capture` и `Record` дают границы для поиска CPU-задержек. На всплесках проверяйте контекстные переключения и блокировки основного потока и TTAPI, CPU samples для сортировок и аллокаций, File I/O для загрузки, интервалы исполнения GR по ядрам и отложенные GPU timestamps. Во всей матрице действует порядок TTAPI из R4. Сравнение работы после прогрева должно подтвердить принадлежность кастеров, порядок и матрицы до изменения вычислений.
