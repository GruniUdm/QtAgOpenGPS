# Карта урожайности в GeoPackage — план переработки

Дата: 2026-12-10
Связанные документы: `geopackage_migration_plan.md`, `field_jobs_gpkg_layout_plan.md`.
Статус: реализовано (2026-12-10), кроме единого слоя с live-перекраской.

## Состояние реализации

Сделано:

- схема v3, миграция `yield_samples`/`yield_strips` → `patches`, удаление таблиц;
- `PatchRec` с yield-полями, `appendPatches`/`loadPatches`;
- `PatchChunk` с временами, задержанная запись покрытия
  (`takeReadyCoveragePatches`);
- `processCount` → `YieldWindow`, `buildYieldPatches` с интерполяцией границ;
- `loadYieldDataFromStore`, итоги и `getYieldPolygonsGeo` из патчей;
- экспорт/импорт серверного JSON: trailing attrs в секциях, старый `yieldData`
  конвертируется в патчи;
- импорт `YieldData.txt` → патчи (`yield_source=2`);
- тесты `tests/fieldstore_test.cpp` обновлены, сборка и тест проходят.

Отклонение от исходного плана: отдельный слой `Yield` пока не удалён — он
служит overlay поверх покрытия и строится из `m_patches`. Покрытие при этом
красится цветами секций (`sectionColor`), так что выключение yield показывает
обычную карту секций. Единый слой с `updateTriangleColors` и перекраской без
перезагрузки — следующий шаг.

## Цель

Хранить карту урожайности не в отдельных таблицах `yield_samples`/`yield_strips`,
а в атрибутах полигонов покрытия секций (`patches`). Одна карта — один набор
полигонов; цвет выбирается при отрисовке: урожайность, если мониторинг включён,
иначе — цвет обычных секций из настроек.

## Принятые решения

1. **Нарезка патчей по окну измерения.** Один ряд `patches` = одна секция/зона
   в пределах одного окна измерения урожайности. Скалярных полей достаточно,
   BLOB-профили по сегментам не нужны.
2. **Таблицы `yield_samples` и `yield_strips` удалить.** Старые данные
   best-effort сконвертировать в `patches`, затем `DROP TABLE`.
3. **Обычные секции красятся цветом из настроек** (`color_secNN` /
   `display_colorSectionsDay`), а не сохранённым `patches.color`.
4. **Секции без данных урожайности при включённом мониторинге** красятся так же,
   как обычные секции — цветом из настроек.
5. **В `patches` хранить `color_index`**, остальные служебные поля секций
   (`strip_type`, `section_start`, `section_end`) не хранить.

## Задержка датчика

За задержку отвечает настройка **`yield_delayTime`** —
`SettingsManager::yield_delayTime()`:

- ключ QSettings: `yield/delayTime`, секунды, по умолчанию **8**
  (`classes/settingsmanager_implementations.cpp:412`);
- UI: `qml/config/ConfigYield.qml:230-233`;
- используется в расчёте `cutTime = now - delayTime*1000`
  (`backend/yield.cpp:434`).

Настройка глобальная, не привязана к культуре; изменение влияет только на новые
окна, уже записанные данные не пересчитываются.

## Схема GPKG (schema_version → 3)

Добавить в `patches` (`backend/fieldstore.cpp:499`):

```sql
ALTER TABLE patches ADD COLUMN pulse_count    INTEGER;
ALTER TABLE patches ADD COLUMN capture_ms     INTEGER;   -- конец окна среза (после задержки)
ALTER TABLE patches ADD COLUMN period_ms      REAL;
ALTER TABLE patches ADD COLUMN speed_kph      REAL;
ALTER TABLE patches ADD COLUMN yield_cen_ha   REAL;      -- NULL = нет данных
ALTER TABLE patches ADD COLUMN mass_kg        REAL;
ALTER TABLE patches ADD COLUMN area_m2        REAL;
ALTER TABLE patches ADD COLUMN crop_index     INTEGER;
ALTER TABLE patches ADD COLUMN color_index    INTEGER;   -- индекс triStrip[j] для secColors
ALTER TABLE patches ADD COLUMN yield_source   INTEGER DEFAULT 0; -- 0 нет, 1 датчик, 2 импорт
ALTER TABLE patches ADD COLUMN yield_delay_ms INTEGER;   -- с какой задержкой посчитано
ALTER TABLE patches ADD COLUMN moisture       REAL;      -- на будущее
CREATE INDEX idx_patches_window ON patches(job_id, capture_ms);
```

- `mass_kg` распределяется по патчам: `mass = yield_cen_ha * area_m2 / 100`,
  чтобы суммы не двоились (датчик даёт общую массу окна на все секции).
- `patches.color` остаётся для обратной совместимости/экспорта; для новых строк
  при отрисовке не используется. Для старых строк без `color_index` —
  fallback на `patches.color`.
- `color_index` — индекс `triStrip[j]`, по которому брался `secColors[j]`.
  В режиме обычных секций совпадает с индексом секции.

## Запись и нарезка по окну

- `CPatches` хранит время каждой пары left/right (параллельный массив к
  `triangleList`, например `patchTimeList` в `classes/cpatches.{h,cpp}`),
  заполняется в `AddMappingPoint`.
- Ввести буфер покрытия с временными метками (сечения: время, тип, индекс,
  start/end секции, left/right).
- При новом `pulseCount` (`Yield::processCount`):
  `cutEnd = now - yield_delayTime*1000`, `cutStart = cutEnd - periodMs`.
- Резать цепочку сечений ровно по `cutStart/cutEnd` (при необходимости
  интерполировать граничные сечения), формируя патч на каждую секцию/зону на
  окно. Атрибуты — из измерения: `pulse_count`, `capture_ms`, `period_ms`,
  `speed_kph`, `yield_cen_ha`, `mass_kg`, `area_m2`, `crop_index`,
  `yield_delay_ms`, `yield_source=1`, `color_index`.
- Разрывы `pulseCount`, скорость < `MIN_YIELD_SPEED_KPH` и смена набора
  секций рвут цепочку (как сейчас в `backend/yield.cpp`).
- Патчи без данных (мониторинг выключен, простой, пропуск пакета) пишутся с
  `yield_cen_ha=NULL` и `yield_source=0`.
- Запись в БД выполняется после получения отложенного измерения — окно уже
  известно. Автосейв/закрытие поля досылает незавершённые окна с `NULL`.
- Исправить автосейв: `formgps.cpp:386` сейчас всегда пишет `YieldData.txt`;
  для store-поля запись должна идти через новый путь патчей.

## Отрисовка

- Убрать отдельный слой `Yield` (`backend/yield.cpp:45-53`), `recalculateAll`,
  `m_records`.
- Карта — один слой покрытия из `patches`.
- Цвет одного патча:
  1. `yield_isOn()` и `yield_cen_ha != NULL` → `Yield::colorForYield()`.
  2. иначе, если `color_isMultiColorSections && tool_isSectionsNotZones` и
     `color_index` валиден (0..15) → `secColors[color_index]`.
  3. иначе → `display_colorSectionsDay()`.
  4. для старых строк без `color_index` — fallback на `patches.color`.
- Альфа день/ночь — как сейчас (152/76).
- Загрузка поля (`formgps_store.cpp:159-216`): строить треугольники сразу с
  вычисленным цветом, без отдельного yield-слоя.
- Переключение `yield_isOn` и изменение `yield/colorStops` — перекраска без
  перезагрузки БД.
- Живьём: при завершении окна (после задержки) перекрашивать треугольники
  соответствующего диапазона. Добавить в `LayersProperties`/`CoverageLayer` API
  вида `updateTriangleColors(layerId, firstTri, count, color)` и учитывать
  возвращаемые индексы при `addSectionVertices/addZoneVertices`.
- `YieldDock`/`getYieldPolygonsGeo()` читает патчи из памяти (yield-цвет или
  цвет секции); формат ответа QML не меняется.
- Итоги: `totalYield = sum(mass_kg)/100`, `totalAreaHa = sum(area_m2)/10000`.
  `appliedAreaHa/overlap` можно оставить на `AreaGrid`.

## Миграция и импорт

- `applyMigrations` (`backend/fieldstore.cpp:779`), версия 3:
  1. добавить колонки в `patches`;
  2. сконвертировать старые `yield_samples`/`yield_strips` в `patches`:
     группировать по `(strip_type, strip_index)`, идти по `capture_ms`,
     строить полосу между соседними сечениями (как в текущем
     `Yield::recalculateAll`), атрибуты брать из сэмпла; массу распределять
     пропорционально площади патча; `color_index` для `type=0` = индекс
     секции, для зон — NULL;
  3. удалить таблицы и их строки из `gpkg_contents`.
- Убрать `yield_samples`/`yield_strips` из `kSchema` для новых файлов,
  `kExtentTables`, `kGeomColumns`, `clearCoverage`, `rebuildGisViews`.
- Удалить `YieldRecordRec`/`YieldStripRec`, `appendYieldRecords`,
  `loadYieldRecords`, `saveYieldDataToStore`, `loadYieldDataFromStore`.
- Старый `YieldData.txt` оставить только для импорта:
  `legacyfieldimport.cpp:333` должен создавать патчи с yield-полями, а не
  `yield_samples`.
- Обновить `docs/yield_data_save.md` под новую схему.

## Изменяемые файлы

- `backend/fieldstore.{h,cpp}` — `PatchRec`, схема v3, append/load/update,
  миграция, удаление yield-таблиц.
- `backend/yield.{h,cpp}` — буфер сечений с временами, нарезка по окну, цвет,
  totals, удаление записей/слоя, `getYieldPolygonsGeo` из патчей.
- `classes/cpatches.{h,cpp}` — таймстемпы сечений, `color_index`.
- `formgps_position.cpp` — передача времени при `AddMappingPoint`, автосейв.
- `formgps_store.cpp` — загрузка/рендер патчей, сохранение, итоги.
- `formgps.cpp` — закрытие/автосейв.
- `scenegraph/layersproperties.{h,cpp}`, `scenegraph/layertypes.h` —
  перекраска треугольников.
- `qml/dock/YieldDock.qml`, `qml/yield/YieldData.qml` — источник данных без
  изменения API.
- `tests/fieldstore_test.cpp` — новые тесты.

## Тесты

- Миграция v3: старый gpkg с yield-таблицами → патчи с атрибутами, таблицы
  удалены.
- Round-trip новых полей `PatchRec`.
- Нарезка окна: синтетические сечения + задержка → корректные границы патчей
  и суммы.
- Выбор цвета: yield on/off, нет данных, multi-color/zones, день/ночь,
  fallback без `color_index`.
- Итоги и `getYieldPolygonsGeo`.
- Импорт legacy txt.

## Риски

- Отложенная запись покрытия: при краше теряется хвост длиной до
  `yield_delayTime` (по умолчанию 8 с, максимум 60 с).
- Миграция старых `yield_strips` → `patches` должна быть аккуратной, иначе
  старые карты урожайности пропадут.
- Изменение `yield_delayTime` влияет только на новые окна; старые данные уже
  посчитаны и сохранены.
