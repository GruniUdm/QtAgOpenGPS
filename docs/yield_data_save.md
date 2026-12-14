# Сохранение данных урожайности (Yield)

## Обзор

Данные урожайности формируются из PGN 243 (Yield Data In) от yield-модуля и
обрабатываются классом `Yield` (`backend/yield.cpp`). В store-режиме они
хранятся не в отдельном файле и не в отдельных таблицах, а в атрибутах
полигонов покрытия `patches` общего GeoPackage поля.

Для legacy-полей без GeoPackage (store недоступен) по-прежнему используется
`YieldData.txt`; этот формат оставлен только как fallback и для импорта старых
папок полей (`backend/legacyfieldimport.cpp`).

## Где хранятся данные

```
<Documents>/QtAgOpenGPS/fields.gpkg   (или путь, выбранный в настройках)
  patches(job_id, patch_index, geom, color, strip,
          pulse_count, capture_ms, period_ms, speed_kph,
          yield_cen_ha, mass_kg, area_m2, crop_index, color_index,
          yield_source, yield_delay_ms, moisture)
```

- Один ряд `patches` — одна секция или зона за одно окно измерения
  урожайности.
- `yield_cen_ha = NULL` означает «покрытие без данных урожайности»
  (`hasYield = false` в `PatchRec`). Геометрия и площадь у такого патча есть.
- `yield_source`: `0` — нет данных, `1` — датчик, `2` — импорт из старого
  текстового формата.
- `color_index`: `-2` — старая запись без индекса (fallback на `patches.color`),
  `-1` — зона, `>= 0` — индекс секции для `color_secNN`.
- Индекс `idx_patches_window(job_id, capture_ms)` ускоряет выборку окна.
- Таблицы `yield_samples` и `yield_strips` удалены; миграция схемы v3
  конвертирует их данные в `patches` и делает `DROP TABLE`.

## Задержка датчика и окно измерения

Зерно проходит от среза до датчика за `yield_delayTime` секунд (ключ
`yield/delayTime`, по умолчанию 8, максимум 60). Поэтому для пакета,
принятого в момент `T`:

```
captureMs  = T - yield_delayTime * 1000   // конец окна среза
cutStartMs = конец предыдущего окна        // если счётчики соседние
           = captureMs - periodMs          // иначе (номинальный период)
```

Счётчик модуля интегрирует время непрерывно, поэтому окно очередного счёта
должно начинаться ровно там, где закончилось предыдущее: время прихода
пакета PGN 223 (повторы по 250 мс, залипание GUI-потока, UDP-джиттер) не
имеет отношения к тому, сколько зерна прошло. Иначе между окнами остаётся
неучтённый промежуток, который на карте виден пустой полосой. Правило
вынесено в `backend/yieldwindow.h` (`yieldwindow::cutStartMs`), тест —
`tests/yieldwindow_test.cpp`:

- `pulseCount` вырос ровно на 1 и разрыв во времени не больше
  `3 × periodMs` — окно начинается в `captureMs` предыдущего окна
  (окна стыкуются без дырок и без перекрытий);
- `pulseCount` прыгнул больше чем на 1 (потеря счётов), машина стояла,
  пакетов не было дольше допуска или метки пришли не по порядку —
  окно остаётся номинальным `captureMs - periodMs`, а промежуток честно
  остаётся непокрытым.

`Yield::processCount` всегда записывает `YieldWindow` в кольцевой буфер
(до 4096 окон, ~2.3 ч):

- окно с валидными данными: `valid=true`, `yieldCenHa`, `massKg`, `areaM2`;
- окно без данных (старт, простой, скорость < 1 км/ч, пропуск пакета):
  `valid=false` — оно всё равно ограничивает патчи, чтобы покрытие не
  сливалось с соседним измерением.

Средняя скорость и площадь окна считаются по буферу геометрии 4 Гц
(`pushWindowSample` / `windowStateForCut`). Задержка влияет только на новые
окна; уже записанные значения не пересчитываются.

## Нарезка покрытия на патчи

`CPatches::AddMappingPoint` добавляет к каждой паре left/right точку времени
(`patchTimeList`). При завершении прохода (`TurnMappingOff`) или при
переполнении (более 61 треугольника) накопленные треугольники вместе с
временами, типом и индексом секции складываются в `PatchChunk`.

`FormGPS::takeReadyCoveragePatches(force)`:

1. забирает `pendingCoverageChunks` и `tool.patchSaveList` под мьютексом;
2. оставляет неготовые чанки, если их последняя точка новее
   `now - yield_delayTime*1000 - 5000` (запас 5 с на дрожание буфера);
3. передаёт готовые чанки в `Yield::buildYieldPatches`.

`buildYieldPatches` для каждого чанка:

- находит окна измерения по времени каждой пары точек;
- интерполирует left/right на границах окон;
- режет цепочку на подынтервалы и сливает соседние подынтервалы одного окна
  в один патч;
- пишет атрибуты окна; `mass_kg = yield_cen_ha * area_m2 / 100` (масса окна
  распределяется по площади, чтобы не двоилась на нескольких секциях);
- при отсутствии окна пишет патч с `yield_cen_ha = NULL`, `yield_source = 0`.

Границы цепочек рвутся при разрыве `pulseCount` (> 2), скорости ниже
`MIN_YIELD_SPEED_KPH` и смене набора секций.

## Запись в GeoPackage

- **Автосохранение поля**: `formgps_position.cpp` вызывает
  `takeReadyCoveragePatches(false)` и пишет полученные `PatchRec` в
  `patches` через `FieldStore::appendPatches` в фоновом потоке.
- **Закрытие поля / выход**: `FormGPS::FileSaveSections` для store-поля
  вызывает `storeSaveSections` → `takeReadyCoveragePatches(true)`; флаг
  `force` дописывает и самые новые чанки (их окна получат `NULL`, если
  измерение ещё не пришло).
- Запись выполняется после получения отложенного измерения; при аварийном
  завершении теряется только хвост длиной до `yield_delayTime` (максимум 60 с).
- В store-режиме `Yield::m_records` не пополняется — источник истины это
  `patches`.

## Загрузка при открытии поля

`formgps_store.cpp` после открытия job вызывает
`Yield::loadYieldDataFromStore(jobId)`:

- читает патчи через `FieldStore::loadPatches`;
- в `m_patches` оставляет только патчи с `hasYield`;
- считает итоги: `totalYield = sum(mass_kg) / 100`,
  `totalAreaHa = sum(area_m2) / 10000`;
- `recalculateAll` строит из `m_patches` треугольники отдельного yield-слоя
  и наполняет `AreaGrid` (один проход на `capture_ms`).

Для legacy-поля без store вызывается `Yield::loadYieldData(fieldDir)` и
читается `YieldData.txt` (старый формат, см. ниже).

## Отрисовка

Одна и та же геометрия используется двумя путями:

- **Слой покрытия (секции)** — цвет патча вычисляет `Yield::sectionColor` /
  `Yield::patchColor`: при `color_isMultiColorSections && tool_isSectionsNotZones`
  берётся `color_secNN` по `color_index`, иначе — `display_colorSectionsDay`;
  для старых строк без `color_index` — сохранённый `patches.color`.
- **Слой Yield (overlay)** — сейчас сохранён для отображения урожайности:
  `recalculateAll` строит его из `m_patches` цветом `colorForYield`; при
  выключенном мониторинге слой скрывается, и видны цвета секций.

`Yield::getYieldPolygonsGeo()` в store-режиме возвращает полигоны из
`m_patches` (только `hasYield`), формат для QML не изменился. Единый слой с
перекраской диапазонов треугольников при переключении yield/colorStops —
следующий шаг (см. `claudedocs/yield_map_gpkg_plan.md`).

## Итоги и формулы

- `patchVolumeL = lowTimeSec * sensorFactor`
- `patchMassKg = patchVolumeL * testWeight / 1000`
- `massFlowKgS = patchMassKg / periodSec`
- `yieldCenHa = patchMassKg / patchAreaM2 * 100`
- `totalYield` (ц) = `sum(mass_kg) / 100`
- `totalAreaHa` = `sum(area_m2) / 10000`
- Запись не создаётся при средней скорости окна среза < 1 км/ч.

## Legacy-формат YieldData.txt

Используется только если GeoPackage/store недоступен, а также при импорте
старых папок полей.

```
<Documents>/QtAgOpenGPS/Fields/<fieldDir>/YieldData.txt
$YieldData
<N>
pulseCount,periodMs,lowTimeMs,speedKph,captureMs,yieldCenHa,patchAreaM2,cmdCount
type,index,startSection,endSection,lx,ly,lz,rx,ry,rz,color
...
```

При импорте `parseYieldTxt` конвертирует записи и команды в `PatchRec`:
соседние сечения одной секции/зоны образуют квадраты, масса окна
распределяется по их площади, `yield_source = 2`, `color_index` берётся из
команды. Импортированные yield-патчи предпочитаются покрытию из
`Sections.txt`.

## Связанные настройки

| Ключ QSettings | Описание |
|----------------|----------|
| `yield/isOn` | Включение отображения/записи урожайности |
| `yield/sensorFactor` | Л/с контакта датчика → объём патча |
| `yield/grainTestWeight` | Насыпная масса, кг/м³ |
| `yield/delayTime` | Задержка от среза до датчика, с (по умолчанию 8) |
| `yield/binCapacity` | Ёмкость бункера, л (калибровка) |
| `yield/colorStops` | Цветовая шкала карты |
| `color/isMultiColorSections` | Красить секции по `color_secNN` |
| `tool/isSectionsNotZones` | Режим отдельных секций, а не зон |

## Диагностика

Все события (вкл/выкл yield, калибровка, пропуски счётчиков, сохранения и
загрузки) дополнительно пишутся в `YieldDiagnostics.txt` в папке Documents:
```
<Documents>/QtAgOpenGPS/YieldDiagnostics.txt
```
