// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
//
// Rate control source code used from https://github.com/SK21/AOG_RC
#include "ratecontrol.h"
#include <QDebug>
#include <QDateTime>
#include "agioservice.h"
#include "pgnparser.h"
#include "cpgn.h"
#include "modulecomm.h"
#include "backend.h"
#include "mainwindowstate.h"

Q_LOGGING_CATEGORY (rc_log, "backend.qtagopengps")

RateControl *RateControl::s_instance = nullptr;
QMutex RateControl::s_mutex;
bool RateControl::s_cpp_created = false;

RateControl::RateControl(QObject *parent)
    : QObject{parent}
{
    m_currentProductIndex = 0;
    ModID = 0;
    cUPM = 0;
    RateSet = 0;
    actualRate = 0;
    aBtnState = 0;
    mBtnState = 0;
    HectaresPerMinute = 0;
    width = 0;
    swidth = 0;
    speed = 0;
    kp = 0;
    ki = 0;
    kd = 0;
    minpwm = 0;
    maxpwm = 0;
    rateSensor = 0;
    speed = 0;

    // Сначала создаем модель
    m_rcModel = new RCModel(this);

    // Инициализация всех массивов
    for (int i = 0; i < 4; i++) {
        ManualPWM[i] = 0;
        Quantity[i] = 0;
        MeterCal[i] = 0;
        ControlType[i] = 0;
        PWMsetting[i] = 0;
        SensorReceiving[i] = false;
        cRateApplied[i] = 0;
        cSmoothRate[i] = 0;
        cCurrentRate[i] = 0;
        cTargetUPM[i] = 0;
        cMinUPMSpeed[i] = 0;
        cMinUPM[i] = 0;
        OnScreen[i] = 0;
        pidscale[i] = 0;
        CoverageUnits[i] = 0;
        AppMode[i] = 0;
        QuantityUnit[i] = 0;
        appRate[i] = 0;
        minSpeed[i] = 0;
        minUPM[i] = 0;
        ProdDensity[i] = 0;
        TargetRate[i] = 0;
    }

    // Создаем начальные продукты в модели
    initializeProducts();

    // Подключаем к AgIOService
    connect(AgIOService::instance(), &AgIOService::rateControlDataReady,
            this, &RateControl::onRateControlDataReady, Qt::DirectConnection);
    connect(AgIOService::instance(), &AgIOService::wheelSpeedDataReady,
            this, &RateControl::onWheelSpeedDataReady, Qt::DirectConnection);

    // Слушаем изменения настроек продуктов — подгружаем их в модель
    connect(SettingsManager::instance(), &SettingsManager::rate_confProduct0Changed,
            this, [this]() { refreshProduct(0); });
    connect(SettingsManager::instance(), &SettingsManager::rate_confProduct1Changed,
            this, [this]() { refreshProduct(1); });
    connect(SettingsManager::instance(), &SettingsManager::rate_confProduct2Changed,
            this, [this]() { refreshProduct(2); });
    connect(SettingsManager::instance(), &SettingsManager::rate_confProduct3Changed,
            this, [this]() { refreshProduct(3); });

    // Реагируем на смену мастер-кнопок секций (обе включают авто-режим rate)
    connect(MainWindowState::instance(), &MainWindowState::autoBtnStateChanged,
            this, [this]() { updateModeState(); });
    connect(MainWindowState::instance(), &MainWindowState::manualBtnStateChanged,
            this, [this]() { updateModeState(); });

    // Ручная скорость для калибровки удалена — вылив идёт на фиксированном ШИМ.

    // Источник скорости (0=GPS, 1=Колесо) — глобальная настройка
    m_useWheelSpeed = (SettingsManager::instance()->rate_speedSource() == 1);
    connect(SettingsManager::instance(), &SettingsManager::rate_speedSourceChanged,
            this, [this]() { setUseWheelSpeed(SettingsManager::instance()->rate_speedSource() == 1); });

    // Watchdog: если PGN 240 не приходит более 10 сек — очищаем SensorReceiving
    m_dataWatchdog.setInterval(10000);
    m_dataWatchdog.setSingleShot(true);

    // Calibration heartbeat: periodic state machine update (1 s, ports clsCalibrate CTimer/Update)
    m_calTimer.setInterval(1000);
    connect(&m_calTimer, &QTimer::timeout, this, [this]() { CalUpdate(); });
    connect(&m_dataWatchdog, &QTimer::timeout, this, [this]() {
        m_dataTimeout = true;
        for (int i = 0; i < 4; i++) {
            SensorReceiving[i] = false;
            appRate[i] = 0;
            PWMsetting[i] = 0;
            m_lastModuleDataMs[i] = 0;
        }
        emit moduleOnlineChanged();
        updateAllProducts();
        if (m_isRateAlarming) {
            m_isRateAlarming = false;
            emit rateAlarmChanged();
        }
    });
}

// Метод для инициализации продуктов
void RateControl::initializeProducts()
{
    if (!m_rcModel) return;

    // Очищаем текущие продукты
    m_rcModel->clear();

    // Создаем 4 продукта
    for (int i = 0; i < 4; ++i) {
        loadSettings(i);
        RCModel::Product product;
        product.name = getProductNameFromSettings(i); // Получаем имя из настроек
        product.setRate = TargetRate[i];
        product.smoothRate = cSmoothRate[i];
        product.actualRate = cCurrentRate[i];
        product.quantity = Quantity[i];
        product.pwm = ManualPWM[i];
        product.actualPwm = PWMsetting[i];
        product.isActive = ProductOn(i);
        product.targetUPM = cTargetUPM[i] / 10.0;
        product.appliedUPM = appRate[i];

        m_rcModel->addProduct(product);
    }
}

// Вспомогательный метод для получения имени из настроек
QString RateControl::getProductNameFromSettings(int index)
{
    if (index < 0 || index >= 4) return QString("Product %1").arg(index + 1);

    switch (index) {
    case 0: return SettingsManager::instance()->rate_productName0();
    case 1: return SettingsManager::instance()->rate_productName1();
    case 2: return SettingsManager::instance()->rate_productName2();
    case 3: return SettingsManager::instance()->rate_productName3();
    default: return QString("Product %1").arg(index + 1);
    }
}

RateControl *RateControl::instance() {
    QMutexLocker locker(&s_mutex);
    if (!s_instance) {
        s_instance = new RateControl();
        qDebug(rc_log) << "RateControl singleton created by C++ code.";
        s_cpp_created = true;
        // ensure cleanup on app exit
        QObject::connect(QCoreApplication::instance(), &QCoreApplication::aboutToQuit,
                         s_instance, []() {
                             delete s_instance; s_instance = nullptr;
                         });
    }
    return s_instance;
}

RateControl *RateControl::create(QQmlEngine *qmlEngine, QJSEngine *jsEngine) {
    Q_UNUSED(jsEngine)

    QMutexLocker locker(&s_mutex);

    if(!s_instance) {
        s_instance = new RateControl();
        qDebug(rc_log) << "RateControl singleton created by QML engine.";
    } else if (s_cpp_created) {
        qmlEngine->setObjectOwnership(s_instance, QQmlEngine::CppOwnership);
    }

    return s_instance;
}

void RateControl::rate_bump(bool up, int index)
{
    // Проверка границ индекса
    if (index < 0 || index >= 4) return;

    // В авто-режиме ручная коррекция не применяется
    if (aBtnState) return;

    if (up) {
        if (ManualPWM[index] < 250) ManualPWM[index] += 10;
        else ManualPWM[index] = 255;
    } else {
        if (ManualPWM[index] > -250) ManualPWM[index] -= 10;
        else ManualPWM[index] = -255;
    }

    // qDebug(rc_log) << "RateControl::rate_bump - Index:" << index
    //            << "ManualPWM:" << ManualPWM[index];

    // ОБНОВЛЯЕМ МОДЕЛЬ!
    updateModel(index);

    // Отправляем команду модулю
    modulesSend241(index);
}

void RateControl::setManualMode(bool on)
{
    if (m_manualMode == on) return;
    m_manualMode = on;
    updateModeState();
    emit manualModeChanged();
}

void RateControl::updateModeState()
{
    // Источник истины режима:
    //  - ручной  — включён automan (RateData.qml)
    //  - авто    — любая мастер-кнопка секций (Auto или Manual)
    //  - off     — ничего не активно
    bool masterOn = (MainWindowState::instance()->autoBtnState() == SectionState::Auto)
                 || (MainWindowState::instance()->manualBtnState() == SectionState::On);

    mBtnState = m_manualMode;
    aBtnState = !m_manualMode && masterOn;

    // При уходе из ручного — сбрасываем остаточный PWM, чтобы он не дошёл до модуля
    if (!mBtnState) {
        for (int i = 0; i < 4; ++i) {
            if (ManualPWM[i] != 0) {
                ManualPWM[i] = 0;
                updateModel(i);
            }
        }
    }

    // Немедленно отправляем новое состояние модулям (без ожидания PGN 240)
    for (int i = 0; i < 4; ++i)
        modulesSend241(i);
}

int RateControl::Command(int index)
{
    // Проверка границ индекса
    if (index < 0 || index >= 4) return 0;

    int Result = 0;

    // Безопасная битовая маска
    if (ControlType[index] >= 0 && ControlType[index] < 32) {
        Result |= (1 << (ControlType[index] + 1));
    }

    if (aBtnState || mBtnState) Result |= (1 << 4);   // MasterOn — любое включённое состояние
    if (aBtnState)                Result |= (1 << 6); // AutoOn

    if (m_resetQuantity[index])
        Result |= (1 << 0);

    return Result;
}

bool RateControl::ProductOn(int index)
{
    // Проверка границ индекса
    if (index < 0 || index >= 4) return false;

    return SensorReceiving[index] || appRate[index] > 0;
}

bool RateControl::moduleOnline(int index) const
{
    if (index < 0 || index >= 4) return false;
    // Модуль считается в сети, если его PGN 240 приходил не более 10 сек назад
    qint64 last = m_lastModuleDataMs[index];
    return (last > 0) && (QDateTime::currentMSecsSinceEpoch() - last < 10000);
}

bool RateControl::calModuleOnline() const
{
    return moduleOnline(m_currentProductIndex);
}

QString RateControl::quantityUnitAbbr(int index) const
{
    if (index < 0 || index >= 4) return QStringLiteral("л");
    switch (QuantityUnit[index]) {
    case 1: return QStringLiteral("гал");
    case 2: return QStringLiteral("кг");
    case 3: return QStringLiteral("г");
    case 4: return QStringLiteral("lb");
    case 5: return QStringLiteral("об");
    default: return QStringLiteral("л");
    }
}

double RateControl::SmoothRate(int index)
{
    // Проверка границ индекса
    if (index < 0 || index >= 4) return 0;

    double Result = 0;
    if (ProductOn(index)) {
        double Ra = RateApplied(index);
        if (ProdDensity[index] > 0) Ra *= ProdDensity[index];

        if (TargetRate[index] > 0) {
            double Rt = Ra / TargetRate[index];

            if (Rt >= 0.95 && Rt <= 1.05 && aBtnState) {
                Result = TargetRate[index];
            } else {
                Result = Ra;
            }
        } else {
            Result = Ra;
        }
    }
    return Result;
}

double RateControl::CurrentRate(int index)
{
    // Проверка границ индекса
    if (index < 0 || index >= 4) return 0;

    if (ProductOn(index)) {
        double V = RateApplied(index);
        if (ProdDensity[index] > 0) V *= ProdDensity[index];
        return V;
    } else {
        return 0;
    }
}

double RateControl::TargetUPM(int index)
{
    // Проверка границ индекса
    if (index < 0 || index >= 4) return 0;

    double Result = 0;
    switch (CoverageUnits[index]) {
    case 0: // acres
        if (AppMode[index] == 1) {
            // Constant UPM
            double HPM = swidth * cMinUPMSpeed[index] / 600.0;
            // Проверка деления на ноль
            if (HPM > 0.0001) {
                Result = TargetRate[index] * HPM * 2.47;
            }
        } else {
            // section controlled UPM
            Result = TargetRate[index] * HectaresPerMinute * 2.47;
        }
        break;

    case 1: // hectares
        if (AppMode[index] == 1) {
            // Constant UPM
            double HPM = swidth * cMinUPMSpeed[index] / 600.0;
            if (HPM > 0.0001) {
                Result = TargetRate[index] * HPM;
            }
        } else {
            // section controlled UPM
            Result = TargetRate[index] * HectaresPerMinute;
        }
        break;

    case 2: // minutes
        Result = TargetRate[index];
        break;

    default: // hours
        Result = TargetRate[index] / 60;
        break;
    }

    if (ProdDensity[index] > 0) {
        Result /= ProdDensity[index];
    }
    return Result;
}

double RateControl::RateApplied(int index)
{
    // Проверка границ индекса
    if (index < 0 || index >= 4) return 0;

    HectaresPerMinute = width * cMinUPMSpeed[index] / 600.0;
    double Result = 0;

    switch (CoverageUnits[index]) {
    case 0: // acres
        if (AppMode[index] == 1) {
            // Constant UPM
            double HPM = swidth * cMinUPMSpeed[index] / 600.0;
            // Правильное условие и проверка деления на ноль
            if (HPM > 0.0001) {
                Result = appRate[index] / (HPM * 2.47);
            }
        } else if (AppMode[index] == 0 || AppMode[index] == 2) {
            // Правильное условие
            if (HectaresPerMinute > 0.0001) {
                Result = appRate[index] / (HectaresPerMinute * 2.47);
            }
        } else {
            // Document target rate
            Result = TargetRate[index];
        }
        break;

    case 1: // hectares
        if (AppMode[index] == 1) {
            double HPM = swidth * cMinUPMSpeed[index] / 600.0;
            if (HPM > 0.0001) {
                Result = appRate[index] / HPM;
            }
        } else if (AppMode[index] == 0 || AppMode[index] == 2) {
            if (HectaresPerMinute > 0.0001) {
                Result = appRate[index] / HectaresPerMinute;
            }
        } else {
            Result = TargetRate[index];
        }
        break;

    case 2: // minutes
        if (AppMode[index] == 3) {
            Result = TargetRate[index];
        } else {
            Result = appRate[index];
        }
        break;

    default: // hours
        if (AppMode[index] == 3) {

            Result = TargetRate[index];
        } else {
            Result = appRate[index] * 60;
        }
        break;
    }

    // Fallback: if result is 0 but we have actual appRate, return it directly
    // This handles cases where width/speed are not configured yet
    if (Result == 0 && appRate[index] > 0) {
        Result = appRate[index];
    }

    return Result;
}

double RateControl::effectiveSpeed() const
{
    if (m_useWheelSpeed)
        return wheelSpeed[m_currentProductIndex];
    return speed;
}

double RateControl::MinUPMSpeed(int index)
{
    // Проверка границ индекса
    if (index < 0 || index >= 4) return 0;

    double spd = effectiveSpeed();
    // Скорость не отсекается только по фактическому движению; без симуляции
    // (как было в калибровке) используем реальную скорость.
    if (spd < minSpeed[index])
        return 0;
    else
        return spd;
}

double RateControl::MinUPM(int index)
{
    // Проверка границ индекса
    if (index < 0 || index >= 4) return 0;

    if (cTargetUPM[index] != 0 && cTargetUPM[index] < minUPM[index])
        return minUPM[index];
    else
        return cTargetUPM[index];
}

void RateControl::loadSettings(int index)
{
    if (index < 0 || index >= 4) return;

    QVector<int> rateSettings;

    switch (index) {
    case 0:
        rateSettings = SettingsManager::instance()->rate_confProduct0();
        break;
    case 1:
        rateSettings = SettingsManager::instance()->rate_confProduct1();
        break;
    case 2:
        rateSettings = SettingsManager::instance()->rate_confProduct2();
        break;
    case 3:
        rateSettings = SettingsManager::instance()->rate_confProduct3();
        break;
    }

    if (rateSettings.size() >= 15) {
        ProdDensity[index] = rateSettings[1];
        OnScreen[index] = rateSettings[2];
        pidscale[index] = rateSettings[8];
        MeterCal[index] = rateSettings[9];
        TargetRate[index] = rateSettings[10];
        AppMode[index] = rateSettings[11];
        ControlType[index] = rateSettings[12];
        CoverageUnits[index] = rateSettings[13];
        minSpeed[index] = rateSettings[14];
        minUPM[index] = rateSettings[15];
        if ((int)rateSettings.size() >= 18)
            QuantityUnit[index] = rateSettings[17];
        else
            QuantityUnit[index] = 0;
    }

    // Обновляем модель после загрузки настроек
    cTargetUPM[index] = TargetUPM(index) * 10;
    updateModel(index);
}

void RateControl::onRateControlDataReady(const PGNParser::ParsedData &data)
{
    // Update data from RC modules

    if (!data.isValid) return;

    // PGN 240: RC Data
    if (data.pgnNumber == 240) {

        // Перезапускаем watchdog — PGN 240 пришёл
        m_dataWatchdog.start();
        m_dataTimeout = false;

        int moduleIndex = data.rateControlInData[0];

        if (moduleIndex >= 0 && moduleIndex < 4) {
            appRate[moduleIndex] = data.rateControlInData[1] / 10.0;
            Quantity[moduleIndex] = data.rateControlInData[2] / 10.0;
            PWMsetting[moduleIndex] = data.rateControlInData[3];
            SensorReceiving[moduleIndex] = data.rateControlInData[4];
            m_lastModuleDataMs[moduleIndex] = QDateTime::currentMSecsSinceEpoch();
            emit moduleOnlineChanged();

            // Don't reload settings from SettingsManager here — settings are loaded
            // once at init (initializeProducts) and on explicit refreshProduct().
            // Loading them on every PGN 240 causes ProdDensity to pick up any
            // transient values from QML/JS array interaction with the settings vector.
            // See: ProdDensity oscillation between 3694 and 6250.

            cTargetUPM[moduleIndex] = TargetUPM(moduleIndex) * 10;
            cRateApplied[moduleIndex] = RateApplied(moduleIndex);
            cSmoothRate[moduleIndex] = SmoothRate(moduleIndex);
            cCurrentRate[moduleIndex] = CurrentRate(moduleIndex);
            cMinUPMSpeed[moduleIndex] = MinUPMSpeed(moduleIndex);
            cMinUPM[moduleIndex] = MinUPM(moduleIndex);

            // Обновляем модель
            if (m_rcModel) {
                updateModel(moduleIndex);
            }

            modulesSend241(moduleIndex);

            // Rate alarm: только в авто-режиме, для текущего продукта
            if (aBtnState && moduleIndex == m_currentProductIndex) {
                if (SettingsManager::instance()->sound_isRCAlarmOn()) {
                    double targetUPM = cTargetUPM[moduleIndex] / 10.0;
                    double actualUPM = appRate[moduleIndex];

                    if (targetUPM > 5) {
                        double deviation = qAbs(actualUPM - targetUPM) / targetUPM;
                        bool isDeviated = deviation > 0.2 && qAbs(actualUPM - targetUPM) > 5;

                        if (isDeviated) {
                            m_alarmTimer += 0.1;
                        } else {
                            m_alarmTimer = 0;
                        }

                        bool shouldAlarm = m_alarmTimer >= 3.0;

                        if (shouldAlarm && !m_isRateAlarming) {
                            m_isRateAlarming = true;
                            QString msg = actualUPM > targetUPM
                                ? tr("High Rate! Increase speed!")
                                : tr("Low Rate! Reduce speed!");
                            Backend::instance()->timedMessage(3000, msg, tr("Rate Alarm"));
                            emit rateAlarmChanged();
                        } else if (!shouldAlarm && m_isRateAlarming) {
                            m_isRateAlarming = false;
                            emit rateAlarmChanged();
                        }
                    } else {
                        m_alarmTimer = 0;
                    }
                } else {
                    m_alarmTimer = 0;
                    if (m_isRateAlarming) {
                        m_isRateAlarming = false;
                        emit rateAlarmChanged();
                    }
                }
            }
        }
    }
}

void RateControl::modulesSend241(int index)
{
    if (index < 0 || index >= 4) return;

    // Rate limit PGN 241 sends per index to 1 Hz
    static QElapsedTimer lastSend[4];
    if (index >= 0 && index < 4 && lastSend[index].isValid() && lastSend[index].elapsed() < 1000) return;
    lastSend[index].start();

    CPGN_F1 &p_241 = ModuleComm::instance()->p_241;
    p_241.pgn[CPGN_F1::ID] = index; // Используем индекс

    // === Calibration path ===
    // Однофазная калибровка: все секции принудительно открыты (ForceSectionsOn),
    // модуль льёт на фиксированном ШИМ (m_calPWM). «Выход на режим» (авто-PID,
    // подбор PWM по скорости) убран.
    if (m_calPowerOn && index == m_currentProductIndex) {
        int cmd = (1 << 4); // MasterOn

        if (m_calRunning) {
            // running: calibration on, manual PWM 200
            cmd |= (1 << 7);                 // CalibrationOn
            p_241.pgn[CPGN_F1::ManualPWM] = (char)((int)m_calPWM / 2);
        } else {
            // stopped: park the sensor (master on, auto on, zero rate) so the
            // PID stays gated off; sections are closed by RestoreSectionState().
            cmd |= (1 << 6);                 // AutoOn
        }

        p_241.pgn[CPGN_F1::RateSetLo] = 0;
        p_241.pgn[CPGN_F1::RateSetHI] = 0;
        p_241.pgn[CPGN_F1::FlowCalLO] = (char)((int)MeterCal[index] * 10);
        p_241.pgn[CPGN_F1::FlowCalHI] = (char)(((int)MeterCal[index] * 10) >> 8);
        p_241.pgn[CPGN_F1::Command] = cmd;

        AgIOService::instance()->sendPgn(p_241.pgn);
        m_resetQuantity[index] = false;
        return;
    }

    p_241.pgn[CPGN_F1::RateSetLo] = (char)((int)cMinUPM[index]); // target rate
    p_241.pgn[CPGN_F1::RateSetHI] = (char)((int)cMinUPM[index] >> 8);
    p_241.pgn[CPGN_F1::FlowCalLO] = (char)((int)MeterCal[index] * 10);
    p_241.pgn[CPGN_F1::FlowCalHI] = (char)(((int)MeterCal[index] * 10) >> 8);
    p_241.pgn[CPGN_F1::Command] = Command(index);
    // PWM уходит только в ручном режиме — остаточные значения не забивают контроллер
    p_241.pgn[CPGN_F1::ManualPWM] = (char)(mBtnState ? ManualPWM[index]/2 : 0);

    AgIOService::instance()->sendPgn(p_241.pgn);

    m_resetQuantity[index] = false;

}

void RateControl::resetQuantity(int index)
{
    if (index < 0 || index >= 4) return;
    m_resetQuantity[index] = true;
    Quantity[index] = 0;
    updateModel(index);
}

void RateControl::onWheelSpeedDataReady(const PGNParser::ParsedData &data)
{
    if (!data.isValid) return;

    if (data.pgnNumber == 243) {
        for (int i = 0; i < 4; i++) {
            if (data.wheelSpeed[i] > 0.0) {
                wheelSpeed[i] = data.wheelSpeed[i];
            }
        }
    }
}

void RateControl::setUseWheelSpeed(bool on)
{
    if (m_useWheelSpeed == on) return;
    m_useWheelSpeed = on;
    SettingsManager::instance()->setRate_speedSource(on ? 1 : 0);
    emit speedSourceChanged();
}

void RateControl::setSpeedSource(int src)
{
    setUseWheelSpeed(src == 1);
}


void RateControl::updateModel(int index)
{
    if (index < 0 || index >= 4) return;

    // Проверяем валидность индекса в модели
    if (!m_rcModel || index >= m_rcModel->count()) return;

    // Получаем данные из Settings для имени
    QString productName = getProductNameFromSettings(index);
    bool isActive = SensorReceiving[index];

    // ОБНОВЛЯЕМ ВСЕ ДАННЫЕ В МОДЕЛИ
    m_rcModel->updateName(index, productName);
    m_rcModel->updateSetRate(index, TargetRate[index]);
    m_rcModel->updateSmoothRate(index, cSmoothRate[index]);
    m_rcModel->updateActualRate(index, cCurrentRate[index]);
    m_rcModel->updateQuantity(index, Quantity[index]);
    m_rcModel->updatePWM(index, ManualPWM[index]);  // Используем ManualPWM
    m_rcModel->updateActualPWM(index, PWMsetting[index]);
    m_rcModel->updateIsActive(index, isActive);
    m_rcModel->updateTargetUPM(index, cTargetUPM[index] / 10.0);
    m_rcModel->updateAppliedUPM(index, appRate[index]);

    if (index == m_currentProductIndex)
        emit currentProductDataChanged();

    // qDebug(rc_log) << "RateControl::updateModel - Index:" << index
    //            << "Name:" << productName
    //            << "SetRate:" << TargetRate[index]
    //            << "PWM:" << ManualPWM[index]
    //            << "Active:" << isActive;
}

void RateControl::setCurrentProductIndex(int index)
{
    if (index >= 0 && index < 4 && m_currentProductIndex != index) {
        m_currentProductIndex = index;
        emit currentProductIndexChanged(index);

        // Обновляем данные для выбранного продукта
        updateModel(index);
    }
}

QVariantMap RateControl::currentProductData() const
{
    if (!m_rcModel) return QVariantMap();
    return m_rcModel->get(m_currentProductIndex);
}

// Q_INVOKABLE методы для QML
void RateControl::increaseSetRate(int index, double step)
{
    if (index < 0 || index >= 4 || !m_rcModel) return;

    TargetRate[index] += step;

    SettingsManager* manager = SettingsManager::instance();

    // Получаем текущий вектор настроек
    QVector<int> settings;

    switch (index) {
    case 0: settings = manager->rate_confProduct0(); break;
    case 1: settings = manager->rate_confProduct1(); break;
    case 2: settings = manager->rate_confProduct2(); break;
    case 3: settings = manager->rate_confProduct3(); break;
    }

    if (settings.size() <= 10) {
        settings.resize(11); // Увеличиваем размер до 11 элементов
        // Заполняем нулями новые элементы, если нужно
        for (int i = settings.size(); i < 10; i++) {
            settings.append(0.0);
        }
    }

    // Изменяем только 10-й элемент (индекс 10)
    settings[10] = TargetRate[index];

    // Сохраняем измененный вектор обратно
    switch (index) {
    case 0: manager->setRate_confProduct0(settings); break;
    case 1: manager->setRate_confProduct1(settings); break;
    case 2: manager->setRate_confProduct2(settings); break;
    case 3: manager->setRate_confProduct3(settings); break;
    }

    // Обновляем модель
    m_rcModel->updateSetRate(index, TargetRate[index]);
    updateModel(index);

    qDebug(rc_log) << "Increased set rate for product" << index
                   << "by" << step << "New rate:" << TargetRate[index];
}

void RateControl::decreaseSetRate(int index, double step)
{
    if (index < 0 || index >= 4 || !m_rcModel) return;

    TargetRate[index] -= step;

    SettingsManager* manager = SettingsManager::instance();

    // Получаем текущий вектор настроек
    QVector<int> settings;

    switch (index) {
    case 0: settings = manager->rate_confProduct0(); break;
    case 1: settings = manager->rate_confProduct1(); break;
    case 2: settings = manager->rate_confProduct2(); break;
    case 3: settings = manager->rate_confProduct3(); break;
    }

    if (settings.size() <= 10) {
        settings.resize(11); // Увеличиваем размер до 11 элементов
        // Заполняем нулями новые элементы, если нужно
        for (int i = settings.size(); i < 10; i++) {
            settings.append(0.0);
        }
    }

    // Изменяем только 10-й элемент (индекс 10)
    settings[10] = TargetRate[index];

    // Сохраняем измененный вектор обратно
    switch (index) {
    case 0: manager->setRate_confProduct0(settings); break;
    case 1: manager->setRate_confProduct1(settings); break;
    case 2: manager->setRate_confProduct2(settings); break;
    case 3: manager->setRate_confProduct3(settings); break;
    }

    // Обновляем модель
    m_rcModel->updateSetRate(index, TargetRate[index]);
    updateModel(index);

    qDebug(rc_log) << "Increased set rate for product" << index
                   << "by" << step << "New rate:" << TargetRate[index];
}

// Метод для обновления всех продуктов
void RateControl::updateAllProducts()
{
    if (!m_rcModel) return;

    for (int i = 0; i < 4 && i < m_rcModel->count(); ++i) {
        updateModel(i);
    }
}

// === Calibration (norm/flow) ===
// Ported from AOG_RC clsCalibrate.cs / frmMenuCalibrate.cs.
//
// Однофазная калибровка по сценарию оператора:
//  - «Старт калибровки»: принудительно открываем все секции (ForceSectionsOn),
//    модулю уходит команда CalibrationOn + фиксированный ШИМ (m_calPWM = 200);
//    «выход на режим» (авто-PID под уставку) удалён, скорость не участвует.
//  - Вылив идёт; накапливаются импульсы расходомера.
//  - «Стоп»: закрываем секции (RestoreSectionState) — вылив прекращается,
//    фиксируем число импульсов.
//  - Вводим применённый объём -> новый MeterCal = пульсы / объём.
//  - «Сохранить калибровку»: пишем новый MeterCal (slot 9) и выходим.
// Пульсы считаются как прирост AccQty (PGN 240) * MeterCal —
// как в оригинале Product.Pulses() = UnitsApplied * MeterCal.

void RateControl::calibrateStart(int index)
{
    if (index < 0 || index >= 4) return;
    if (m_currentProductIndex != index) setCurrentProductIndex(index);
    if (m_calRunning) return;

    // Нельзя начинать калибровку, если модуль этого продукта не присылает данные
    if (!moduleOnline(index)) {
        qDebug() << "calibrateStart: module" << index << "offline - calibration blocked";
        emit calStateChanged();
        return;
    }

    // Вход в режим калибровки (первый раз в этой сессии)
    if (!m_calPowerOn) {
        SetCalRunState(true);
        m_calPowerOn = true;
    }

    // Всегда открываем секции заново (после «Стоп» они были закрыты)
    SaveSectionState();
    ForceSectionsOn();
    // В обычном режиме машину PGN с секциями FormGPS шлёт только при запущенном
    // задании — во время калибровки задание может отсутствовать, поэтому шлём сами
    sendCalSections();

    m_calRunning = true;
    m_calPhase = 1;                  // идёт вылив
    m_calQuantityStart = Quantity[index];
    m_calMeasuredAmount = 0;
    m_calPulseCount = 0;
    m_calExpectedAmount = 0;
    m_calMeterCal = MeterCal[index];

    m_calTimer.start();
    emit calStateChanged();
    emit calDataChanged();
    modulesSend241(index);
}

void RateControl::calibrateStop(int index)
{
    if (index < 0 || index >= 4) return;
    m_calTimer.stop();
    m_calRunning = false;
    m_calPhase = 2;                  // ввод применённого объёма

    // финальное число импульсов
    double qty = Quantity[index];
    double delta = qty - m_calQuantityStart;
    if (delta < 0) delta = 0;        // quantity was reset
    m_calPulseCount = delta * MeterCal[index];
    if (MeterCal[index] > 0)
        m_calExpectedAmount = m_calPulseCount / MeterCal[index];
    else
        m_calExpectedAmount = 0;

    // закрываем секции — вылив прекращается (клапан может удерживать положение)
    RestoreSectionState();
    sendCalSections();
    emit calStateChanged();
    emit calDataChanged();
    modulesSend241(index);
    qDebug() << "calibrateStop: qty=" << qty
             << "delta=" << delta
             << "meterCal=" << MeterCal[index]
             << "pulses=" << m_calPulseCount
             << "expected=" << m_calExpectedAmount;
}

void RateControl::calibrateSave(int index)
{
    if (index < 0 || index >= 4) return;
    // Новый калибр. фактор = пульсы / применённый объём (если объём введён)
    double newCal = (m_calMeasuredAmount > 0)
        ? m_calPulseCount / m_calMeasuredAmount
        : m_calMeterCal;
    if (newCal <= 0) newCal = MeterCal[index];

    QVector<int> s;
    switch (index) {
    case 0: s = SettingsManager::instance()->rate_confProduct0(); break;
    case 1: s = SettingsManager::instance()->rate_confProduct1(); break;
    case 2: s = SettingsManager::instance()->rate_confProduct2(); break;
    case 3: s = SettingsManager::instance()->rate_confProduct3(); break;
    }
    // meter cal at slot 9 (as read by loadSettings/modulesSend241)
    if (s.size() >= 10) s[9] = (int)newCal;
    switch (index) {
    case 0: SettingsManager::instance()->setRate_confProduct0(s); break;
    case 1: SettingsManager::instance()->setRate_confProduct1(s); break;
    case 2: SettingsManager::instance()->setRate_confProduct2(s); break;
    case 3: SettingsManager::instance()->setRate_confProduct3(s); break;
    }
    // make the new cal factor effective immediately
    MeterCal[index] = newCal;

    // выход из режима калибровки
    m_calTimer.stop();
    m_calRunning = false;
    m_calPhase = 0;
    RestoreSectionState();
    m_calPowerOn = false;

    // возвращаем ручной режим RC, заданный оператором до калибровки
    setManualMode(m_calManualModeSave);

    // сразу применяем новый FlowCal на модуле (нормальная ветка с новым MeterCal)
    modulesSend241(index);
    sendCalSections();
    emit calStateChanged();
    emit calDataChanged();
}

void RateControl::calibrateCancel(int index)
{
    if (index < 0 || index >= 4) return;
    m_calTimer.stop();
    if (m_calPowerOn) {
        RestoreSectionState();
        sendCalSections();
    }
    m_calPowerOn = false;
    m_calRunning = false;
    m_calPhase = 0;

    // возвращаем ручной режим RC, заданный оператором до калибровки
    setManualMode(m_calManualModeSave);

    RestoreCalState();
    emit calStateChanged();
    emit calDataChanged();
    modulesSend241(index);
}

// periodic calibration update (ports clsCalibrate.Update + CTimer_Tick)
void RateControl::CalUpdate()
{
    int idx = m_currentProductIndex;
    if (!m_calPowerOn || !m_calRunning) return;

    // Pulse count = accumulated qty delta * MeterCal (as in original Pulses())
    double qty = Quantity[idx];
    double delta = qty - m_calQuantityStart;
    if (delta < 0) delta = 0; // quantity was reset
    m_calPulseCount = delta * MeterCal[idx];
    if (MeterCal[idx] > 0)
        m_calExpectedAmount = m_calPulseCount / MeterCal[idx];
    else
        m_calExpectedAmount = 0;

    emit calDataChanged();
    modulesSend241(idx);
    sendCalSections();
}

void RateControl::SetCalRunState(bool on)
{
    int idx = m_currentProductIndex;
    if (idx < 0 || idx >= 4) return;

    if (on) {
        // save non-calibration state and enter calibration mode
        m_calRunning = false;
        m_calPhase = 0;
        m_calMeterCal = MeterCal[idx];
        m_calMeasuredAmount = 0;

        // Калибровка: RC переводится в ручной режим, чтобы модуль лил
        // на фиксированном ШИМ (PWM 200). При выходе состояние вернём.
        m_calManualModeSave = m_manualMode;
        setManualMode(true);
    } else {
        RestoreCalState();
    }
}

void RateControl::RestoreCalState()
{
    m_calTimer.stop();
    m_calRunning = false;
    m_calPhase = 0;
    m_calPulseCount = 0;
    m_calExpectedAmount = 0;
    m_calMeasuredAmount = 0;
}

// Отправляем модулю машину PGN (p_239, байты sc1to8/sc9to16) с текущими состояниями
// секций. В рабочем режиме его отправляет FormGPS только при запущенном задании
// (formgps_position.cpp), поэтому во время калибровки задание может отсутствовать
// и секции до модуля не доходили — здесь шлём сами, чтобы клапаны реально открылись.
void RateControl::sendCalSections()
{
    int sc1To8 = 0, sc9To16 = 0;
    int toolIndex = SettingsManager::instance()->tool_isTBT() ? 1 : 0;

    if (Tool *tool = Tools::instance()->toolAt(toolIndex)) {
        SectionButtonsModel *model = tool->sectionButtonsModel();
        if (model) {
            for (int j = 0; j < model->count(); ++j) {
                SectionButtonsModel::ButtonState bs = model->rowAt(j);
                if (bs.state != SectionState::On) continue;
                if (bs.index < 8) sc1To8 |= (1 << bs.index);
                else sc9To16 |= (1 << (bs.index - 8));
            }
        }
    }

    CPGN_EF &p_239 = ModuleComm::instance()->p_239;
    p_239.pgn[CPGN_EF::sc1to8] = (char)sc1To8;
    p_239.pgn[CPGN_EF::sc9to16] = (char)sc9To16;
    AgIOService::instance()->sendPgn(p_239.pgn);
    emit ModuleComm::instance()->p_239_changed();
}

// Сохраняем текущее состояние секций (мастер и каждый переключатель),
// чтобы вернуть его после калибровки
void RateControl::SaveSectionState()
{
    m_calSectionsSaved = false;
    int toolIndex = SettingsManager::instance()->tool_isTBT() ? 1 : 0;

    m_calSaveAutoBtn = MainWindowState::instance()->autoBtnState();
    m_calSaveManualBtn = MainWindowState::instance()->manualBtnState();
    m_calSaveSectionStates.clear();

    if (Tool *tool = Tools::instance()->toolAt(toolIndex)) {
        SectionButtonsModel *model = tool->sectionButtonsModel();
        if (model) {
            for (int i = 0; i < model->count(); ++i)
                m_calSaveSectionStates.append(model->rowAt(i));
            m_calSectionsSaved = true;
        }
    }
}

// Принудительно переводим все секции в ручной вкл (Manual On).
// В ручном режиме ctool форсирует sectionOnRequest=true независимо от скорости
// (см. ctool.cpp: "Manual on, force the section On"), поэтому секции открываются
// даже когда машина стоит на месте.
void RateControl::ForceSectionsOn()
{
    int toolIndex = SettingsManager::instance()->tool_isTBT() ? 1 : 0;
    Tools::instance()->setAllSectionButtonsToState(toolIndex, SectionButtonsModel::State::On);
    MainWindowState::instance()->set_autoBtnState(SectionState::Off);
    MainWindowState::instance()->set_manualBtnState(SectionState::On);
}

// Восстанавливаем сохранённое состояние секций после калибровки
void RateControl::RestoreSectionState()
{
    if (!m_calSectionsSaved) return;
    int toolIndex = SettingsManager::instance()->tool_isTBT() ? 1 : 0;

    if (Tool *tool = Tools::instance()->toolAt(toolIndex)) {
        SectionButtonsModel *model = tool->sectionButtonsModel();
        if (model) {
            for (const auto &bs : m_calSaveSectionStates) {
                if (bs.index >= 0 && bs.index < model->count())
                    model->setState(bs.index, bs.state);
            }
        }
    }

    MainWindowState::instance()->set_autoBtnState(m_calSaveAutoBtn);
    MainWindowState::instance()->set_manualBtnState(m_calSaveManualBtn);
    m_calSectionsSaved = false;
}

void RateControl::setCalMeasuredAmount(double v)
{
    // Только положительное значение (пустое/мусорное игнорируем)
    if (!(v > 0)) return;
    m_calMeasuredAmount = v;
    // NewMeterCal = PulseCount / MeasuredAmount (SetNewMeterCal)
    m_calMeterCal = m_calPulseCount / m_calMeasuredAmount;
    qDebug() << "setCalMeasuredAmount: v=" << v
             << "pulses=" << m_calPulseCount
             << "newMeterCal=" << m_calMeterCal;
    emit calDataChanged();
}

// Метод для принудительного обновления продукта
void RateControl::refreshProduct(int index)
{
    if (index < 0 || index >= 4) return;

    loadSettings(index);
    updateModel(index);
}
