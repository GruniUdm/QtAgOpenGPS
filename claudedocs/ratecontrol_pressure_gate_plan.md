# План: перенос чтения аналогового сигнала давления (RateControl) + отображение в UI

## 1. Текущее состояние (что уже есть)

Аналоговый сигнал (давление/ток) приходит в Qt по **PGN 250** и попадает в `ModuleComm.sensorData`:

| Звено | Файл | Строки | Что делает |
|---|---|---|---|
| PGN-парсер | `classes/pgnparser.cpp` | 1706–1748 | `parsePGN250()`: `sensorValue = data[5]` (0–255) |
| Роутинг | `classes/agioservice_udp.cpp` | 619–623 | PGN 253+250 → `steerDataReady` |
| Прокидка | `formgps_position.cpp` | 2089, 2305 | `ModuleComm::instance()->set_sensorData(data.sensorValue)` |
| Свойство | `backend/modulecomm.h` | 103, 130 | `SIMPLE_BINDABLE_PROPERTY(int, sensorData)` + сигнал `sensorDataChanged` |
| UI (единственный) | `qml/steerconfig/SteerConfigSettings.qml` | 425–433 | Прогресс-бар `"N %"` |

`RateControl` (канал PGN 240/241) **pressure-сигнал НЕ видит** — связи с `ModuleComm.sensorData` нет.

Rate-каналы в `RateControl`:
- Вход **240** (rate/qty/PWM/status) → `onRateControlDataReady()` — `backend/ratecontrol.cpp:565`
- Выход **241** (set rate / flow cal / command / PWM) → `modulesSend241(index)` — `backend/ratecontrol.cpp:652`
- Watchdog 10 c по PGN 240 — `backend/ratecontrol.cpp:105–125`
- Rate-alarm + звук — `backend/ratecontrol.cpp:608–647`, `qml/AOGTheme.qml:226–237`

Настройки продукта живут в `SettingsManager.rate_confProduct0..3` (QVector<int>, слоты `[0]..[17]`, сейчас используется до `[17]`). Виджеты настраиваются в `qml/config/ConfigRateControl.qml`.

## 2. Архитектурные решения (согласовано)

1. **Давление приходит через PGN 250** (`ModuleComm.sensorData`, 0–255), уже есть — переносим как есть.
2. **Pressure gate на стороне Qt**: при превышении порога Qt гасит подачу через PGN 241 (PWM=0, Command снят). Само ядро не меняется.
3. **Порог — на продукт**: новый слот `rate_confProductX[18]` (MaxPressure, 0–255; 0 или 255 → функция отключена, обратная совместимость).
4. **Остановка подачи — PWM=0** (без latch): отпускается автоматически при спаде давления ниже порога минус гистерезис (~5%).
5. Отображение: **индикатор давления + авария в `qml/RateData.qml`**, звук через `qml/AOGTheme.qml`.

## 3. Шаги реализации

### Шаг 1. Порог на продукт в конфиге — `qml/config/ConfigRateControl.qml`

- Слот `settings[18]` = MaxPressure (0–255, байт в шкале PGN 250).
- `loadCurrentProduct()` (строка 75): `rateMaxPressure.value = product.settings.length > 18 ? product.settings[18] : 255;`
- `saveCurrentProduct()` (строка 102): расширить вектор при необходимости
  (`if (product.settings.length <= 18) product.settings.length = 19;`, по аналогии со слотом 17, строка 122) и записать `product.settings[18] = rateMaxPressure.value;`
- Добавить в `GridLayout` виджет `SpinBoxCustomized { id: rateMaxPressure, text: qsTr("Max Pressure (%): ") }` в свободную ячейку (например, row 3, col 0–1 напротив tankVol).

### Шаг 2. Прокидка сигнала датчика в RateControl — `backend/ratecontrol.h`, `backend/ratecontrol.cpp`

- В конструкторе (после строки 79) подключиться к источнику:
  ```cpp
  connect(ModuleComm::instance(), &ModuleComm::sensorDataChanged,
          this, [this]() {
              m_sensorValue = ModuleComm::instance()->sensorData();
              checkPressureGate();
          });
  ```
- Приватное поле `int m_sensorValue = -1;` (в `ratecontrol.h`).

Примечание: `ModuleComm` — единственный получатель PGN 250, переиспользуем его сигнал, парсер PGN 250 не трогаем.

### Шаг 3. Логика pressure gate — `backend/ratecontrol.h`, `backend/ratecontrol.cpp`

Новые поля (в `ratecontrol.h`, private):
- `bool m_pressureGated[4] = {false,false,false,false};` — активный gate на продукт
- `bool m_pressureActive = false;` — gate активен для текущего продукта (для UI/аварии)
- `int m_currentPressureThreshold[4] = {255,255,255,255};` — пороги из настроек
- `qint64 m_pressureGateSinceMs[4] = {0,0,0,0};` — время срабатывания (для сообщения)

QML-свойства + сигналы:
- `Q_PROPERTY(int sensorPressure READ sensorPressure NOTIFY pressureChanged)` — `m_sensorValue`
- `Q_PROPERTY(bool pressureGateActive READ pressureGateActive NOTIFY pressureGateChanged)` — `m_pressureActive`
- Сигналы `void pressureChanged();`, `void pressureGateChanged();`

Метод `void checkPressureGate();` (для текущего продукта, т.к. сенсор глобальный), вызывается из:
1. обработчика `sensorDataChanged`,
2. watchdog-таймера (сброс),
3. `loadSettings(index)` (перечитать пороги).

Псевдокод (по мотивам `Motor.ino:100–169 CheckPressure`, упрощённо — Qt-сторона):
```
i = m_currentProductIndex
threshold = m_currentPressureThreshold[i]

if (threshold <= 0 || threshold >= 255) {      // отключено
    if (m_pressureActive) { m_pressureActive = false; emit pressureGateChanged(); }
    return;
}

if (m_sensorValue >= threshold) {
    if (!m_pressureActive) {
        m_pressureActive = true;
        m_pressureGateSinceMs[i] = now;
        Backend::instance()->timedMessage(3000, tr("High Pressure!"), tr("Pressure Alarm"));
        emit pressureGateChanged();
    }
    modulesSend241(i);                          // немедленно погасить подачу
} else if (m_sensorValue < threshold * 0.95) {  // гистерезис 5%
    if (m_pressureActive) { m_pressureActive = false; emit pressureGateChanged(); }
}
```
`m_pressureGated[i]` — по-продуктовое хранилище состояния (синхронизируется с `m_pressureActive` для текущего продукта; в авто-режиме gate применяется только к текущему продукту — сенсор глобальный).

### Шаг 4. Остановка подачи через PGN 241 — `backend/ratecontrol.cpp: modulesSend241(int index)`

- Вставить в начало метода (после rate-limit, **до** калибровочной ветки `m_calPowerOn`):
  ```cpp
  if (index == m_currentProductIndex && m_pressureActive) {
      p_241.pgn[CPGN_F1::RateSetLo] = 0;
      p_241.pgn[CPGN_F1::RateSetHI] = 0;
      p_241.pgn[CPGN_F1::FlowCalLO] = (char)((int)MeterCal[index] * 10);
      p_241.pgn[CPGN_F1::FlowCalHI] = (char)(((int)MeterCal[index] * 10) >> 8);
      p_241.pgn[CPGN_F1::Command] = 0;                 // без AutoOn/MasterOn
      p_241.pgn[CPGN_F1::ManualPWM] = 0;               // PWM=0
      AgIOService::instance()->sendPgn(p_241.pgn);
      return;
  }
  ```
- Калибровочную ветку (`m_calPowerOn && index == m_currentProductIndex`) **не трогать** — калибровка приоритетнее gate.

### Шаг 5. Отображение в RateData UI — `qml/RateData.qml`

- Свойства QML:
  - `property int currentPressure: RateControl.sensorPressure`
  - `property bool pressureActive: RateControl.pressureGateActive`
- Обновление:
  ```qml
  Connections {
      target: RateControl           // активен всегда (не только при видимости)
      function onPressureChanged() { currentPressure = RateControl.sensorPressure; }
      function onPressureGateChanged() { pressureActive = RateControl.pressureGateActive; }
  }
  ```
- Индикатор: добавить в `mainGrid` строку/бар (например, новая строка 5, rows 5→6):
  - `Rectangle`-бар шириной пропорционально `currentPressure / maxPressure(current)` (или существующий `ProgressBar`),
  - текст `qsTr("Pressure: %1 %").arg(currentPressure)`,
  - цвет: синий/зелёный в норме, **красный** при `pressureActive`,
  - текст-предупреждение `"Pressure! PWM=0"` при `pressureActive`.

### Шаг 6. Аварийный звук — `qml/AOGTheme.qml`

- Добавить рядом с rateAlarmSound (строка 226):
  ```qml
  SoundEffect { id: pressureAlarmSound; source: prefix + "/sounds/RC_alarm.wav" }
  ```
- Добавить обработчик:
  ```qml
  Connections {
      target: RateControl
      function onPressureGateChanged() {
          if (RateControl.pressureGateActive) pressureAlarmSound.play();
      }
  }
  ```

### Шаг 7. Сброс по watchdog — `backend/ratecontrol.cpp:111–125`

- В обработчике таймаута watchdog добавить сброс pressure-состояния:
  ```cpp
  m_sensorValue = -1;
  for (int i = 0; i < 4; ++i) { m_pressureGated[i] = false; m_pressureGateSinceMs[i] = 0; }
  if (m_pressureActive) { m_pressureActive = false; emit pressureGateChanged(); }
  ```

## 4. Затрагиваемые файлы

| Файл | Изменение |
|---|---|
| `qml/config/ConfigRateControl.qml` | слот `[18]` MaxPressure + виджет |
| `backend/ratecontrol.h` | поля, Q_PROPERTY, сигналы, `checkPressureGate()` |
| `backend/ratecontrol.cpp` | connect к sensorDataChanged, логика gate, PGN 241, watchdog |
| `qml/RateData.qml` | индикатор давления + предупреждение |
| `qml/AOGTheme.qml` | звук аварии давления |

Итого: парсер PGN 250 и `ModuleComm` НЕ меняются (сигнал уже есть).

## 5. Не меняем / вне области

- Модульная прошивка (AOG_RC `Modules/`, `Plough_Can_bus/`, `AIO_Keya_.../`) — не трогаем.
- Протокол PGN 250 / добавление отдельного PGN давления — вне области (используем существующий канал).
- Latch-поведение (удержание аварии до сброса оператором) — не требуется, gate автоматически снимается по гистерезису.
- Гистерезис зафиксирован **5%** от порога (константа `PRESSURE_HYSTERESIS = 0.95`); при необходимости выносится в настройку.

## 6. Проверка

1. `cmake`/сборка без ошибок (проект собирается CMake ≥ 3.22, Qt 6.x).
2. Ручная проверка без железа: переключать `ModuleComm.sensorData` (или дать тестовый источник PGN 250) и наблюдать:
   - индикатор давления обновляется в RateData;
   - при `sensorValue >= порог` → gate активен, бьётся сообщение + звук, PWM в PGN 241 = 0, Command=0;
   - при спаде до `< 0.95*порог` → gate снимается, управление восстанавливается;
   - при пороге 0/255 → функция отключена (поведение не изменилось);
   - таймаут watchdog (10 c без PGN 240) сбрасывает pressure-состояние.