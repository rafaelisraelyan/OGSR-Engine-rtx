# Поколения

|Контроль|Пара исходников|Решение|
|---|---|---|
|V6|[Weather.cpp](V-DYNAMIC-WEATHER-MASTER/src/Weather.cpp) и [Weather.hlsl](V-DYNAMIC-WEATHER-MASTER/src/Weather.hlsl)|Историческая скорость. ABI 128, девять проходов|
|R18|[Weather.cpp](V-DYNAMIC-WEATHER-MASTER-FIX-01/src/Weather.cpp) и [Crest](V-DYNAMIC-WEATHER-MASTER-FIX-01/src/Crest.hlsl)|Визуальный контроль, десять проходов. Air5 теряет поток|
|P4|[Weather.cpp](V-DYNAMIC-WEATHER-MASTER-FIX-02/src/Weather.cpp) и [p4](V-DYNAMIC-WEATHER-MASTER-FIX-03/src/p4.hlsl)|Плотный контроль и история. При медленном движении рост ошибки на 3,25%|
|P7|[Compact](V-DYNAMIC-WEATHER-MASTER-FIX-03/src/Compact.cpp) и [p7](V-DYNAMIC-WEATHER-MASTER-FIX-03/src/p7.hlsl)|Компактные ресурсы и оптическая глубина. Дешёвый шаг даёт штриховку|
|Q1, Q2|[Branch](V-DYNAMIC-WEATHER-MASTER-FIX-03/src/Branch.cpp), [q1](V-DYNAMIC-WEATHER-MASTER-FIX-03/src/q1.hlsl), [q2](V-DYNAMIC-WEATHER-MASTER-FIX-03/src/q2.hlsl)|Вложенная плотность и угловая LUT. Затем изменение Cu и дождя|
|Q3, Q3b|[q3](V-DYNAMIC-WEATHER-MASTER-FIX-03/src/q3.hlsl), [q3b](V-DYNAMIC-WEATHER-MASTER-FIX-03/src/q3b.hlsl)|Маска в Lit. В Q3 неверный пропуск при ненулевом дальнем весе. Исправление Q3b служит рабочим контролем|
|Q4, Q4b|[q4](V-DYNAMIC-WEATHER-MASTER-FIX-03/src/q4.hlsl), [q4b](V-DYNAMIC-WEATHER-MASTER-FIX-03/src/q4b.hlsl)|Привязка высоты к основанию и интерполяция корня плотности. Потеря массы на краях|

Использовать заголовки своего поколения. P и Q имеют ABI 144. Все Q используют Branch. [Q1/Q2](V-DYNAMIC-WEATHER-MASTER-FIX-03/scripts/variant.py), [Q3](V-DYNAMIC-WEATHER-MASTER-FIX-03/scripts/fast.py), [Q4](V-DYNAMIC-WEATHER-MASTER-FIX-03/shape/outer.py), [Q4b](V-DYNAMIC-WEATHER-MASTER-FIX-03/shape/outer2.py). Q3b хранится полным исходником. S1 и S2 изолируют ошибку поля. [B10 и B11](V-DYNAMIC-WEATHER-MASTER-FIX-03/shape/RESIDUAL-OUTER.md) проверялись только на CPU.
