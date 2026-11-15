#ifndef RateControl_H
#define RateControl_H

#include <QObject>
#include <QVariant>
#include <QVariantList>
#include <QTimer>
#include <QElapsedTimer>
#include "settingsmanager.h"
#include "pgnparser.h"
#include "rcmodel.h"
#include "simpleproperty.h"
#include "tools.h"
#include "mainwindowstate.h"
#include "sectionstate.h"

class RateControl : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    QMutex mutex;

protected:
    explicit RateControl(QObject *parent = nullptr);
    ~RateControl() override=default;

    //prevent copying
    RateControl(const RateControl &) = delete;
    RateControl &operator=(const RateControl &) = delete;

    static RateControl *s_instance;
    static QMutex s_mutex;
    static bool s_cpp_created;

public:
    static RateControl *instance();
    static RateControl *create (QQmlEngine *qmlEngine, QJSEngine *jsEngine);
    Q_PROPERTY(RCModel *rcModel READ rcModel CONSTANT)
    RCModel *rcModel() const { return m_rcModel; }
    RCModel *m_rcModel;

    // Заменяем currentProductId на currentProductIndex
    Q_PROPERTY(int currentProductIndex READ currentProductIndex WRITE setCurrentProductIndex NOTIFY currentProductIndexChanged)
    Q_PROPERTY(QVariantMap currentProductData READ currentProductData NOTIFY currentProductDataChanged)
    Q_PROPERTY(bool isRateAlarm READ isRateAlarm NOTIFY rateAlarmChanged)
    Q_PROPERTY(bool manualMode READ manualMode WRITE setManualMode NOTIFY manualModeChanged)
    Q_PROPERTY(bool useWheelSpeed READ useWheelSpeed WRITE setUseWheelSpeed NOTIFY speedSourceChanged)

    // Calibration state (norm/flow calibration, ported from AOG_RC clsCalibrate)
    Q_PROPERTY(bool calPowerOn READ calPowerOn NOTIFY calStateChanged)
    Q_PROPERTY(bool calRunning READ calRunning NOTIFY calStateChanged)
    Q_PROPERTY(int calPhase READ calPhase NOTIFY calStateChanged) // 0=idle,1=running(pour),2=measured amount entry
    Q_PROPERTY(double calPulseCount READ calPulseCount NOTIFY calDataChanged)
    Q_PROPERTY(double calExpectedAmount READ calExpectedAmount NOTIFY calDataChanged)
    Q_PROPERTY(double calMeasuredAmount READ calMeasuredAmount WRITE setCalMeasuredAmount NOTIFY calDataChanged)
    Q_PROPERTY(double calPWM READ calPWM NOTIFY calDataChanged)
    Q_PROPERTY(double calMeterCal READ calMeterCal NOTIFY calDataChanged)
    Q_PROPERTY(bool calModuleOnline READ calModuleOnline NOTIFY moduleOnlineChanged)

    Q_INVOKABLE void rate_bump(bool up, int ID);
    Q_INVOKABLE void setCurrentProductIndex(int index);
    Q_INVOKABLE void increaseSetRate(int index, double step = 10);
    Q_INVOKABLE void decreaseSetRate(int index, double step = 10);
    Q_INVOKABLE void refreshProduct(int index);
    Q_INVOKABLE void updateAllProducts();
    Q_INVOKABLE void resetQuantity(int index);

    // Calibration controls (norm/flow calibration)
    Q_INVOKABLE void calibrateStart(int index);     // enter cal mode + start pouring (PWM 200)
    Q_INVOKABLE void calibrateStop(int index);      // stop pouring, measure dispensed volume
    Q_INVOKABLE void calibrateSave(int index);      // save MeterCal (pulses / measured) and exit
    Q_INVOKABLE void calibrateCancel(int index);    // reset calibration state (like btnCancel)

    int currentProductIndex() const { return m_currentProductIndex; }
    QVariantMap currentProductData() const;
    bool isRateAlarm() const { return m_isRateAlarming; }
    bool manualMode() const { return m_manualMode; }
    void setManualMode(bool on);

    bool useWheelSpeed() const { return m_useWheelSpeed; }
    void setUseWheelSpeed(bool on);
    Q_INVOKABLE void setSpeedSource(int src); // 0=GPS, 1=Wheel
    double effectiveSpeed() const;            // selected source speed for rate calc (km/h)

    // Публичные поля для доступа извне
    int ModID;
    int ManualPWM[4];
    double cUPM;
    double Quantity[4];
    bool m_resetQuantity[4] = {false, false, false, false};
    double MeterCal[4];
    double RateSet;
    double actualRate;
    int ControlType[4];
    double TargetUPM(int ID);
    double RateApplied(int ID);
    double SmoothRate(int ID);
    double CurrentRate(int ID);
    int Command(int ID);
    double MinUPMSpeed(int ID);
    double MinUPM(int ID);
    void loadSettings(int ID);
    void modulesSend241(int ID);
    void updateModel(int ID);

    bool calPowerOn() const { return m_calPowerOn; }
    bool calRunning() const { return m_calRunning; }
    int calPhase() const { return m_calPhase; }
    double calPulseCount() const { return m_calPulseCount; }
    double calExpectedAmount() const { return m_calExpectedAmount; }
    double calMeasuredAmount() const { return m_calMeasuredAmount; }
    double calPWM() const { return m_calPWM; }
    double calMeterCal() const { return m_calMeterCal; }
    Q_INVOKABLE void setCalMeasuredAmount(double v);
    bool isCalibrating() const { return m_calPowerOn; }
    bool calModuleOnline() const;
    bool moduleOnline(int index) const;
    Q_INVOKABLE QString quantityUnitAbbr(int index) const;

    int PWMsetting[4];
    bool SensorReceiving[4];
    bool aBtnState;
    bool mBtnState;
    double cRateApplied[4];
    double cSmoothRate[4];
    double cCurrentRate[4];
    double cTargetUPM[4];
    double cMinUPMSpeed[4];
    double cMinUPM[4];
    double speed; //For now filled in by formGPS.
    double wheelSpeed[4] = {0.0, 0.0, 0.0, 0.0}; // km/h from wheel sensor (PGN 243)
    double width; // tool width section control
    double swidth; // tool width fot constant upm

private:
    // Вспомогательные методы
    void initializeProducts();
    QString getProductNameFromSettings(int index);
    void updateModeState();

    bool ProductOn(int ID);
    int OnScreen[4];
    int kp;
    int ki;
    int kd;
    int minpwm;
    int maxpwm;
    int pidscale[4];
    int rateSensor;
    double TargetRate[4] {100,200,200,240};
    double HectaresPerMinute;
    int CoverageUnits[4];
    int AppMode[4];
    int QuantityUnit[4]; // единица количества/массы: 0=л,1=гал,2=кг,3=г,4=lb,5=об (слот 17)
    double appRate[4];
    double minSpeed[4];
    double minUPM[4];
    double ProdDensity[4];
    bool cEnableProdDensity = false;
    int m_currentProductIndex = 0; // Заменяем на индекс

    QTimer m_dataWatchdog;
    bool m_dataTimeout = false;
    bool m_isRateAlarming = false;
    double m_alarmTimer = 0;
    bool m_manualMode = false;
    bool m_useWheelSpeed = false;

    // Calibration state (norm/flow calibration)
    bool m_calPowerOn = false;
    bool m_calRunning = false;
    int m_calPhase = 0;          // 0=idle,1=running(pour),2=measured amount entry
    double m_calPulseCount = 0;
    double m_calExpectedAmount = 0;
    double m_calMeasuredAmount = 0;
    double m_calPWM = 200;                          // fixed pour PWM during calibration
    double m_calMeterCal = 0;
    double m_calQuantityStart = 0;  // Accumulated qty (AccQty) at step start
    bool m_calManualModeSave = false; // заданный оператором ручной режим RC до калибровки
    QTimer m_calTimer;

    // Актуальность данных модуля: метка времени последнего PGN 240 (мс)
    qint64 m_lastModuleDataMs[4] = {0, 0, 0, 0};

    // Восстановление состояния секций при калибровке (переводим все секции в ручной вкл)
    bool m_calSectionsSaved = false;
    SectionState::State m_calSaveAutoBtn = SectionState::Off;
    SectionState::State m_calSaveManualBtn = SectionState::Off;
    QVector<SectionButtonsModel::ButtonState> m_calSaveSectionStates;

    void SaveSectionState();
    void RestoreSectionState();
    void ForceSectionsOn();
    void sendCalSections();

    void CalUpdate();            // periodic update (ports clsCalibrate.Update)
    void RestoreCalState();
    void SetCalRunState(bool on);

signals:
    void currentProductIndexChanged(int index);
    void currentProductDataChanged();
    void rateAlarmChanged();
    void manualModeChanged();
    void calStateChanged();
    void calDataChanged();
    void speedSourceChanged();
    void moduleOnlineChanged();

public slots:
    void onRateControlDataReady(const PGNParser::ParsedData& data);
    void onWheelSpeedDataReady(const PGNParser::ParsedData& data);
};

#endif // RateControl_H
