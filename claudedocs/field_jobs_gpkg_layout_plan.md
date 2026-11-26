# Тип задания при создании поля + структура gpkg для QGIS — план

Дата: 2026-11-26
Связанные планы: `geopackage_migration_plan.md`, `jobs_per_field_plan.md`.

## Статус: 🚧 В РАБОТЕ

- Этап 1 (тип/название/комментарий задания при создании поля) — ✅ **готово**
  (2026-11-26): общий компонент `qml/components/JobFields.qml`; `fieldNew*`
  принимают workType/taskName/notes; `storeCreateField` переносит их в первое
  задание; `FieldStore::uniqueTaskName` (`_2`, `_3`…) и `distinctWorkTypes`;
  `aog.fieldWorkTypeSuggestions()`. Проверено: юнит-тесты (2/2 passed),
  offscreen-прогон с временным хуком (поле+задание с типом/названием/
  комментарием; дубль имени → `_2`; кастомный тип попадает в подсказки),
  QML без предупреждений.
- Этап 2 (схема gpkg) — ✅ **готово** (2026-11-26): корректный WKT EPSG:4326
  (+ миграция `schema_version=1`), `gpkg_contents.last_change` при каждой
  записи, реальные экстенты полным сканом при миграции и при штатном
  закрытии. Проверено на копии реального файла (163 МБ): WKT парсится GDAL,
  экстенты у всех 12 гео-слоёв.
- Этап 3 (мультиполигон покрытия) — ✅ **готово**: `gpkg::MultiPolygon`,
  таблица `coverage` (1 строка = 1 задание), растворение полос Clipper2 при
  закрытии задания и очистке, догрузка для старых завершённых заданий при
  старте. Замер: 3000 полос → 48 мс; реальное задание (2934 патча) — 5 строк
  покрытия на 5 заданий за 0.7 с.
- Этап 4 (слои QGIS) — ✅ **готово**: `<Поле> · <n> <layer>` и
  `<Поле> · 8 Job <task_name>`, VIEW + регистрация в `gpkg_contents` /
  `gpkg_geometry_columns`, реестр `aog_gis_views`, перестройка при
  создании/удалении поля и задания, при закрытии задания и в фоне при
  старте. Проверено на копии реального файла: 243 слоя, все открываются в
  GDAL без ошибок, время перестройки ~0.6 с.
- Этап 5 (тесты) — ✅ 123 проверки, 2/2 passed; тесты на MultiPolygon,
  растворение (300 м² вместо 400), слои и экстенты.
- Осталось: `tools/gpkg_check.sh` (по желанию) и ручной осмотр в QGIS.

## Принятые решения

1. **При создании поля** — выбор типа задания, названия задания и комментария
   (во всех диалогах создания: New / From Existing / From KML / From Server).
2. **Мультиполигон покрытия** (`coverage`) строится **только при закрытии
   задания** (и при `clearCoverage` — очистка). Во время работы не пересчитывается.
3. **`.qgs`-проект не генерируем.** Структура в QGIS — через соглашение об
   именах слоёв (VIEW) внутри gpkg.

## Текущее состояние (аудит)

- Все пути создания поля (`field_new`, `field_new_from`, `field_new_from_KML`,
  `field_new_from_server`, `formgps_ui_field.cpp`) вызывают `storeCreateField()`
  (`formgps_store.cpp:345`), который безусловно создаёт задание
  `storeStartNewJob("", "", "")` → `task_name = YYYY-MM-DD_job`, `work_type = ''`.
- Список типов захардкожен в `qml/field/StartWorkSession.qml:224`.
- `createJob` при дубле `UNIQUE(field_id, task_name)` молча возвращает -1.

### Дефекты gpkg (проверено ogrinfo / GDAL 3.4)

1. WKT EPSG:4326 в `gpkg_spatial_ref_sys` синтаксически битый
   (`fieldstore.cpp:489-491`: лишняя `]` после SPHEROID) — GDAL:
   `buildCS: missing UNIT`. Маскируется `organization='EPSG'`.
2. `gpkg_contents`: экстенты всегда NULL, `last_change` не обновляется.
3. В GeoPackage нет папок; GDAL/QGIS показывают в списке и
   незарегистрированные таблицы — спрятать «сырые» таблицы нельзя.
4. Покрытие = тысячи strip-полигонов в `patches`, нет одного мультиполигона
   на задание.
5. Кодек `gpkg` не умеет MultiPolygon (проверено: GDAL читает корректно
   закодированный MULTIPOLYGON без проблем).
6. Нет app-level версии схемы для миграций.

## Этап 1. Тип / название / комментарий задания при создании поля

### Backend
- `int storeCreateField(const QString &workType, const QString &taskName,
  const QString &notes)` — создаёт поле и первое задание с этими данными.
  Пустой `taskName` → `YYYY-MM-DD_<workType>` (или `_job`).
- Перегрузки Q_INVOKABLE с параметрами задания:
  `fieldNew(name, workType, taskName, notes)`,
  `fieldNewFrom(src, name, flags, workType, taskName, notes)`,
  `fieldNewFromKML(name, path, workType, taskName, notes)`,
  `fieldNewFromServer(name, json, workType, taskName, notes)`.
  Сигналы `FieldInterface::newField*` без параметров задания оставить
  (работают с дефолтом).
- `FieldStore::distinctWorkTypes()` + встроенный список (один массив в C++)
  → `FieldInterface.workTypeSuggestions`.
- Коллизия имени задания: автоматически суффикс `_2`, `_3`… вместо тихого -1
  (и в `storeStartNewJob` из StartWorkSession тоже).

### QML
- Новый компонент `qml/components/JobFields.qml`: Work type (editable ComboBox
  с `workTypeSuggestions`), Task name (автозаполнение от даты и типа, пока
  пользователь не правил вручную), Notes. Свойства `workType/taskName/notes`.
- Вставить в `FieldNew.qml`, `FieldFromExisting.qml`, `FieldFromKML.qml`,
  `FieldFromServer.qml`; заменить инлайн-форму в `StartWorkSession.qml`.
- Высоту диалогов увеличить под форму; экранная клавиатура —
  `KeyboardTextField`.

## Этап 2. Корректность схемы gpkg

- Исправить WKT EPSG:4326 (+ `AUTHORITY["EPSG","4326"]`), миграция:
  `UPDATE gpkg_spatial_ref_sys SET definition=? WHERE srs_id=4326`.
- `aog_meta['schema_version']` + последовательные миграции в `ensureSchema`.
  `PRAGMA user_version` остаётся 10300 (GeoPackage).
- `gpkg_contents`: обновлять `last_change` и экстенты (min/max x/y) для
  таблиц, в которые пишем (по границам — field-level; по coverage — job).

## Этап 3. Мультиполигон покрытия на задание

- Кодек: `gpkg::MultiPolygon = 6`, `encodeMultiPolygon`, поддержка в `decode`
  (каждый вложенный полигон — со своим byte order + type).
- Таблица:
  ```sql
  CREATE TABLE coverage (
    job_id INTEGER PRIMARY KEY REFERENCES jobs(id) ON DELETE CASCADE,
    field_id INTEGER NOT NULL REFERENCES fields(id) ON DELETE CASCADE,
    area_m2 REAL, patch_count INTEGER, updated_at TEXT, geom BLOB);
  ```
  Регистрация: `features`, `MULTIPOLYGON`, 4326.
- `FieldStore::rebuildCoverage(jobId)`: загрузить strips задания (локальные
  e/n), outline каждого → Clipper2 `Union` (NonZero, точность см) → WGS84 →
  MULTIPOLYGON с дырами; `area_m2` — площадь объединения.
- Вызов: в `storeCloseJob()` (на writer-потоке, чтобы не блокировать UI);
  `clearCoverage(jobId)` удаляет строку `coverage`.
- Миграция существующих данных: для заданий со статусом `done` без строки
  `coverage` — фоновая перестройка при старте (как legacy import).
- `patches` остаётся источником истины для загрузки покрытия в приложении.

## Этап 4. Слои для QGIS (VIEW по полям и заданиям)

Соглашение об именах — «папка» = префикс имени поля:
```
<Поле> · 1 Boundary                 POLYGON
<Поле> · 2 Headland                 POLYGON
<Поле> · 3 Tracks                   LINESTRING
<Поле> · 4 Flags                    POINT
<Поле> · 5 Tramlines                LINESTRING
<Поле> · 6 Job · <task_name>        MULTIPOLYGON  (coverage задания)
```
- `FieldStore::rebuildGisViews(fieldId)`: DROP старых view поля, CREATE новых
  (`SELECT id, geom, <атрибуты> FROM <table> WHERE field_id=…`), регистрация
  в `gpkg_contents` (identifier = имя слоя, description = тип) и
  `gpkg_geometry_columns`; удаление регистраций при сносе.
- Вызывается: создание/переименование/удаление поля, создание/удаление
  задания, закрытие задания, при открытии БД (полная синхронизация).
- Имена экранируются (`"…"`), коллизии → суффикс ` (#<id>)`.
  Проверено: кириллица, пробелы, `·` в именах слоёв GDAL/QGIS читают.
- Пустые слои (нет tramlines/flags) не создаём — меньше шума.
- В слое задания атрибуты: `task_name, work_type, notes, status,
  started_at, ended_at, area_m2`.

## Этап 5. Тесты и проверка

- `tests/fieldstore_test.cpp`: MultiPolygon round-trip; `rebuildCoverage`
  (две перекрывающиеся полосы → площадь объединения, а не сумма; clear →
  строки нет); SRS 4326 — корректный WKT; `rebuildGisViews` создаёт/сносит
  слои при create/delete поля и задания; экстенты не NULL;
  авто-суффикс имени задания; `distinctWorkTypes`.
- `tools/gpkg_check.sh`: `ogrinfo` по всем слоям, отсутствие ERROR/Warning,
  SRS = EPSG:4326.
- Ручная приёмка: создать поле с типом/названием/комментарием → проехать →
  закрыть задание → открыть `fields.gpkg` в QGIS 3.22: слои сгруппированы по
  имени поля, покрытие — один мультиполигон на задание.

## Порядок работ

1. Этап 1 — тип/название/комментарий при создании поля.
2. Этап 2 — SRS, schema_version, gpkg_contents.
3. Этап 3 — MultiPolygon + coverage при закрытии задания.
4. Этап 4 — VIEW-слои для QGIS.
5. Этап 5 — тесты, gpkg_check, прогон в QGIS.

## Вне масштаба

- Генерация `.qgs`/`.qgz`.
- Перестройка coverage во время работы.
- Геометрия для `elevation`/`yield_records` (возможный следующий шаг).
