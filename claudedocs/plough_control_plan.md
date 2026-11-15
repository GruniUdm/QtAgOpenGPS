# План: копирование управления плугом из /home/dim/github/QtAgOpenGPS

## 1. Что копируем (архитектура референса)

В референсе управление плугом состоит из 4 слоёв:

| Слой | Файлы (референс) | Назначение |
|---|---|---|
| PGN-парсер | `classes/pgnparser.h/.cpp` (parsePGN237, поля `width/mode/deadBand` в `ParsedData`) | Разбор входящего PGN с модуля плуга |
| Сигналы | `classes/agioservice_udp.cpp` (роутинг `case 237`) | `ploughDataReady` → специализированный сигнал |
| Логика | `backend/ploughcontrol.h/.cpp`, `models/ploughmodel.h/.cpp` | Синглтон-контроллер (QML_ELEMENT) + QAbstractListModel данных плуга |
| UI | `qml/config/ConfigPlough.qml`, `qml/PloughData.qml`, правки в `MainTopPanel.qml`, `Config.qml`, `MainWindow.qml` | Настройки модуля + попап текущих данных |

Настройки плуга живут в `SettingsManager` (10 свойств `plough_*`, генерируются из `settings_config.txt` скриптом `generate_settings.py`).

## 2. Изменение PGN (главное отличие от референса)

Референс использует: вход **237** (0xED), конфиг **238** (0xEE, класс `CPGN_EE`), статус **239** (0xEF, класс `CPGN_EF`).
Мы используем **свои номера** — финальные значения:

| Назначение | Референс | Новый номер | Байт заголовка | Класс |
|---|---|---|---|---|
| Вход: данные с модуля плуга (ширина, режим, мёртвая зона) | 237 (0xED) | **220 (0xDC)** | `0x80 0x81 0x7B 0xDC` | `parsePGN220` |
| Выход: настройки/калибровка на модуль | 238 (0xEE) | **221 (0xDD)** | `0x80 0x81 0x7F 0xDD` | `CPGN_DD` (p_221) |
| Выход: статус (расстояние до линии) | 239 (0xEF) | **222 (0xDE)** | `0x80 0x81 0x7F 0xDE` | `CPGN_DE` (p_222) |

Номер PGN = **байт 3** заголовка (`extractPGNNumber` в `classes/pgnparser.cpp`), поэтому для выхода достаточно поменять байт 3 в новом классе, для входа — проверку в парсере и `case` в диспетчере.
Конфиг-класс создаём новый (`CPGN_F8`), **не** переиспользуем `p_238`/`p_239` (они общие для Machine Config/Status и используются `modulecomm`).

Формат данных внутри PGN не меняем (см. шаг 1).

## 3. Шаги реализации

### Шаг 1. PGN-парсер — `classes/pgnparser.h/.cpp` ✅
- В `ParsedData` добавлены поля: `int width = 0; int mode = 0; int deadBand = 0;`
- Реализован `parsePGN220()`: проверка `data[0]==0x80, data[1]==0x81, data[3]==0xDC`; `width` = int16 из байт [5],[6] (LE), `mode` = байт [7], `deadBand` = байт [12]; `result.pgnNumber = 220`.
- В диспетчере `parsePGN()` добавлен `case 220: return parsePGN220(data);`.

### Шаг 2. AgIOService — `classes/agioservice.h`, `classes/agioservice_udp.cpp`, `classes/agioservice.cpp` ✅
- Добавлен сигнал `ploughDataReady(const PGNParser::ParsedData&)`.
- В `agioservice_udp.cpp` добавлен `case 220: setPloughConnected(true); emit ploughDataReady(parsedData);`.
- Добавлено свойство `ploughConnected` (Q_PROPERTY + bindable + getter/setter в agioservice.cpp).

### Шаг 3. Выходные PGN — `classes/cpgn.h/.cpp` ✅
- Новый класс `CPGN_DD` (PNG 221, 0xDD): поля `raiseTime=5, lowerTime=6, enableHyd=7, set0=8, user1..user4=9..12`, конструктор + `MakeCRC()`.
- Новый класс `CPGN_DE` (PNG 222, 0xDE): поля `uturn..sc9to16` (как CPGN_EF, `user=10`), конструктор + `MakeCRC()`.

### Шаг 4. modulecomm — `backend/modulecomm.h/.cpp` ✅
- Добавлены `Q_PROPERTY(CPGN_DD p_221 ...)` и `Q_PROPERTY(CPGN_DE p_222 ...)` + сигналы `p_221_changed()/p_222_changed()` + члены `p_221/p_222`.
- Добавлен `modulesSend221()`: заполняет `set0` из `plough_setting0`, `user1` = `(plough_desiredWidth-200)/10`, `user3/user4` = `plough_measuredDiff` (LE), вызывает `MakeCRC()` и `emit p_221_changed()`, шлёт через `AgIOService::sendPgn`.

### Шаг 5. SettingsManager — 10 настроек плуга ✅
- В `settings_config.txt` добавлены 10 строк `plough_*`; перегенерировано `python3 generate_settings.py` (423 свойства).

### Шаг 6. Модель — `models/ploughmodel.h/.cpp` ✅
- Скопированы целиком из референса.

### Шаг 7. Контроллер — `backend/ploughcontrol.h/.cpp` ✅
- Скопирован из референса со следующими исправлениями:
  1. В конструкторе подключён `AgIOService::ploughDataReady → onPloughDataReady` (в референсе не подключён).
  2. `calibrateMin()/calibrateMax()` шлют через `p_221` (`CPGN_DD`), `MakeCRC()` + `emit p_221_changed()` (в референсе — неверный `p_239_changed`).
  3. `onPloughDataReady()`: `data.pgnNumber == 220`; статус шлётся через `p_222` (`CPGN_DE::user` = lineDistance) с `MakeCRC()` + `emit p_222_changed()`.
  4. `sendCurrentSettings()` — через `p_221` с `MakeCRC()`.

### Шаг 8. QML UI ✅
- `qml/config/ConfigPlough.qml` — скопирован; исправлены кривые функции `calibrateMin/calibrateMax` (убран вложенный `onClicked`); `save_settings()` вызывает `ModuleComm.modulesSend221()`.
- `qml/PloughData.qml` — скопирован из референса.
- `qml/MainTopPanel.qml` — добавлена кнопка `btnPloughInfo` (иконка `plow1.png`), видима при `AgIOService.ploughConnected && SettingsManager.plough_plowControlOn`.
- `qml/config/Config.qml` — добавлена кнопка меню `configPloughbtn` и страница `ConfigPlough`.
- `qml/MainWindow.qml` — добавлен попап `PloughData{ id: ploughData }`.

### Шаг 9. Иконки ✅
- Скопированы `images/plow1.png`, `images/Config/PloughOFF.png`, `images/Config/PloughOn.png`, `images/Config/PloughWidth.png` (остальные уже были).

### Шаг 10. CMakeLists.txt ✅
- В `qt_add_qml_module` добавлены `SOURCES backend/ploughcontrol.h backend/ploughcontrol.cpp` и `SOURCES models/ploughmodel.h models/ploughmodel.cpp`.
- QML/иконки подхватываются автоматически (глоббинг `process_qml_files`/`process_files`).

### Шаг 11. Сборка ✅
- `cmake -B build -DCMAKE_PREFIX_PATH=/home/dim/Qt/6.9.3/gcc_64 -DCMAKE_BUILD_TYPE=Debug -DLOCAL_QML=OFF` → сборка `[100%] Built target QtAgOpenGPS`.
- Проверено: `PloughControl`, `ploughDataReady`, `modulesSend221`, `p_221/p_222`, `plough_*` (50 вхождений) присутствуют в metatypes; `PloughData_qml.cpp` и `ConfigPlough_qml.cpp` скомпилированы в qmlcache без ошибок.

## 4. Порядок и зависимости

1 → 2 → 3 → 4 → 5 → 6 → 7 → 8 → 9 → 10.
Шаги 4 и 5 независимы (можно параллелить). Шаг 6 зависит от 1–5. Шаг 7 зависит от 6.

## 5. Открытые вопросы (уточнить перед реализацией)

1. ~~Точные номера PGN~~ → **решено: 220/221/222**.
2. Source-байт входящего PGN: в парсере проверяется только байт PGN (0xDC), source (0x7B) не проверяется — совместимо с любым модулем.
3. Формат ширины в `user1` выхода: `(desiredWidth-200)/10` — как в референсе.
4. `PloughData.qml` и названия режимов — оставлены русские строки референса.
5. `ploughConnected` добавлен: кнопка в MainTopPanel видна при `ploughConnected && plough_plowControlOn`.