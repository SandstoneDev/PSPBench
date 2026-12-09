# PSPBench

[English](README.md) · **Русский**

Бенчмарки для Sony PSP, измеренные на настоящей консоли: как быстро рисует графический чип, как быстро
читается карта памяти, как быстро копируется память, как ведёт себя второй процессор — Media Engine, — правильно ли
консоль считает на каждой частоте и сколько памяти на самом деле может получить программа.
Все цифры здесь получены на железе и подтверждены скриншотами, снятыми прямо на PSP. Ни одна цифра не взята из эмулятора.

<table>
<tr>
<td align="center"><a href="gebench/"><img src="docs/images/gebench_icon.png" width="144" alt="GEBENCH"></a><br><b>GEBENCH</b><br>Графический чип (GE):<br>треугольники в секунду, цена функций</td>
<td align="center"><a href="msbench/"><img src="docs/images/msbench_icon.png" width="144" alt="MSBENCH"></a><br><b>MSBENCH</b><br>Карта памяти:<br>открытие, чтение, поиск, запись</td>
<td align="center"><a href="membench/"><img src="docs/images/membench_icon.png" width="144" alt="MEMBENCH"></a><br><b>MEMBENCH</b><br>Память:<br>способы копирования, конкуренция за шину</td>
<td align="center"><a href="gesampv/"><img src="docs/images/gesampv_icon.png" width="144" alt="GESAMPV"></a><br><b>GESAMPV</b><br>Проверка измерителя загрузки GE:<br>насколько занят графический чип</td>
<td align="center"><a href="mebench/"><img src="docs/images/mebench_icon.png" width="144" alt="MEBENCH"></a><br><b>MEBENCH</b><br>Media Engine:<br>частота, память, передача работы, когерентность</td>
<td align="center"><a href="powerbench/"><img src="docs/images/powerbench_icon.png" width="144" alt="POWERBENCH"></a><br><b>POWERBENCH</b><br>Стабильность на каждой частоте:<br>проверки CPU, VFPU, GE, памяти</td>
<td align="center"><a href="memmap/"><img src="docs/images/memmap_icon.png" width="144" alt="MEMMAP"></a><br><b>MEMMAP</b><br>Распределение памяти:<br>каждый байт сверх кучи</td>
<td align="center"><a href="cmpbench/"><img src="docs/images/cmpbench_icon.png" width="144" alt="CMPBENCH"></a><br><b>CMPBENCH</b><br>Сжатие:<br>скорость распаковки, пулы в RAM, ME</td>
</tr>
</table>

**Скачать:** [последний релиз](https://github.com/SandstoneDev/PSPBench/releases/latest).
Это один архив: распакуйте его в корень карты памяти, и все восемь программ появятся в XMB в разделе *Игра*.
MEBENCH использует режим ядра, и чтобы он тронул Media Engine, нужен ещё один файл: сначала прочитайте его [замечания о безопасности](mebench/README.md#safety-read-this-before-running-it).
CMPBENCH работает в пользовательском режиме, пока вы не добавите его файлы-флаги (Media Engine, распаковщики прошивки): см. его [замечания о безопасности](cmpbench/README.ru.md#безопасность-прочтите-прежде-чем-создавать-me_ontxt-или-sys_ontxt).

## Главные результаты

Всё измерено на **PSP-3008** (плата TA-095v2, прошивка 6.61 с ARK), штатные 333/166 МГц, если не сказано иное.

| Что | Результат | Цифра Sony |
|---|---|---|
| Треугольников в секунду, только геометрия (все треугольники отсечены) | **34,3 млн/с** | «Geometry 35M polygons/sec» (Hot Chips 2004) |
| **Видимых** треугольников в секунду (по 2 пикселя, вершины в основной RAM) | **32,7 млн/с** | «T&L max 33M polygons/sec» (2003) |
| То же с профилем разгона ARK «443» (на деле 454 МГц; графический чип ускоряется в 1,37 раза) | **44,8 млн/с** | — |
| Тесселяция Bezier-поверхностей, 16×16 на патч | **55,7 тыс. патчей/с** (= 28,5 млн треугольников/с) | «58K patches/sec» (Hot Chips 2004) |
| Заливка пикселей сплошным цветом (треугольники по 512 пикселей) | **548 млн пикселей/с** (760 на 443) | «664M pixels/sec» (2003) |
| Время графического чипа на кадр как в GTA (30 тыс. треугольников, 40 текстур с mip-уровнями, перерисовка 2,5) | **3,7 мс** (2,7 мс на 443) | — |
| Последовательное чтение карты памяти | **16,2 МиБ/с** (18,6 на 443 = 99% предела шины Memory Stick PRO, 19,7 МБ/с) | — |
| Открытие любого файла на карте | **15–18 мс** | — |
| Самое быстрое копирование больших блоков | `sceDmacMemcpy`, 202–469 МБ/с в зависимости от направления | — |
| Вершин в секунду в зависимости от формата (видимые треугольники по 2 пикселя) | позиции s16 в основной RAM: **33,0 млн/с**; нормали во float −30%, 4 веса скиннинга −77% | — |
| Частота Media Engine (второго процессора) | **частота PLL:** 331,4 МГц на 333, те же 331,3, когда основной CPU поделён до 164 МГц; 454 МГц на ARK «443» | «1-333MHz» (Hot Chips 2004, только диапазон) |
| Цена на CPU персонажа со скиннингом и светом, на 1000 вершин (4 кости, 1 свет) | скалярный CPU **1978 мкс**, VFPU 844 мкс, силами графического чипа: **2,6 мкс** CPU + 261 мкс времени чипа | — |
| Стабильность (проверки целых, FPU, VFPU, графического чипа и памяти) | **0 ошибок** на 222, 333 и 454 МГц, включая 15 минут полной нагрузки на ARK «443» | — |
| Память программы с настройкой ARK «Use Extra Memory» на MAX / выкл. | раздел 2: **51 МиБ** / 24 МиБ; куча newlib 46 / 19 МиБ при запасе 4 МиБ | — |
| Память, которую программа в пользовательском режиме получает сверх кучи | **+5,22 МБ**: 4 МБ volatile-памяти, 1,2 МБ VRAM, 16 КБ scratchpad | — |
| Автоматический mip-уровень графического чипа (перспектива, fovy 60) | log2(глубина × плотность текселей) − 5,68 + смещение: при смещении 0 **на 2,2 уровня размытее**, чем 1 тексель на пиксель | — |
| Самая быстрая распаковка (LZ4, 2,5 МБ десяти типов ассетов) | **29 МБ/с** = 29% от `memcpy`; zlib inflate 12,8, zstd 6,6 | — |
| CPU + Media Engine распаковывают LZ4 вместе | **58,4 МБ/с** (1,94×) | — |
| Основная память, которую видит Media Engine | **16 МБ: 0x08000000–0x08FFFFFF**, на обеих моделях | — |

### PSP-1000 против PSP-3008

GEBENCH, MEMBENCH, MEMMAP, MSBENCH, MEBENCH и CMPBENCH прогнаны и на **PSP-1000** (плата TA-081v2, прошивка 6.61 с ARK-5).
На 333 МГц она работает с той же скоростью, что PSP-3008: основная таблица GEBENCH — в пределах 0,34%, остальные
таблицы GEBENCH, память и Media Engine почти везде — в пределах 2% (немногие исключения перечислены в отчёте).
Отличается память:

| | PSP-1000 | PSP-3008 |
|---|---|---|
| Видимых треугольников в секунду (вершины в RAM) | 32,7 млн | 32,7 млн |
| Персонаж со скиннингом и светом на 1000 вершин: CPU / VFPU / время графического чипа | 1978 / 844 / 261 мкс | 1978 / 844 / 261 мкс |
| Промах кеша в основную память | 218 нс | 218 нс |
| Частота Media Engine | 331,4 МГц | 331,4 МГц |
| Основная память / пользовательский раздел | **32 МБ** / 24 МБ | 64 МБ / 24 МБ, 51 МБ с дополнительной памятью ARK |
| VRAM (eDRAM графического чипа) | **2 МБ** | 2 МБ, 4 МБ из режима ядра |
| Окно eDRAM Media Engine | **2 МБ** | 4 МБ |
| Профиль ARK «443», намерено | **440 МГц** | 454 МГц |
| Распаковка LZ4 на CPU (CMPBENCH) | 29,0 МБ/с | 29,1 МБ/с |
| CPU + Media Engine, LZ4 | 58,4 МБ/с | 58,4 МБ/с |
| Основная память, которую видит Media Engine | 0x08000000–0x08FFFFFF | 0x08000000–0x08FFFFFF |

MSBENCH сравнивать нельзя (карта была почти заполнена). Подробности, исключения и ревизии железа PSP-1000:
[отчёт §10](docs/REPORT.ru.md#10-psp-1000-против-psp-3008-m).

## Скриншоты с PSP

Сняты самими программами на PSP-3008 (кнопка SELECT), а не камерой; снимки с PSP-1000 — в конце. Нажмите на картинку, чтобы открыть её в полном размере.

<table>
<tr><th></th><th>333 МГц (штатно)</th><th>ARK «443»</th></tr>
<tr><td><b>GEBENCH: основная таблица</b></td><td align="center"><a href="screenshots/gebench/psp3008_b7_main_table_333.png"><img src="screenshots/gebench/psp3008_b7_main_table_333.png" width="400" alt="GEBENCH: основная таблица 333"></a></td><td align="center"><a href="screenshots/gebench/psp3008_b6_main_table_443.png"><img src="screenshots/gebench/psp3008_b6_main_table_443.png" width="400" alt="GEBENCH: основная таблица 443"></a></td></tr>
<tr><td><b>GEBENCH: большие сцены</b></td><td align="center"><a href="screenshots/gebench/psp3008_b8_big_scenes_333.png"><img src="screenshots/gebench/psp3008_b8_big_scenes_333.png" width="400" alt="GEBENCH: большие сцены 333"></a></td><td align="center"><a href="screenshots/gebench/psp3008_b8_big_scenes_443.png"><img src="screenshots/gebench/psp3008_b8_big_scenes_443.png" width="400" alt="GEBENCH: большие сцены 443"></a></td></tr>
<tr><td><b>GEBENCH: геометрия портов, стр. 1</b></td><td align="center"><a href="screenshots/gebench/psp3008_b10_port_geometry_333_p1.png"><img src="screenshots/gebench/psp3008_b10_port_geometry_333_p1.png" width="400" alt="геометрия портов стр.1 333"></a></td><td align="center"><a href="screenshots/gebench/psp3008_b10_port_geometry_443_p1.png"><img src="screenshots/gebench/psp3008_b10_port_geometry_443_p1.png" width="400" alt="геометрия портов стр.1 443"></a></td></tr>
<tr><td><b>GEBENCH: геометрия портов, стр. 2</b></td><td align="center"><a href="screenshots/gebench/psp3008_b10_port_geometry_333_p2.png"><img src="screenshots/gebench/psp3008_b10_port_geometry_333_p2.png" width="400" alt="геометрия портов стр.2 333"></a></td><td align="center"><a href="screenshots/gebench/psp3008_b10_port_geometry_443_p2.png"><img src="screenshots/gebench/psp3008_b10_port_geometry_443_p2.png" width="400" alt="геометрия портов стр.2 443"></a></td></tr>
<tr><td><b>GEBENCH: форматы текстур</b></td><td align="center"><a href="screenshots/gebench/psp3008_b9_texture_formats_333.png"><img src="screenshots/gebench/psp3008_b9_texture_formats_333.png" width="400" alt="GEBENCH: форматы текстур 333"></a></td><td align="center"><a href="screenshots/gebench/psp3008_b9_texture_formats_443.png"><img src="screenshots/gebench/psp3008_b9_texture_formats_443.png" width="400" alt="GEBENCH: форматы текстур 443"></a></td></tr>
<tr><td><b>GEBENCH: форматы вершин</b></td><td align="center"><a href="screenshots/gebench/psp3008_b11_vertex_formats_333.png"><img src="screenshots/gebench/psp3008_b11_vertex_formats_333.png" width="400" alt="GEBENCH: форматы вершин 333"></a></td><td align="center"><a href="screenshots/gebench/psp3008_b11_vertex_formats_443.png"><img src="screenshots/gebench/psp3008_b11_vertex_formats_443.png" width="400" alt="GEBENCH: форматы вершин 443"></a></td></tr>
<tr><td><b>GEBENCH: перенос работы, стр. 1</b></td><td align="center"><a href="screenshots/gebench/psp3008_b12_offload_333_p1.png"><img src="screenshots/gebench/psp3008_b12_offload_333_p1.png" width="400" alt="GEBENCH: перенос работы стр.1 333"></a></td><td align="center"><a href="screenshots/gebench/psp3008_b12_offload_443_p1.png"><img src="screenshots/gebench/psp3008_b12_offload_443_p1.png" width="400" alt="GEBENCH: перенос работы стр.1 443"></a></td></tr>
<tr><td><b>GEBENCH: перенос работы, стр. 2</b></td><td align="center"><a href="screenshots/gebench/psp3008_b12_offload_333_p2.png"><img src="screenshots/gebench/psp3008_b12_offload_333_p2.png" width="400" alt="GEBENCH: перенос работы стр.2 333"></a></td><td align="center"><a href="screenshots/gebench/psp3008_b12_offload_443_p2.png"><img src="screenshots/gebench/psp3008_b12_offload_443_p2.png" width="400" alt="GEBENCH: перенос работы стр.2 443"></a></td></tr>
<tr><td><b>GEBENCH: точность вершин</b></td><td align="center"><a href="screenshots/gebench/psp3008_b11_vertex_precision_333.png"><img src="screenshots/gebench/psp3008_b11_vertex_precision_333.png" width="400" alt="GEBENCH: точность вершин 333"></a></td><td align="center"><a href="screenshots/gebench/psp3008_b11_vertex_precision_443.png"><img src="screenshots/gebench/psp3008_b11_vertex_precision_443.png" width="400" alt="GEBENCH: точность вершин 443"></a></td></tr>
<tr><td><b>GEBENCH: модель стоимостей</b></td><td align="center"><a href="screenshots/gebench/psp3008_b7_ge_cost_model_333.png"><img src="screenshots/gebench/psp3008_b7_ge_cost_model_333.png" width="400" alt="GEBENCH: модель стоимостей 333"></a></td><td align="center"><a href="screenshots/gebench/psp3008_b6_ge_cost_model_443.png"><img src="screenshots/gebench/psp3008_b6_ge_cost_model_443.png" width="400" alt="GEBENCH: модель стоимостей 443"></a></td></tr>
<tr><td><b>GEBENCH: проверка измерителя</b></td><td align="center"><a href="screenshots/gebench/psp3008_b7_sampler_validation_333.png"><img src="screenshots/gebench/psp3008_b7_sampler_validation_333.png" width="400" alt="GEBENCH: проверка измерителя 333"></a></td><td align="center"><a href="screenshots/gebench/psp3008_b6_sampler_validation_443.png"><img src="screenshots/gebench/psp3008_b6_sampler_validation_443.png" width="400" alt="GEBENCH: проверка измерителя 443"></a></td></tr>
<tr><td><b>GESAMPV</b></td><td align="center"><a href="screenshots/gesampv/psp3008_gesampv_b2_333.png"><img src="screenshots/gesampv/psp3008_gesampv_b2_333.png" width="400" alt="GESAMPV 333"></a></td><td align="center">—</td></tr>
<tr><td><b>MSBENCH стр. 1</b></td><td align="center"><a href="screenshots/msbench/psp3008_msbench_b5_p1.png"><img src="screenshots/msbench/psp3008_msbench_b5_p1.png" width="400" alt="MSBENCH стр. 1 333"></a></td><td align="center"><a href="screenshots/msbench/psp3008_msbench_b5_443_p1.png"><img src="screenshots/msbench/psp3008_msbench_b5_443_p1.png" width="400" alt="MSBENCH стр. 1 443"></a></td></tr>
<tr><td><b>MSBENCH стр. 2</b></td><td align="center"><a href="screenshots/msbench/psp3008_msbench_b5_p2.png"><img src="screenshots/msbench/psp3008_msbench_b5_p2.png" width="400" alt="MSBENCH стр. 2 333"></a></td><td align="center"><a href="screenshots/msbench/psp3008_msbench_b5_443_p2.png"><img src="screenshots/msbench/psp3008_msbench_b5_443_p2.png" width="400" alt="MSBENCH стр. 2 443"></a></td></tr>
<tr><td><b>POWERBENCH: стабильность</b></td><td align="center"><a href="screenshots/powerbench/psp3008_powerbench_b1_333_stability.png"><img src="screenshots/powerbench/psp3008_powerbench_b1_333_stability.png" width="400" alt="POWERBENCH: стабильность 333"></a></td><td align="center"><a href="screenshots/powerbench/psp3008_powerbench_b1_443_stability.png"><img src="screenshots/powerbench/psp3008_powerbench_b1_443_stability.png" width="400" alt="POWERBENCH: стабильность 443"></a></td></tr>
<tr><td><b>MEBENCH: сводка</b></td><td align="center"><a href="screenshots/mebench/psp3008_mebench_b9_333_p1.png"><img src="screenshots/mebench/psp3008_mebench_b9_333_p1.png" width="400" alt="MEBENCH: сводка 333"></a></td><td align="center"><a href="screenshots/mebench/psp3008_mebench_b9_443_p1.png"><img src="screenshots/mebench/psp3008_mebench_b9_443_p1.png" width="400" alt="MEBENCH: сводка 443"></a></td></tr>
<tr><td><b>MEMMAP: сводка</b></td><td align="center"><a href="screenshots/memmap/psp3008_memmap_b4_summary.png"><img src="screenshots/memmap/psp3008_memmap_b4_summary.png" width="400" alt="MEMMAP: сводка 333"></a></td><td align="center">—</td></tr>
<tr><td><b>MEMMAP: сон и диалоги</b></td><td align="center"><a href="screenshots/memmap/psp3008_memmap_b4_sleep_dialogs.png"><img src="screenshots/memmap/psp3008_memmap_b4_sleep_dialogs.png" width="400" alt="MEMMAP: сон и диалоги 333"></a></td><td align="center">—</td></tr>
</table>

MEBENCH на других частотах (Media Engine идёт за PLL, основной CPU — за своим делителем):

<table>
<tr><th></th><th>222/222/111</th><th>333/166/166</th><th>ARK «133»</th></tr>
<tr><td><b>MEBENCH: сводка</b></td><td align="center"><a href="screenshots/mebench/psp3008_mebench_b9_222_p1.png"><img src="screenshots/mebench/psp3008_mebench_b9_222_p1.png" width="300" alt="MEBENCH: сводка 222/222/111"></a></td><td align="center"><a href="screenshots/mebench/psp3008_mebench_b9_333-166_p1.png"><img src="screenshots/mebench/psp3008_mebench_b9_333-166_p1.png" width="300" alt="MEBENCH: сводка 333/166/166"></a></td><td align="center"><a href="screenshots/mebench/psp3008_mebench_b9_ark133_p1.png"><img src="screenshots/mebench/psp3008_mebench_b9_ark133_p1.png" width="300" alt="MEBENCH: сводка ARK 133"></a></td></tr>
</table>

<details>
<summary><b>MEBENCH, страницы 2–5 (четыре режима частоты)</b></summary>

<table>
<tr><th></th><th>222/222/111</th><th>333/166/166</th><th>ARK «133»</th><th>ARK «443»</th></tr>
<tr><td><b>T1: частота ME</b></td><td align="center"><a href="screenshots/mebench/psp3008_mebench_b9_222_p2.png"><img src="screenshots/mebench/psp3008_mebench_b9_222_p2.png" width="300" alt="MEBENCH p2 222/222/111"></a></td><td align="center"><a href="screenshots/mebench/psp3008_mebench_b9_333-166_p2.png"><img src="screenshots/mebench/psp3008_mebench_b9_333-166_p2.png" width="300" alt="MEBENCH p2 333/166/166"></a></td><td align="center"><a href="screenshots/mebench/psp3008_mebench_b9_ark133_p2.png"><img src="screenshots/mebench/psp3008_mebench_b9_ark133_p2.png" width="300" alt="MEBENCH p2 ARK 133"></a></td><td align="center"><a href="screenshots/mebench/psp3008_mebench_b9_443_p2.png"><img src="screenshots/mebench/psp3008_mebench_b9_443_p2.png" width="300" alt="MEBENCH p2 443"></a></td></tr>
<tr><td><b>T0/T2: запуск, передача</b></td><td align="center"><a href="screenshots/mebench/psp3008_mebench_b9_222_p3.png"><img src="screenshots/mebench/psp3008_mebench_b9_222_p3.png" width="300" alt="MEBENCH p3 222/222/111"></a></td><td align="center"><a href="screenshots/mebench/psp3008_mebench_b9_333-166_p3.png"><img src="screenshots/mebench/psp3008_mebench_b9_333-166_p3.png" width="300" alt="MEBENCH p3 333/166/166"></a></td><td align="center"><a href="screenshots/mebench/psp3008_mebench_b9_ark133_p3.png"><img src="screenshots/mebench/psp3008_mebench_b9_ark133_p3.png" width="300" alt="MEBENCH p3 ARK 133"></a></td><td align="center"><a href="screenshots/mebench/psp3008_mebench_b9_443_p3.png"><img src="screenshots/mebench/psp3008_mebench_b9_443_p3.png" width="300" alt="MEBENCH p3 443"></a></td></tr>
<tr><td><b>T3: память ME</b></td><td align="center"><a href="screenshots/mebench/psp3008_mebench_b9_222_p4.png"><img src="screenshots/mebench/psp3008_mebench_b9_222_p4.png" width="300" alt="MEBENCH p4 222/222/111"></a></td><td align="center"><a href="screenshots/mebench/psp3008_mebench_b9_333-166_p4.png"><img src="screenshots/mebench/psp3008_mebench_b9_333-166_p4.png" width="300" alt="MEBENCH p4 333/166/166"></a></td><td align="center"><a href="screenshots/mebench/psp3008_mebench_b9_ark133_p4.png"><img src="screenshots/mebench/psp3008_mebench_b9_ark133_p4.png" width="300" alt="MEBENCH p4 ARK 133"></a></td><td align="center"><a href="screenshots/mebench/psp3008_mebench_b9_443_p4.png"><img src="screenshots/mebench/psp3008_mebench_b9_443_p4.png" width="300" alt="MEBENCH p4 443"></a></td></tr>
<tr><td><b>T4/S2: кеши</b></td><td align="center"><a href="screenshots/mebench/psp3008_mebench_b9_222_p5.png"><img src="screenshots/mebench/psp3008_mebench_b9_222_p5.png" width="300" alt="MEBENCH p5 222/222/111"></a></td><td align="center"><a href="screenshots/mebench/psp3008_mebench_b9_333-166_p5.png"><img src="screenshots/mebench/psp3008_mebench_b9_333-166_p5.png" width="300" alt="MEBENCH p5 333/166/166"></a></td><td align="center"><a href="screenshots/mebench/psp3008_mebench_b9_ark133_p5.png"><img src="screenshots/mebench/psp3008_mebench_b9_ark133_p5.png" width="300" alt="MEBENCH p5 ARK 133"></a></td><td align="center"><a href="screenshots/mebench/psp3008_mebench_b9_443_p5.png"><img src="screenshots/mebench/psp3008_mebench_b9_443_p5.png" width="300" alt="MEBENCH p5 443"></a></td></tr>
</table>

</details>

POWERBENCH, другие прогоны (страницы стабильности; значения батареи, которые POWERBENCH тоже показывает, на нашей
консоли недостоверны, см. [отчёт](docs/REPORT.ru.md#8-частоты-стабильность-на-каждой-частоте-и-как-её-задаёт-pll)):

<table>
<tr><th>222/222/111</th><th>ARK «443», стресс 15 мин</th><th>экспериментальный плагин, 366 МГц</th><th>ARK перекрывает запрос 333</th></tr>
<tr><td align="center"><a href="screenshots/powerbench/psp3008_powerbench_b1_222_stability.png"><img src="screenshots/powerbench/psp3008_powerbench_b1_222_stability.png" width="300" alt="POWERBENCH: стабильность 222"></a></td><td align="center"><a href="screenshots/powerbench/psp3008_powerbench_b1_443_stress_stability.png"><img src="screenshots/powerbench/psp3008_powerbench_b1_443_stress_stability.png" width="300" alt="POWERBENCH: стресс на 443"></a></td><td align="center"><a href="screenshots/powerbench/psp3008_powerbench_b1_dr01_stability.png"><img src="screenshots/powerbench/psp3008_powerbench_b1_dr01_stability.png" width="300" alt="POWERBENCH: плагин, 366 МГц"></a></td><td align="center"><a href="screenshots/powerbench/psp3008_powerbench_b1_ark_override_warning.png"><img src="screenshots/powerbench/psp3008_powerbench_b1_ark_override_warning.png" width="300" alt="POWERBENCH: предупреждение о перекрытии ARK (значения батареи закрыты)"></a></td></tr>
</table>

<details>
<summary><b>MEMBENCH, все 7 страниц</b></summary>

<table>
<tr><th></th><th>333 МГц (штатно)</th><th>ARK «443»</th></tr>
<tr><td><b>MEMBENCH стр. 1</b></td><td align="center"><a href="screenshots/membench/psp3008_membench_b3_p1.png"><img src="screenshots/membench/psp3008_membench_b3_p1.png" width="400" alt="MEMBENCH стр. 1 333"></a></td><td align="center"><a href="screenshots/membench/psp3008_membench_b3_443_p1.png"><img src="screenshots/membench/psp3008_membench_b3_443_p1.png" width="400" alt="MEMBENCH стр. 1 443"></a></td></tr>
<tr><td><b>MEMBENCH стр. 2</b></td><td align="center"><a href="screenshots/membench/psp3008_membench_b3_p2.png"><img src="screenshots/membench/psp3008_membench_b3_p2.png" width="400" alt="MEMBENCH стр. 2 333"></a></td><td align="center"><a href="screenshots/membench/psp3008_membench_b3_443_p2.png"><img src="screenshots/membench/psp3008_membench_b3_443_p2.png" width="400" alt="MEMBENCH стр. 2 443"></a></td></tr>
<tr><td><b>MEMBENCH стр. 3</b></td><td align="center"><a href="screenshots/membench/psp3008_membench_b3_p3.png"><img src="screenshots/membench/psp3008_membench_b3_p3.png" width="400" alt="MEMBENCH стр. 3 333"></a></td><td align="center"><a href="screenshots/membench/psp3008_membench_b3_443_p3.png"><img src="screenshots/membench/psp3008_membench_b3_443_p3.png" width="400" alt="MEMBENCH стр. 3 443"></a></td></tr>
<tr><td><b>MEMBENCH стр. 4</b></td><td align="center"><a href="screenshots/membench/psp3008_membench_b3_p4.png"><img src="screenshots/membench/psp3008_membench_b3_p4.png" width="400" alt="MEMBENCH стр. 4 333"></a></td><td align="center"><a href="screenshots/membench/psp3008_membench_b3_443_p4.png"><img src="screenshots/membench/psp3008_membench_b3_443_p4.png" width="400" alt="MEMBENCH стр. 4 443"></a></td></tr>
<tr><td><b>MEMBENCH стр. 5</b></td><td align="center"><a href="screenshots/membench/psp3008_membench_b3_p5.png"><img src="screenshots/membench/psp3008_membench_b3_p5.png" width="400" alt="MEMBENCH стр. 5 333"></a></td><td align="center"><a href="screenshots/membench/psp3008_membench_b3_443_p5.png"><img src="screenshots/membench/psp3008_membench_b3_443_p5.png" width="400" alt="MEMBENCH стр. 5 443"></a></td></tr>
<tr><td><b>MEMBENCH стр. 6</b></td><td align="center"><a href="screenshots/membench/psp3008_membench_b3_p6.png"><img src="screenshots/membench/psp3008_membench_b3_p6.png" width="400" alt="MEMBENCH стр. 6 333"></a></td><td align="center"><a href="screenshots/membench/psp3008_membench_b3_443_p6.png"><img src="screenshots/membench/psp3008_membench_b3_443_p6.png" width="400" alt="MEMBENCH стр. 6 443"></a></td></tr>
<tr><td><b>MEMBENCH стр. 7</b></td><td align="center"><a href="screenshots/membench/psp3008_membench_b3_p7.png"><img src="screenshots/membench/psp3008_membench_b3_p7.png" width="400" alt="MEMBENCH стр. 7 333"></a></td><td align="center"><a href="screenshots/membench/psp3008_membench_b3_443_p7.png"><img src="screenshots/membench/psp3008_membench_b3_443_p7.png" width="400" alt="MEMBENCH стр. 7 443"></a></td></tr>
</table>

</details>

<details>
<summary><b>PSP-1000, 333 МГц</b></summary>

<table>
<tr><td align="center"><a href="screenshots/gebench/psp1000_b12_main_table_333.png"><img src="screenshots/gebench/psp1000_b12_main_table_333.png" width="400" alt="GEBENCH: основная таблица"></a><br>GEBENCH: основная таблица</td><td align="center"><a href="screenshots/gebench/psp1000_b12_vertex_formats_333.png"><img src="screenshots/gebench/psp1000_b12_vertex_formats_333.png" width="400" alt="GEBENCH: форматы вершин"></a><br>GEBENCH: форматы вершин</td></tr>
<tr><td align="center"><a href="screenshots/gebench/psp1000_b12_offload_333_p1.png"><img src="screenshots/gebench/psp1000_b12_offload_333_p1.png" width="400" alt="GEBENCH: перенос работы, стр. 1"></a><br>GEBENCH: перенос работы, стр. 1</td><td align="center"><a href="screenshots/gebench/psp1000_b12_offload_333_p2.png"><img src="screenshots/gebench/psp1000_b12_offload_333_p2.png" width="400" alt="GEBENCH: перенос работы, стр. 2"></a><br>GEBENCH: перенос работы, стр. 2</td></tr>
<tr><td align="center"><a href="screenshots/gebench/psp1000_b12_vertex_precision_333.png"><img src="screenshots/gebench/psp1000_b12_vertex_precision_333.png" width="400" alt="GEBENCH: точность вершин"></a><br>GEBENCH: точность вершин</td><td align="center"><a href="screenshots/membench/psp1000_membench_b3_p1.png"><img src="screenshots/membench/psp1000_membench_b3_p1.png" width="400" alt="MEMBENCH, страница 1"></a><br>MEMBENCH, страница 1</td></tr>
<tr><td align="center"><a href="screenshots/membench/psp1000_membench_b3_p5.png"><img src="screenshots/membench/psp1000_membench_b3_p5.png" width="400" alt="MEMBENCH, страница 5: чтение, задержки"></a><br>MEMBENCH, страница 5: чтение, задержки</td><td align="center"><a href="screenshots/membench/psp1000_membench_b3_p7.png"><img src="screenshots/membench/psp1000_membench_b3_p7.png" width="400" alt="MEMBENCH, страница 7: свободная память"></a><br>MEMBENCH, страница 7: свободная память</td></tr>
<tr><td align="center"><a href="screenshots/memmap/psp1000_memmap_b4_summary.png"><img src="screenshots/memmap/psp1000_memmap_b4_summary.png" width="400" alt="MEMMAP: сводка"></a><br>MEMMAP: сводка</td><td align="center"><a href="screenshots/memmap/psp1000_memmap_b4_heap_partition2.png"><img src="screenshots/memmap/psp1000_memmap_b4_heap_partition2.png" width="400" alt="MEMMAP: куча и раздел 2"></a><br>MEMMAP: куча и раздел 2</td></tr>
<tr><td align="center"><a href="screenshots/mebench/psp1000_mebench_b11_333_p1.png"><img src="screenshots/mebench/psp1000_mebench_b11_333_p1.png" width="400" alt="MEBENCH: сводка"></a><br>MEBENCH: сводка</td><td align="center"><a href="screenshots/mebench/psp1000_mebench_b11_333_p6.png"><img src="screenshots/mebench/psp1000_mebench_b11_333_p6.png" width="400" alt="MEBENCH: T9, eDRAM"></a><br>MEBENCH: T9, eDRAM</td></tr>
<tr><td align="center"><a href="screenshots/msbench/psp1000_msbench_b5_p1.png"><img src="screenshots/msbench/psp1000_msbench_b5_p1.png" width="400" alt="MSBENCH, страница 1 (сравнивать нельзя, см. отчёт)"></a><br>MSBENCH, страница 1 (сравнивать нельзя, см. отчёт)</td><td align="center"><a href="screenshots/msbench/psp1000_msbench_b5_p2.png"><img src="screenshots/msbench/psp1000_msbench_b5_p2.png" width="400" alt="MSBENCH, страница 2"></a><br>MSBENCH, страница 2</td></tr>
</table>

</details>

Сырые логи, ровно такими, какими их записала PSP, — в [results/](results/).

## Что из этого полезно разработчику

- **Вершины держите в основной RAM, а текстуры — в VRAM.** Когда вершины и текстуры лежат в *разных* видах памяти, отрисовка была на 58% быстрее худшего варианта.
  Вершины в VRAM выигрывают, только если текстуры лежат в RAM.
- **Никогда не рисуйте через индексы.** Чип не переиспользует вершины, а вершины по индексам выбирает в 4–6 раз медленнее: индексированный список треугольников оказался в 19 раз медленнее полос (1,7 против 32,7 млн треугольников/с, вершины в RAM). Переводите модели в полосы без индексов заранее.
- **Переносите работу с вершинами с CPU на графический чип.** На 1000 вершин персонаж со скиннингом и светом стоит 1978 мкс
  скалярного CPU и 844 мкс на VFPU; силами чипа — 2,6 мкс CPU, а самому чипу нужно на это 261 мкс. Порты обычно упираются
  в CPU, так что скиннинг (≤ 8 костей на отрисовку: чип хранит 8 матриц костей), свет и трансформацию отдавайте чипу.
  Кешируйте меши как готовые списки команд: пересборка меша из 1024 вершин каждый кадр стоит 434 мкс CPU, вызов его
  готового списка — 0,8 мкс.
- **Не считайте матрицы через gum на каждый объект.** `sceGumTranslate` + `sceGumRotateXYZ` стоят 18 мкс CPU на объект, а любой другой вызов `sceGu*` — 0,1–0,2 мкс. Загружайте свои матрицы или запекайте статичные объекты в пакеты и вызывайте через `sceGuCallList` (0,12 мкс на объект).
- **Для мелких 2D-прямоугольников берите `GU_SPRITES`** (частицы, буквы): на 8×8 в 2–3 раза быстрее треугольников, но на 64×64 на 20% медленнее.
- **Каждый байт вершины стоит скорости.** На одной и той же сцене:

  | размер вершины | млн треугольников/с |
  |---|---|
  | 6 байт | 22,7 |
  | 8 байт + текстура | 16,8 |
  | 10 байт | 15,7 |
  | 36 байт | 10,5 |

- **Выбирайте формат вершин по размеру: позиции s16, UV u8/u16, цвет 16 бит.** По одному компоненту на одной сетке
  (видимые треугольники по 2 пикселя, млн вершин/с):

  | вершина | млн вершин/с |
  |---|---|
  | позиция s16, в основной RAM / в VRAM | **33,0** / 22,9 |
  | + UV u8 или + цвет 16 бит | 22,9 (бесплатно) |
  | + UV u16 / + UV f32 | 21,0 / 18,5 |
  | + цвет 8888 | 21,4 |
  | + нормаль s8 / s16 / f32 | 21,0 / 21,4 / 16,1 |
  | + 1 / 4 веса скиннинга | 15,5 / 5,3 |
  | одна позиция s8 (3 байта), в основной RAM | 20,0 |

  Позиции s8 берите только для мелких объектов и внутри более крупной вершины: шаг s8 — 1/254 бокса объекта, и у двух
  чанков рельефа по 50 м на s8 вдоль шва было 293 пикселя-трещины, а на s16 — ни одного.
- **Делайте draw-вызовы крупными.** Каждый вызов стоит ~0,2 мкс: при 2 треугольниках на вызов получается 7 млн/с, при 32 — 30 млн/с.
- **Функции графического чипа не бесплатны.** Цена на вершину:

  | функция | цена |
  |---|---|
  | точечный свет или прожектор | +87 нс, в 5 раз дороже направленного света |
  | каждый лишний вес скиннинга | около +40 нс |
  | загрузка палитры (CLUT) | ~1 мкс за раз |

- **Текстуры: палитра 4 или 8 бит, swizzle, mip-уровни.** Кеш текстур на 8 КБ мешает, только если формат или раскладка неудачные:

  | текстура 256×256, 1 тексель на пиксель | млн пикселей/с |
  |---|---|
  | без текстуры / текстура влезает в кеш | 514 / 510 |
  | палитра 4 бит / 8 бит | 360 / 270 |
  | 16 бит / 32 бит / DXT1 | 89 / 49 / 43 |
  | палитра 8 бит без swizzle | 152 |
  | палитра 8 бит издалека (4 текселя на пиксель), без mip-уровней / с ними | 23 / 510 |

- **Не перепривязывайте текстуры без нужды.** Каждая привязка сбрасывает кеш текстур и стоит ≈ 6,5–7 мкс, как её ни записывай. Сортируйте вызовы по текстуре.
- **Переключайте палитры бесплатно:** держите на чипе до 32 палитр по 16 цветов и выбирайте нужную полем CSA (0,007 мкс), а не перезагружайте палитру (0,7–1,3 мкс).
- **Mip-уровни отнимают 46% на крупных текстурах вблизи:** при нескольких привязанных уровнях каждому достаётся половина кеша текстур. Близким объектам, упирающимся в заливку, привязывайте один уровень. Трилинейная фильтрация бесплатна.
- **Задайте одно общее смещение LOD из проекции: смещение = 5,68 − log2(f_px),** где f_px = (высота экрана / 2) /
  tan(fovy / 2); при fovy 60 это −2,2. Автоматический уровень чип выбирает как log2(глубина × плотность текселей) − 5,68
  + смещение, что бы ни было на экране, поэтому при смещении 0 каждая текстура примерно на 2,2 уровня размытее, чем
  1 тексель на пиксель. Ещё более резкое смещение стоило 2–6% времени чипа; уровень 0 везде — 11–39%. PPSSPP выбирает
  уровень иначе и прячет размытие. Измерено ASSETBENCH — бенчмарком нашего конвейера ассетов (пока не опубликован);
  см. [отчёт](docs/REPORT.ru.md#mip-уровни-на-железе-какой-уровень-выбирает-графический-чип-m).
- **Туман стоит ~40% на текстурированных поверхностях, упирающихся в заливку** (без текстуры бесплатен); прозрачность, z-тест, альфа-тест и стенсил бесплатны.
- **Всегда сбрасывайте кеш после смены текстуры.** Без TFLUSH рисуются тексели прежней текстуры (в нашей проверке неверным был каждый пиксель).
- **Открывайте как можно меньше файлов.** Один архив и один открытый дескриптор лучше россыпи мелких файлов.
  Читайте блоками по 64–256 КБ в буферы, выровненные по 64 байтам.
- **Асинхронное чтение перекрывается с работой, только если поднять его приоритет** выше рабочего потока.
- **Пользуйтесь памятью сверх кучи.** Без кода ядра программа получает 4 МБ volatile-памяти
  (`sceKernelVolatileMemTryLock`, на 0x08400000, так же быстра, как куча), ~1,2 МБ VRAM сверх двойного 16-битного
  буфера и 16 КБ scratchpad (задержка без кеша 46 нс против 170 нс у RAM). Считайте volatile-блок кешем: отдавайте его
  по биту переключателя POWER в колбэке питания и перед каждым системным диалогом и ждите, что после этого он пуст.
  Всё это делает библиотека `pspmem` в [memmap/lib](memmap/lib/); сейчас она публикуется в
  [SandstonePSPTools](https://github.com/SandstoneDev/SandstonePSPTools).
- **Никогда не выделяйте память в разделе 5.** Даже выделение с освобождением из пользовательского режима оставляет все
  диалоги `sceUtility*` в INIT до выхода из программы. Берите volatile-блок.
- **Задавайте запас вне кучи через `PSP_HEAP_THRESHOLD_SIZE_KB`.** В современном pspsdk любое отрицательное
  `PSP_HEAP_SIZE_KB` означает «всё, кроме порога», а порог по умолчанию — 512 КБ. `PSP_HEAP_SIZE_KB(-4096)` +
  `PSP_HEAP_THRESHOLD_SIZE_KB(4096)` оставили ровно 4 МиБ на стеки потоков и файловые буферы.
- **Дополнительная память ARK даёт раздел пользователя в 51 МиБ** («Use Extra Memory» на MAX, `MEMSIZE=1` в PARAM.SFO;
  без неё — 24 МиБ). Это настройка игрока: проверяйте `sceKernelTotalMemSize` и прогоняйте программу и с 24 МиБ.
- **Копирование:** до 16 КБ быстрее всего копирует VFPU, начиная с 64 КБ — `sceDmacMemcpy`.
  Никогда не читайте VRAM через некешированный указатель (35–45 МБ/с).
- **Если CPU обращается к VRAM, пока рисует графический чип, чип замедляется в 4–10 раз.**
- **Media Engine не следит за кешами.** Инвалидируйте кеш перед чтением того, что записало другое ядро (иначе устарели
  1024 из 1024 слов), делайте writeback или пишите без кеша и никогда не давайте обоим ядрам писать в одну 64-байтную
  строку (потеряны 64 из 64 слов). Передавайте работу, крутясь на некешированных словах: 0,35 мкс туда и обратно.
  Основной CPU, который между опросами спит через `sceKernelDelayThread`, ждёт ~220 мкс, какую бы задержку ни просил.
- **«443» в ARK — это 454 МГц.** Оба процессора работали на 454 МГц, а `scePowerGetCpuClockFrequencyInt` говорила 333;
  поэтому на «443» всё быстрее в 1,37 раза (454/331). Фиксированная частота в ARK к тому же заставляет
  `scePowerSetClockFrequency` вернуть 0 и ничего не менять. Наша PSP-3008 считала без единой ошибки на 222, 333 и
  454 МГц (POWERBENCH), но одна консоль — не все консоли: проверяйте всю программу на той частоте, с которой выпускаете.

### Сжатие: что держать сжатым и как (CMPBENCH)

Измерено на PSP-1000 и PSP-3008 (совпадают в пределах 1%); каждое число ведёт на строку лога, который записала PSP.
Все десять типов данных вместе, 2,5 МБ; МБ/с распакованного выхода, холодный кэш:

| кодек (декодер) | распаковка МБ/с | размер смеси | RAM декодера | доказательство (PSP-1000 b5, PSP-3008 b5) |
|---|---|---|---|---|
| `memcpy` (libc), для масштаба | 101,6 | 100 % | 0 | [psp1000_b5 L190](results/cmpbench/cmpbench_log_psp1000_b5.txt#L190), [psp3008_b5 L190](results/cmpbench/cmpbench_log_psp3008_b5.txt#L190) |
| **LZ4HC 9, liblz4 `LZ4_decompress_safe`** | **29,0** | **57,9 %** | **0** | [psp1000_b5 L195](results/cmpbench/cmpbench_log_psp1000_b5.txt#L195), [psp3008_b5 L195](results/cmpbench/cmpbench_log_psp3008_b5.txt#L195) |
| LZ4HC 9, `LZ4_decompress_fast` из ARK (вызов ядра) | 31,5 | 57,9 % | 0 | [psp1000_b5 L206](results/cmpbench/cmpbench_log_psp1000_b5.txt#L206), [psp3008_b5 L206](results/cmpbench/cmpbench_log_psp3008_b5.txt#L206) |
| LZ4 fast, liblz4 | 26,5 | 67,1 % | 0 | [psp1000_b5 L194](results/cmpbench/cmpbench_log_psp1000_b5.txt#L194), [psp3008_b5 L194](results/cmpbench/cmpbench_log_psp3008_b5.txt#L194) |
| дельта-фильтр + LZ4HC | 19,2 | 50,4 % | 0 | [psp1000_b5 L198](results/cmpbench/cmpbench_log_psp1000_b5.txt#L198), [psp3008_b5 L198](results/cmpbench/cmpbench_log_psp3008_b5.txt#L198) |
| deflate 9, zlib inflate | 12,8 | 49,4 % | 7 КБ + окно 32 КБ | [psp1000_b5 L203](results/cmpbench/cmpbench_log_psp1000_b5.txt#L203), [psp3008_b5 L203](results/cmpbench/cmpbench_log_psp3008_b5.txt#L203) |
| deflate 9, прошивочный `sceKernelDeflateDecompress` | 10,3 | 49,4 % | — | [psp1000_b5 L205](results/cmpbench/cmpbench_log_psp1000_b5.txt#L205), [psp3008_b5 L205](results/cmpbench/cmpbench_log_psp3008_b5.txt#L205) |
| zstd 19, окно 64 КБ | 6,6 | 45,1 % | 94 КБ | [psp1000_b5 L200](results/cmpbench/cmpbench_log_psp1000_b5.txt#L200), [psp3008_b5 L200](results/cmpbench/cmpbench_log_psp3008_b5.txt#L200) |
| LZMA2 6, словарь 256 КБ | 2,05 | 39,5 % | 320 КБ | [psp1000_b5 L204](results/cmpbench/cmpbench_log_psp1000_b5.txt#L204), [psp3008_b5 L204](results/cmpbench/cmpbench_log_psp3008_b5.txt#L204) |

Сколько сырых данных помещается в память, которая обычно остаётся у программы, если держать их сжатыми:

| кодек | размер смеси | сырых данных в **7,5 МиБ** (PSP-1000) | сырых данных в **23,4 МиБ** (PSP-3008) | распаковка МБ/с |
|---|---|---|---|---|
| без сжатия | 100 % | 7,5 МиБ | 23,4 МиБ | (`memcpy` 102) |
| LZ4HC | 57,9 % | **12,9 МиБ** | **40,5 МиБ** | 29 |
| дельта + LZ4HC | 50,4 % | 14,8 МиБ | 46,5 МиБ | 19 |
| zstd 19 | 45,1 % | 16,5 МиБ | 51,9 МиБ | 6,6 |
| LZMA2 | 39,5 % | 18,9 МиБ | 59,3 МиБ | 2,0 |

Свободная память — сколько MEBENCH нашёл свободным при своей куче 16 МиБ: 7638 КБ на PSP-1000
([mebench_log_psp1000_b11 L6](results/mebench/mebench_log_psp1000_b11.txt#L6)) и 24008 КБ на PSP-3008 ([mebench_log_psp3008_b13 L6](results/mebench/mebench_log_psp3008_b13.txt#L6)); весь пользовательский
раздел — 24 МиБ / 51 МиБ с дополнительной памятью ARK ([memmap_log_psp1000_b4 L3](results/memmap/memmap_log_psp1000_b4.txt#L3), [memmap_log_psp3008_b1 L3](results/memmap/memmap_log_psp3008_b1.txt#L3)).
Ёмкость = свободно / размер [I]. Размер — среднее по десяти синтетическим типам данных; по типам от 25 % (записи уровня,
×4) до 100 % (звук, ×1). Вычесть кэш распакованных блоков (256 КБ в T2) и буферы распаковки.

Загрузка с Memory Stick и разделение работы с Media Engine:

| загрузка 2,5 МБ с Memory Stick | PSP-1000 | PSP-3008 | доказательство |
|---|---|---|---|
| сырой файл | 15,5 МБ/с (169 мс) | 14,8 МБ/с | [psp1000_b5 L334](results/cmpbench/cmpbench_log_psp1000_b5.txt#L334), [psp3008_b5 L331](results/cmpbench/cmpbench_log_psp3008_b5.txt#L331) |
| LZ4HC: прочитать файл, потом распаковать | 13,4 МБ/с (196 мс): **медленнее сырого** | 13,1 | [psp1000_b5 L335](results/cmpbench/cmpbench_log_psp1000_b5.txt#L335), [psp3008_b5 L332](results/cmpbench/cmpbench_log_psp3008_b5.txt#L332) |
| **LZ4HC: асинхронное чтение внахлёст с распаковкой** | **19,5 МБ/с (134 мс): +26 %** | **18,9** | [psp1000_b5 L336](results/cmpbench/cmpbench_log_psp1000_b5.txt#L336), [psp3008_b5 L333](results/cmpbench/cmpbench_log_psp3008_b5.txt#L333) |
| zstd 19 внахлёст | 6,4 МБ/с (409 мс) | 6,4 | [psp1000_b5 L338](results/cmpbench/cmpbench_log_psp1000_b5.txt#L338), [psp3008_b5 L335](results/cmpbench/cmpbench_log_psp3008_b5.txt#L335) |

| распаковка LZ4, 40 блоков по 64 КБ | PSP-1000 | PSP-3008 | доказательство |
|---|---|---|---|
| CPU один | 30,2 МБ/с | 30,2 МБ/с | [psp1000_b5 L297](results/cmpbench/cmpbench_log_psp1000_b5.txt#L297), [psp3008_b5 L297](results/cmpbench/cmpbench_log_psp3008_b5.txt#L297) |
| Media Engine один | 29,9 МБ/с | 29,9 МБ/с | [psp1000_b5 L321](results/cmpbench/cmpbench_log_psp1000_b5.txt#L321), [psp3008_b5 L321](results/cmpbench/cmpbench_log_psp3008_b5.txt#L321) |
| **CPU + Media Engine пополам** | **58,4 МБ/с (1,94×)** | **58,4 МБ/с** | [psp1000_b5 L323](results/cmpbench/cmpbench_log_psp1000_b5.txt#L323), [psp3008_b5 L323](results/cmpbench/cmpbench_log_psp3008_b5.txt#L323) |
| замедление работы CPU по памяти за это время | +2,9 % | +2,5 % | [psp1000_b5 L327](results/cmpbench/cmpbench_log_psp1000_b5.txt#L327), [psp3008_b5 L327](results/cmpbench/cmpbench_log_psp3008_b5.txt#L327) |
| окно Media Engine в основную RAM | 0x08000000–0x08FFFFFF | то же | [psp1000_b5 L318](results/cmpbench/cmpbench_log_psp1000_b5.txt#L318), [psp3008_b5 L318](results/cmpbench/cmpbench_log_psp3008_b5.txt#L318) |

- **Берите LZ4 (LZ4HC 9 офлайн) и распаковывайте liblz4.** zstd, deflate и LZMA экономят на 15–32% байт больше, но
  распаковывают в 2,3–14× медленнее; zstd на этом CPU медленнее даже самой карты памяти.
- **С карты распаковывайте, пока грузятся следующие блоки** (асинхронное чтение с приоритетом async выше потока загрузки).
  «Сначала прочитать, потом распаковать» медленнее, чем читать сырой файл.
- **В RAM сжимайте холодные данные блоками по 4–16 КБ** (промах стоит 116–490 мкс), держите небольшой кэш распакованных
  блоков для данных, которые используются вместе, а записям меньше 1 КБ давайте общий словарь 32 КБ (текст по 256 Б:
  88% → 39%).
- **Не сжимайте** звук (PCM и ADPCM остаются на 91–100%), свизл-текстуры, которые читает графический чип, и всё, что
  пришлось бы распаковывать каждый кадр.
- **Media Engine распаковывает так же быстро, как CPU**, поэтому удваивает пропускную способность ценой ~3% CPU — но
  только для буферов ниже 0x09000000: выделяйте их первыми. Всё выше останавливает Media Engine ошибкой шины.

Полные таблицы, размеры блоков, словари и эффекты кэша: [cmpbench/RESULTS.ru.md](cmpbench/RESULTS.ru.md) и
[отчёт §11](docs/REPORT.ru.md#11-cmpbench--сжатие-m).

Подробности и все таблицы — в **[полном отчёте](docs/REPORT.ru.md)**.
Ещё больше практических заметок (замеры графического чипа, память, карта памяти, разгон, ловушки ARK, эмулятор, как делать бенчмарки) —
в **[docs/OBSERVATIONS.ru.md](docs/OBSERVATIONS.ru.md)**.

## Что мы нашли по дороге

1. **`sceGeDrawSync(1)` никогда не сообщает «жду CPU» для программ на pspsdk.**
   Прошивка сравнивает адрес остановки в двух разных формах записи.
   Исправлено тремя обёртками при линковке, см. [gebench/stallfix.c](gebench/stallfix.c).
2. **Аппаратного счётчика загрузки графического чипа нет.** Мы проверили профайлер SDK, SN ProDG Tuner и uOFW.
   Опрос состояния драйвера (`sceGeDrawSync(1)`) точен, когда узкое место — чип, но показывает 0%,
   когда CPU подаёт отрисовки по одной. Однократный повтор display-списков кадра точен до 1 пункта во всех случаях
   ([отчёт §4.1](docs/REPORT.ru.md#41-когда-опрос-ошибается-и-что-работает-вместо-него-gesampv-m)).
   Прерывание SIGNAL приходит, когда чип *выбирает* команду, — до 1,3 мс раньше, чем дорисуются предыдущие отрисовки.
3. **Под ARK игра не может сменить частоту CPU.** Настройка по умолчанию фиксирует 333 МГц,
   а функции чтения частоты при разгоне продолжают показывать 333. Реальную частоту меряйте циклом-таймером:
   профиль ARK «443» на деле работает на 454 МГц, а фиксированный «133» — с PLL на 189 МГц и CPU на 131.
4. **Под ARK у программы, запущенной из XMB, нет текущей папки для ядра.**
   Относительные пути не открываются, ошибка `0x8002032C`. Первым делом вызовите `sceIoChdir` в папку вашего EBOOT.
5. **Эмулятор PPSSPP нельзя использовать для замеров.** Он выдавал ровно 16,48 млн/с в каждом тесте графики
   и молча пропускает плохие обращения к памяти, на которых настоящая PSP падает.
6. **Media Engine работает на частоте PLL, а не на частоте основного CPU.** Когда CPU поделён до 164 МГц
   (333/166/166), ME остался на 331 МГц. В слайдах Sony сказано только «1-333MHz»
   ([отчёт §7](docs/REPORT.ru.md#7-mebench--media-engine-m)).
7. **Выделение памяти в разделе 5 из пользовательского режима вешает все системные диалоги**, даже если блок сразу
   освобождён: диалог остаётся в INIT до выхода из программы. Найдено делением пополам на неизменённом примере из pspsdk
   ([отчёт §9](docs/REPORT.ru.md#9-memmap--распределение-памяти-m)).
8. **Автоматический mip-уровень графического чипа не смотрит на экран.** Он следует за глубиной и плотностью текселей
   треугольника, поэтому при смещении 0 в обычной перспективе каждая текстура примерно на 2,2 уровня размытее, чем 1:1;
   PPSSPP выбирает уровень иначе и показывает её резкой.
9. **Media Engine видит только первые 16 МБ основной памяти** (0x08000000–0x08FFFFFF, на PSP-1000 и PSP-3008). Буфер
   выше останавливает Media Engine ошибкой шины, о которой процессор сообщает с опозданием, на одной из следующих
   инструкций, поэтому сначала это выглядело как проблема невыровненной записи
   ([отчёт §11](docs/REPORT.ru.md#11-cmpbench--сжатие-m)).

## Как запускать

1. Распакуйте архив релиза в корень карты памяти и запустите **GEBENCH**, **MSBENCH**, **MEMBENCH**, **GESAMPV**,
   **MEBENCH**, **POWERBENCH**, **MEMMAP** или **CMPBENCH** из XMB. Перед MEBENCH прочитайте его [замечания о безопасности](mebench/README.md#safety-read-this-before-running-it).
2. Дождитесь результатов, ничего не нажимая. Кнопки каждого бенчмарка подписаны на экране и описаны в его README.
3. На экране результатов нажмите **SELECT** — рядом с программой сохранится скриншот `shotNNN.bmp`.
   Результаты также дописываются в текстовый лог в той же папке.

| Программа | Сколько идёт | Подробно |
|---|---|---|
| GEBENCH | ~2,5 мин основная таблица, ~1 мин модель стоимостей, ~10 с проверка измерителя загрузки | [gebench/README.md](gebench/README.md) |
| MSBENCH | ~2 мин на прогон; первый прогон ещё создаёт файл на 32 МиБ и 384 мелких, удалить — два раза TRIANGLE | [msbench/README.ru.md](msbench/README.ru.md) |
| MEMBENCH | 2–4 мин | [membench/README.ru.md](membench/README.ru.md) |
| GESAMPV | ~15 с | [gesampv/README.ru.md](gesampv/README.ru.md) |
| MEBENCH | ~1 мин на частоту; часть с Media Engine работает, только если рядом с EBOOT лежит пустой `me_on.txt`; после прогона выключите PSP полностью; заряд батареи держите выше 50% | [mebench/README.md](mebench/README.md) |
| POWERBENCH | ~13 мин на частоту (четыре фазы по 180 с); для 15-минутного стресс-прогона держите при запуске TRIANGLE | [powerbench/README.md](powerbench/README.md) |
| MEMMAP | ~15 с, затем страницы результатов; тесты сна и диалогов на странице 8 делаются вручную | [memmap/README.md](memmap/README.md) |
| CMPBENCH | ~6 мин (первый прогон ещё пишет 5 МБ в `data/`; удалить — два раза TRIANGLE); строки Media Engine и распаковщиков прошивки — только с пустыми `me_on.txt` / `sys_on.txt` рядом с EBOOT; батарея выше 40% или зарядка | [cmpbench/README.ru.md](cmpbench/README.ru.md) |

**Сборка из исходников:** установите [pspdev](https://github.com/pspdev/pspdev) и выполните `make` в папке бенчмарка.
Для CMPBENCH ещё нужны исходники zstd 1.5.7 (`ZSTD_SRC=... cmpbench/tools/build_zstd.sh`).
`./build_release.sh 1.4` собирает все восемь программ и упаковывает архив релиза; `./build_release.sh 1.4 dist/PSPBench-1.3.zip`
берёт шесть программ из архива 1.3 без изменений и собирает только MEMMAP.

## Как мы мерили

- Засчитываются только цифры с настоящей PSP. Эмулятор используется только для проверки, что программа запускается.
- Тесты графики один раз записывают команды отрисовки и замеряют время до сигнала графического чипа «закончил».
  Проверка покрытия читает кадр обратно, чтобы убедиться, что треугольники действительно нарисованы.
- Каждый тест повторяется несколько раз; в таблицах лучший результат и медиана.
- Реальная частота CPU проверяется фиксированным циклом: при разгоне через ARK функции чтения частоты врут.
- Шесть программ работают только в пользовательском режиме. MEBENCH забирает Media Engine через kubridge из ARK;
  CMPBENCH делает то же записями первой фазы MEBENCH и вызывает через ARK два распаковщика прошивки — только если рядом
  лежат его файлы-флаги. Оба пишут только в регистры, перечисленные в их README, и никогда не трогают flash, NAND,
  IdStorage и syscon.
- Тестовая консоль:
  - PSP-3008, плата TA-095v2, прошивка 6.61 с ARK.
  - PSP-1000, плата TA-081v2, прошивка 6.61 с ARK-5 (GEBENCH, MEMBENCH, MEMMAP, MSBENCH, MEBENCH, CMPBENCH; [отчёт §10](docs/REPORT.ru.md#10-psp-1000-против-psp-3008-m)).
  - Карта памяти: KIOXIA microSDXC 64 ГБ (UHS-I U1) в адаптере microSD → Memory Stick PRO Duo.

## Связанные проекты

- [SandstonePSPTools](https://github.com/SandstoneDev/SandstonePSPTools) — ловушка крашей и профайлер кадра для PSP-хоумбрю.
  Измеритель загрузки графического чипа из GEBENCH сейчас добавляется в его профайлер, а библиотека `pspmem` из MEMMAP —
  в его инструменты для памяти.
- [psp-developer](https://github.com/SandstoneDev/psp-developer) — практические заметки по разработке под PSP.

## Лицензия

MIT, см. [LICENSE](LICENSE). Проект не связан с Sony Interactive Entertainment.
