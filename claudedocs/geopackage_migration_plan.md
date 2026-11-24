# Ускорение приложения: переход на единый GeoPackage — аудит и поэтапный план

Дата аудита: 2026-11-21

Цель: ускорить работу приложения (открытие списка полей, загрузка/сохранение
поля, автосейв во время движения, спутниковая подложка в дизайнерах) за счёт
замены легаси-текстовых файлов AOG на один общий GeoPackage (SQLite), включая
кэш спутниковых тайлов.

Принятые решения (согласовано с заказчиком):
1. **Один общий `.gpkg` на всё** — все поля и тайлы в одном файле.
2. **Легаси-формат AOG — только импорт.** Читаем старые папки с txt при
   миграции; обратно в txt не пишем. Обмен с AgShare/классическим AOG —
   через существующие JSON/KML экспорты.
3. **Полная спека GeoPackage** — служебные таблицы, WKB-геометрии, EPSG:4326.
   Поля должны открываться в QGIS и любом GIS-софте.
4. **Сначала этап 0** — быстрые победы без смены формата отдельным шагом.

## Статус выполнения

| Этап | Статус | Коммит |
|---|---|---|
| 0. Быстрые победы (0.1-0.7) | ✅ **Выполнено** (2026-11-21) | `96aa2f42` |
| 1. Хранилище GeoPackage (поля) | 🟩 **Готово** (слой данных, миграция, проводка, AgShare, бэкапы); остался ручной прогон с симулятором | — |
| 2. Тайлы в GeoPackage | 🟩 **Готово** — плагин `aog`, кэш в gpkg, импорт старого кэша | — |

Проверка этапа 0: сборка Qt 6.9.3 Debug — успешно (576/576 целей);
тест `coverageplanner` — Passed; smoke-запуск (offscreen) — QML грузится
без ошибок, приложение стабильно. Ручной прогон с симулятором и реальными
полями (замеры до/после) — ещё предстоит.

### Прогресс этапа 1 (2026-11-22)

Готово и покрыто юнит-тестами (`tests/fieldstore_test.cpp`, 66 проверок,
`ctest` — Passed):
- **3.1 Инфраструктура** ✅ — `Qt6::Sql` подключён (`CMakeLists.txt`),
  `backend/fieldstore.{h,cpp}`: единственный поток-писатель (очередь задач,
  транзакции), per-thread read-соединения, WAL/synchronous=NORMAL/
  foreign_keys/busy_timeout, `application_id=0x47504B47`, `user_version=10300`.
- **3.2 Служебные таблицы** ✅ — `gpkg_spatial_ref_sys` (−1/0/4326/3857),
  `gpkg_contents`, `gpkg_geometry_columns`, `gpkg_tile_matrix_set`,
  `gpkg_tile_matrix` (z0..22), `tiles`, `aog_meta`.
- **3.3 Feature-таблицы** ✅ — fields/boundaries/headlands/headlines/tracks/
  flags/tram/tram_lines/patches/contours/recpaths/yield_records/elevation,
  FK `ON DELETE CASCADE`, индексы по `field_id`.
- **Гео-кодек** ✅ — namespace `gpkg`: GPKG-binary+WKB (Point/LineString/
  Polygon), `GeoRef` local↔WGS84 (формулы CNMEA, round-trip < 1e-6 м).
  Границы — POLYGON + `npts` для round-trip без потерь; патчи — POLYGON-контур +
  lossless local-strip blob (без повторной триангуляции при загрузке).
- **Entity API** ✅ — save/load всех сущностей (replace в транзакции для
  редактируемых, append для покрытия/контура/yield/elevation).
- **3.5 Миграция** ✅ — `backend/legacyfieldimport.{h,cpp}`: парс всех txt
  форматов → store; `FormGPS::setupFieldStore()` открывает
  `<Documents>/QtAgOpenGPS/fields.gpkg` при старте и запускает фоновый
  `importAll`. **Проверено на реальных данных: 54 поля, 45 границ, 95 треков,
  55121 патч, 2902 контура, 20158 записей yield — без ошибок импорта.**
  txt-папки не тронуты.
- **3.4 Проводка** ✅ — `formgps_store.cpp`: `fileOpenFieldFromStore`
  (загрузка всех сущностей в живое состояние, повторение логики
  `FileOpenField`), `storeCreateField`, `storeSave*` для всех сущностей.
  `FileOpenField`/`FileSave*`/автосейв покрытия маршрутизируются на store
  при `m_storeFieldId > 0`; список полей — из store (+ легаси-фолбэк на
  время миграции); создание/удаление полей — в store. Настройки поля —
  store-профиль (`SettingsManager::setActiveStoreFieldProfile`, дебаунс
  пишет в gpkg). Yield — `loadYieldDataFromStore`/`saveYieldDataToStore`.
  **Проверено end-to-end на реальном поле: store-открытие даёт те же
  сущности, что и исходный txt (2 границы, 5 треков, 1 патч-полоса).**

- **3.6 AgShare** ✅ — `storeFieldFullJson` (экспорт store→JSON, та же схема,
  что `getFieldFullJson`) и `storeImportFieldFromJson` (импорт JSON→store);
  `getFieldFullJson`/`importFieldFromJson` маршрутизируются на store.
  **Проверено end-to-end: экспорт+импорт поля «Сосна ячмень» даёт точное
  совпадение (1 трек, 66 патчей, 4785 записей yield).**
- **3.7 Бэкапы** ✅ — `FieldStore::backupTo` (`VACUUM INTO`, консистентная
  копия) при штатном закрытии → `fields.backup.gpkg`; `integrityOk`
  (`PRAGMA quick_check`) при открытии существующей БД. Покрыто юнит-тестом.

Осталось по этапу 1:
- Ручной прогон с симулятором: полный цикл движения/автосейва/закрытия
  store-поля, сверка покрытия и площади до/после.

### Исправленные баги проводки (2026-11-23)

- **Краш при закрытии поля, импортированного с сервера** (`QList::operator[]
  index out of range`, `Yield::saveYieldDataToStore`): после `clearRecords()`
  `m_savedRecordCount = -1`, guard `size() <= savedCount` (0 <= -1) не
  срабатывал и цикл шёл с `i = -1` → `m_records[-1]`. Исправлено: guard
  `isEmpty()` + `start = qMax(0, m_savedRecordCount)`. Воспроизведено под gdb
  (импорт с сервера при открытом поле → закрытие), после фикса — чисто.
- **Затирание данных при импорте поверх открытого поля**:
  `storeImportFieldFromJson` выставлял `m_storeFieldId = id`, из-за чего
  `field_open()` сохранял живое состояние СТАРОГО поля в запись НОВОГО.
  Исправлено: импорт не трогает `m_storeFieldId` (его ставит `FileOpenField`
  при открытии). Проверено: данные открытого поля остаются целы.
- **Новые поля создавали пустые txt-папки в `Fields/`**: легаси `FileCreate*`
  и авто-KML при закрытии продолжали писать скелеты. Исправлено: `FileCreate*`
  no-op при открытом store; `field_new*` не вызывают txt-создание; авто-KML
  при закрытии только для легаси-полей; граница из KML/сервера сохраняется в
  store сразу (`storeSaveBoundary`); `deleteAppliedArea` чистит покрытие в
  store (`clearCoverage`). Проверено: `field_new` и `field_new_from_server`
  больше не создают папок, поля и граница сразу в gpkg.

---

## 1. Аудит текущего состояния

### 1.1. Хранение полей

Формат: легаси AOG, папка на поле. Корень захардкожен (~30 повторений):
`QStandardPaths::DocumentsLocation + "/QtAgOpenGPS/Fields/"` (desktop),
`/storage/emulated/0/Documents/<app>/Fields/` (Android, `formgps.h:149`).
Хелпер `fieldDirPath()` — `formgps_ui_field.cpp:735-744`; дублируется в
`backend/yield.cpp:627-633,683-689` и
`backend/recordedpathinterface.cpp:162-168,272-277,349-359`.
`QSettings`-ключ `f/currentDir` хранит только имя последнего поля.
**SQLite/QSqlDatabase в проекте нет нигде**, модуль Qt Sql не подключён.

Весь I/O сосредоточен в `FormGPS` (`formgps_saveopen.cpp`, 2798 строк);
модельные классы (`cboundary`, `cpatches`, `ctram`, `ctrack`, `ccontour`) —
чисто in-memory, файлового I/O не содержат (кроме двух read-хелперов
`CBoundary`). Всё синхронное, кроме отложенного на 100 мс сейва настроек
транспортного средства.

Состав папки поля и функции записи/чтения (все в `formgps_saveopen.cpp`,
если не указано иное):

| Файл | Формат | Запись (режим) | Чтение |
|---|---|---|---|
| Field.txt | дата, `$FieldDir`, имя, `$Offsets`, Convergence, StartFix lat/lon, `$ActiveTrackIndex` | `FileCreateField` 1768-1845 (только создание) | `FileOpenField` 857-974; `FileFieldInfo` 762-840; `readFieldTxt` `formgps_ui_field.cpp:746-787` |
| Boundary.txt | `$Boundary`; на полигон: True/False driveThru, count, `e,n,heading` | `FileSaveBoundary` 2100-2157 (**полная перезапись**, RAM-буфер); `FileCreateBoundary` 1989 | `FileOpenField` 1396-1499; `CBoundary::getSavedFieldArea` `classes/cboundary.cpp:188-258` |
| Headland.txt | `$Headland`; count + `e,n,heading` | `FileSaveHeadland` 2239-2288 (полная) | `FileOpenField` 1500-1572 |
| HeadLines.txt | `$HeadLines`; имя, moveDistance, mode, a_point, count, pts | `FileSaveHeadLines` 54-127 (полная) | `FileLoadHeadLines` 129-226 |
| TrackLines.txt | `$TrackLines`; имя, heading, ptA, ptB, nudge, mode, visible, count, curve pts | `FileSaveTracks` 228-313 (полная; **заодно перезаписывает ABLines+CurveLines**, 309-310) | `FileLoadTracks` 315-452; легаси-фолбэк `FileLoadABLines` 685-760, `FileLoadCurveLines` 517-630 |
| ABLines.txt / CurveLines.txt | легаси-форматы | `FileSaveABLines` 632-683 / `FileSaveCurveLines` 454-515 (полные, при каждом сейве треков) | только импорт |
| Sections.txt (покрытие) | без заголовка; на патч: count вершин, `x,y,z`; vertex[0] = RGB-цвет | `FileSaveSections` 1912-1961 (**append-only**, RAM-буфер, одна запись, очистка `tool.patchSaveList`); `FileCreateSections` 1963 (truncate) | `FileOpenField` 998-1250 |
| Contour.txt | `$Contour`; на полосу: count + `e,n,heading` | `FileSaveContour` 2051-2098 (**append-only** из `contourSaveList`); `FileCreateContour` 2023 | `FileOpenField` 1256-1307 |
| Flags.txt | `$Flags`, count, `lat,lon,e,n,heading,color,id,notes` | `FileSaveFlags` 2562-2620 (**полная перезапись**) | `FileOpenField` 1309-1394 |
| Tram.txt | `$Tram`; outer count+pts, inner count+pts, lineCount, на линию count+pts (`e,n`) | `FileSaveTram` 2159-2237 (полная) | `FileOpenField` 1574-1677 (включая «лечение» легаси-формата) |
| RecPath.txt / *.rec | `$RecPath`, count, `e,n,heading,speed,True/False` | `FileSaveRecPath` 2328-2377 (полная), именованный вариант 2379-2427; `FileCreateRecPath` 2290 | `FileOpenField` 1679-1730; `FileLoadRecPath` 2429-2560; `RecordedPathInterface::pathOpen` копирует .rec→RecPath.txt (`backend/recordedpathinterface.cpp:153-266`) |
| Elevation.txt | заголовок как Field.txt + CSV-строки | `FileSaveElevation` 2661-2698 (**append** `sbGrid`); `FileCreateElevation` 1847 | только экспорт (`readElevation` `formgps_ui_field.cpp:1337`) |
| NMEA_log.txt | сырые предложения | `FileSaveNMEA` 2622-2659 (**append**) | — |
| YieldData.txt | `$YieldData`, count; записи по 8 полей + команды отрисовки по 11 | `Yield::saveYieldData` `backend/yield.cpp:620-673` (**полная перезапись**) | `loadYieldData` 675+; формат: `docs/yield_data_save.md` |
| BackPic.txt | гео-экстенты | писателя в репозитории нет | `FileOpenField` 1732-1757 |
| Field.kml | KML-экспорт | `ExportFieldAs_KML` 2700-2777 (при каждом закрытии поля) | — |
| `<field>_settings.json` (рядом с папкой) | полный дамп настроек | `SettingsManager::saveJson` `classes/settingsmanager.cpp:134-163` | `loadJson` 165-229; `field_load_json` `formgps_ui_field.cpp:626-647` |

### 1.2. Триггеры и частота сохранений

Во время движения (горячий путь):
- **Автосейв покрытия/контура ~каждые 31 с**: `minuteCounter++` раз в секунду
  в `tmrWatchdog_timeout` (`formgps.cpp:481`, таймер 250 мс, старт
  `formgps_ui.cpp:279-281`); при `minuteCounter > 30 && sentenceCounter < 20`
  → `FileSaveSections()` + `FileSaveContour()` + опц. `FileSaveElevation()`
  (`formgps_position.cpp:1437-1466`). **Выполняется синхронно на GUI-потоке**:
  хотя обёрнуто в `QtConcurrent::run` (1405), блок сейва находится внутри
  внутренней лямбды `QMetaObject::invokeMethod(..., Qt::QueuedConnection)`
  (1411-1484); вне потока только отрисовка back-buffer.
- **Флаги: полная перезапись Flags.txt на каждый флаг**, причём дважды:
  `FlagsInterface::flag` эмитит `saveFlags` (`backend/flagsinterface.cpp:177`),
  `flagAtLatLon` эмитит **ещё раз** (190); также `cancelCurrentFlag` 242,
  `clearFlags` 253; подключение `formgps_ui.cpp:274`.
- **Треки: тройная полная перезапись (TrackLines+ABLines+CurveLines) на
  каждое выделение/правление трека**: `CTrack::saveTracks` → `FileSaveTracks`
  (QueuedConnection, `formgps_ui.cpp:312`); эмитится из `CTrack::select`
  (`classes/ctrack.cpp:661`, там же комментарий «Do we really need to do this
  here?»), `delete_track` 1022 и 10 операций правки в
  `classes/ctrackdrawer.cpp` (413, 486, 596, 604, 629, 648, 707, 720, 733, 745).
- **Yield: полная перезапись каждые 30 с при dirty** (`formgps.cpp:368-377`,
  120×250 мс); записи приходят 4 Гц из PGN 243.
- **NMEA-лог: append каждые 3 с** (`formgps.cpp:467`); строки elevation
  буферизуются на каждый fix (`formgps_position.cpp:1334-1355`), сбрасываются
  вместе с 31-секундным автосейвом.
- **Настройки**: каждый из 385 сгенерированных сеттеров делает
  `m_qsettings->sync()` (перезапись INI) **и** перезапускает 500-мс дебаунс,
  перезаписывающий весь `<field>_settings.json`, пока поле открыто
  (`classes/settingsmanager_macros.h:44-58`, `settingsmanager.cpp:318-362`).

По действию пользователя: Boundary (`CBoundary::saveBoundaryRequested` →
`FileSaveBoundary`, DirectConnection, `formgps_ui.cpp:310`; эмит
`cboundary.cpp:308,380`), Tram (`FormTramLine::saveTram`,
`formgps_ui.cpp:251`), Headland/HeadLines (`formgps_ui.cpp:239-246,601-615`),
RecPath (`FormCoveragePath::saveRecPath`, `formgps_ui.cpp:257,441`).

При закрытии/смене/создании поля/выходе:
`FileSaveEverythingBeforeClosingField` (`formgps.cpp:752-832`): flush
mapping под write-lock → Boundary (полная) → Sections (append) → Contour
(append) → Tracks (полная ×3) → Flags (полная) → Yield (полная) → KML-экспорт
→ опц. сейв vehicle через 100 мс → `JobClose`. Вызывается из
`field_close/field_open/field_new/field_new_from*`
(`formgps_ui_field.cpp:113,127,142,175,434,504`) и синхронно при выходе
(`applicationClosingChanged`, `formgps.cpp:118-135`).
Нюансы: сейв Headland закомментирован (785); Tram/RecPath здесь не
сохраняются; `JobClose` даже **обрезает RecPath.txt** через
`FileCreateRecPath` (`formgps.cpp:548,703`).

### 1.3. Перечисление и открытие полей

- `FormGPS::field_update_list` (`formgps_ui_field.cpp:35-60`):
  **`QDirIterator` по `Fields/` с `Subdirectories`, фильтр `Field.txt`**;
  на каждое совпадение `FileFieldInfo` (`formgps_saveopen.cpp:762-840`)
  парсит Field.txt **и полностью парсит первый полигон Boundary.txt**
  (`getSavedFieldArea`) только ради площади. **Без кэша**, перескан на каждый
  QML `updateList`, после удаления (623) и JSON-импорта (2055). GUI-поток.
- `backend/fieldinterface.cpp` — тонкий QML-синглтон со списком полей
  (сигналы `formgps_ui.cpp:261-268`); `backend/fieldinfo.cpp` пустой
  (header-only gadget).
- `backend/layerservice.cpp` — чисто in-memory слои отрисовки; долговечность
  покрытия обеспечивается только Sections.txt; при загрузке полосы заново
  разворачиваются в треугольники (`formgps_saveopen.cpp:1184-1248`).
- `backend/serverimportservice.cpp` — HTTP/JSON (login/geozones/list/
  download/upload); локальная материализация через
  `FormGPS::importFieldFromJson` (`formgps_ui_field.cpp:1535-2058`),
  перезаписывающую все txt; `getFieldFullJson` (1394-1533) заново парсит все
  файлы (плюс отладочные дампы в `/tmp`).
- `FileOpenField` (`formgps_saveopen.cpp:842-1766`, flags=-1 = грузить всё,
  `formgps.h:450`): синхронно; `QReadWriteLock` (`formgps.h:295`) держится
  только на финальном присваивании после локального парса («Phase 1.3»).
  `caseInsensitiveFilename` (35-52) делает **листинг QDir на каждый доступ
  к файлу**.

### 1.4. Узкие места (что реально тормозит)

1. **Загрузка Sections.txt** (`formgps_saveopen.cpp:998-1250`): полный парс
   вечно растущего append-only файла на GUI-потоке, **O(n²)-детекция вееров
   на патч** (1061-1148), пересчёт площади, плюс дублирующее разворачивание
   полос в треугольники для LayerService.
2. **Список полей**: скан каталога + полный парс первого полигона на поле,
   без кэша, GUI-поток (`formgps_ui_field.cpp:49-57` +
   `cboundary.cpp:188-258`).
3. **Полные перезаписи на тривиальные события**: Flags.txt на каждый флаг
   (×2 через `flagAtLatLon`); 3 файла треков на каждое *выделение* трека;
   Boundary.txt на каждую правку границы; YieldData.txt каждые 30 с,
   растущий при 4 Гц; INI на каждый сеттер + дебаунс-перезапись всего JSON.
4. **31-секундный автосейв блокирует UI-поток** (queued invoke,
   `formgps_position.cpp:1411-1484`); RAM-буферизация («Phase 2.x»)
   уменьшила, но не убрала синхронный I/O.
5. **Нет атомарной записи** (нет `QSaveFile`; прямой `WriteOnly`-truncate) —
   краш посреди сейва портит файлы (в загрузчике Tram даже есть «лечение»
   последствий прошлого бага сейва, 1627-1634).
6. Перестроение геометрии при загрузке под write-lock: `BuildTurnLines`,
   `calculateMinMax` (1490-1498); KML-экспорт делает per-point конвертацию
   WGS84 при каждом закрытии (2779-2797).

### 1.5. Спутниковые тайлы

Все карты — штатный QtLocation `osm`-плагин, источник — Google-спутник
`http://mt1.google.com/vt/lyrs=s&x=%x&y=%y&z=%z` (plain HTTP сознательно:
Android APK без OpenSSL, комментарий `qml/dock/YieldDock.qml:149-150`).
ArcGIS-URL — только закомментированные альтернативы
(`qml/boundary/BoundaryOSM.qml:26-28`).

| Файл | Конфигурация плагина | Карта |
|---|---|---|
| `qml/boundary/BoundaryOSM.qml:20-32` | только `osm.mapping.host` | `Map` 179-186, `activeMapType: supportedMapTypes[last]` («Custom URL Map», mapId 8) |
| `qml/components/SatelliteUnderlay.qml:32-41` | только `osm.mapping.host` | `Map` 43-62; общая подложка дизайнеров |
| `qml/dock/YieldDock.qml:135-170` | полный конфиг: `providersrepository.disabled`, `osm.mapping.cache.directory`, `osm.mapping.custom.host`, `osm.useragent`, `prefetching_style: TwoNeighbourLayers`, copyrights | `YieldMap` 172-261, экземпляр 263-266 |

`SatelliteUnderlay` используется в: `qml/tracks/LineDrawer.qml:68`,
`qml/HeadlandDesigner.qml:69`, `qml/HeadAcheDesigner.qml:128`,
`qml/TramLineDesigner.qml:66`, `qml/CoveragePathDesigner.qml:73`.

Своего C++-кэша тайлов нет (ни `QNetworkDiskCache`, ни `cacheDirectory` в
коде приложения). Всё внутри osm-плагина (проверено по исходникам Qt 6.8.3
`~/Qt/6.8.3/Src/qtlocation`):
- `QGeoFileTileCacheOsm` — плоские файлы; `QNetworkDiskCache` только для
  метаданных провайдеров (`<cacheDir>/providers`).
- Каталог по умолчанию: `QStandardPaths::CacheLocation +
  "QtLocation/5.8/tiles/osm"` → на Linux
  `~/.cache/QtAgOpenGPS/QtAgOpenGPS/QtLocation/5.8/tiles/osm/`.
- Имена: `osm-<mapId>-<z>-<x>-<y>[-version].png`; Google custom map всегда
  **mapId 8** (`qgeotiledmappingmanagerengineosm.cpp:186-196`).
- Лимиты по умолчанию: **50 MiB диск, 3 MiB память, 6 MiB текстуры**
  (`qgeofiletilecache.cpp:93,100,107`), переопределяются через
  `osm.mapping.cache.disk.size` и т.п.
- BoundaryOSM и SatelliteUnderlay не задают `cache.directory` → общий
  дефолтный каталог и mapId 8, тайлы переживают сессии. **YieldDock —
  исключение**: свой каталог `<CacheLocation>/yield-map-sat`
  (`YieldDock.qml:61-68`, параметр 143-146) → дублирующие загрузки.
- Порядок поиска: память → offline dir → диск; отсутствует — сеть;
  офлайн без кэша = пустая карта. Встроенный механизм
  `osm.mapping.offline.directory` приложением **не используется**.
- BoundaryOSM/SatelliteUnderlay оставляют providers repository включённым →
  плагин резолвит метаданные провайдеров онлайн и может вычищать
  «устаревшие» тайлы (`clearObsoleteTiles`); YieldDock его отключает.

Прочее: превью-картинок полей (`BackImage`, `grabToImage`, `QImage::save`)
нет. Сборка: Qt6 ≥ 6.8, модули `CMakeLists.txt:96-111`, линковка 659-671
(Widgets, Gui, SerialPort, Quick, QuickWidgets, Network, Multimedia,
LinguistTools, Bluetooth, ShaderTools, Core, Positioning, PositioningQuick,
Location). **Qt Sql нет.** thirdparty: только clipper2 (576-580) и ffmpeg
(598). Приватные заголовки QtLocation (`qgeotiledmappingmanagerengine_p.h`,
`qgeofiletilecache_p.h`, `qabstractgeotilecache_p.h`, `qgeotilefetcher_p.h`)
присутствуют в установленных Qt 6.8.3 и 6.9.3 — свой плагин карт реализуем.

---

## 2. Этап 0 — быстрые победы (без смены формата) — ✅ ВЫПОЛНЕНО

Коммит `96aa2f42` «Performance: phase 0 of GeoPackage plan - faster field
saves and tile cache» (21 файл, +1111/−244). Не меняет формат данных,
снижает нагрузку на GUI-поток и диск. На этом очищенном коде строятся
этапы 1-2.

### 0.1. Кэш списка полей + фоновый скан — ✅
- Файлы: `formgps_ui_field.cpp:35-60` (`field_update_list`),
  `formgps_saveopen.cpp:762-840` (`FileFieldInfo`).
- Ввести кэш сводок полей (имя, площадь, дата, путь) в памяти `FormGPS`
  (или `FieldInterface`): заполняется один раз фоновым сканом
  (`QtConcurrent::run`), результат публикуется в модель через
  queued-сигнал. Инвалидация точечная: создание/удаление/импорт/
  переименование поля обновляет одну запись, а не пересканирует всё.
- Площадь считать один раз при импорте/создании и хранить в сводке
  (не парсить Boundary.txt при каждом показе списка).
- Критерий: повторный показ списка полей — без файловых операций;
  первый показ не блокирует UI.
- **Сделано:** `cachedFieldList` + `fieldListDirty`/`fieldListScanRunning`
  в `FormGPS`, скан в `QtConcurrent::run`, публикация queued-лямбдой;
  `invalidateFieldListCache()` вызывается при create/delete/import и в
  `FileSaveBoundary`/`FileCreateBoundary`; `FileFieldInfo(path, false)`
  без message box для фонового потока.

### 0.2. Флаги: убрать двойной сейв + дебаунс — ✅
- Файлы: `backend/flagsinterface.cpp:177,190,242,253`,
  `formgps_ui.cpp:274`, `formgps_saveopen.cpp:2562-2620`.
- Удалить повторный `emit saveFlags()` в `flagAtLatLon` (190) — `flag()`
  уже эмитит (177).
- В обработчике `FileSaveFlags` ввести дебаунс ~500 мс (`QTimer`
  single-shot restart): серия флагов подряд = одна запись. При закрытии
  поля/выходе — принудительный flush (таймер stop + немедленный сейв).
- Критерий: N флагов подряд → 1 перезапись Flags.txt вместо 2N.
- **Сделано:** повторный emit в `flagAtLatLon` удалён; `FileSaveFlags()`
  стал дебаунс-входом (`flagsSaveTimer`, 500 мс), реальная запись —
  `fileSaveFlagsNow()`; немедленный flush при закрытии поля
  (`FileSaveEverythingBeforeClosingField`) и создании (`field_new*`).

### 0.3. Треки: не сохранять при выделении — ✅
- Файлы: `classes/ctrack.cpp:661` (`select`), `classes/ctrackdrawer.cpp`
  (10 точек эмитa), `formgps_saveopen.cpp:228-313`.
- Убрать эмит `saveTracks` из `CTrack::select` (сохранение только при
  реальных правках/удалении). Проверить, что `ActiveTrackIndex` в Field.txt
  обновляется отдельным лёгким путём при закрытии поля (уже есть в
  `FileSaveEverythingBeforeClosingField`).
- Критерий: переключение треков не вызывает файловых записей.
- **Сделано:** эмит `saveTracks` из `CTrack::select` удалён. Проверено:
  `$ActiveTrackIndex` пишется только при создании/импорте поля,
  `FileSaveTracks` его не сохраняет — потери состояния нет.

### 0.4. Автосейв покрытия — реально в фон — ✅
- Файлы: `formgps_position.cpp:1437-1452`, `formgps_saveopen.cpp:1912-1961`
  (`FileSaveSections`), 2051-2098 (`FileSaveContour`), 2661-2698
  (`FileSaveElevation`); буферы `tool.patchSaveList`
  (`classes/cpatches.cpp:116,198-223`), `contourSaveList`
  (`classes/ccontour.cpp:657-676`), `sbGrid`.
- Вынести блок сейва из queued-лямбды GUI-потока: под мьютексом сделать
  swap буферов (`patchSaveList`, `contourSaveList`, `sbGrid`) в локальные
  копии, запись копий выполнять в `QtConcurrent::run` (или общем
  writer-потоке, который появится на этапе 1 — заложить интерфейс).
- Гонки: продюсер патчей — GPS-поток; swap только под мьютексом, запись
  копии без блокировки продюсера.
- Критерий: 31-секундный автосейв не выполняет файловый I/O на GUI-потоке;
  при краше теряется не больше одного интервала (как сейчас).
- **Сделано:** общий `saveBuffersMutex` (в `FormGPS`, указатель продублирован
  в `CTool` для `ProcessLookAhead`); все продюсеры (GPS-поток:
  `AddSectionOrPathPoints`, `AddContourPoints`, `sbGrid.append`; GUI:
  `ProcessLookAhead`, close/deleteAppliedArea) под мьютексом. Запись
  вынесена в статические `writeSectionsBuffer/writeContourBuffer/
  writeElevationBuffer`, автосейв делает swap + `QtConcurrent::run`
  (`pendingFieldAutoSave`); `flushPendingFieldAutoSave()` перед
  синхронными сейвами при закрытии поля и `deleteAppliedArea`.

### 0.5. Атомарная запись — ✅
- Файл: `formgps_saveopen.cpp` — все полные перезаписи (Boundary, Headland,
  HeadLines, Tracks, Flags, Tram, RecPath, YieldData в `backend/yield.cpp`).
- Заменить `QFile(WriteOnly|Truncate)` на `QSaveFile` + `commit()`
  (атомарный rename). Append-only файлы (Sections, Contour, Elevation,
  NMEA) не трогаем — append атомарен на уровне одной write-операции.
- Критерий: краш посреди сейва не оставляет обрезанный файл.
- **Сделано:** `QSaveFile`+`commit()` во всех полных перезаписях
  `formgps_saveopen.cpp` (включая FileCreate*), в `Yield::saveYieldData`,
  `SettingsManager::saveJson` и во всех 12 файловых блоках
  `importFieldFromJson` (`formgps_ui_field.cpp`). Append-only файлы не
  тронуты.

### 0.6. Настройки: убрать sync() на каждый сеттер — ✅
- Файлы: `classes/settingsmanager_macros.h:44-58` (макрос
  `SETTINGS_PROPERTY_IMPL`), `classes/settingsmanager.cpp:318-362`.
- Убрать `m_qsettings->sync()` из макроса (QSettings и так сбрасывает
  отложенно); добавить принудительный `sync()` в существующий 500-мс
  дебаунс и при закрытии приложения/смене профиля.
- Убрать/понизить `qDebug() << "SettingsManager: save"` на каждый сеттер
  (385 сеттеров × логирование).
- Критерий: движение ползунков в настройках не вызывает перезапись INI на
  каждый тик; итоговые значения сохраняются (проверить после перезапуска).
- **Сделано:** в макросе `SETTINGS_PROPERTY_IMPL` `sync()` заменён на
  `scheduleIniSync()` (новый дебаунс-таймер `m_iniSyncTimer`, 2 с),
  per-setter `qDebug` убран; синхронно обновлены 10 ручных
  `QVector<int>`-сеттеров в `settingsmanager_implementations.cpp` и шаблон
  в `generate_settings.py`; принудительный `sync()` в JSON-дебаунсах и
  деструкторе.

### 0.7. Тайлы: единый кэш и увеличенные лимиты (QML) — ✅
- Файлы: `qml/boundary/BoundaryOSM.qml:20-32`,
  `qml/components/SatelliteUnderlay.qml:32-41`,
  `qml/dock/YieldDock.qml:135-170` (+ `mapCacheDir()` 61-68).
- Во всех трёх картах одинаковый набор параметров:
  - `osm.mapping.host` = Google satellite (как сейчас);
  - `osm.mapping.cache.directory` = единый каталог (например
    `<CacheLocation>/sat-tiles`, вынести в общий хелпер/синглтон);
  - `osm.mapping.providersrepository.disabled` = true;
  - `osm.mapping.cache.disk.size` = 512 (MiB), memory/texture — поднять
    до разумных (например 32/64 MiB);
  - `osm.useragent` — как в YieldDock.
- YieldDock перестаёт использовать отдельный `yield-map-sat` → дублей
  загрузок нет.
- Критерий: тайл, загруженный в BoundaryOSM, виден офлайн в
  HeadlandDesigner/TramLineDesigner/YieldDock без повторной загрузки.
- **Сделано:** новый общий компонент `qml/components/SatelliteMapPlugin.qml`
  (единый каталог `<CacheLocation>/sat-tiles`, providers repository
  отключён, диск 512 MiB / память 32 MiB / текстуры 64 MiB, host/useragent/
  prefetch/copyrights). Подключён в BoundaryOSM, SatelliteUnderlay и
  YieldDock; отдельный кэш `yield-map-sat` и `mapCacheDir()` удалены.

### Проверка этапа 0
- [x] Сборка Qt 6.9.3 Debug (`build/Desktop_Qt_6_9_3-Debug`) — 576/576 целей.
- [x] Тест `coverageplanner` (`AOG_BUILD_TESTS=ON`) — Passed.
- [x] Smoke-запуск offscreen — QML без ошибок, приложение стабильно.
- [ ] Ручной прогон: симулятор (`formgps_sim.cpp`) — 31-с автосейв не фризит UI
  (замер `QElapsedTimer` вокруг GUI-лямбды до/после); серия флагов; переключение
  треков; открытие списка из 50+ полей; офлайн-подложка в дизайнерах.

---

## 3. Этап 1 — хранилище GeoPackage (поля)

### 3.1. Инфраструктура
- `CMakeLists.txt`: добавить `Sql` в `find_package` (96-111) и
  `Qt6::Sql` в `target_link_libraries` (659-671). Драйвер QSQLITE входит в
  Qt (desktop и Android). Альтернатива при проблемах с драйвером на
  Android — вендорный sqlite3 в `thirdparty/` (решить по факту сборки).
- Файл БД: `<Documents>/QtAgOpenGPS/fields.gpkg` (рядом с существующей
  папкой `Fields/`, которая остаётся резервной копией легаси).
- Настройка соединения (writer и каждый reader):
  `PRAGMA journal_mode=WAL; PRAGMA synchronous=NORMAL;
  PRAGMA busy_timeout=5000; PRAGMA foreign_keys=ON;`
- `PRAGMA application_id=0x47504B47` («GPKG»), `user_version=10300`
  (GeoPackage 1.3). При открытии: проверка `application_id`,
  `PRAGMA integrity_check` (быстрый вариант — `quick_check`), при
  повреждении — предложение восстановиться из бэкапа (3.7).

### 3.2. Служебные таблицы спеки GeoPackage
- `gpkg_spatial_ref_sys`: обязательные записи srs_id −1 (undefined
  Cartesian), 0 (undefined geographic), 4326 (WGS84).
- `gpkg_contents`: регистрация всех feature-таблиц (`data_type='features'`,
  identifier, srs_id=4326, min_x/min_y/max_x/max_y) и таблицы `tiles`
  (`data_type='tiles'`, srs_id=3857) на этапе 2; `fields` можно
  зарегистрировать и как features (POINT-origin), и как attributes.
- `gpkg_geometry_columns`: table_name, column_name='geom',
  geometry_type_name, srs_id=4326, z=0, m=0.
- Геометрия — GPKG Binary: заголовок (magic «GP», version 0, flags,
  srs_id, envelope) + WKB. Реализовать хелперы
  `gpkgEncode(geom, srs)/gpkgDecode(blob)` в store (без GDAL).
- R-tree индексы (`rtree_<table>_geom` + `gpkg_extensions`) — опционально,
  если появятся viewport-запросы; для полей масштаба одного хозяйства
  достаточно обычных индексов по `field_id`.

### 3.3. Feature-таблицы (все: `id INTEGER PRIMARY KEY AUTOINCREMENT`, `field_id` FK → fields.id, `geom` BLOB где указано)

Геометрии храним в **EPSG:4326** (конвертация через `CNMEA`
ConvertLocalToWGS84/ConvertWGS84ToLocal). Origin поля (latStart/lonStart),
convergence и offsets хранятся в `fields` — локальные e/n восстанавливаются
точно; заголовки вершин (heading), которых нет в WKB, сохраняются в
атрибуте `headings` (JSON-массив) там, где они используются (boundary,
headland, contour, recpath).

| Таблица | Геометрия | Атрибуты | Заменяет |
|---|---|---|---|
| `fields` | POINT (origin) | name UNIQUE, created/modified, origin_lat, origin_lon, convergence, offset_e, offset_n, start_fix_lat/lon, active_track_index, area, settings_json TEXT | Field.txt + `<field>_settings.json` |
| `boundaries` | POLYGON | sort_order, drive_thru BOOL, headings JSON | Boundary.txt |
| `headlands` | POLYGON | boundary_index, headings JSON | Headland.txt |
| `headlines` | LINESTRING | name, mode, move_distance, a_point_e/n | HeadLines.txt |
| `tracks` | LINESTRING | name, kind (AB/curve), heading, ptA/ptB, nudge, mode, visible, sort_order | TrackLines.txt (ABLines/CurveLines — только импорт) |
| `flags` | POINT | color, flag_id TEXT, notes, heading, sort_order | Flags.txt |
| `tram` | — | outer/inner geom (две POLYGON-строки kind='outer'/'inner' либо отдельные колонки) | Tram.txt (шапка) |
| `tram_lines` | LINESTRING | line_index | Tram.txt (линии) |
| `patches` | POLYGON | color (RGB из vertex[0]), patch_index | Sections.txt |
| `contours` | LINESTRING | strip_index, headings JSON | Contour.txt |
| `recpaths` | LINESTRING | name, speeds JSON, work_flags JSON | RecPath.txt / *.rec |
| `yield_records` | POINT | timestamp, value, width, секции и пр. (поля из `docs/yield_data_save.md`); команды отрисовки — JSON-атрибут или таблица `yield_draw` | YieldData.txt |
| `elevation` | — | CSV-строки sbGrid (или POINT + z) | Elevation.txt |

Индексы: `CREATE INDEX ... ON <table>(field_id)` для всех дочерних таблиц;
`fields(name)` UNIQUE.

**Патчи покрытия храним готовыми полигонами** (как рисуются), а не
полосами треугольников → при загрузке не нужна O(n²)-детекция вееров
(`formgps_saveopen.cpp:1061-1148`) и повторное разворачивание для
LayerService: SELECT полигонов → сразу в слой. Это главный выигрыш времени
открытия больших полей.

### 3.4. Архитектура FieldStore
- Новый класс `backend/fieldstore.{h,cpp}` (QObject):
  - **Единственный поток-писатель** (QThread + очередь задач-лямбд,
    одна QSqlDatabase-соединение). Все записи — батчами в транзакциях
    (`BEGIN IMMEDIATE ... COMMIT`). Публичные методы потокобезопасны
    (постановка задачи в очередь), возвращают `QFuture`/сигналы.
  - **Чтения** — отдельные соединения per-thread (WAL допускает
    конкурентных читателей). API загрузки поля возвращает структуру
    `FieldData` (все сущности), парс/конвертация вне GUI-потока;
    публикация в модель — queued-сигналом.
  - Дебаунс/батчинг частых событий (флаги, yield) — на стороне store.
- `FileSave*`/`FileOpen*`/`FileCreate*` в `formgps_saveopen.cpp` становятся
  тонкими обёртками над store (сохраняем имена и сигнатуры, чтобы не
  править ~30 call sites разом). Внутри — маппинг:
  - `FileSaveBoundary` → upsert boundaries поля (транзакция: delete+insert
    или diff по sort_order);
  - `FileSaveSections` → INSERT новых патчей из swap-буфера (инкремент,
    без перезаписи существующих);
  - `FileSaveContour` → INSERT новых полос;
  - `FileSaveFlags` → upsert flags (delete+insert в транзакции, дебаунс);
  - `FileSaveTracks` → upsert tracks (одна таблица вместо трёх файлов);
  - `FileSaveHeadland/HeadLines/Tram/RecPath/Elevation` → upsert
    соответствующих таблиц;
  - `Yield::saveYieldData` (`backend/yield.cpp:620-673`) → INSERT новых
    записей (инкремент вместо полной перезаписи);
  - `FileOpenField` → загрузка FieldData из store;
  - `FileCreateField`/`field_new*` → INSERT fields + пустые дочерние;
  - `FileFieldInfo`/`field_update_list` → SELECT сводки (площадь хранится
    в fields.area, пересчитывается при сейве границы).
- `FileSaveEverythingBeforeClosingField` (`formgps.cpp:752-832`) →
  flush очереди писателя + финальная транзакция; KML-экспорт оставляем
  (читает из памяти). Заодно исправить: сейв Headland сейчас
  закомментирован (785) — включить; RecPath не должен обрезаться
  (`JobClose`, `formgps.cpp:548,703`) — сохранение именованных recpaths
  в таблицу вместо truncate.
- Настройки поля: `settings_json` в `fields` заменяет
  `<field>_settings.json`; `SettingsManager::saveJson/loadJson`
  (`classes/settingsmanager.cpp:134-229`) получают backend «строка в БД»
  вместо файла. Глобальный INI остаётся как есть (после правки 0.6).

### 3.5. Миграция легаси-полей (только импорт)
- При первом старте после обновления: фоновая задача импорта — обход
  `Fields/*/Field.txt`, на каждое поле транзакция: парс существующими
  функциями (переиспользовать логику `FileOpenField`, но без присвоения
  в рабочее состояние) → INSERT в gpkg. Прогресс в QML (N из M).
- Идемпотентность: поле с таким name уже в gpkg → пропуск (или сравнение
  mtime, решить при реализации; базово — пропуск).
- txt-папки **не удаляем и не меняем** — резервная копия; приложению
  больше не нужны. Повторный скан легаси не выполняется (флаг миграции
  в gpkg, таблица `meta` или `gpkg_metadata`).
- `f/currentDir` (имя последнего поля) → резолвится в fields.id.
- Новые поля создаются сразу в gpkg; папки на диске больше не создаются.

### 3.6. AgShare / импорт-экспорт
- `backend/serverimportservice.cpp` + `FormGPS::importFieldFromJson`
  (`formgps_ui_field.cpp:1535-2058`): вместо записи txt — INSERT в gpkg
  (та же транзакция на поле).
- `getFieldFullJson` (`formgps_ui_field.cpp:1394-1533`): читает из gpkg
  (или из памяти открытого поля); формат JSON не меняется — upload на
  сервер совместим. Убрать отладочные дампы в `/tmp`.
- KML-экспорт (`ExportFieldAs_KML`, `formgps_saveopen.cpp:2700-2777`)
  сохраняется как есть (из памяти). Экспорт в txt не делаем (решение 2).

### 3.7. Надёжность единого файла
- Все записи — транзакции; WAL + synchronous=NORMAL (потеря при краше —
  максимум последние незакреплённые транзакции, как сейчас с 31-с
  автосейвом).
- **Автобэкап**: при штатном закрытии приложения — SQLite online backup
  API (`sqlite3_backup_init`) в `fields.backup.gpkg` (перезапись предыдущего).
  При `integrity_check`-ошибке на старте — предложение восстановиться из
  бэкапа. Стоимость бэкапа пропорциональна размеру; при больших тайлах
  (этап 2) рассмотреть бэкап только по требованию/раз в сутки.
- Очистка тайлов (этап 2) не должна трогать feature-таблицы; LRU-удаление
  только из `tiles`.

### 3.8. Критерии приёмки этапа 1
- Старое поле импортируется; площади, границы, треки, флаги, покрытие,
  tram, recpath, yield совпадают с легаси (сверка через KML/JSON-экспорт
  до и после, допуск суб-мм по геометрии).
- Открытие списка полей — один SELECT, без скана каталога.
- Открытие большого поля (тысячи патчей) — заметно быстрее парса
  Sections.txt (замер `QElapsedTimer`, цель ≥5× на тестовом поле).
- Поле открывается в QGIS: геометрии в WGS84, корректные полигоны/линии.
- Краш-тест (kill -9 посреди автосейва) → БД открывается, потеря ≤
  интервала автосейва.
- AgShare download/upload работает без изменений формата JSON.

---

## 4. Этап 2 — тайлы в том же GeoPackage — ✅ ВЫПОЛНЕНО (2026-11-24)

Реализация: `backend/aogtiles/` (статический плагин QtLocation `aog`,
отдельная static-библиотека с `QT_STATICPLUGIN`, чтобы не сломать загрузку
shared-плагина QSQLITE), `Q_IMPORT_PLUGIN(AogGeoPlugin)` в `main.cpp`.
- **4.1 Таблицы** ✅ — созданы ещё на этапе 1 (`tiles`, `gpkg_tile_matrix_set`,
  `gpkg_tile_matrix` z0..22, srs 3857). TMS-переворот `tile_row = 2^z−1−y`
  в `FieldStore::tileData/insertTile`.
- **4.2 Плагин** ✅ — `AogTileEngine` (один satellite mapType, tileSize 256,
  zoom 0..22), `AogTileFetcher` (сеть при промахе, Google URL), `AogTileCache`
  (наследник `QGeoFileTileCache`: memory/texture-кэш reuse, диск → gpkg).
  `FieldStore::tileData/insertTile/tilesSize/trimTiles` (FIFO-очистка).
- **4.3 Интеграция** ✅ — `SatelliteMapPlugin.qml` переключён на `name:"aog"`
  (все 3 карты: BoundaryOSM, SatelliteUnderlay дизайнеров, YieldDock).
  Импорт старого плоского кэша `FieldStore::importFlatTileCache` (разово,
  флаг `tiles_imported`): **278 тайлов (3.9 МБ, zoom 11-19) перенесены**.
  Очистка `trimTiles(512 MiB)` при старте.

Проверено end-to-end:
- плагин регистрируется (`QGeoServiceProvider("aog")` error=0);
- round-trip тайла insert→read, TMS корректен;
- offline-чтение `AogTileCache::get` → валидная текстура 256×256 из gpkg;
- **QML `Map` с плагином `aog` рендерится, скачивает тайлы из сети и пишет
  их в gpkg** (tilesSize вырос на ~113 КБ за 6 с).

### 4.1. Таблицы спеки
- `gpkg_tile_matrix_set`: table_name='tiles', srs_id=3857, границы
  Web Mercator (±20037508.342789244), min_x/max_x/min_y/max_y.
- `gpkg_tile_matrix`: строки на zoom 0..22, matrix_width/height=2^z,
  tile_width/height=256, pixel_x_size/pixel_y_size =
  40075016.685578488 / (256·2^z).
- `tiles`: `id INTEGER PRIMARY KEY AUTOINCREMENT, zoom_level INTEGER,
  tile_column INTEGER, tile_row INTEGER, tile_data BLOB,
  UNIQUE(zoom_level, tile_column, tile_row)`.
- **TMS-переворот**: GeoPackage tile_row считается снизу (TMS), Google/XYZ
  сверху: `tile_row = (2^z − 1) − y`. Учесть при чтении/записи/импорте.
- Регистрация `tiles` в `gpkg_contents` (data_type='tiles', srs_id=3857).

### 4.2. Свой плагин карт QtLocation «aog»
Штатный osm-плагин не умеет читать GeoPackage, поэтому:
- Новый QML-плагин геосервисов: класс `QGeoServiceProviderFactory`
  (Q_PLUGIN_METADATA, json-ключ «aog»), регистрируется в Qt через
  `QT_PLUGIN_METADATA`/статическую регистрацию (для Android —
  `Q_IMPORT_PLUGIN`).
- `AogTiledMappingManagerEngine : QGeoTiledMappingManagerEngine`
  (приватные заголовки QtLocation есть в 6.8.3/6.9.3; подключить
  `Qt6::LocationPrivate` в CMake): один mapType «Satellite», tileSize 256,
  zoom 0..22.
- `AogTileFetcher : QGeoTileFetcher`:
  1. запрос тайла → SELECT из `tiles` (через read-соединение store);
  2. промах → `QNetworkAccessManager` GET Google-URL (http, как сейчас);
  3. успешная загрузка → постановка INSERT в очередь писателя store
     (UPSERT по UNIQUE), тайл отдаётся карте.
- Кэш: `AogTileCache : QAbstractGeoTileCache` — memory LRU (текстуры/
  QImage) + БД как дисковый уровень; либо переиспользовать
  `QGeoFileTileCache` только как memory-уровень (решить при реализации;
  цель — один источник истины в gpkg).
- Офлайн: промах в БД + нет сети → пустой тайл (как сейчас), без
  обращений к providers repository (его просто нет в своём плагине).

### 4.3. Интеграция
- QML: заменить `Plugin { name: "osm" ... }` на `Plugin { name: "aog" }`
  в `BoundaryOSM.qml:20-32`, `SatelliteUnderlay.qml:32-41`,
  `YieldDock.qml:135-170`; параметры host/cache больше не нужны
  (источник и кэш зашиты в плагин, настройки — через SettingsManager).
- **Импорт существующего кэша**: при первом старте этапа 2 — фоновый
  обход `~/.cache/.../QtLocation/5.8/tiles/osm/osm-8-z-x-y.png` (и
  `yield-map-sat`), парс имени → INSERT в tiles с TMS-переворотом.
  Старые каталоги не удаляем (резерв).
- **Лимит размера**: настройка (дефолт 512 MiB); при превышении —
  LRU-удаление старых тайлов (`DELETE ... ORDER BY id LIMIT ...` или
  колонка last_access; решить при реализации), периодический
  `PRAGMA incremental_vacuum` при auto_vacuum=INCREMENTAL.
- Prefetch области поля при открытии (тайлы z15-19 по bbox границы) —
  опциональная подзадача после базовой интеграции.

### 4.4. Критерии приёмки этапа 2
- Тайл, загруженный один раз в любой карте, доступен офлайн во всех
  остальных (BoundaryOSM, все 5 дизайнеров через SatelliteUnderlay,
  YieldDock).
- gpkg с тайлами открывается в QGIS как растровый слой (корректный
  TMS/Web Mercator).
- Лимит кэша соблюдается; очистка тайлов не повреждает поля.
- Повторный запуск приложения: карта поля рисуется без сети.

---

## 5. Риски и mitigations

| Риск | Митигция |
|---|---|
| Единый файл — единая точка отказа | WAL+транзакции, integrity/quick_check на старте, автобэкап backup API (3.7) |
| Файл разрастается за счёт тайлов | Лимит + LRU-очистка только tiles (4.3); поля не страдают |
| Потеря совместимости с классическим AOG | Осознанное решение (только импорт); обмен через KML/JSON; легаси-папки остаются нетронутыми как резерв |
| Конвертация local↔WGS84 теряет точность | double ~1e-9° ≈ 0.1 мм; origin/convergence/offsets в fields; headings в JSON-атрибутах; тест round-trip |
| Приватные API QtLocation меняются между версиями | Плагин изолирован в одном модуле; пины версий Qt 6.8/6.9; фолбэк — osm-плагин + `osm.mapping.offline.directory` с синхронизацией из gpkg (вариант B, если приватные API окажутся нестабильны) |
| Конкуренция писателей (покрытие + тайлы + настройки) | Единственный поток-писатель, очередь, батч-транзакции; читатели отдельно (WAL) |
| QSQLITE-драйвер на Android | Проверить на ранней сборке; фолбэк — вендорный sqlite3 в thirdparty |
| Долгая миграция больших полей | Фон + прогресс; приложение работает с уже импортированными полями, очередь импорта не блокирует UI |

---

## 6. Проверка и тесты

- Юнит-тесты по образцу `tests/coverageplanner_test.cpp`
  (`CMakeLists.txt:586-593`, `enable_testing`/`add_test`):
  - `fieldstore_test`: round-trip геометрий (local→WGS84→GPKG blob→обратно),
    импорт легаси-поля (эталонные txt в tests/fixtures), инкремент патчей,
    дебаунс флагов, TMS-координаты тайлов, валидность служебных таблиц
    спеки (gpkg_contents/geometry_columns/tile_matrix).
- Замеры `QElapsedTimer` до/после: показ списка (50+ полей), открытие
  большого поля, 31-с автосейв (длительность GUI-лямбды), серия из 100
  флагов.
- Ручной прогон: симулятор (`formgps_sim.cpp`), дизайнеры с подложкой,
  офлайн-режим, AgShare import/export, открытие gpkg в QGIS.
- Краш-тесты: kill -9 во время автосейва и во время записи тайлов.

---

## 7. Порядок работ и зависимости

```
Этап 0 — ✅ ВЫПОЛНЕНО (коммит 96aa2f42)
  0.1 кэш списка ✅  0.2 флаги ✅  0.3 треки ✅  0.4 автосейв в фон ✅
  0.5 QSaveFile ✅   0.6 настройки sync ✅  0.7 единый кэш тайлов (QML) ✅
        │
        ▼
Этап 1 (store + схема + миграция)          Этап 2 (тайлы)
  3.1 инфраструктура Sql                     4.1 таблицы tiles
  3.2 служебные таблицы GPKG                 4.2 плагин «aog» (engine/fetcher/cache)
  3.3 feature-таблицы                        4.3 QML + импорт кэша + лимиты
  3.4 FieldStore + обёртки FileSave*         (зависит от 3.4: очередь писателя)
  3.5 миграция легаси
  3.6 AgShare
  3.7 бэкапы
        │                                        │
        └──────────────┬─────────────────────────┘
                       ▼
        Финальная приёмка (раздел 6), обновление README/TODO
```

Этапы 1 и 2 можно вести параллельно после готовности FieldStore (3.4):
тайловый плагин использует его очередь писателя и read-соединения.