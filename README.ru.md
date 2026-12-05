# PSPBench

[English](README.md) · **Русский**

Бенчмарки для Sony PSP, измеренные на настоящей консоли: как быстро рисует графический чип, как быстро
читается карта памяти и как быстро копируется память. Все цифры здесь получены на железе и подтверждены
скриншотами, снятыми прямо на PSP. Ни одна цифра не взята из эмулятора.

<table>
<tr>
<td align="center"><a href="gebench/"><img src="docs/images/gebench_icon.png" width="144" alt="GEBENCH"></a><br><b>GEBENCH</b><br>Графический чип (GE):<br>треугольники в секунду, цена функций</td>
<td align="center"><a href="msbench/"><img src="docs/images/msbench_icon.png" width="144" alt="MSBENCH"></a><br><b>MSBENCH</b><br>Карта памяти:<br>открытие, чтение, поиск, запись</td>
<td align="center"><a href="membench/"><img src="docs/images/membench_icon.png" width="144" alt="MEMBENCH"></a><br><b>MEMBENCH</b><br>Память:<br>способы копирования, конкуренция за шину</td>
<td align="center"><a href="gesampv/"><img src="docs/images/gesampv_icon.png" width="144" alt="GESAMPV"></a><br><b>GESAMPV</b><br>Проверка измерителя загрузки GE:<br>насколько занят графический чип</td>
</tr>
</table>

**Скачать:** [последний релиз](https://github.com/SandstoneDev/PSPBench/releases/latest).
Это один архив: распакуйте его в корень карты памяти, и все четыре программы появятся в XMB в разделе *Игра*.

## Главные результаты

Всё измерено на **PSP-3008** (плата TA-095v2, прошивка 6.61 с ARK), штатные 333/166 МГц, если не сказано иное.

| Что | Результат | Цифра Sony |
|---|---|---|
| Треугольников в секунду, только геометрия (все треугольники отсечены) | **34,3 млн/с** | «Geometry 35M polygons/sec» (Hot Chips 2004) |
| **Видимых** треугольников в секунду (по 2 пикселя, вершины в основной RAM) | **32,7 млн/с** | «T&L max 33M polygons/sec» (2003) |
| То же при разгоне CPU в ARK до 443 МГц (графический чип ускоряется в 1,37 раза) | **44,8 млн/с** | — |
| Тесселяция Bezier-поверхностей, 16×16 на патч | **55,7 тыс. патчей/с** (= 28,5 млн треугольников/с) | «58K patches/sec» (Hot Chips 2004) |
| Заливка пикселей сплошным цветом (треугольники по 512 пикселей) | **548 млн пикселей/с** (760 на 443) | «664M pixels/sec» (2003) |
| Время графического чипа на кадр как в GTA (30 тыс. треугольников, 40 текстур с mip-уровнями, перерисовка 2,5) | **3,7 мс** (2,7 мс на 443) | — |
| Последовательное чтение карты памяти | **16,2 МиБ/с** (18,6 на 443 = 99% предела шины Memory Stick PRO, 19,7 МБ/с) | — |
| Открытие любого файла на карте | **15–18 мс** | — |
| Самое быстрое копирование больших блоков | `sceDmacMemcpy`, 202–469 МБ/с в зависимости от направления | — |

## Скриншоты с PSP

Сняты самими программами на PSP-3008 (кнопка SELECT), а не камерой. Нажмите на картинку, чтобы открыть её в полном размере.

<table>
<tr><th></th><th>333 МГц (штатно)</th><th>ARK «443»</th></tr>
<tr><td><b>GEBENCH: основная таблица</b></td><td align="center"><a href="screenshots/gebench/psp3008_b7_main_table_333.png"><img src="screenshots/gebench/psp3008_b7_main_table_333.png" width="400" alt="GEBENCH: основная таблица 333"></a></td><td align="center"><a href="screenshots/gebench/psp3008_b6_main_table_443.png"><img src="screenshots/gebench/psp3008_b6_main_table_443.png" width="400" alt="GEBENCH: основная таблица 443"></a></td></tr>
<tr><td><b>GEBENCH: большие сцены</b></td><td align="center"><a href="screenshots/gebench/psp3008_b8_big_scenes_333.png"><img src="screenshots/gebench/psp3008_b8_big_scenes_333.png" width="400" alt="GEBENCH: большие сцены 333"></a></td><td align="center"><a href="screenshots/gebench/psp3008_b8_big_scenes_443.png"><img src="screenshots/gebench/psp3008_b8_big_scenes_443.png" width="400" alt="GEBENCH: большие сцены 443"></a></td></tr>
<tr><td><b>GEBENCH: геометрия портов, стр. 1</b></td><td align="center"><a href="screenshots/gebench/psp3008_b10_port_geometry_333_p1.png"><img src="screenshots/gebench/psp3008_b10_port_geometry_333_p1.png" width="400" alt="геометрия портов стр.1 333"></a></td><td align="center"><a href="screenshots/gebench/psp3008_b10_port_geometry_443_p1.png"><img src="screenshots/gebench/psp3008_b10_port_geometry_443_p1.png" width="400" alt="геометрия портов стр.1 443"></a></td></tr>
<tr><td><b>GEBENCH: геометрия портов, стр. 2</b></td><td align="center"><a href="screenshots/gebench/psp3008_b10_port_geometry_333_p2.png"><img src="screenshots/gebench/psp3008_b10_port_geometry_333_p2.png" width="400" alt="геометрия портов стр.2 333"></a></td><td align="center"><a href="screenshots/gebench/psp3008_b10_port_geometry_443_p2.png"><img src="screenshots/gebench/psp3008_b10_port_geometry_443_p2.png" width="400" alt="геометрия портов стр.2 443"></a></td></tr>
<tr><td><b>GEBENCH: форматы текстур</b></td><td align="center"><a href="screenshots/gebench/psp3008_b9_texture_formats_333.png"><img src="screenshots/gebench/psp3008_b9_texture_formats_333.png" width="400" alt="GEBENCH: форматы текстур 333"></a></td><td align="center"><a href="screenshots/gebench/psp3008_b9_texture_formats_443.png"><img src="screenshots/gebench/psp3008_b9_texture_formats_443.png" width="400" alt="GEBENCH: форматы текстур 443"></a></td></tr>
<tr><td><b>GEBENCH: модель стоимостей</b></td><td align="center"><a href="screenshots/gebench/psp3008_b7_ge_cost_model_333.png"><img src="screenshots/gebench/psp3008_b7_ge_cost_model_333.png" width="400" alt="GEBENCH: модель стоимостей 333"></a></td><td align="center"><a href="screenshots/gebench/psp3008_b6_ge_cost_model_443.png"><img src="screenshots/gebench/psp3008_b6_ge_cost_model_443.png" width="400" alt="GEBENCH: модель стоимостей 443"></a></td></tr>
<tr><td><b>GEBENCH: проверка измерителя</b></td><td align="center"><a href="screenshots/gebench/psp3008_b7_sampler_validation_333.png"><img src="screenshots/gebench/psp3008_b7_sampler_validation_333.png" width="400" alt="GEBENCH: проверка измерителя 333"></a></td><td align="center"><a href="screenshots/gebench/psp3008_b6_sampler_validation_443.png"><img src="screenshots/gebench/psp3008_b6_sampler_validation_443.png" width="400" alt="GEBENCH: проверка измерителя 443"></a></td></tr>
<tr><td><b>GESAMPV</b></td><td align="center"><a href="screenshots/gesampv/psp3008_gesampv_b2_333.png"><img src="screenshots/gesampv/psp3008_gesampv_b2_333.png" width="400" alt="GESAMPV 333"></a></td><td align="center">—</td></tr>
<tr><td><b>MSBENCH стр. 1</b></td><td align="center"><a href="screenshots/msbench/psp3008_msbench_b5_p1.png"><img src="screenshots/msbench/psp3008_msbench_b5_p1.png" width="400" alt="MSBENCH стр. 1 333"></a></td><td align="center"><a href="screenshots/msbench/psp3008_msbench_b5_443_p1.png"><img src="screenshots/msbench/psp3008_msbench_b5_443_p1.png" width="400" alt="MSBENCH стр. 1 443"></a></td></tr>
<tr><td><b>MSBENCH стр. 2</b></td><td align="center"><a href="screenshots/msbench/psp3008_msbench_b5_p2.png"><img src="screenshots/msbench/psp3008_msbench_b5_p2.png" width="400" alt="MSBENCH стр. 2 333"></a></td><td align="center"><a href="screenshots/msbench/psp3008_msbench_b5_443_p2.png"><img src="screenshots/msbench/psp3008_msbench_b5_443_p2.png" width="400" alt="MSBENCH стр. 2 443"></a></td></tr>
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

Сырые логи, ровно такими, какими их записала PSP, — в [results/](results/).

## Что из этого полезно разработчику

- **Вершины держите в основной RAM, а текстуры — в VRAM.** Когда вершины и текстуры лежат в *разных* видах памяти, отрисовка была на 58% быстрее худшего варианта.
  Вершины в VRAM выигрывают, только если текстуры лежат в RAM.
- **Никогда не рисуйте через индексы.** Чип не переиспользует вершины, а вершины по индексам выбирает в 4–6 раз медленнее: индексированный список треугольников оказался в 19 раз медленнее полос (1,7 против 32,7 млн треугольников/с, вершины в RAM). Переводите модели в полосы без индексов заранее.
- **Не считайте матрицы через gum на каждый объект.** `sceGumTranslate` + `sceGumRotateXYZ` стоят 18 мкс CPU на объект, а любой другой вызов `sceGu*` — 0,1–0,2 мкс. Загружайте свои матрицы или запекайте статичные объекты в пакеты и вызывайте через `sceGuCallList` (0,12 мкс на объект).
- **Для мелких 2D-прямоугольников берите `GU_SPRITES`** (частицы, буквы): на 8×8 в 2–3 раза быстрее треугольников, но на 64×64 на 20% медленнее.
- **Каждый байт вершины стоит скорости.** На одной и той же сцене:

  | размер вершины | млн треугольников/с |
  |---|---|
  | 6 байт | 22,7 |
  | 8 байт + текстура | 16,8 |
  | 10 байт | 15,7 |
  | 36 байт | 10,5 |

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
- **Mip-уровни отнимают 46% на крупных текстурах вблизи:** при нескольких привязанных уровнях каждому достаётся половина кеша текстур. Для близких объектов привязывайте один уровень или ставьте смещение LOD +0,5. Трилинейная фильтрация бесплатна.
- **Туман стоит ~40% на текстурированных поверхностях, упирающихся в заливку** (без текстуры бесплатен); прозрачность, z-тест, альфа-тест и стенсил бесплатны.
- **Всегда сбрасывайте кеш после смены текстуры.** Без TFLUSH рисуются тексели прежней текстуры (в нашей проверке неверным был каждый пиксель).
- **Открывайте как можно меньше файлов.** Один архив и один открытый дескриптор лучше россыпи мелких файлов.
  Читайте блоками по 64–256 КБ в буферы, выровненные по 64 байтам.
- **Асинхронное чтение перекрывается с работой, только если поднять его приоритет** выше рабочего потока.
- **Копирование:** до 16 КБ быстрее всего копирует VFPU, начиная с 64 КБ — `sceDmacMemcpy`.
  Никогда не читайте VRAM через некешированный указатель (35–45 МБ/с).
- **Если CPU обращается к VRAM, пока рисует графический чип, чип замедляется в 4–10 раз.**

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
   а функции чтения частоты при разгоне продолжают показывать 333. Реальную частоту меряйте циклом-таймером.
4. **Под ARK у программы, запущенной из XMB, нет текущей папки для ядра.**
   Относительные пути не открываются, ошибка `0x8002032C`. Первым делом вызовите `sceIoChdir` в папку вашего EBOOT.
5. **Эмулятор PPSSPP нельзя использовать для замеров.** Он выдавал ровно 16,48 млн/с в каждом тесте графики
   и молча пропускает плохие обращения к памяти, на которых настоящая PSP падает.

## Как запускать

1. Распакуйте архив релиза в корень карты памяти и запустите **GEBENCH**, **MSBENCH**, **MEMBENCH** или **GESAMPV** из XMB.
2. Дождитесь результатов, ничего не нажимая. Кнопки каждого бенчмарка подписаны на экране и описаны в его README.
3. На экране результатов нажмите **SELECT** — рядом с программой сохранится скриншот `shotNNN.bmp`.
   Результаты также дописываются в текстовый лог в той же папке.

| Программа | Сколько идёт | Подробно |
|---|---|---|
| GEBENCH | ~2,5 мин основная таблица, ~1 мин модель стоимостей, ~10 с проверка измерителя загрузки | [gebench/README.md](gebench/README.md) |
| MSBENCH | ~2 мин на прогон; первый прогон ещё создаёт файл на 32 МиБ и 384 мелких, удалить — два раза TRIANGLE | [msbench/README.ru.md](msbench/README.ru.md) |
| MEMBENCH | 2–4 мин | [membench/README.ru.md](membench/README.ru.md) |
| GESAMPV | ~15 с | [gesampv/README.ru.md](gesampv/README.ru.md) |

**Сборка из исходников:** установите [pspdev](https://github.com/pspdev/pspdev) и выполните `make` в папке бенчмарка.
`./build_release.sh 1.0` собирает все четыре программы и упаковывает архив релиза.

## Как мы мерили

- Засчитываются только цифры с настоящей PSP. Эмулятор используется только для проверки, что программа запускается.
- Тесты графики один раз записывают команды отрисовки и замеряют время до сигнала графического чипа «закончил».
  Проверка покрытия читает кадр обратно, чтобы убедиться, что треугольники действительно нарисованы.
- Каждый тест повторяется несколько раз; в таблицах лучший результат и медиана.
- Реальная частота CPU проверяется фиксированным циклом: при разгоне через ARK функции чтения частоты врут.
- Тестовая консоль:
  - PSP-3008, плата TA-095v2, прошивка 6.61 с ARK.
  - Карта памяти: KIOXIA microSDXC 64 ГБ (UHS-I U1) в адаптере microSD → Memory Stick PRO Duo.

## Связанные проекты

- [SandstonePSPTools](https://github.com/SandstoneDev/SandstonePSPTools) — ловушка крашей и профайлер кадра для PSP-хоумбрю.
  Измеритель загрузки графического чипа из GEBENCH сейчас добавляется в его профайлер.
- [psp-developer](https://github.com/SandstoneDev/psp-developer) — практические заметки по разработке под PSP.

## Лицензия

MIT, см. [LICENSE](LICENSE). Проект не связан с Sony Interactive Entertainment.
