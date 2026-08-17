# План: Импорт/Экспорт полных данных поля через сервер RTKBase

## Текущая ситуация
- Клиент отправляет только boundary (полигон границы) через `POST /api/geozones` как `{name, crop, points: [[lat,lon],...]}`
- Сервер не получает AB линии, флаги, треки, секции, контуры, гребень, tram, recPath, elevation и т.д.
- При загрузке с сервера клиент получает только полигон границы, без остальных данных поля

## Цель
Передавать ВСЕ данные поля на сервер и загружать их обратно, чтобы поле можно было полностью восстановить на другом устройстве.

---

## Часть 1. Серверная сторона (RTKBase Flask)

### 1.1 Новая таблица в SQLite

```sql
CREATE TABLE field_data (
    id          TEXT PRIMARY KEY,
    name        TEXT UNIQUE NOT NULL,
    data        TEXT NOT NULL,          -- полный JSON поля
    created     INTEGER DEFAULT (strftime('%s','now')),
    updated     INTEGER DEFAULT (strftime('%s','now'))
);
```

### 1.2 Новые эндпоинты

| Метод | Путь | Назначение | Тело запроса |
|-------|------|-------------|--------------|
| `POST` | `/api/fields/import` | Создать/обновить поле | JSON поля |
| `GET` | `/api/fields/<name>/export` | Получить JSON поля | — |
| `GET` | `/api/fields/list` | Список имён полей | — |
| `DELETE` | `/api/fields/<name>` | Удалить поле | — |

### 1.3 Обработка POST /api/fields/import

- Проверка CSRF-токена (как на всех POST-эндпоинтах)
- Парсинг JSON из тела запроса
- Извлечение `name` из JSON
- `INSERT OR REPLACE INTO field_data (id, name, data) VALUES (?, ?, ?)`
- Возврат `{"id": "...", "name": "..."}` со статусом 201

### 1.4 Обработка GET /api/fields/<name>/export

- `SELECT data FROM field_data WHERE name = ?`
- Парсинг JSON из поля `data`
- Возврат JSON со статусом 200
- Если не найдено — 404

### 1.5 Обработка GET /api/fields/list

- `SELECT name, created, updated FROM field_data ORDER BY name`
- Возврат `[{"name": "...", "created": ..., "updated": ...}, ...]`

### 1.6 Обработка DELETE /api/fields/<name>

- `DELETE FROM field_data WHERE name = ?`
- Возврат 204

---

## Часть 2. Клиентская сторона (QtAgOpenGPS C++)

### 2.1 Функция `FormGPS::getFieldFullJson(fieldName)` — `formgps_ui_field.cpp`

Читает ВСЕ файлы поля из директории `Documents/QtAgOpenGPS/Fields/<fieldName>/`.

#### 2.1.1 Field.txt — метаданные
```
date:          строка из первой строки
offsets:       easting, northing (из $Offsets)
convergence:   число (из Convergence)
startFix:      lat, lon (из StartFix)
activeTrackIndex: число из $ActiveTrackIndex (если есть)
```

#### 2.1.2 Boundary.txt — граница
```
isDriveThru:   true/false (первая строка после $Boundary)
polygons:      массив полигонов
               каждый: name, isDriveThru, area, points: [[easting, northing, height], ...]
```
Конвертировать easting/northing в [lat, lon, height] через `pn.ConvertLocalToWGS84()`.

#### 2.1.3 Flags.txt — флаги
```
count:         число флагов
flags:         [{
                 lat, lon,
                 easting, northing,
                 heading,
                 color, id, notes
               }, ...]
```

#### 2.1.4 TrackLines.txt — треки (AB линии, кривые)
```
tracks: [{
         name,
         heading (radians),
         pta: {easting, northing},
         ptb: {easting, northing},
         endPta: {easting, northing} (если есть),
         endPtb: {easting, northing} (если есть),
         nudgeDistance,
         mode: int (2=AB, 4=Curve, ...),
         isVisible: bool,
         curvePts: [[easting, northing, heading], ...]
       }, ...]
```

#### 2.1.5 Sections.txt — секции (треугольники покрытия)
```
numVerts:      общее количество вершин
triangles:     [[x, y, z], ...]  (каждый треугольник — 3 вершины)
```

#### 2.1.6 Contour.txt — контуры
```
strips: [{
         numPoints: int,
         points: [[easting, northing, heading], ...]
       }, ...]
```

#### 2.1.7 Headland.txt — гребень
```
polygons: [{
           numPoints: int,
           points: [[easting, northing, heading], ...]
         }, ...]
```

#### 2.1.8 HeadLines.txt — линии гребня
```
paths: [{
         name,
         moveDistance,
         mode, aPoint,
         points: [[easting, northing, heading], ...]
       }, ...]
```

#### 2.1.9 Tram.txt — колеи
```
outer:     [[easting, northing], ...]
inner:     [[easting, northing], ...]
lines:     [[[easting, northing], ...], ...]
```

#### 2.1.10 RecPath.txt + *.rec — записи пути
```
recPath: {
          points: [[easting, northing, heading, speed, autoBtn], ...]
        }
recFiles: {
           "1.rec": { points: [[...], ...] },
           ...
         }
```

#### 2.1.11 Elevation.txt — высоты
```
header: ["Latitude","Longitude","Elevation","Quality","Easting","Northing","Heading","Roll"]
rows:   [[lat, lon, elev, quality, east, north, head, roll], ...]
```

**Важно:** для всех easting/northing использовать `pn.ConvertLocalToWGS84()` для правильной конвертации в [lat, lon]. Не использовать приблизительные формулы как в текущем `getFieldBoundaryJson`.

### 2.2 Новые Q_INVOKABLE методы

```cpp
// formgps.h
Q_INVOKABLE QString getFieldFullJson(const QString &fieldName);
Q_INVOKABLE bool importFieldFromJson(const QString &fieldName, const QString &jsonData);
```

- `getFieldFullJson` — собирает полный JSON (пункт 2.1)
- `importFieldFromJson` — создаёт/перезаписывает файлы поля из JSON (обратная конвертация WGS84→UTM через `pn.ConvertWGS84ToLocal()`)

### 2.3 Новый метод в ServerImportService — `serverimportservice.h/.cpp`

```cpp
Q_INVOKABLE void uploadFullField(const QString &name, const QString &fullJson);
Q_INVOKABLE void fetchFieldList();          // GET /api/fields/list
Q_INVOKABLE void downloadField(const QString &name);  // GET /api/fields/<name>/export
```

- `uploadFullField` — POST на `/api/fields/import`
- `fetchFieldList` — GET список полей на сервере
- `downloadField` — GET полный JSON поля

Новые сигналы:
- `uploadFullFieldSuccess()`
- `uploadFullFieldFailed(error)`
- `fieldListReady(fields)` — QJsonArray
- `fieldDownloadReady(name, json)`
- `fieldDownloadFailed(error)`

---

## Часть 3. Клиентская сторона (QML)

### 3.1 Обновить `FieldSendToServer.qml`

- Добавить `CheckBox` с текстом «Include full field data (AB lines, flags, tracks, etc.)»
- Если чекбокс включён:
  - Вызывать `aog.getFieldFullJson(name)` вместо `aog.getFieldBoundaryJson(name)`
  - Отправлять через `ServerImportService.uploadFullField(name, fullJson)`
- Если выключен — текущее поведение (только boundary как geozone)

### 3.2 Обновить `FieldFromServer.qml`

- Добавить страницу выбора типа импорта:
  - «Import as geozone (boundary only)» — текущее поведение
  - «Import full field data» — вызывает `ServerImportService.downloadField(name)`
- На странице импорта, после получения полного JSON:
  - Вызывать `aog.importFieldFromJson(name, json)`
  - Показывать прогресс создания файлов

### 3.3 Обновить `ServerSettings.qml`

- Добавить кнопку «Server Fields» — открывает список полей на сервере
- Показывать список с возможностью удалить поле с сервера

---

## Часть 4. Координаты: конвертация

### 4.1 Клиент → Сервер (UTM → WGS84)

```
pn.ConvertLocalToWGS84(northing, easting, lat, lon)
```
Результат: `[lat, lon]` в WGS84.

Используется в `getFieldFullJson()` для всех easting/northing координат.

### 4.2 Сервер → Клиент (WGS84 → UTM)

```
pn.ConvertWGS84ToLocal(lat, lon, easting, northing)
```
Результат: `[easting, northing]` в UTM (local projected coordinates).

Используется в `importFieldFromJson()` для восстановления файлов поля.

---

## Часть 5. Пошаговый план реализации

### Шаг 1 — Сервер
- [ ] Открыть исходники RTKBase Flask
- [ ] Добавить модель `FieldData` в SQLite
- [ ] Реализовать `POST /api/fields/import`
- [ ] Реализовать `GET /api/fields/<name>/export`
- [ ] Реализовать `GET /api/fields/list`
- [ ] Реализовать `DELETE /api/fields/<name>`
- [ ] Протестировать через curl

### Шаг 2 — Клиент: getFieldFullJson()
- [ ] Написать функцию чтения всех файлов поля
- [ ] Включить конвертацию UTM→WGS84 через `pn.ConvertLocalToWGS84()`
- [ ] Собрать полный JSON по схеме
- [ ] Проверить на поле `new`

### Шаг 3 — Клиент: importFieldFromJson()
- [ ] Написать функцию создания файлов поля из JSON
- [ ] Включить конвертацию WGS84→UTM
- [ ] Проверить: экспорт → импорт → сравнение файлов

### Шаг 4 — Клиент: ServerImportService
- [ ] Добавить `uploadFullField()`
- [ ] Добавить `fetchFieldList()`
- [ ] Добавить `downloadField()`
- [ ] Добавить сигналы ошибок/успеха

### Шаг 5 — QML
- [ ] Обновить `FieldSendToServer.qml` (чекбокс полных данных)
- [ ] Обновить `FieldFromServer.qml` (выбор типа импорта)
- [ ] Обновить `ServerSettings.qml` (список полей на сервере)
- [ ] Перевести строки в `i18n/qmlfield14.ts`

### Шаг 6 — Тестирование
- [ ] Собрать проект
- [ ] Отправить полные данные поля на сервер
- [ ] Удалить локальное поле
- [ ] Загрузить полные данные с сервера
- [ ] Сравнить исходное и восстановленное поле

---

## Приложение A. Полная JSON-схема

```json
{
  "_version": 1,
  "name": "new",

  "field": {
    "date": "2026-March-10 21:02:17 +0400",
    "offsets": { "easting": 0, "northing": 0 },
    "convergence": 0,
    "startFix": { "lat": 56.484138, "lon": 52.475425 },
    "activeTrackIndex": -1
  },

  "boundary": {
    "isDriveThru": false,
    "polygons": [
      {
        "name": "main",
        "isDriveThru": false,
        "points": [
          [56.484138, 52.475425, 3.09396],
          [56.484200, 52.476000, 3.09396]
        ]
      }
    ]
  },

  "flags": [
    {
      "lat": 56.484186,
      "lon": 52.475425,
      "heading": 5.247474,
      "color": 0,
      "id": 1,
      "notes": ""
    }
  ],

  "tracks": [
    {
      "name": "AB Line 1",
      "heading": 6.234055,
      "ptA": { "easting": 10.0, "northing": 20.0 },
      "ptB": { "easting": 10.0, "northing": -280.0 },
      "nudgeDistance": 0.0,
      "mode": 2,
      "isVisible": true,
      "curvePts": []
    }
  ],

  "sections": {
    "numVerts": 71,
    "triangles": [[0.106, 0.592, 0.627], [13.157, 116.592, 0.000]]
  },

  "contour": [
    {
      "numPoints": 568,
      "points": [[17.202, 123.529, 0.145], [17.257, 123.910, 0.145]]
    }
  ],

  "headland": [
    {
      "numPoints": 647,
      "points": [[-208.541, 144.791, 3.094], [-206.890, 110.159, 3.094]]
    }
  ],

  "headLines": [
    {
      "name": "Cu 14:07",
      "moveDistance": 0.0,
      "mode": 4,
      "aPoint": 63,
      "points": [[-210.749, 191.073, 3.09392], [-210.701, 190.074, 3.09392]]
    }
  ],

  "tram": {
    "outer": [[3.500, -293.813], [3.500, -292.313]],
    "inner": [],
    "lines": []
  },

  "recPath": {
    "points": [[1.924, 18.962, 0.147, 4.0, true], [2.589, 23.480, 0.146, 5.4, true]]
  },

  "recFiles": {
    "1.rec": {
      "points": [[1.924, 18.962, 0.147, 4.0, true], [2.589, 23.480, 0.146, 5.4, true]]
    }
  },

  "elevation": {
    "header": ["Latitude","Longitude","Elevation","Quality","Easting","Northing","Heading","Roll"],
    "rows": [[0.00, 0.00, 0.00, 8, 5.876, 0.000, 0.000, 0.000], [1.95, 19.16, 0.31, 8, 0.147, 0.000, 0.000, 0.000]]
  }
}
```
