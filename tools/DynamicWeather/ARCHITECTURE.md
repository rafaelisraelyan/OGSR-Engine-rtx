# Изолированный стенд

[Branch](V-DYNAMIC-WEATHER-MASTER-FIX-03/src/Branch.cpp) → [WeatherVisualAdapter](V-DYNAMIC-WEATHER-MASTER-FIX-03/src/WeatherVisualAdapter.h) → 36 корневых констант → [Q3b](V-DYNAMIC-WEATHER-MASTER-FIX-03/src/q3b.hlsl) → Result → readback. [Renderer](V-DYNAMIC-WEATHER-MASTER-FIX-03/src/stand/Renderer.cpp) и Window управляют окном, устройством D3D12 и очередью. Lab владеет сигнатурой, 13 PSO, дескрипторами, объёмами и запросами времени. Буферы задания живут до завершения ExecuteImmediate. После записи UAV выполняется переход к SRV для объёмов или барьер для буферов. Копирование LUT предшествует выборке. Два буфера по 32 байта обеспечивают привязки неактивных путей.

[Подробная схема](V-DYNAMIC-WEATHER-MASTER-FIX-03/ARCHITECTURE.md) · [Модель слоя](V-DYNAMIC-WEATHER-MASTER-FIX-03/light/LIGHTING.md) · [Конечная сфера](V-DYNAMIC-WEATHER-MASTER-FIX-03/light/geo/SPHERE.md) · [Кэш](V-DYNAMIC-WEATHER-MASTER-FIX-03/light/geo/CACHE.md).

Игровой DX12 не линкуется. [Контракт NativeFrame](V-DYNAMIC-WEATHER-MASTER-FIX-03/qa/NATIVE-READINESS.md) изучен на локальном e682a9f220cbaae15a274209ebf1b5232cd652b1. Удалённая integration/dx12-unified-hud-world уже на 4d012a94aaaacf9f51546dca42e1837cd32d1276. Для переноса потребуется сверить PassGraph, глубину, HDR, владельца атмосферного транспорта, снимок CEnvironment, поколения и fence, воду и прозрачность.
