#include "agioservice.h"
#include "canbridge.h"
#include "settingsmanager.h"
#include "formgps.h"
#include "backend/backend.h"
#include <QDebug>
#include <QLoggingCategory>
#include <QCoreApplication>
#include <QStandardPaths>
#include <QDir>
#include <QElapsedTimer>
#include <QHostInfo>
#include <QDateTime>
#include <QRegularExpression>

#ifdef Q_OS_ANDROID
#include <QJniObject>
#endif

#ifdef Q_OS_ANDROID
namespace {
const char* kQtAndroidServiceClass = "org/qtagopengps/service/QtAndroidService";

QString androidBuildField(const char* fieldName) {
    QJniObject value = QJniObject::getStaticObjectField("android/os/Build", fieldName, "Ljava/lang/String;");
    return value.isValid() ? value.toString() : QString();
}

bool isSupportedAndroidServiceModel() {
    const QString model = androidBuildField("MODEL");
    const QString device = androidBuildField("DEVICE");
    return model.compare("Device", Qt::CaseInsensitive) == 0
           || device.compare("Device", Qt::CaseInsensitive) == 0;
}

QJniObject androidContext() {
    QJniObject context = QJniObject::callStaticObjectMethod(
        "org/qtproject/qt/android/QtNative",
        "context",
        "()Landroid/content/Context;");
    if (context.isValid()) {
        return context;
    }

    QJniObject activity = QJniObject::callStaticObjectMethod(
        "org/qtproject/qt/android/QtNative",
        "activity",
        "()Landroid/app/Activity;");
    return activity;
}

void startQtAndroidServiceIfNeeded() {
    if (!isSupportedAndroidServiceModel()) {
        qDebug() << "QtAndroidService start skipped: unsupported model/device"
                 << "MODEL=" << androidBuildField("MODEL")
                 << "DEVICE=" << androidBuildField("DEVICE");
        return;
    }

    QJniObject context = androidContext();
    if (!context.isValid()) {
        qWarning() << "QtAndroidService start skipped: invalid Android context";
        return;
    }

    QJniObject::callStaticMethod<void>(
        kQtAndroidServiceClass,
        "startQtAndroidService",
        "(Landroid/content/Context;)V",
        context.object());
    qDebug() << "QtAndroidService start requested for supported model Device";
}

void stopQtAndroidServiceIfNeeded() {
    QJniObject context = androidContext();
    if (!context.isValid()) {
        qWarning() << "QtAndroidService stop skipped: invalid Android context";
        return;
    }

    QJniObject::callStaticMethod<void>(
        kQtAndroidServiceClass,
        "stopQtAndroidService",
        "(Landroid/content/Context;)V",
        context.object());
    qDebug() << "QtAndroidService stop requested";
}
}
#endif

void AgIOService::stopAndroidForegroundService()
{
#ifdef Q_OS_ANDROID
    stopQtAndroidServiceIfNeeded();
#else
    qDebug() << "stopAndroidForegroundService: no-op on non-Android platform";
#endif
}

// Phase 6.0.24: Logging category definition for selective debug logging
// Usage: qCDebug(agioservice) << "message"; instead of qDebug()
// Control via main.cpp: agioservice.debug=true|false
Q_LOGGING_CATEGORY(agioservice, "agioservice")

AgIOService *AgIOService::s_instance = nullptr;
QMutex AgIOService::s_mutex;
bool AgIOService::s_cpp_created = false;

// SomcoSoftware approach: Qt manages the singleton automatically

AgIOService::AgIOService(QObject *parent)
    : QObject(parent)
    // RECTANGLE PATTERN: All Q_OBJECT_BINDABLE_PROPERTY members auto-initialized
    // No manual initialization needed for: m_latitude, m_longitude, m_heading, etc.
    // Rectangle Pattern handles initialization automatically with default values
    // Phase 6.0.21: m_easting, m_northing removed (stored in FormGPS now)
    // Configuration variables removed - use SettingsManager::instance() directly
    // Phase 6.0.21: m_gpsThread removed (GPSWorker deleted)
    // Phase 6.0.24: m_udpThread removed (event-driven socket in main thread)
    // Phase DeviceInterface: SerialWorker replaced with DeviceManager
    , m_ntripThread(nullptr)
    // Phase 6.0.21: m_gpsWorker removed (GPSWorker deleted)
    // Phase 6.0.24: m_udpWorker removed (event-driven socket in main thread)
    // Phase DeviceInterface: DeviceManager handles serial in main thread (no thread needed)
    , m_ntripWorker(nullptr)
    , m_deviceManager(nullptr)
    , m_traffic(nullptr)  // Phase 6.0.21.2: Initialized FIRST (matches .h line 794 order)
    , m_satelliteModel(nullptr)  // Satellite info model
    , m_pgnParser(nullptr)  // Phase 6.0.21: Centralized NMEA + PGN parser
    , m_heartbeatTimer(nullptr)
    , m_moduleStatusUpdateTimer(nullptr)  // PHASE 6.0.22: Throttle property updates
    , m_pendingModuleUpdates(false)
    , m_initialized(false)
    , m_ready(false)  // ✅ Phase 6.0.21.3: QML guard - will be set true after full initialization
    , m_cachedAvailablePorts()       // Empty port list initially
    , m_cachedPortNames()           // Empty port names map
    , m_cachedBaudRates()           // Empty baud rates map
{
    // ✅ Phase 6.0.21.3: Create CTraffic immediately (Main Thread)
    // CRITICAL: Must be first line in constructor body to prevent QML nullptr access
    // NO PARENT (nullptr) for explicit lifecycle management
    m_traffic = new CTraffic(nullptr);
    qDebug() << "✅ CTraffic created in Main Thread (thread-safe for QML)";

    // Satellite model for GPS info display - create singleton for QML
    m_satelliteModel = SatelliteModel::instance();
    if (!m_satelliteModel) {
        SatelliteModel::s_instance = new SatelliteModel(this);
        m_satelliteModel = SatelliteModel::s_instance;
    }
    qCDebug(agioservice) << "✅ SatelliteModel ready:" << m_satelliteModel;
    qCDebug(agioservice) << "🔍 AgIOService GPS data path - checking if data arrives...";

    qDebug() << "🔧 AgIOService constructor - Main Thread:" << QThread::currentThread();
    
    qDebug() << "🏗️ AgIOService singleton constructor called, parent:" << parent;
    
    // Initialize AgIO-specific settings - now via SettingsManager (thread-safe)
    // Uses unified QtAgOpenGPS.ini via SettingsManager
    qDebug() << "📁 AgIOService now uses SettingsManager for thread-safe settings";
    
    // Initialize heartbeat timer
    m_heartbeatTimer = new QTimer(this);
    m_heartbeatTimer->setInterval(1000); // 1Hz heartbeat
    connect(m_heartbeatTimer, &QTimer::timeout, this, &AgIOService::logDebugInfo);

    // PHASE 6.0.22: Initialize module status update timer (throttle QML property updates)
    m_moduleStatusUpdateTimer = new QTimer(this);
    m_moduleStatusUpdateTimer->setInterval(1000); // 1Hz update rate - aligns with frequency calculation window
    m_moduleStatusUpdateTimer->setSingleShot(false);
    connect(m_moduleStatusUpdateTimer, &QTimer::timeout, this, &AgIOService::applyPendingModuleUpdates);

    // PHASE 6.0.22.12: Initialize module ping timer (sends PGN 200 hello every second for ModSim compatibility)
    m_modulePingTimer = new QTimer(this);
    m_modulePingTimer->setInterval(1000); // 1Hz - matches C# AgIO OneSecondLoop
    m_modulePingTimer->setSingleShot(false);
    connect(m_modulePingTimer, &QTimer::timeout, this, &AgIOService::sendModuleHello);

    // Phase 6.0.21: Initialize centralized NMEA + PGN parser
    m_pgnParser = new PGNParser(this);
    qDebug() << "PGNParser initialized - centralized NMEA and PGN binary parsing ready";

    // Phase 6.0.24: Initialize UDP timers (main thread event-driven architecture)
    m_statusTimer = new QTimer(this);
    m_statusTimer->setInterval(2000);
    connect(m_statusTimer, &QTimer::timeout, this, &AgIOService::checkConnectionStatus);

    m_udpHeartbeatTimer = new QTimer(this);
    m_udpHeartbeatTimer->setInterval(5000);
    connect(m_udpHeartbeatTimer, &QTimer::timeout, this, &AgIOService::sendHeartbeat);

    m_trafficTimer = new QTimer(this);
    m_trafficTimer->setInterval(2000);
    connect(m_trafficTimer, &QTimer::timeout, this, &AgIOService::doTraffic);

    m_discoveryTimer = new QTimer(this);
    m_discoveryTimer->setInterval(2000);
    connect(m_discoveryTimer, &QTimer::timeout, this, &AgIOService::broadcastHello);

    m_timeoutTimer = new QTimer(this);
    m_timeoutTimer->setInterval(10000);
    connect(m_timeoutTimer, &QTimer::timeout, this, &AgIOService::checkModuleTimeouts);

    m_subnetScanTimer = new QTimer(this);
    m_subnetScanTimer->setInterval(5000);
    m_subnetScanTimer->setSingleShot(true);
    connect(m_subnetScanTimer, &QTimer::timeout, this, [this]() {
        m_currentSubnetIndex++;
        scanAllSubnets();
    });

    m_heartbeatMonitorTimer = new QTimer(this);
    m_heartbeatMonitorTimer->setInterval(5000);
    connect(m_heartbeatMonitorTimer, &QTimer::timeout, this, &AgIOService::checkModuleHeartbeats);

    m_nmeaRelayTimer = new QTimer(this);
    m_nmeaRelayTimer->setInterval(100);

    // Initialize common subnets for multi-subnet discovery
    m_commonSubnets << "192.168.1" << "192.168.2" << "192.168.3" << "192.168.4" << "192.168.5" << "192.168.0";

    // Initialize module status monitoring
    initializeModuleStatus();

    // Start traffic monitoring timer
    m_trafficTimer->start();

    qDebug() << "Phase 6.0.24: UDP timers initialized (event-driven main thread architecture)";

    // Phase 6.0.24: Initialize UDP state variables
    m_udpSocket = nullptr;
    m_tractorAddress = QHostAddress::Broadcast;  // Temporary - will be updated to subnet broadcast from SettingsManager
    m_tractorPort = 8888;                        // Default AgIO module port (PGN, autosteer, IMU)
    m_rtcmPort = 2233;                           // NTRIP/RTCM corrections port (AgOpenGPS standard)
    m_listenPort = 9999;                         // Default AgIO listen port
    m_yieldModuleAddress = QHostAddress::Broadcast;
    m_yieldModulePort = 8888;
    m_isRunning = false;
    m_isConnected = false;
    m_isUdpEnabled = false;
    m_lastDataTime = 0;
    m_dataTimeoutMs = 5000;

    // Phase 6.0.24: Initialize UDP statistics
    m_bytesReceived = 0;
    m_bytesSent = 0;
    m_packetsReceived = 0;
    m_packetsSent = 0;
    m_receiveRate = 0.0;
    m_sendRate = 0.0;

    // Phase 6.0.24: Initialize traffic counter variables (CRITICAL - prevents garbage values)
    m_udpOutBytes = 0;
    m_udpInBytes = 0;
    m_udpOutStartTime = 0;
    m_udpInStartTime = 0;
    m_udpOutPackets = 0;
    m_udpInPackets = 0;

    // Phase 6.0.24: Initialize delta tracking variables (Problem 9 fix)
    m_udpInBytesLast = 0;
    m_udpInPacketsLast = 0;
    m_udpOutBytesLast = 0;
    m_udpOutPacketsLast = 0;
    m_lastTrafficTime = 0;

    m_localCntrMachine = 99;      // 99 = disconnected (as per CTraffic initialization)
    m_localCntrBlockage = 99;
    m_localCntrRateControl = 99;
    m_localCntrSteer = 99;
    m_localCntrIMU = 99;
    m_localCntrYield = 99;
    m_localCntrPlough = 99;
    m_localCntrGPS = 99;
    m_localCntrUDPOut = 0;
    m_localCntrUDPIn = 0;
    m_localCntrUDPInBytes = 0;
    m_localUdpOutRate = 0.0;
    m_localUdpInRate = 0.0;
    m_localUdpOutFreq = 0.0;
    m_localUdpInFreq = 0.0;

    qDebug() << "Phase 6.0.24: UDP state and traffic variables initialized";

    // Connect SettingsManager feature_isAgIOOn signal to our toggle handler
    SettingsManager* settings = SettingsManager::instance();
    connect(settings, &SettingsManager::feature_isAgIOOnChanged, this, &AgIOService::onAgIOServiceToggled);

    // Open / close the implement CAN bus when a module transport switches to or from CAN
    connect(settings, &SettingsManager::can_interfaceChanged, this, &AgIOService::updateCanBridge);
    connect(settings, &SettingsManager::transport_blockageChanged, this, &AgIOService::updateCanBridge);
    connect(settings, &SettingsManager::transport_rateControlChanged, this, &AgIOService::updateCanBridge);
    connect(settings, &SettingsManager::transport_yieldChanged, this, &AgIOService::updateCanBridge);
    connect(settings, &SettingsManager::transport_machineChanged, this, &AgIOService::updateCanBridge);
    
    // Load default settings
    loadDefaultSettings();
    
    // Initialize immediately comme CTrack/CVehicle singleton pattern
    initialize();
    // CDC Architecture: Settings loaded automatically by SettingsManager

    // ✅ PHASE 5.1 DEBUG - Force save to create missing INI entries
    qDebug() << "🔧 Phase 5.1 - Forcing settings save to create INI entries...";

    // 🔍 DEBUG: Qt6 Pure Architecture - INI path managed internally by QSettings
    qDebug() << "📁 SettingsManager uses Qt6 automatic INI persistence";
    qDebug() << "📁 Expected INI Location: C:\\Users\\TheRedBoots\\Documents\\QtAgOpenGPS\\QtAgOpenGPS.ini";

    // CDC Architecture: Settings saved automatically by SettingsManager

    // Start communication only if AgIOService is enabled
    if (settings->feature_isAgIOOn()) {
        startCommunication();
        qDebug() << "✅ AgIOService created and STARTED - hardware priority enabled";
    } else {
        qDebug() << "✅ AgIOService created but STOPPED - manual QML controls enabled";
    }

    qDebug() << "✅ AgIOService created - Phase 1 thread-safe architecture + Phase 6.2.1 CTraffic ready";
}

AgIOService::~AgIOService()
{
    qDebug() << "AgIOService destructor - stopping threads...";

#ifdef Q_OS_ANDROID
    // Stop foreground service to prevent it from running after app exits
    // This handles the case where shutdown() was not called (e.g. aboutToQuit path)
    stopQtAndroidServiceIfNeeded();
#endif

    // Phase 6.0.21.2: Cleanup CTraffic (no parent, must delete manually)
    if (m_traffic) {
        delete m_traffic;
        m_traffic = nullptr;
        qDebug() << "✅ CTraffic deleted in destructor";
    }

    // Stop NTRIP thread to prevent crash: "QThread: Destroyed while thread is still running"
    if (m_ntripThread) {
        m_ntripThread->quit();
        m_ntripThread->wait(3000);
        m_ntripThread->deleteLater();
        m_ntripThread = nullptr;
    }

    // Stop serial thread
    // if (m_serialThread) {
    //     m_serialThread->quit();
    //     m_serialThread->wait(3000);
    //     m_serialThread->deleteLater();
    //     m_serialThread = nullptr;
    // }

    qDebug() << "✅ AgIOService destructor complete";
}

AgIOService *AgIOService::instance() {
    QMutexLocker locker(&s_mutex);
    if (!s_instance) {
        s_instance = new AgIOService();
        qDebug(agioservice) << "singleton created by C++ code.";
        s_cpp_created = true;
        // ensure cleanup on app exit
        QObject::connect(QCoreApplication::instance(), &QCoreApplication::aboutToQuit,
                         s_instance, []() {
                             s_instance->shutdown();
                         });
    }
    return s_instance;
}

AgIOService *AgIOService::create(QQmlEngine *qmlEngine, QJSEngine *jsEngine) {
    Q_UNUSED(jsEngine)

    QMutexLocker locker(&s_mutex);

    if(!s_instance) {
        s_instance = new AgIOService();
        qDebug(agioservice) << "singleton created by QML engine.";
    } else if (s_cpp_created) {
        qmlEngine->setObjectOwnership(s_instance, QQmlEngine::CppOwnership);
    }

    return s_instance;
}


// ============================================================================
// RECTANGLE PATTERN: Manual Implementation of Getters, Setters, and Bindables
// ============================================================================
// Qt 6.8 Q_OBJECT_BINDABLE_PROPERTY requires manual implementation of:
// - Getters: return m_property.value()
// - Setters: m_property.setValue(value)
// - Bindables: return &m_property

// Phase 6.0.21: GPS/IMU data property implementations removed - moved to FormGPS

// Connection Status Properties
bool AgIOService::gpsConnected() const { return m_gpsConnected.value(); }
void AgIOService::setGpsConnected(bool gpsConnected) { m_gpsConnected.setValue(gpsConnected); }
QBindable<bool> AgIOService::bindableGpsConnected() { return &m_gpsConnected; }

bool AgIOService::gpsPortConnected() const { return m_gpsPortConnected.value(); }
void AgIOService::setGpsPortConnected(bool gpsPortConnected) { m_gpsPortConnected.setValue(gpsPortConnected); }
QBindable<bool> AgIOService::bindableGpsPortConnected() { return &m_gpsPortConnected; }

bool AgIOService::bluetoothConnected() const { return m_bluetoothConnected.value(); }
void AgIOService::setBluetoothConnected(bool bluetoothConnected) { m_bluetoothConnected.setValue(bluetoothConnected); }
QBindable<bool> AgIOService::bindableBluetoothConnected() { return &m_bluetoothConnected; }

bool AgIOService::ethernetConnected() const { return m_ethernetConnected.value(); }
void AgIOService::setEthernetConnected(bool ethernetConnected) { m_ethernetConnected.setValue(ethernetConnected); }
QBindable<bool> AgIOService::bindableEthernetConnected() { return &m_ethernetConnected; }

bool AgIOService::ntripConnected() const { return m_ntripConnected.value(); }
void AgIOService::setNtripConnected(bool ntripConnected) { m_ntripConnected.setValue(ntripConnected); }
QBindable<bool> AgIOService::bindableNtripConnected() { return &m_ntripConnected; }

// GPS Quality Properties
int AgIOService::gpsQuality() const { return m_gpsQuality.value(); }
void AgIOService::setGpsQuality(int gpsQuality) { m_gpsQuality.setValue(gpsQuality); }
QBindable<int> AgIOService::bindableGpsQuality() { return &m_gpsQuality; }

int AgIOService::satellites() const { return m_satellites.value(); }
void AgIOService::setSatellites(int satellites) { m_satellites.setValue(satellites); }
QBindable<int> AgIOService::bindableSatellites() { return &m_satellites; }

// Bluetooth Properties
QString AgIOService::bluetoothDevice() const { return m_bluetoothDevice.value(); }
void AgIOService::setBluetoothDevice(const QString& bluetoothDevice) { m_bluetoothDevice.setValue(bluetoothDevice); }
QBindable<QString> AgIOService::bindableBluetoothDevice() { return &m_bluetoothDevice; }

// NTRIP Properties
int AgIOService::ntripStatus() const { return m_ntripStatus.value(); }
void AgIOService::setNtripStatus(int ntripStatus) { m_ntripStatus.setValue(ntripStatus); }
QBindable<int> AgIOService::bindableNtripStatus() { return &m_ntripStatus; }

int AgIOService::rawTripCount() const { return m_rawTripCount.value(); }
void AgIOService::setRawTripCount(int rawTripCount) { m_rawTripCount.setValue(rawTripCount); }
QBindable<int> AgIOService::bindableRawTripCount() { return &m_rawTripCount; }

// Configuration Properties
bool AgIOService::udpListenOnly() const { return m_udpListenOnly.value(); }
void AgIOService::setUdpListenOnly(bool udpListenOnly) { m_udpListenOnly.setValue(udpListenOnly); }
QBindable<bool> AgIOService::bindableUdpListenOnly() { return &m_udpListenOnly; }

bool AgIOService::ntripDebugEnabled() const { return m_ntripDebugEnabled.value(); }
void AgIOService::setNtripDebugEnabled(bool ntripDebugEnabled) { m_ntripDebugEnabled.setValue(ntripDebugEnabled); }
QBindable<bool> AgIOService::bindableNtripDebugEnabled() { return &m_ntripDebugEnabled; }

bool AgIOService::bluetoothDebugEnabled() const { return m_bluetoothDebugEnabled.value(); }
void AgIOService::setBluetoothDebugEnabled(bool bluetoothDebugEnabled) { m_bluetoothDebugEnabled.setValue(bluetoothDebugEnabled); }
QBindable<bool> AgIOService::bindableBluetoothDebugEnabled() { return &m_bluetoothDebugEnabled; }

QString AgIOService::ntripUrlIP() const { return m_ntripUrlIP.value(); }
void AgIOService::setNtripUrlIP(const QString& ntripUrlIP) { m_ntripUrlIP.setValue(ntripUrlIP); }
QBindable<QString> AgIOService::bindableNtripUrlIP() { return &m_ntripUrlIP; }

// Module Connection Properties
bool AgIOService::imuConnected() const { return m_imuConnected.value(); }
void AgIOService::setImuConnected(bool imuConnected) { m_imuConnected.setValue(imuConnected); }
QBindable<bool> AgIOService::bindableImuConnected() { return &m_imuConnected; }

bool AgIOService::steerConnected() const { return m_steerConnected.value(); }
void AgIOService::setSteerConnected(bool steerConnected) { m_steerConnected.setValue(steerConnected); }
QBindable<bool> AgIOService::bindableSteerConnected() { return &m_steerConnected; }

bool AgIOService::machineConnected() const { return m_machineConnected.value(); }
void AgIOService::setMachineConnected(bool machineConnected) { m_machineConnected.setValue(machineConnected); }
QBindable<bool> AgIOService::bindableMachineConnected() { return &m_machineConnected; }

bool AgIOService::blockageConnected() const { return m_blockageConnected.value(); }
void AgIOService::setBlockageConnected(bool blockageConnected) { m_blockageConnected.setValue(blockageConnected); }
QBindable<bool> AgIOService::bindableBlockageConnected() { return &m_blockageConnected; }

bool AgIOService::rateControlConnected() const { return m_rateControlConnected.value(); }
void AgIOService::setRateControlConnected(bool rateControlConnected) { m_rateControlConnected.setValue(rateControlConnected); }
QBindable<bool> AgIOService::bindableRateControlConnected() { return &m_rateControlConnected; }

bool AgIOService::yieldConnected() const { return m_yieldConnected.value(); }
void AgIOService::setYieldConnected(bool yieldConnected) { m_yieldConnected.setValue(yieldConnected); }
QBindable<bool> AgIOService::bindableYieldConnected() { return &m_yieldConnected; }

bool AgIOService::ploughConnected() const { return m_ploughConnected.value(); }
void AgIOService::setPloughConnected(bool ploughConnected) { m_ploughConnected.setValue(ploughConnected); }
QBindable<bool> AgIOService::bindablePloughConnected() { return &m_ploughConnected; }

QString AgIOService::canStatusText() const { return m_canStatusText.value(); }
QBindable<QString> AgIOService::bindableCanStatusText() { return &m_canStatusText; }

// PHASE 6.0.22.3: Module source and frequency property implementations
QString AgIOService::gpsSource() const { return m_gpsSource.value(); }
void AgIOService::setGpsSource(const QString& gpsSource) { m_gpsSource.setValue(gpsSource); }
QBindable<QString> AgIOService::bindableGpsSource() { return &m_gpsSource; }

QString AgIOService::imuSource() const { return m_imuSource.value(); }
void AgIOService::setImuSource(const QString& imuSource) { m_imuSource.setValue(imuSource); }
QBindable<QString> AgIOService::bindableImuSource() { return &m_imuSource; }

QString AgIOService::steerSource() const { return m_steerSource.value(); }
void AgIOService::setSteerSource(const QString& steerSource) { m_steerSource.setValue(steerSource); }
QBindable<QString> AgIOService::bindableSteerSource() { return &m_steerSource; }

QString AgIOService::machineSource() const { return m_machineSource.value(); }
void AgIOService::setMachineSource(const QString& machineSource) { m_machineSource.setValue(machineSource); }
QBindable<QString> AgIOService::bindableMachineSource() { return &m_machineSource; }

double AgIOService::gpsFrequency() const { return m_gpsFrequency.value(); }
void AgIOService::setGpsFrequency(double gpsFrequency) { m_gpsFrequency.setValue(gpsFrequency); }
QBindable<double> AgIOService::bindableGpsFrequency() { return &m_gpsFrequency; }

// Built-in Android GNSS (QtPositioning)
bool AgIOService::androidGnssActive() const { return m_androidGnssActive.value(); }
QBindable<bool> AgIOService::bindableAndroidGnssActive() { return &m_androidGnssActive; }

void AgIOService::setAndroidGnssActive(bool active)
{
    if (m_androidGnssActive.value() == active)
        return;

    if (active)
        startAndroidGnss();
    else
        stopAndroidGnss();
}

void AgIOService::startAndroidGnss()
{
    if (m_androidGnssActive.value())
        return;

    if (!m_androidGnssSource)
        m_androidGnssSource = new AndroidGnssSource(this);

    if (!m_androidGnssSource->hasSource()) {
        qWarning() << "AgIOService: Android GNSS unavailable (no positioning source)";
        return;
    }

#ifdef Q_OS_ANDROID
    connect(m_androidGnssSource, &AndroidGnssSource::positionReady,
            this, &AgIOService::onAndroidGnssPosition, Qt::UniqueConnection);
    m_androidGnssSource->start();
    m_androidGnssActive.setValue(true);
    setGpsSource("Android");
    if (!gpsConnected()) setGpsConnected(true);
    qInfo() << "AgIOService: Android GNSS started";
#else
    qWarning() << "AgIOService: Android GNSS requested on non-Android platform - ignored";
#endif
}

void AgIOService::stopAndroidGnss()
{
    if (!m_androidGnssActive.value())
        return;

    if (m_androidGnssSource) {
        disconnect(m_androidGnssSource, nullptr, this, nullptr);
        m_androidGnssSource->stop();
    }
    m_androidGnssActive.setValue(false);
    qInfo() << "AgIOService: Android GNSS stopped";
}

double AgIOService::imuFrequency() const { return m_imuFrequency.value(); }
void AgIOService::setImuFrequency(double imuFrequency) { m_imuFrequency.setValue(imuFrequency); }
QBindable<double> AgIOService::bindableImuFrequency() { return &m_imuFrequency; }

double AgIOService::steerFrequency() const { return m_steerFrequency.value(); }
void AgIOService::setSteerFrequency(double steerFrequency) { m_steerFrequency.setValue(steerFrequency); }
QBindable<double> AgIOService::bindableSteerFrequency() { return &m_steerFrequency; }

double AgIOService::machineFrequency() const { return m_machineFrequency.value(); }
void AgIOService::setMachineFrequency(double machineFrequency) { m_machineFrequency.setValue(machineFrequency); }
QBindable<double> AgIOService::bindableMachineFrequency() { return &m_machineFrequency; }

// PHASE 6.0.22.12: Dynamic protocol list generation
QVariantList AgIOService::activeProtocols() const
{
    QVariantList protocols;

    for (auto it = m_protocolStatusMap.constBegin(); it != m_protocolStatusMap.constEnd(); ++it) {
        const ModuleStatus& status = it.value();

        // Only include active protocols (received data within last 2 seconds)
        if (!status.isActive) continue;

        QVariantMap protocol;
        protocol["id"] = it.key();  // "$PANDA" or "PGN211"
        protocol["description"] = getProtocolDescription(it.key());
        protocol["source"] = QString("%1:%2").arg(status.transport, status.sourceID);
        protocol["frequency"] = status.frequency;

        protocols.append(protocol);
    }

    return protocols;
}

// PHASE 6.0.22.12: Protocol description lookup
QString AgIOService::getProtocolDescription(const QString& protocolId) const
{
    // Hardcoded descriptions from NMEA_Sentences.md and PGN_Sentences.md
    static const QMap<QString, QString> descriptions = {
        // NMEA Sentences
        {"$GGA", "GPS Fix Data"},
        {"$VTG", "Track and Speed"},
        {"$HDT", "Heading True"},
        {"$PANDA", "Single Antenna + IMU"},
        {"$PAOGI", "Dual Antenna + IMU"},
        {"$AVR", "Trimble Dual Antenna Attitude"},
        {"$HPD", "High Precision Distance"},
        {"$KSXT", "Integrated GNSS/IMU"},

        // PGN Messages - AutoSteer Module
        {"PGN254", "Steer Data IN"},
        {"PGN253", "AutoSteer Status OUT"},
        {"PGN252", "Steer Settings IN"},
        {"PGN251", "Steer Config IN"},
        {"PGN250", "AutoSteer Sensor OUT"},
        {"PGN126", "Hello AutoSteer OUT"},

        // PGN Messages - Machine Module
        {"PGN239", "Machine Data IN"},
        {"PGN238", "Machine Config IN"},
        {"PGN236", "Pin Config IN"},
        {"PGN235", "Section Dimensions IN"},
        {"PGN237", "Machine Status OUT"},
        {"PGN229", "64 Sections IN"},
        {"PGN122", "Hello RateControl OUT"},
        {"PGN123", "Hello Machine OUT"},
        {"PGN244", "Blockage Data IN"},
        {"PGN240", "RateControl Data IN"},

        // PGN Messages - IMU Module
        {"PGN211", "IMU Data OUT"},
        {"PGN121", "Hello IMU OUT"},

        // PGN Messages - GPS Module
        {"PGN214", "Main Antenna OUT"},
        {"PGN215", "Tool Antenna OUT"},
        {"PGN120", "Hello GPS OUT"},

        // PGN Messages - Communication
        {"PGN200", "Hello Command"},
        {"PGN201", "Subnet Change"},
        {"PGN202", "Scan Request"},
        {"PGN203", "Scan Reply"}
    };

    return descriptions.value(protocolId, "Unknown Protocol");
}

// NMEA Sentence Properties
QString AgIOService::gga() const { return m_ggaSentence.value(); }
QBindable<QString> AgIOService::bindableGga() { return &m_ggaSentence; }

QString AgIOService::vtg() const { return m_vtgSentence.value(); }
QBindable<QString> AgIOService::bindableVtg() { return &m_vtgSentence; }

QString AgIOService::rmc() const { return m_rmcSentence.value(); }
QBindable<QString> AgIOService::bindableRmc() { return &m_rmcSentence; }

QString AgIOService::panda() const { return m_pandaSentence.value(); }
QBindable<QString> AgIOService::bindablePanda() { return &m_pandaSentence; }

QString AgIOService::paogi() const { return m_paogiSentence.value(); }
QBindable<QString> AgIOService::bindablePaogi() { return &m_paogiSentence; }

QString AgIOService::hdt() const { return m_hdtSentence.value(); }
QBindable<QString> AgIOService::bindableHdt() { return &m_hdtSentence; }

QString AgIOService::avr() const { return m_avrSentence.value(); }
QBindable<QString> AgIOService::bindableAvr() { return &m_avrSentence; }

QString AgIOService::hpd() const { return m_hpdSentence.value(); }
QBindable<QString> AgIOService::bindableHpd() { return &m_hpdSentence; }

QString AgIOService::sxt() const { return m_sxtSentence.value(); }
QBindable<QString> AgIOService::bindableSxt() { return &m_sxtSentence; }

QString AgIOService::unknownSentence() const { return m_unknownSentence.value(); }
void AgIOService::setUnknownSentence(const QString& unknownSentence) { m_unknownSentence.setValue(unknownSentence); }
QBindable<QString> AgIOService::bindableUnknownSentence() { return &m_unknownSentence; }

// Status Text Properties
QString AgIOService::ntripStatusText() const { return m_ntripStatusText.value(); }
void AgIOService::setNtripStatusText(const QString& ntripStatusText) { m_ntripStatusText.setValue(ntripStatusText); }
QBindable<QString> AgIOService::bindableNtripStatusText() { return &m_ntripStatusText; }

// CTraffic read-only proxy to UDPWorker->m_traffic
CTraffic* AgIOService::traffic() const {
    return m_traffic;  // Returns pointer to UDPWorker-owned CTraffic instance
}

// Satellite model for GPS info display
SatelliteModel* AgIOService::satelliteModel() const {
    return m_satelliteModel;
}

QString AgIOService::gpsStatusText() const { return m_gpsStatusText.value(); }
void AgIOService::setGpsStatusText(const QString& gpsStatusText) { m_gpsStatusText.setValue(gpsStatusText); }
QBindable<QString> AgIOService::bindableGpsStatusText() { return &m_gpsStatusText; }

QString AgIOService::moduleStatusText() const { return m_moduleStatusText.value(); }
void AgIOService::setModuleStatusText(const QString& moduleStatusText) { m_moduleStatusText.setValue(moduleStatusText); }
QBindable<QString> AgIOService::bindableModuleStatusText() { return &m_moduleStatusText; }

QString AgIOService::serialStatusText() const { return m_serialStatusText.value(); }
void AgIOService::setSerialStatusText(const QString& serialStatusText) { m_serialStatusText.setValue(serialStatusText); }
QBindable<QString> AgIOService::bindableSerialStatusText() { return &m_serialStatusText; }

bool AgIOService::showErrorDialog() const { return m_showErrorDialog.value(); }
void AgIOService::setShowErrorDialog(bool showErrorDialog) { m_showErrorDialog.setValue(showErrorDialog); }
QBindable<bool> AgIOService::bindableShowErrorDialog() { return &m_showErrorDialog; }

QString AgIOService::lastErrorMessage() const { return m_lastErrorMessage.value(); }
void AgIOService::setLastErrorMessage(const QString& lastErrorMessage) { m_lastErrorMessage.setValue(lastErrorMessage); }
QBindable<QString> AgIOService::bindableLastErrorMessage() { return &m_lastErrorMessage; }

QVariantList AgIOService::discoveredModules() const { return m_discoveredModules.value(); }
void AgIOService::setDiscoveredModules(const QVariantList& discoveredModules) { m_discoveredModules.setValue(discoveredModules); }
QBindable<QVariantList> AgIOService::bindableDiscoveredModules() { return &m_discoveredModules; }

QVariantList AgIOService::networkInterfaces() const { return m_networkInterfaces.value(); }
void AgIOService::setNetworkInterfaces(const QVariantList& networkInterfaces) { m_networkInterfaces.setValue(networkInterfaces); }
QBindable<QVariantList> AgIOService::bindableNetworkInterfaces() { return &m_networkInterfaces; }

QString AgIOService::discoveredModuleSubnet() const { return m_discoveredModuleSubnet.value(); }
void AgIOService::setDiscoveredModuleSubnet(const QString& discoveredModuleSubnet) { m_discoveredModuleSubnet.setValue(discoveredModuleSubnet); }
QBindable<QString> AgIOService::bindableDiscoveredModuleSubnet() { return &m_discoveredModuleSubnet; }

QString AgIOService::discoveredModuleIP() const { return m_discoveredModuleIP.value(); }
void AgIOService::setDiscoveredModuleIP(const QString& discoveredModuleIP) { m_discoveredModuleIP.setValue(discoveredModuleIP); }
QBindable<QString> AgIOService::bindableDiscoveredModuleIP() { return &m_discoveredModuleIP; }

// ===== NMEA Sentence Properties =====
QString AgIOService::ggaSentence() const { return m_ggaSentence.value(); }
void AgIOService::setGgaSentence(const QString& ggaSentence) { m_ggaSentence.setValue(ggaSentence); }
QBindable<QString> AgIOService::bindableGgaSentence() { return &m_ggaSentence; }

QString AgIOService::vtgSentence() const { return m_vtgSentence.value(); }
void AgIOService::setVtgSentence(const QString& vtgSentence) { m_vtgSentence.setValue(vtgSentence); }
QBindable<QString> AgIOService::bindableVtgSentence() { return &m_vtgSentence; }

QString AgIOService::rmcSentence() const { return m_rmcSentence.value(); }
void AgIOService::setRmcSentence(const QString& rmcSentence) { m_rmcSentence.setValue(rmcSentence); }
QBindable<QString> AgIOService::bindableRmcSentence() { return &m_rmcSentence; }

QString AgIOService::pandaSentence() const { return m_pandaSentence.value(); }
void AgIOService::setPandaSentence(const QString& pandaSentence) { m_pandaSentence.setValue(pandaSentence); }
QBindable<QString> AgIOService::bindablePandaSentence() { return &m_pandaSentence; }

QString AgIOService::paogiSentence() const { return m_paogiSentence.value(); }
void AgIOService::setPaogiSentence(const QString& paogiSentence) { m_paogiSentence.setValue(paogiSentence); }
QBindable<QString> AgIOService::bindablePaogiSentence() { return &m_paogiSentence; }

QString AgIOService::hdtSentence() const { return m_hdtSentence.value(); }
void AgIOService::setHdtSentence(const QString& hdtSentence) { m_hdtSentence.setValue(hdtSentence); }
QBindable<QString> AgIOService::bindableHdtSentence() { return &m_hdtSentence; }

QString AgIOService::avrSentence() const { return m_avrSentence.value(); }
void AgIOService::setAvrSentence(const QString& avrSentence) { m_avrSentence.setValue(avrSentence); }
QBindable<QString> AgIOService::bindableAvrSentence() { return &m_avrSentence; }

QString AgIOService::hpdSentence() const { return m_hpdSentence.value(); }
void AgIOService::setHpdSentence(const QString& hpdSentence) { m_hpdSentence.setValue(hpdSentence); }
QBindable<QString> AgIOService::bindableHpdSentence() { return &m_hpdSentence; }

QString AgIOService::sxtSentence() const { return m_sxtSentence.value(); }
void AgIOService::setSxtSentence(const QString& sxtSentence) { m_sxtSentence.setValue(sxtSentence); }
QBindable<QString> AgIOService::bindableSxtSentence() { return &m_sxtSentence; }

// ===== Missing Core Properties =====
QVariantList AgIOService::bluetoothDevices() const { return m_bluetoothDevices.value(); }
void AgIOService::setBluetoothDevices(const QVariantList& bluetoothDevices) { m_bluetoothDevices.setValue(bluetoothDevices); }
QBindable<QVariantList> AgIOService::bindableBluetoothDevices() { return &m_bluetoothDevices; }

QByteArray AgIOService::serialData() const { return m_serialData.value(); }
void AgIOService::setSerialData(const QByteArray& serialData) { m_serialData.setValue(serialData); }
QBindable<QByteArray> AgIOService::bindableSerialData() { return &m_serialData; }

QString AgIOService::serialPort() const { return m_serialPort.value(); }
void AgIOService::setSerialPort(const QString& serialPort) { m_serialPort.setValue(serialPort); }
QBindable<QString> AgIOService::bindableSerialPort() { return &m_serialPort; }

int AgIOService::baudRate() const { return m_baudRate.value(); }
void AgIOService::setBaudRate(int baudRate) { m_baudRate.setValue(baudRate); }
QBindable<int> AgIOService::bindableBaudRate() { return &m_baudRate; }

bool AgIOService::isOpen() const { return m_isOpen.value(); }
void AgIOService::setIsOpen(bool isOpen) { m_isOpen.setValue(isOpen); }
QBindable<bool> AgIOService::bindableIsOpen() { return &m_isOpen; }



// ============================================================================
// END RECTANGLE PATTERN MANUAL IMPLEMENTATIONS
// ============================================================================

QString AgIOService::fixQuality() const
{
    switch(m_gpsQuality) {
    case 0:
        return "Invalid: ";
    case 1:
        return "GPS 1: ";
    case 2:
        return "DGPS : ";
    case 3:
        return "PPS : ";
    case 4:
        return "RTK fix: ";
    case 5:
        return "Float: ";
    case 6:
        return "Estimate: ";
    case 7:
        return "Man IP: ";
    case 8:
        return "Sim: ";
    default:
        return "Unknown: ";
    }
}

// Forward declaration for GGA builder (defined later in this file)
QString buildGGASentence(double lat, double lon, double alt, int quality, int satellites, const QString& timeStr);

// QML invokable methods
void AgIOService::configureNTRIP()
{
    // CDC Architecture: Get values directly from SettingsManager (no loadSettings needed)
    auto* settings = SettingsManager::instance();
    QString ntripUrl = settings->ntrip_url();
    QString ntripMount = settings->ntrip_mount();
    QString ntripUser = settings->ntrip_userName();
    QString ntripPassword = settings->ntrip_password();
    int ntripPort = settings->ntrip_port();
    bool ntripEnabled = settings->ntrip_isTCP();

    qDebug() << "Configuring NTRIP:" << ntripUrl << "mount:" << ntripMount << "port:" << ntripPort;

    if (ntripEnabled && !ntripUrl.isEmpty() && !ntripMount.isEmpty()) {
        // Configure GGA and routing BEFORE starting connection (avoids race)
        if (m_ntripWorker) {
            bool ggaEnabled = settings->ntrip_sendGGA();
            int ggaInterval = settings->ntrip_ggaInterval();
            QString ggaString = ggaEnabled ? this->ggaSentence() : QString();
            QMetaObject::invokeMethod(m_ntripWorker, "configureGGA",
                                      Qt::QueuedConnection,
                                      Q_ARG(QString, ggaString),
                                      Q_ARG(bool, ggaEnabled),
                                       Q_ARG(int, ggaInterval));
            qDebug() << "NTRIP GGA:" << (ggaEnabled ? "enabled" : "disabled");

            // Auto-route RTCM corrections to the same source as GPS data
            bool sendToSerial = false;
            QString src = gpsSource();
            if (src == "Serial") {
                sendToSerial = true;
            } else if (src == "UDP") {
                sendToSerial = false;
            } else {
                // GPS source not yet known - check if serial GPS is configured
                QString gpsPort = settings->gnss_SerialPort();
                sendToSerial = (!gpsPort.isEmpty() && gpsPort != "COM3" && gpsPort != "ttyHSL2");
            }
            bool sendToUDP = !sendToSerial;
            QMetaObject::invokeMethod(m_ntripWorker, "enableSerialRouting",
                                      Qt::QueuedConnection, Q_ARG(bool, sendToSerial));
            QMetaObject::invokeMethod(m_ntripWorker, "enableUDPBroadcast",
                                      Qt::QueuedConnection, Q_ARG(bool, sendToUDP));
            qDebug() << "NTRIP routing: serial=" << sendToSerial << "udp=" << sendToUDP << "(gpsSource:" << gpsSource() << ")";
        }

        // Start connection after config is enqueued
        emit requestStartNTRIP(ntripUrl, ntripUser, ntripPassword, ntripMount, ntripPort);

        qDebug() << "NTRIP started with" << ntripUrl << "/" << ntripMount << ":" << ntripPort;
    } else {
        emit requestStopNTRIP();
        qDebug() << "NTRIP stopped";
    }
}

void AgIOService::startBluetoothDiscovery()
{
    qDebug() << "🔍 Starting Bluetooth discovery...";
    emit requestBluetoothScan();
}

void AgIOService::stopBluetoothDiscovery()
{
    qDebug() << "🛑 Stopping Bluetooth discovery...";
    if (m_deviceManager) {
        m_deviceManager->stopBluetoothDiscovery();
    }
}

void AgIOService::connectBluetooth(const QString& deviceName)
{
    qDebug() << "📱 Connecting to Bluetooth device:" << deviceName;
    // ✅ RECTANGLE PATTERN: Direct assignment (auto-emits bluetoothDeviceChanged())
    m_bluetoothDevice = deviceName;
    // TODO: Implement actual Bluetooth connection via worker
}

void AgIOService::startCommunication()
{
    if (m_initialized) {
        qDebug() << "⚠️ AgIO communication already started";
        return;
    }
    
    qDebug() << "🚀 Starting AgIO communication - Main Thread:" << QThread::currentThread();

#ifdef Q_OS_ANDROID
    startQtAndroidServiceIfNeeded();
#endif
    
    // Setup worker threads
    setupWorkerThreads();

    // Phase 6.0.24: Initialize event-driven UDP socket in main thread
    initializeUdpSocket();

    // ✅ CDC Compliance - Initialize async caches by triggering initial scans
    QTimer::singleShot(500, this, [this]() {
        if (m_deviceManager) {
            qDebug() << "🔧 Initializing serial port cache...";
            m_deviceManager->scanAvailablePortsAsync();
        }
    });

    // ✅ Auto-reconnect previously connected serial ports after startup
    QTimer::singleShot(1000, this, [this]() {
        qDebug() << "🔄 Auto-reconnecting previously connected serial ports...";

        // CDC Architecture: Get values directly from SettingsManager
        auto* settings = SettingsManager::instance();

        // Reconnect GPS if it was configured
        QString gpsPort = settings->gnss_SerialPort();
        int gpsBaud = settings->gnss_BaudRate();
        if (gpsPort == "AndroidGNSS") {
            qDebug() << "🔄 Re-enabling built-in Android GNSS (saved selection)";
            startAndroidGnss();
        } else if (!gpsPort.isEmpty() && gpsPort != "COM3" && gpsPort != "ttyHSL2") {
            qDebug() << "🔄 Auto-reconnecting GPS to" << gpsPort << "at" << gpsBaud;
            connectPort("GPS", gpsPort, gpsBaud);
        }

        // Reconnect IMU if it was configured
        QString imuPort = settings->imu_SerialPort();
        int imuBaud = settings->imu_BaudRate();
        if (!imuPort.isEmpty() && imuPort != "COM4" && imuPort != "ttyHSL0") {
            qDebug() << "🔄 Auto-reconnecting IMU to" << imuPort << "at" << imuBaud;
            connectPort("IMU", imuPort, imuBaud);
        }

        // Reconnect AutoSteer if it was configured
        QString steerPort = settings->steer_SerialPort();
        int steerBaud = settings->steer_BaudRate();
        if (!steerPort.isEmpty() && steerPort != "ttyHSL3") {
            qDebug() << "🔄 Auto-reconnecting AutoSteer to" << steerPort << "at" << steerBaud;
            connectPort("Steer", steerPort, steerBaud);
        }

        // Reconnect Machine / Blockage ports when a module transport uses them
        const bool machinePortUsed = moduleTransportForPgn(239) == "Serial" ||
                                     moduleTransportForPgn(240) == "Serial" ||
                                     moduleTransportForPgn(223) == "Serial";
        const bool blockagePortUsed = moduleTransportForPgn(244) == "Serial";

        QString machinePort = settings->machine_SerialPort();
        if (machinePortUsed && !machinePort.isEmpty()) {
            qDebug() << "🔄 Auto-reconnecting Machine to" << machinePort << "at" << settings->machine_BaudRate();
            connectPort("Machine", machinePort, settings->machine_BaudRate());
        }
        QString blockagePort = settings->blockage_SerialPort();
        if (blockagePortUsed && !blockagePort.isEmpty()) {
            qDebug() << "🔄 Auto-reconnecting Blockage to" << blockagePort << "at" << settings->blockage_BaudRate();
            connectPort("Blockage", blockagePort, settings->blockage_BaudRate());
        }
    });

    // Start heartbeat
    m_heartbeatTimer->start();

    // PHASE 6.0.22: Start module status update timer (throttled QML updates)
    m_moduleStatusUpdateTimer->start();

    // PHASE 6.0.22.12: Start module ping timer (PGN 200 hello for ModSim compatibility)
    m_modulePingTimer->start();

    // ⚡ PHASE 6.0.20 FIX: Initialize broadcast address and start UDP immediately
    auto* settings = SettingsManager::instance();

    // Initialize broadcast address from SettingsManager
    m_udpBroadcastAddress = QString("%1.%2.%3.255")
        .arg(settings->ethernet_ipOne())
        .arg(settings->ethernet_ipTwo())
        .arg(settings->ethernet_ipThree());
    qDebug() << "🌐 Broadcast address initialized:" << m_udpBroadcastAddress;

    // PHASE 6.0.37: Update tractor address to use subnet broadcast (like C# epModule)
    // Communication normale avec modules sur 192.168.X.255 (pas 255.255.255.255)
    m_tractorAddress = QHostAddress(m_udpBroadcastAddress);
    qDebug(agioservice) << "Tractor address initialized for subnet broadcast:" << m_udpBroadcastAddress;

    // Start UDP if enabled (avoids race condition with QTimer::singleShot)
    if (settings->ethernet_isOn()) {
        emit requestStartUDP(m_udpBroadcastAddress, 8888);
        qDebug() << "🚀 UDP auto-started immediately (ethernet_isOn=true)";
    } else {
        qDebug() << "ℹ️ UDP not started (ethernet_isOn=false) - use agioService.enableUDP(true) or EthernetConfig";
    }

    m_initialized = true;
    qDebug() << "✅ AgIO service started successfully";

    updateCanBridge();

#ifdef Q_OS_ANDROID
    // Built-in phone GNSS: usable when no serial GPS is configured,
    // or when the user explicitly picked it in the "Gnss Input Source" dialog
    // (gnss_SerialPort == "AndroidGNSS").
    QString gpsPort = settings->gnss_SerialPort();
    bool gpsIsInternal = (gpsPort == "AndroidGNSS");
    bool serialGpsConfigured = !gpsPort.isEmpty() && gpsPort != "COM3" && gpsPort != "ttyHSL2" && !gpsIsInternal;
    if (!serialGpsConfigured && !SettingsManager::instance()->menu_isSimulatorOn()) {
        qDebug() << "🛰 Auto-starting built-in Android GNSS (no serial GPS configured"
                 << (gpsIsInternal ? ", user selection: AndroidGNSS" : "") << ")";
        startAndroidGnss();
    } else {
        qDebug() << "🛰 Skipping Android GNSS (serial GPS configured or simulator on)";
    }
#endif
}

void AgIOService::stopCommunication()
{
    if (!m_initialized) {
        return;
    }
    
    qDebug() << "🛑 Stopping AgIO communication";
    
    // Stop heartbeat
    m_heartbeatTimer->stop();
    
    // Stop all workers
    emit requestStopGPS();
    emit requestStopNTRIP();
    emit requestStopUDP();

    stopAndroidGnss();

    m_initialized = false;
    updateCanBridge();
}

// saveSettings() removed - SettingsManager provides automatic persistence via syncPropertyToINI()
// CDC Architecture: Single Source of Truth with auto-sync eliminates duplicate save logic

// loadSettings() removed - SettingsManager provides automatic loading on-demand
// CDC Architecture: Properties are loaded lazily when accessed, eliminating explicit load calls

void AgIOService::testThreadCommunication()
{
    qDebug() << "🧪 === THREAD COMMUNICATION TEST ===";
    qDebug() << "Main/AgIOService Thread:" << QThread::currentThread();
    qDebug() << "NTRIP Thread:" << m_ntripThread << "Worker:" << (m_ntripWorker ? "✅" : "❌");
    qDebug() << "UDP: Main thread event-driven socket (Phase 6.0.24)";
    qDebug() << "Service Initialized:" << m_initialized;
    qDebug() << "GPS Connected:" << m_gpsConnected;
    qDebug() << "NTRIP Status:" << m_ntripStatus;
    qDebug() << "Ethernet Connected:" << m_ethernetConnected;
    qDebug() << "=== END TEST ===";
}

void AgIOService::configureSubnet()
{
    // CDC Architecture: Get values directly from SettingsManager
    auto* settings = SettingsManager::instance();
    qDebug() << "🌐 Sending subnet configuration to modules:" << settings->ethernet_ipOne() << "." << settings->ethernet_ipTwo() << "." << settings->ethernet_ipThree() << ".x";

    // ✅ CRITICAL FIX: DO NOT pause UDP! Module dormant server needs port 9999 open!
    // AgIO original NEVER closes UDP during Set IP - modules need continuous connection
    qDebug() << "🌐 Keeping UDP active for dormant server compatibility (like AgIO original)";

    // Phase 6.0.21: GPS pause removed (GPSWorker deleted - UDP handles GPS now)

    qDebug() << "✅ UDP kept active for dormant modules - starting async sequence...";

    // ✅ CDC COMPLIANT: Replace all QThread::msleep() with async QTimer::singleShot()
    // Step 1: Reduce traffic noise (200ms async delay)
    QTimer::singleShot(200, this, [this]() {
        qDebug() << "🔍 Step 1a: Verifying UDP port accessibility...";

        // Phase 6.0.24: Direct call in main thread (no worker thread)
        testPortAccessibility(8888, "Module command port");
        testPortAccessibility(9999, "AgIO response port");

        // Step 2: Brief pause for port tests (100ms async delay)
        QTimer::singleShot(100, this, [this]() {
            qDebug() << "📡 Step 1b: Waking up modules using dedicated function";

            // Phase 6.0.24: Direct call in main thread (no worker thread)
            wakeUpModules("255.255.255.255");
            qDebug() << "✅ PGN 202 sent via working wakeUpModules() function";

            // Step 3: Wait for module wake up (2000ms async delay)
            qDebug() << "👂 Step 1c: Listening for PGN 203 responses on port 9999 for 2 seconds...";
            qDebug() << "⏰ Module had broadcast silence - giving time to wake up";
            QTimer::singleShot(2000, this, [this]() {
                qDebug() << "⏳ Step 2: Module should be awake (expect PGN 203 responses), now sending PGN 201...";
                // Continue with PGN 201 sequence
                sendPGN201ToAllInterfaces();
            });
        });
    });

    // ✅ CDC COMPLIANT: Move all PGN 201 logic to separate method
    // This will be called from the async timer chain above
}

void AgIOService::sendPGN201ToAllInterfaces()
{
    // Build PGN 201 message to configure module IP (AgIO original format - 5 bytes payload)
    QByteArray sendIPToModules;
    sendIPToModules.append(char(0x80)); // Header 1
    sendIPToModules.append(char(0x81)); // Header 2
    sendIPToModules.append(char(0x7F)); // Source AgIO
    sendIPToModules.append(char(201)); // PGN 201 (Set Subnet - 0xC9)
    sendIPToModules.append(char(5)); // Length = 5 bytes payload (AgIO original!)

    // 5-byte payload (AgIO original format) - CDC Architecture: Get from SettingsManager
    auto* settings = SettingsManager::instance();
    int udpIP1 = settings->ethernet_ipOne();
    int udpIP2 = settings->ethernet_ipTwo();
    int udpIP3 = settings->ethernet_ipThree();

    sendIPToModules.append(char(201)); // Payload 1: PGN repeat (0xC9)
    sendIPToModules.append(char(201)); // Payload 2: PGN repeat (0xC9)
    sendIPToModules.append(char(udpIP1)); // Payload 3: IP1 (192 = 0xC0)
    sendIPToModules.append(char(udpIP2)); // Payload 4: IP2 (168 = 0xA8)
    sendIPToModules.append(char(udpIP3)); // Payload 5: IP3 (subnet 1 or 5)

    // Calculate checksum - AgIO original uses 0x47 fixed checksum for all subnets
    quint8 checksum = 0x47;

    sendIPToModules.append(char(checksum)); // Subnet-specific checksum

    qDebug() << "📦 PGN 201 message:" << sendIPToModules.toHex(' ');
    qDebug() << "🔢 Checksum:" << QString("0x%1").arg(checksum, 2, 16, QChar('0')).toUpper() << "for subnet" << udpIP3;
    qDebug() << "🎯 Target: 255.255.255.255:8888 (global broadcast to module command port)";
    qDebug() << "📋 Expected: Module will receive PGN 201, save to EEPROM, and restart with new IP";

    // ✅ OPTIMIZED: Send PGN 201 only to detected module subnet (if known)
    // Phase 6.0.24: Use BINDABLE property directly (main thread)
    QString detectedSubnet = m_discoveredModuleSubnet;
    QStringList subnets;

    if (!detectedSubnet.isEmpty()) {
        // We know exactly where the module is - send only to that subnet!
        QString targetSubnet = detectedSubnet + ".255";
        subnets = {targetSubnet};
        qDebug() << "🎯 Sending PGN 201 ONLY to detected module subnet:" << targetSubnet;
    } else {
        // Fallback: scan multiple subnets if module location unknown
        subnets = {"192.168.1.255", "192.168.5.255", "192.168.2.255", "192.168.3.255"};
        qDebug() << "🌐 Module location unknown - sending PGN 201 to multiple subnets...";
    }

    // ✅ CDC COMPLIANT: Replace QThread::msleep() with async subnet sending
    sendPGN201ToNextSubnet(sendIPToModules, subnets, 0);

    // CDC Architecture: Settings saved automatically by SettingsManager

    qDebug() << "✅ PGN 201 subnet command sent to modules";

    // Module will restart after receiving PGN 201 (takes ~2-3 seconds)

    // Schedule module restart handling (async)
    QTimer::singleShot(5000, this, [this]() {
        handleModuleRestart();
    });
}

void AgIOService::sendPGN201ToNextSubnet(const QByteArray& message, const QStringList& subnets, int index)
{
    if (index >= subnets.size()) {
        qDebug() << "✅ PGN 201 sent to all" << subnets.size() << "subnets - module should receive command";
        return;
    }

    const QString& subnet = subnets[index];
    qDebug() << "🌐 PGN 201 broadcast to subnet:" << subnet;

    // Phase 6.0.24: Direct call in main thread (no worker thread)
    sendToAllInterfaces(message, subnet, 8888);

    // ✅ CDC COMPLIANT: Replace QThread::msleep(100) with async delay
    QTimer::singleShot(100, this, [this, message, subnets, index]() {
        sendPGN201ToNextSubnet(message, subnets, index + 1);
    });
}

void AgIOService::handleModuleRestart()
{
    qDebug() << "🔄 Module should have restarted, now reconfiguring UDP...";

    // CDC Architecture: Get values directly from SettingsManager
    auto* settings = SettingsManager::instance();
    // Update broadcast address for new subnet
    m_udpBroadcastAddress = QString("%1.%2.%3.255").arg(settings->ethernet_ipOne()).arg(settings->ethernet_ipTwo()).arg(settings->ethernet_ipThree());
    qDebug() << "🌐 New broadcast address:" << m_udpBroadcastAddress;

    // Resume UDP traffic (socket stays open, just resume timers)
    // ✅ PHASE 6.2 FIX - Resume ALL UDP traffic (RX+TX) after module restart
    // UDP was never paused, just restart GPS transmission
    // Phase 6.0.21: GPS resume removed (GPSWorker deleted - UDP handles GPS now)

    // ✅ CRITICAL FIX: Send PGN 202 scan to wake up modules on new subnet
    // This will reset traffic counters and make buttons green again!
    qDebug() << "🔍 Sending PGN 202 scan to wake up modules on new subnet...";
    // Phase 6.0.24: Direct call in main thread (no worker thread)
    wakeUpModules("255.255.255.255");

    qDebug() << "✅ UDP active, GPS resumed, modules scanned - should see green buttons soon!";
}

// Phase 6.0.24: wakeUpModules() implementation moved to agioservice_udp.cpp
// This wrapper is no longer needed - function is implemented directly

// Legacy method removed - Phase 4.5: FormLoop eliminated
// AgIOService now gets GPS data directly from UDPWorker/GPSWorker

// Public slots
void AgIOService::initialize()
{
    qDebug(agioservice) << "Initializing AgIOService";

    // CDC Architecture: Settings loaded automatically by SettingsManager
    startCommunication();

    // PHASE 6.0.38: Auto-start NTRIP if configured ON in settings
    SettingsManager* settings = SettingsManager::instance();
    if (settings->ntrip_isTCP()) {
        qDebug(agioservice) << "NTRIP configured ON in settings, auto-starting connection";
        configureNTRIP();
    } else {
        qDebug(agioservice) << "NTRIP configured OFF in settings, not starting";
    }

    // ✅ Phase 6.0.21.3: Signal QML that AgIOService is ready for safe access
    m_ready = true;
    emit readyChanged();

    qDebug(agioservice) << "AgIOService initialized and ready for QML access";
}

void AgIOService::shutdown()
{
    qDebug() << "🛑 Shutting down AgIOService...";

    // Stop ALL timers to prevent callbacks during shutdown
    m_heartbeatTimer->stop();
    m_moduleStatusUpdateTimer->stop();
    m_modulePingTimer->stop();
    m_statusTimer->stop();
    m_udpHeartbeatTimer->stop();
    m_trafficTimer->stop();
    m_discoveryTimer->stop();
    m_timeoutTimer->stop();
    m_subnetScanTimer->stop();
    m_heartbeatMonitorTimer->stop();
    m_nmeaRelayTimer->stop();

    stopCommunication();
    // CDC Architecture: Settings saved automatically by SettingsManager
    
    // Clean up workers and threads
    // Phase 6.0.21: GPSWorker cleanup removed (deleted in Phase 1)

    if (m_ntripWorker) {
        m_ntripWorker->deleteLater();
        m_ntripWorker = nullptr;
    }
    if (m_ntripThread) {
        m_ntripThread->quit();
        m_ntripThread->wait(3000);
        m_ntripThread->deleteLater();
        m_ntripThread = nullptr;
    }

    // Phase 6.0.24: m_udpWorker and m_udpThread removed (event-driven socket in main thread)
    // UDP socket cleanup handled by stopUDP() in agioservice_udp.cpp

    // Phase DeviceInterface: DeviceManager cleanup
    if (m_deviceManager) {
        m_deviceManager->stopWorker();
        m_deviceManager->disconnectAll();
        m_deviceManager = nullptr;
    }

#ifdef Q_OS_ANDROID
    // Stop foreground service to prevent it from running after app closes
    stopQtAndroidServiceIfNeeded();
#endif
    
    qDebug() << "✅ AgIOService shutdown complete";
}

// 🎯 RECTANGLE PATTERN PURE: Old slots removed - workers call setters directly
// Note: onGpsDataReceived/onImuDataReceived removed - workers call setters directly:
//   GPS: setLatitude(), setLongitude(), setHeading(), setSpeed()
//   IMU: setImuRoll(), setImuPitch(), setImuYaw()

// Phase 6.0.21.7: REMOVED - Dead code, never connected, replaced by onDataReceived()
// void AgIOService::onNmeaSentenceReceived() - was for legacy serial NMEA parsing

void AgIOService::onNtripStatusChanged(int status, const QString& statusText)
{
    m_ntripStatus = status;
    m_ntripStatusText = statusText;

    // NTRIP is truly connected when ReceivingData (status == 4)
    m_ntripConnected = (status == 4); // ConnectionState::ReceivingData

    // ✅ RECTANGLE PATTERN: Auto-emitted via ntripConnectedChanged(), ntripStatusChanged(), ntripStatusTextChanged()

    qDebug() << "📡 NTRIP status:" << status << statusText
             << "Connected:" << m_ntripConnected.value();
}

void AgIOService::onNtripDataReceived(const QByteArray& rtcmData)
{
    // Forward RTCM corrections to GPS worker or UDP worker
    // This maintains real-time data flow
    Q_UNUSED(rtcmData)
    
    static int dataCounter = 0;
    if (++dataCounter % 100 == 0) { // Debug every 100 packets
        qDebug() << "📡 NTRIP data received:" << rtcmData.size() << "bytes";
    }
}

// Private methods
void AgIOService::setupWorkerThreads()
{
    qCDebug(agioservice) << "Setting up worker threads...";

    // Phase 6.0.21: GPS worker thread removed (GPSWorker deleted - useless thread with no I/O)
    // SerialWorker handles GPS serial I/O, parsing done in AgIOService via PGNParser

    // Create NTRIP worker thread
    m_ntripThread = new QThread(this);
    m_ntripThread->setObjectName("NTRIPWorkerThread");
    m_ntripWorker = new NTRIPWorker();
    m_ntripWorker->moveToThread(m_ntripThread);

    // Phase 6.0.24: UDP socket in main thread (event-driven, no worker needed)
    // Event-driven QUdpSocket initialized after worker threads

    // Phase DeviceInterface: DeviceManager works in main thread (no QThread needed)
    m_deviceManager = DeviceManager::instance();
    m_deviceManager->startWorker();

    // Phase 6.0.24: Start threads (1 worker: NTRIP)
    // UDP is now event-driven in main thread (no worker thread)
    // DeviceManager is also in main thread
    m_ntripThread->start();

    qCDebug(agioservice) << "Worker threads created and started (1 worker: NTRIP, DeviceManager in main thread)";

    // Setup thread-safe connections
    connectWorkerSignals();
}

void AgIOService::connectWorkerSignals()
{
    qCDebug(agioservice) << "Connecting worker signals...";

    // Phase 6.0.21: GPS Worker connections removed (GPSWorker deleted)
    // Serial GPS data now flows: SerialWorker → AgIOService (parse via PGNParser) → FormGPS

    // === NTRIP WORKER CONNECTIONS ===
    if (m_ntripWorker) {
        // Data signals (Qt::QueuedConnection for thread-safe processing)
        connect(m_ntripWorker, &NTRIPWorker::ntripDataReceived,
                this, &AgIOService::onNtripDataReceived, Qt::QueuedConnection);
        connect(m_ntripWorker, &NTRIPWorker::ntripStatusChanged,
                this, &AgIOService::onNtripStatusChanged, Qt::QueuedConnection);
        
        // Command signals (Qt::QueuedConnection for thread-safe commands)
        connect(this, &AgIOService::requestStartNTRIP,
                m_ntripWorker, &NTRIPWorker::startNTRIP, Qt::QueuedConnection);
        connect(this, &AgIOService::requestStopNTRIP,
                m_ntripWorker, &NTRIPWorker::stopNTRIP, Qt::QueuedConnection);

        // ✅ PHASE 5.3 - Advanced NTRIP RTCM Routing Signals
        connect(m_ntripWorker, &NTRIPWorker::routeRTCMToSerial,
                this, &AgIOService::onNTRIPRouteRTCMToSerial, Qt::QueuedConnection);
        connect(m_ntripWorker, &NTRIPWorker::broadcastRTCMToUDP,
                this, &AgIOService::onNTRIPBroadcastRTCMToUDP, Qt::QueuedConnection);
        connect(m_ntripWorker, &NTRIPWorker::rtcmPacketProcessed,
                this, &AgIOService::onNTRIPRTCMPacketProcessed, Qt::QueuedConnection);

        // ✅ Dynamically update NTRIP routing when GPS source is determined/changed
        connect(this, &AgIOService::gpsSourceChanged, this, [this]() {
            if (m_ntripWorker && ntripConnected()) {
                bool sendToSerial = (gpsSource() == "Serial");
                bool sendToUDP = !sendToSerial;
                QMetaObject::invokeMethod(m_ntripWorker, "enableSerialRouting",
                    Qt::QueuedConnection, Q_ARG(bool, sendToSerial));
                QMetaObject::invokeMethod(m_ntripWorker, "enableUDPBroadcast",
                    Qt::QueuedConnection, Q_ARG(bool, sendToUDP));
                qDebug(agioservice) << "NTRIP routing updated dynamically: serial=" << sendToSerial;
            }
        });

        qCDebug(agioservice) << "  ✅ NTRIP worker signals connected (Phase 5.3 + Advanced RTCM routing + dynamic source routing)";
    }

    // === UDP MAIN THREAD CONNECTIONS (Phase 6.0.24) ===
    // Event-driven UDP socket in main thread - no worker thread needed
    // Connect requestStartUDP/requestStopUDP signals to main thread methods
    // Qt::DirectConnection = synchronous same-thread call (<20ns overhead, outside 40 Hz loop)
        connect(this, &AgIOService::requestStartUDP,
             this, &AgIOService::startUDP, Qt::DirectConnection);
    connect(this, &AgIOService::requestStopUDP,
             this, &AgIOService::stopUDP, Qt::DirectConnection);
    connect(this, &AgIOService::requestBluetoothScan,
             this, [this]() {
                 if (m_deviceManager) {
                     m_deviceManager->startBluetoothDiscovery();
                 }
             }, Qt::DirectConnection);

    qCDebug(agioservice) << "  ✅ UDP main thread signals connected (Phase 6.0.24 event-driven architecture)";
    
    // === DEVICE MANAGER CONNECTIONS (Phase DeviceInterface) ===
    // DeviceManager works in main thread - no Qt::QueuedConnection needed
    if (m_deviceManager) {
        // Data reception signals - Legacy 3 ports
        connect(m_deviceManager, &DeviceManager::gpsDataReceived,
                this, &AgIOService::onSerialGPSDataReceived);
        connect(m_deviceManager, &DeviceManager::imuDataReceived,
                this, &AgIOService::onSerialIMUDataReceived);
        connect(m_deviceManager, &DeviceManager::autosteerResponseReceived,
                this, &AgIOService::onSerialAutosteerResponse);

        // Data reception signals - 5 new ports
        connect(m_deviceManager, &DeviceManager::machineDataReceived,
                this, &AgIOService::onSerialMachineDataReceived);
        connect(m_deviceManager, &DeviceManager::radioDataReceived,
                this, &AgIOService::onSerialRadioDataReceived);
        connect(m_deviceManager, &DeviceManager::rtcmDataReceived,
                this, &AgIOService::onSerialRTCMDataReceived);
        connect(m_deviceManager, &DeviceManager::toolDataReceived,
                this, &AgIOService::onSerialToolDataReceived);

        // Connection status signals - Legacy 3 ports
        connect(m_deviceManager, &DeviceManager::gpsConnected,
                this, &AgIOService::onSerialGPSConnected);
        connect(m_deviceManager, &DeviceManager::imuConnected,
                this, &AgIOService::onSerialIMUConnected);
        connect(m_deviceManager, &DeviceManager::autosteerConnected,
                this, &AgIOService::onSerialAutosteerConnected);

        // Connection status signals - 5 new ports
        connect(m_deviceManager, &DeviceManager::gps2Connected,
                this, &AgIOService::onSerialGPS2Connected);
        connect(m_deviceManager, &DeviceManager::machineConnected,
                this, &AgIOService::onSerialMachineConnected);
        connect(m_deviceManager, &DeviceManager::radioConnected,
                this, &AgIOService::onSerialRadioConnected);
        connect(m_deviceManager, &DeviceManager::rtcmConnected,
                this, &AgIOService::onSerialRTCMConnected);
        connect(m_deviceManager, &DeviceManager::toolConnected,
                this, &AgIOService::onSerialToolConnected);

        // Error signals
        connect(m_deviceManager, &DeviceManager::serialError,
                this, &AgIOService::onSerialError);

        // Async operation result signals
        connect(m_deviceManager, &DeviceManager::availablePortsResult,
                this, &AgIOService::onAvailablePortsResult);
        connect(m_deviceManager, &DeviceManager::bluetoothDevicesUpdated,
                this, [this](const QVariantList& devices) {
                    m_bluetoothDevices = devices;
                    emit serialPortListChanged();
                });
        connect(m_deviceManager, &DeviceManager::bluetoothDiscoveryFinished,
                this, [this]() {
                    emit serialPortListChanged();
                });
        connect(m_deviceManager, &DeviceManager::bluetoothDiscoveryError,
                this, [this](const QString& error) {
                    qWarning() << "Bluetooth discovery error:" << error;
                    emit serialPortListChanged();
                });
        
        qDebug() << "  ✅ DeviceManager signals connected";
    }
    
    // Phase 6.0.24: Enhanced UDP worker connections removed (event-driven socket)
    // Module discovery and network scanning will be re-implemented if needed in Phase 2
    
    // Architecture notes:
    // - AgIOService handles GPS UDP reception on port 9999 (exclusive)
    // - AgIOService sends module commands on port 8888
    // - AgIOService complements with:
    //   * Serial GPS via GPSWorker
    //   * NTRIP corrections via NTRIPWorker
    //   * Module communication on port 9999 (GPS data, diagnostics)

    // ✅ PHASE 6.0.20 FIX: QTimer::singleShot(1000) REMOVED
    // UDP now starts immediately in startCommunication() with initialized broadcast address
    // This eliminates race condition and double UDP start
    
    qDebug() << "✅ All worker signals connected";
}

void AgIOService::loadDefaultSettings()
{
    qDebug() << "📂 Default settings handled by SettingsManager - AgIOService no longer manages config";
    // CDC Architecture: All defaults are now handled by SettingsManager
    // AgIOService focuses only on real-time data and communication
}

// Phase 6.0.21: updateVehiclePosition() removed - GPS/position data now stored in FormGPS
// FormHeadland has its own updateVehiclePosition() for headland design

// PHASE 6.0.22.12: Protocol status tracking (protocol-centric)

void AgIOService::updateModuleStatus(const QString& protocolId, const QString& transport,
                                    const QString& sourceID, qint64 timestampMs)
{
    ModuleStatus& status = m_protocolStatusMap[protocolId];  // Key changed from moduleType to protocolId

    status.transport = transport;
    status.sourceID = sourceID;
    status.lastSeenMs = timestampMs;
    status.packetCount++;
    status.isActive = true;

    // Calculate frequency over 1-second windows
    if (status.freqStartTime == 0) {
        status.freqStartTime = timestampMs;
        status.freqPacketCount = 1;
    } else {
        qint64 elapsed = timestampMs - status.freqStartTime;
        status.freqPacketCount++;

        if (elapsed >= 1000) {  // 1 second window
            status.frequency = (status.freqPacketCount * 1000.0) / elapsed;

            // Reset window
            status.freqStartTime = timestampMs;
            status.freqPacketCount = 0;
        }
    }

    // PHASE 6.0.22: Mark pending updates - actual QML property updates happen in timer
    m_pendingModuleUpdates = true;
}

void AgIOService::applyPendingModuleUpdates()
{
    // PHASE 6.0.22.12: Throttled QML property updates (1000ms interval = 1 Hz)
    // - Aligns with frequency calculation window (1 second)
    // - Prevents QML engine corruption from high-frequency updates
    // - 1 Hz is sufficient for monitoring/status display

    if (!m_ready || !m_pendingModuleUpdates) return;

    m_pendingModuleUpdates = false;
    qint64 now = QDateTime::currentMSecsSinceEpoch();

    // Mark protocols as inactive if no data received within 2 seconds
    for (auto it = m_protocolStatusMap.begin(); it != m_protocolStatusMap.end(); ++it) {
        ModuleStatus& status = it.value();
        if (status.isActive && (now - status.lastSeenMs > 2000)) {
            status.isActive = false;
        }
    }

    // PHASE 6.0.22.12: Emit single protocol change signal (replaces 4 individual signals)
    emit activeProtocolsChanged();
}

void AgIOService::sendModuleHello()
{
    // PHASE 6.0.22.12: Send PGN 200 hello to modules every second
    // - Triggers ModSim and hardware modules to respond with PGN 126/123/121 hello messages
    // - Matches C# AgIO OneSecondLoop behavior (FormLoop.cs line 448)
    // - Required for ModSim simulator compatibility

    if (!m_ready) return;

    // Phase 6.0.24: Direct call in main thread (implementation in agioservice_udp.cpp)
    // Send PGN 200 hello to broadcast address (modules listening on port 8888)
    auto* settings = SettingsManager::instance();
    QString ipStr = QString("%1.%2.%3")
                        .arg(settings->ethernet_ipOne())
                        .arg(settings->ethernet_ipTwo())
                        .arg(settings->ethernet_ipThree());
    sendHelloMessage(ipStr);  // Empty string = use broadcast address ???
}

bool AgIOService::shouldAcceptData(const QString& protocolId, const QString& transport)
{
    // PHASE 6.0.22.12: UDP priority logic - Always accept UDP, only accept Serial if UDP inactive
    if (transport == "UDP") return true;

    if (transport == "Serial") {
        // Check if UDP is active for this protocol
        if (!m_protocolStatusMap.contains(protocolId)) return true;

        const ModuleStatus& status = m_protocolStatusMap[protocolId];

        // Accept Serial only if:
        // 1. UDP transport is not active, OR
        // 2. UDP data is stale (>2 seconds old)
        qint64 now = QDateTime::currentMSecsSinceEpoch();
        bool udpActive = (status.transport == "UDP") &&
                        (status.isActive) &&
                        ((now - status.lastSeenMs) < 2000);

        return !udpActive;
    }

    return false;
}

// GSV/GSA -> SatelliteModel. Every sentence of a (possibly multi-line) buffer is
// passed on: a GSV cycle spans several sentences and must not lose any of them.
void AgIOService::feedSatelliteModel(const QByteArray& nmea, const QString& transport, const QString& sourceID)
{
    if (!m_satelliteModel || !nmea.contains("GS")) return;

    const QList<QByteArray> lines = nmea.split('\n');
    for (const QByteArray& line : lines) {
        const QString sentence = QString::fromLatin1(line).trimmed();
        const QString type = PGNParser::extractSentenceType(sentence);
        if (type.length() != 5 || !(type.endsWith("GSV") || type.endsWith("GSA"))) continue;

        const QString protocolId = "$" + type.right(3);
        if (!shouldAcceptData(protocolId, transport)) continue;

        PGNParser::ParsedData parsed = m_pgnParser->parseNMEA(sentence);
        if (!parsed.isValid) continue;

        updateModuleStatus(protocolId, transport, sourceID, QDateTime::currentMSecsSinceEpoch());
        if (parsed.sentenceType == "GSV") m_satelliteModel->processGsv(parsed);
        else m_satelliteModel->processGsa(parsed);
    }
}

void AgIOService::logDebugInfo() const
{
    static int heartbeatCounter = 0;
    if (++heartbeatCounter % 25 == 0) { // Every 25 seconds - reduced spam
        qDebug() << "💓 AgIOService heartbeat - GPS:" << m_gpsConnected 
                << "BT:" << m_bluetoothConnected 
                << "NTRIP:" << m_ntripStatus
                << "Thread:" << QThread::currentThread();
    }
}

// ❌ LEGACY METHODS REMOVED - Replaced by Rectangle Pattern properties
// btnUDPListenOnly_clicked(int) → udpListenOnly property with automatic setter
// ntripDebug(int) → ntripDebugEnabled property with automatic setter
// bluetoothDebug(int) → bluetoothDebugEnabled property with automatic setter
// setIPFromUrl(QString) → ntripUrlIP property with automatic setter

void AgIOService::bt_search(const QString& deviceName)
{
    qDebug() << "🔍 Bluetooth search and connect to device:" << deviceName;
    // Use existing connectBluetooth method which handles the connection
    connectBluetooth(deviceName);
}

void AgIOService::bt_remove_device(const QString& deviceName)
{
    qDebug() << "🗑️ Remove Bluetooth device from paired list:" << deviceName;
    // TODO: Implement device removal from Bluetooth settings/pairing
    // This would typically involve:
    // 1. Remove from system Bluetooth paired devices
    // 2. Update m_bluetoothDevices QVariantList
    // 3. Emit settingsChanged()
}

// ❌ LEGACY METHOD REMOVED: setIPFromUrl → ntripUrlIP property with automatic setter
// DNS lookup logic moved to property setter automatically generated by Rectangle Pattern

void AgIOService::sendPgn(const QByteArray& pgnData)
{
    // Phase 4.6: PGN transmission via UDPWorker (replaces FormGPS SendPgnToLoop)

    if (!pgnData.isEmpty()) {
        // Qt 6.8 fix: Remove debug spam - this function is called very frequently
        // qDebug() << "📡 Sending PGN data:" << pgnData.size() << "bytes via UDP";

        // Blockage / RateControl / Yield / Machine PGNs go to the transport selected in settings
        if (routeModulePgn(pgnData)) {
            return;
        }

        // Route AutoSteer PGNs to the transport where the module's hello was received:
        // hello via serial → write to serial port, hello via UDP → broadcast via UDP
        if (m_autosteerTransport == AutosteerTransport::Serial &&
            isAutoSteerPgn(pgnData) &&
            m_deviceManager && m_deviceManager->isConnected("AutoSteer")) {
            m_deviceManager->sendToDevice("AutoSteer", pgnData);
            m_packetsSent++;
        } else {
            // Phase 6.0.24: Direct call in main thread (implementation in agioservice_udp.cpp)
            sendToTractor(pgnData);
        }
    } else {
        qWarning() << "❌ Cannot send PGN: empty data";
    }
}

bool AgIOService::isAutoSteerPgn(const QByteArray& pgnData) const
{
    if (pgnData.size() < 5) return false;
    if (static_cast<quint8>(pgnData[0]) != 0x80 ||
        static_cast<quint8>(pgnData[1]) != 0x81) return false;

    quint8 pgn = static_cast<quint8>(pgnData[3]);
    return (pgn == 254 || pgn == 252 || pgn == 251);
}

QString AgIOService::moduleTransportForPgn(quint8 pgn, QString* serialDevice) const
{
    auto* settings = SettingsManager::instance();
    QString transport;
    QString device = QStringLiteral("Machine");

    switch (pgn) {
    case 244:  // Blockage data
    case 245:  // Blockage settings
        transport = settings->transport_blockage();
        device = QStringLiteral("Tool");  // QML "Blockage" port
        break;
    case 240:  // RateControl data
    case 241:  // Rate settings
    case 242:  // Rate PID
        transport = settings->transport_rateControl();
        break;
    case 223:  // Yield data
    case 224:  // Yield calibration command
        transport = settings->transport_yield();
        break;
    case 239:  // Machine data (sections, hydraulics)
        transport = settings->transport_machine();
        break;
    default:
        return QString();
    }

    if (serialDevice) {
        *serialDevice = device;
    }
    return transport;
}

bool AgIOService::isCanTransportUsed() const
{
    auto* settings = SettingsManager::instance();
    return settings->transport_blockage() == "CAN" ||
           settings->transport_rateControl() == "CAN" ||
           settings->transport_yield() == "CAN" ||
           settings->transport_machine() == "CAN";
}

bool AgIOService::routeModulePgn(const QByteArray& pgnData)
{
    if (pgnData.size() < 5 ||
        static_cast<quint8>(pgnData[0]) != 0x80 ||
        static_cast<quint8>(pgnData[1]) != 0x81) {
        return false;
    }

    QString serialDevice;
    const QString transport = moduleTransportForPgn(static_cast<quint8>(pgnData[3]), &serialDevice);

    if (transport == "Serial") {
        if (m_deviceManager && m_deviceManager->isConnected(serialDevice)) {
            m_deviceManager->sendToDevice(serialDevice, pgnData);
            m_packetsSent++;
        }
        return true;
    }

#ifndef Q_OS_ANDROID
    if (transport == "CAN") {
        // PGNs without a CAN id (e.g. 245) are not sent anywhere
        if (m_canBridge) {
            m_canBridge->sendPgn(pgnData);
        }
        return true;
    }
#endif

    // "UDP" - and "CAN" on Android, where the Java service forwards UDP to CAN
    return false;
}

void AgIOService::processModuleFrame(const QByteArray& frame, const QString& transport, const QString& sourceID)
{
    if (!m_pgnParser || frame.size() < 6 ||
        static_cast<quint8>(frame[0]) != 0x80 ||
        static_cast<quint8>(frame[1]) != 0x81) {
        return;
    }

    PGNParser::ParsedData parsedData = m_pgnParser->parse(frame);
    if (!parsedData.isValid || parsedData.sourceType != "PGN") {
        return;
    }

    qint64 timestamp = QDateTime::currentMSecsSinceEpoch();
    parsedData.sourceTransport = transport;
    parsedData.sourceID = sourceID;
    parsedData.timestampMs = timestamp;
    updateModuleStatus("PGN" + QString::number(parsedData.pgnNumber), transport, sourceID, timestamp);

    switch (parsedData.pgnNumber) {
    case 122:  // Hello RateControl
        m_localCntrRateControl = 0;
        if (!rateControlConnected()) setRateControlConnected(true);
        break;
    case 123:  // Hello Machine
        m_localCntrMachine = 0;
        if (!machineConnected()) setMachineConnected(true);
        break;
    case 124:  // Hello Blockage
        m_localCntrBlockage = 0;
        if (!blockageConnected()) setBlockageConnected(true);
        break;
    default:
        dispatchModulePgn(parsedData);
        break;
    }
}

void AgIOService::dispatchModulePgn(const PGNParser::ParsedData& data)
{
    switch (data.pgnNumber) {
    case 244:  // Blockage Data
        m_localCntrBlockage = 0;
        if (!blockageConnected()) setBlockageConnected(true);
        emit blockageDataReady(data);
        break;

    case 240:  // RateControl Data
        m_localCntrRateControl = 0;
        if (!rateControlConnected()) setRateControlConnected(true);
        emit rateControlDataReady(data);
        break;

    case 223:  // Yield Data
        m_localCntrYield = 0;
        setYieldConnected(true);
        emit yieldDataReady(data);
        break;

    case 243:  // Wheel Speed
        emit wheelSpeedDataReady(data);
        break;

    case 220:  // Machine Plough Data
        m_localCntrPlough = 0;
        if (!ploughConnected()) setPloughConnected(true);
        emit ploughDataReady(data);
        break;

    default:
        break;
    }
}

void AgIOService::onCanPgnReceived(const QByteArray& pgnPacket)
{
    processModuleFrame(pgnPacket, "CAN", m_canBridge ? m_canBridge->interfaceName() : QString());
}

void AgIOService::updateCanBridge()
{
#ifndef Q_OS_ANDROID
    auto* settings = SettingsManager::instance();
    const bool canUsed = m_initialized && isCanTransportUsed();

    if (!canUsed) {
        if (m_canBridge) {
            m_canBridge->close();
        }
    } else {
        if (!m_canBridge) {
            m_canBridge = new CanBridge(this);
            connect(m_canBridge, &CanBridge::pgnReceived, this, &AgIOService::onCanPgnReceived);
            connect(m_canBridge, &CanBridge::openChanged, this, &AgIOService::updateCanStatusText);
        }
        m_canBridge->open(settings->can_interface());
    }
#endif
    updateCanStatusText();
}

void AgIOService::updateCanStatusText()
{
#ifdef Q_OS_ANDROID
    // The Java service owns the CAN bus and talks to us over UDP
    m_canStatusText = tr("CAN via Android service (UDP)");
#else
    const bool canUsed = m_initialized && isCanTransportUsed();

    if (!m_canBridge || !canUsed) {
        m_canStatusText = tr("CAN not used");
    } else if (!m_canBridge->isOpen()) {
        m_canStatusText = tr("%1: not available, retrying").arg(m_canBridge->interfaceName());
    } else {
        m_canStatusText = tr("%1: RX %2  TX %3  TX errors %4")
                              .arg(m_canBridge->interfaceName())
                              .arg(m_canBridge->rxFrames())
                              .arg(m_canBridge->txFrames())
                              .arg(m_canBridge->txErrors());
    }
#endif
}

void AgIOService::updateGgaFromCorrectedPosition(double lat, double lon, double alt, int quality, int satellites)
{
    if (quality <= 0 || satellites <= 0) return;
    QString gga = buildGGASentence(lat, lon, alt, quality, satellites, QString());
    setGgaSentence(gga);
    if (m_ntripWorker) {
        QMetaObject::invokeMethod(m_ntripWorker, "updateGGA",
                                  Qt::QueuedConnection,
                                  Q_ARG(QString, gga));
    }
}

// Build GGA sentence from parsed position data (KSXT → GGA conversion)
QString buildGGASentence(double lat, double lon, double alt, int quality, int satellites, const QString& timeStr)
{
    // Time: HHMMSS.SS from KSXT format YYYYMMDDHHMMSS.SS
    QString ggaTime = "000000.00";
    if (timeStr.length() >= 14) {
        ggaTime = timeStr.mid(8, 6) + ".00"; // HHMMSS.00
    }

    // Lat: DDMM.MMMMMM (decimal degrees → degrees minutes)
    char latHem = lat >= 0 ? 'N' : 'S';
    double latAbs = qAbs(lat);
    int latDeg = static_cast<int>(latAbs);
    double latMin = (latAbs - latDeg) * 60.0;
    QString latStr = QString("%1%2")
        .arg(latDeg, 2, 10, QChar('0'))
        .arg(latMin, 7, 'f', 5, QChar('0'));

    // Lon: DDDMM.MMMMMM
    char lonHem = lon >= 0 ? 'E' : 'W';
    double lonAbs = qAbs(lon);
    int lonDeg = static_cast<int>(lonAbs);
    double lonMin = (lonAbs - lonDeg) * 60.0;
    QString lonStr = QString("%1%2")
        .arg(lonDeg, 3, 10, QChar('0'))
        .arg(lonMin, 7, 'f', 5, QChar('0'));

    QString altStr = QString::number(alt, 'f', 1);
    QString gga = QString("$GPGGA,%1,%2,%3,%4,%5,%6,%7,1.0,%8,M,0.0,M,,")
        .arg(ggaTime)
        .arg(latStr)
        .arg(latHem)
        .arg(lonStr)
        .arg(lonHem)
        .arg(quality)
        .arg(satellites)
        .arg(altStr);

    // Checksum
    int checksum = 0;
    for (int i = 1; i < gga.length(); ++i) {
        checksum ^= static_cast<unsigned char>(gga.at(i).toLatin1());
    }
    gga += QString("*%1").arg(checksum, 2, 16, QChar('0')).toUpper();
    return gga;
}

// Serial Worker slot implementations
void AgIOService::onSerialGPSDataReceived(const QString& nmea)
{
    qDebug(agioservice) << "AgIOService: onSerialGPSDataReceived received:" << nmea.left(50);
    if (nmea.isEmpty()) return;

    m_localCntrGPS = 0;

    QByteArray data = nmea.toUtf8();
    feedSatelliteModel(data, "Serial", "GPS");

    PGNParser::ParsedData parsedData = m_pgnParser->parse(data);

    if (!parsedData.isValid) {
        return;
    }

    // GSV/GSA only for SatelliteModel (fed above)
    if (parsedData.sentenceType == "GSV" || parsedData.sentenceType == "GSA") {
        return;
    }

    if (parsedData.sourceType == "NMEA") {
        qDebug() << "AgIOService: emitting nmeaDataReady, sentenceType:" << parsedData.sentenceType << "lat:" << parsedData.latitude << "lon:" << parsedData.longitude;
        setGpsSource("Serial");
        emit nmeaDataReady(parsedData);

        static int propertyUpdateCounter = 0;
        if (++propertyUpdateCounter % 4 == 0) {
            setGpsQuality(parsedData.quality);
            setSatellites(parsedData.satellites);
            if (!gpsConnected()) setGpsConnected(true);

            QString sentence = nmea.trimmed();
            if (parsedData.sentenceType == "GGA") setGgaSentence(sentence);
            else if (parsedData.sentenceType == "VTG") setVtgSentence(sentence);
            else if (parsedData.sentenceType == "RMC") setRmcSentence(sentence);
            else if (parsedData.sentenceType == "PANDA") setPandaSentence(sentence);
            else if (parsedData.sentenceType == "PAOGI") setPaogiSentence(sentence);
            else if (parsedData.sentenceType == "HDT") setHdtSentence(sentence);
            else if (parsedData.sentenceType == "AVR") setAvrSentence(sentence);
            else if (parsedData.sentenceType == "KSXT") setSxtSentence(sentence);
        }

        QString protocolId = "$" + parsedData.sentenceType;
        qint64 timestamp = QDateTime::currentMSecsSinceEpoch();
        updateModuleStatus(protocolId, "Serial", "GPS", timestamp);

        emit gpsDataReceived(nmea);
    }
}

void AgIOService::onAndroidGnssPosition(const PGNParser::ParsedData &data)
{
    if (!data.isValid)
        return;

    m_localCntrGPS = 0;
    setGpsSource("Android");
    setGpsConnected(true);
    setSatellites(data.satellites);
    setGpsQuality(data.quality);
    emit nmeaDataReady(data);
}

void AgIOService::onSerialIMUDataReceived(const QByteArray& imuData)
{
    // PHASE 6.1 - Real-time module type detection
    QString detectedType = analyzeDataPattern(imuData);
    if (detectedType == "GPS") {
        QString portName = getConnectedPortName("IMU");
        qWarning() << "⚠️ GPS data detected on IMU port" << portName << "! Auto-disconnecting to prevent errors.";
        emit moduleTypeDetected(portName, "GPS", QString::fromLatin1(imuData));
        emit moduleValidationFailed(portName, "IMU", "GPS");

        // Auto-disconnect to prevent infinite loop
        QMetaObject::invokeMethod(this, [this]() {
            disconnectPort("IMU");
            qDebug() << "🔌 Auto-disconnected IMU port due to wrong module type";
        }, Qt::QueuedConnection);
        return;
    }
    else if (detectedType == "Computer") {
        QString portName = getConnectedPortName("IMU");
        qWarning() << "⚠️ Computer/System data detected on IMU port" << portName << "! Auto-disconnecting to prevent errors.";
        emit moduleTypeDetected(portName, "Computer", QString::fromLatin1(imuData));
        emit moduleValidationFailed(portName, "IMU", "Computer");

        // Auto-disconnect to prevent infinite loop
        QMetaObject::invokeMethod(this, [this]() {
            disconnectPort("IMU");
            qDebug() << "🔌 Auto-disconnected IMU port due to wrong module type";
        }, Qt::QueuedConnection);
        return;
    }

    // Emit signal for QML SerialMonitor (Phase 6.1)
    emit imuDataReceived(QString::fromLatin1(imuData.toHex(' ')));

    m_localCntrIMU = 0;

    // Process IMU binary data and extract roll, pitch, yaw
    // This is a simplified implementation - actual parsing depends on IMU protocol

    if (imuData.size() >= 32) { // Assuming 32-byte IMU packets
        // Extract IMU data (implementation depends on specific IMU protocol)
        // For now, just emit the signal
        qDebug() << "📐 Serial IMU data received:" << imuData.size() << "bytes";

        // TODO: Parse actual IMU data format and update m_imuRoll, m_imuPitch, etc.
        // ✅ RECTANGLE PATTERN: Auto-emitted via imuRollChanged(), imuPitchChanged(), imuYawChanged()
    }
}

void AgIOService::onSerialAutosteerResponse(const QByteArray& response)
{
    // PHASE 6.1 - Real-time module type detection
    QString detectedType = analyzeDataPattern(response);
    if (detectedType == "GPS") {
        QString portName = getConnectedPortName("Steer");
        qWarning() << "⚠️ GPS data detected on AutoSteer port" << portName << "! Auto-disconnecting to prevent errors.";
        emit moduleTypeDetected(portName, "GPS", QString::fromLatin1(response));
        emit moduleValidationFailed(portName, "Steer", "GPS");

        // Auto-disconnect to prevent infinite loop
        QMetaObject::invokeMethod(this, [this]() {
            disconnectPort("Steer");
            qDebug() << "🔌 Auto-disconnected Steer port due to wrong module type";
        }, Qt::QueuedConnection);
        return;
    }
    else if (detectedType == "Computer") {
        QString portName = getConnectedPortName("Steer");
        qWarning() << "⚠️ Computer/System data detected on AutoSteer port" << portName << "! Auto-disconnecting to prevent errors.";
        emit moduleTypeDetected(portName, "Computer", QString::fromLatin1(response));
        emit moduleValidationFailed(portName, "Steer", "Computer");

        // Auto-disconnect to prevent infinite loop
        QMetaObject::invokeMethod(this, [this]() {
            disconnectPort("Steer");
            qDebug() << "🔌 Auto-disconnected Steer port due to wrong module type";
        }, Qt::QueuedConnection);
        return;
    }

    // Detect AutoSteer module hello/status on serial and route PGNs back to serial
    if (response.size() >= 5 &&
        static_cast<quint8>(response[0]) == 0x80 &&
        static_cast<quint8>(response[1]) == 0x81) {
        quint8 pgn = static_cast<quint8>(response[3]);
        if (pgn == 199 || pgn == 126 || pgn == 253) {
            m_localCntrSteer = 0;
            if (m_autosteerTransport != AutosteerTransport::Serial) {
                m_autosteerTransport = AutosteerTransport::Serial;
                qDebug() << "🎛️ AutoSteer module detected on SERIAL (PGN" << pgn
                         << ") - routing AutoSteer PGNs to serial port";
            }
            if (!steerConnected()) setSteerConnected(true);
            qint64 timestamp = QDateTime::currentMSecsSinceEpoch();
            updateModuleStatus("PGN" + QString::number(pgn), "Serial", getConnectedPortName("Steer"), timestamp);
        }
    }

    // Parse AutoSteer PGN feedback (PGN 253/250) and forward to UI (same as UDP path)
    if (response.size() >= 5 &&
        static_cast<quint8>(response[0]) == 0x80 &&
        static_cast<quint8>(response[1]) == 0x81) {
        PGNParser::ParsedData parsedData = m_pgnParser->parse(response);
        if (parsedData.isValid) {
            switch (parsedData.pgnNumber) {
                case 253:  // AutoSteer status (actual angle, switches, PWM)
                m_localCntrSteer = 0;
                if (!steerConnected()) setSteerConnected(true);
                case 250:  // AutoSteer sensor (pressure/current)
                    emit steerDataReady(parsedData);
                    break;
                case 211:  // External IMU module
                    m_localCntrIMU = 0;
                    emit imuDataReady(parsedData);
                    break;
                case 212:  // IMU disconnect sentinel
                    emit imuDataReady(parsedData);
                    break;
                default:
                    break;
            }
        }
    }

    // Emit signal for QML SerialMonitor (Phase 6.1)
    emit autosteerDataReceived(QString::fromLatin1(response.toHex(' ')));

    qDebug() << "🎛️ Serial AutoSteer response:" << response;

    // Process AutoSteer response - could be status, acknowledgment, or error
    // Implementation depends on AutoSteer protocol

    // For now, just log the response
    QString responseStr = QString::fromLatin1(response);
    qDebug() << "AutoSteer response:" << responseStr;
}

void AgIOService::onSerialGPSConnected(bool connected)
{
    qDebug() << "📡 Serial GPS connection status:" << connected;

    // Update GPS connection status for QML (Phase 6.1) - Qt 6.8 QProperty setValue()
    m_gpsConnected = connected;  // Rectangle Pattern: auto-emits gpsConnectedChanged()
    // ✅ RECTANGLE PATTERN: Auto-emitted via gpsConnectedChanged(), gpsQualityChanged(), satellitesChanged(), ageChanged()
}

void AgIOService::onSerialIMUConnected(bool connected)
{
    qDebug() << "🧭 Serial IMU connection status:" << connected;

    // Update IMU connection status for QML (Phase 6.1)
    m_imuConnected = connected;
    // ✅ RECTANGLE PATTERN: Auto-emitted via imuConnectedChanged()

    if (connected) {
        qDebug() << "✅ Serial IMU connected and ready";
    } else {
        qDebug() << "❌ Serial IMU disconnected";
    }
    
    // TODO: Add specific serial IMU status property if needed
    // ✅ RECTANGLE PATTERN: Auto-emitted via imuRollChanged(), imuPitchChanged(), imuYawChanged()
}

void AgIOService::onSerialAutosteerConnected(bool connected)
{
    qDebug() << "🎛️ Serial AutoSteer connection status:" << connected;

    // Update Steer connection status for QML (Phase 6.1)
    m_steerConnected = connected;
    // ✅ RECTANGLE PATTERN: Auto-emitted via steerConnectedChanged()

    if (connected) {
        qDebug() << "✅ Serial AutoSteer connected and ready";
    } else {
        qDebug() << "❌ Serial AutoSteer disconnected";
    }
    
    // TODO: Add specific serial AutoSteer status property if needed
}

void AgIOService::onSerialError(const QString& portName, const QString& error)
{
    // Log a given error only once per port. Run-time errors (port removed,
    // open failures) were being re-logged on every retry/open attempt,
    // which flooded the log with identical lines (e.g. twice per port at
    // startup on desktop with no serial devices).
    if (m_lastSerialError.value(portName) == error)
        return;
    m_lastSerialError.insert(portName, error);
    qWarning() << "⚠️ Serial error on" << portName << ":" << error;
    
    // Handle serial errors - could trigger reconnection attempts or UI notifications
    // For critical errors, might want to emit specific error signals
    
    if (error.contains("Resource error") || error.contains("Device not found")) {
        qCritical() << "🚨 Critical serial error on" << portName << "- device disconnected";
        
        // Update connection status based on port
        if (portName == "GPS") {
            onSerialGPSConnected(false);
        } else if (portName == "IMU") {
            onSerialIMUConnected(false);
        } else if (portName == "AutoSteer") {
            onSerialAutosteerConnected(false);
        }
    }
}

// ========== Enhanced UI Integration (Phase 4.5.4) ==========

// Note: UI Status getters moved to header as inline functions using .value()
// Note: discoveredModules() getter moved to header as inline function using .value()
// Note: Network Interface getters moved to header as inline functions using .value()

void AgIOService::refreshNetworkInterfaces()
{
    qDebug() << "🔄 Refreshing network interfaces";

    // Phase 6.0.24: Direct call in main thread (implementation in agioservice_udp.cpp)
    QVariantList interfaces = getNetworkInterfaces();
    setNetworkInterfaces(interfaces);
    qDebug() << "✅ Network interfaces refreshed:" << interfaces.size() << "interfaces found";
}

void AgIOService::autoConfigureFromDetection()
{
    // Phase 6.0.24: Use BINDABLE property directly (main thread)
    QString detectedSubnet = m_discoveredModuleSubnet;
    if (detectedSubnet.isEmpty()) {
        qDebug() << "⚠️ No module subnet detected for auto-configuration";
        return;
    }

    qDebug() << "🎯 Auto-configuring from detected subnet:" << detectedSubnet;

    // Parse subnet parts (e.g., "192.168.5" -> 192, 168, 5)
    QStringList parts = detectedSubnet.split('.');
    if (parts.size() >= 3) {
        bool ok1, ok2, ok3;
        int ip1 = parts[0].toInt(&ok1);
        int ip2 = parts[1].toInt(&ok2);
        int ip3 = parts[2].toInt(&ok3);

        if (ok1 && ok2 && ok3) {
            // ✅ CRITICAL FIX: Auto-Configure should bring MODULE to PC subnet (192.168.1.x)
            // Force target subnet to PC subnet (not current UDP settings)
            QString pcSubnet = "192.168.1";  // Hardcode for now - we know PC is on 192.168.1.x
            QStringList pcParts = pcSubnet.split('.');

            if (pcParts.size() >= 3) {
                int targetIP1 = pcParts[0].toInt();
                int targetIP2 = pcParts[1].toInt();
                int targetIP3 = pcParts[2].toInt();

                qDebug() << "🎯 Module detected on" << detectedSubnet << "- bringing module to PC subnet" << targetIP1 << "." << targetIP2 << "." << targetIP3;

                // CDC Architecture: Temporarily set UDP config to PC subnet via SettingsManager
                auto* settings = SettingsManager::instance();
                int oldIP3 = settings->ethernet_ipThree();
                settings->setEthernet_ipOne(targetIP1);
                settings->setEthernet_ipTwo(targetIP2);
                settings->setEthernet_ipThree(targetIP3);

                // ✅ TEST: Add PGN 202 wake-up call before PGN 201 to test response
                qDebug() << "🔊 TEST: Sending PGN 202 wake-up before PGN 201...";
                // Phase 6.0.24: Direct call in main thread (implementation in agioservice_udp.cpp)
                wakeUpModules("255.255.255.255");

                // ✅ CDC COMPLIANT: Replace QThread::msleep(1000) with async timer
                QTimer::singleShot(1000, this, [this]() {
                    qDebug() << "⏰ Waited 1 second for module wake-up response";
                    // Now send PGN 201
                    sendPGN201ToDetectedModule();
                    // Phase 6.0.38: Wait 3 seconds for module to reboot, then verify with new scan
                    QTimer::singleShot(3000, this, [this]() {
                        qDebug() << "🔍 Auto-Configure: Module should have rebooted - starting verification scan...";
                        scanAllSubnets();
                    });
                });

                qDebug() << "✅ Auto-Configure: Sent PGN 201 to change module from" << detectedSubnet << "to" << targetIP1 << "." << targetIP2 << "." << targetIP3;
            } else {
                qDebug() << "❌ Cannot determine PC subnet for auto-configure";
            }

            // configureSubnet() handles the logging
        } else {
            qDebug() << "❌ Invalid subnet format:" << detectedSubnet;
        }
    } else {
        qDebug() << "❌ Invalid subnet format:" << detectedSubnet;
    }
}

void AgIOService::sendPGN201ToDetectedModule()
{
    qDebug() << "🚀 Sending direct PGN 201 to detected module (skipping PGN 202 scan)";

    // Build PGN 201 message - exactly like configureSubnet() but without 202 scan
    QByteArray sendIPToModules;
    sendIPToModules.append(char(0x80)); // Header 1
    sendIPToModules.append(char(0x81)); // Header 2
    sendIPToModules.append(char(0x7F)); // Source AgIO
    sendIPToModules.append(char(201)); // PGN 201 (Set Subnet - 0xC9)
    sendIPToModules.append(char(5)); // Length = 5 bytes payload

    // 5-byte payload (AgIO original format):
    sendIPToModules.append(char(201)); // Payload 1: PGN repeat (0xC9)
    sendIPToModules.append(char(201)); // Payload 2: PGN repeat (0xC9)
    // CDC Architecture: Get IP values from SettingsManager
    auto* settings = SettingsManager::instance();
    sendIPToModules.append(char(settings->ethernet_ipOne())); // Payload 3: IP1 (192 = 0xC0)
    sendIPToModules.append(char(settings->ethernet_ipTwo())); // Payload 4: IP2 (168 = 0xA8)
    sendIPToModules.append(char(settings->ethernet_ipThree())); // Payload 5: IP3 (target subnet)

    // Calculate checksum
    quint8 checksum = 0x47;
    sendIPToModules.append(char(checksum));

    qDebug() << "📦 PGN 201 message:" << sendIPToModules.toHex(' ');
    qDebug() << "🎯 Target subnet:" << settings->ethernet_ipOne() << "." << settings->ethernet_ipTwo() << "." << settings->ethernet_ipThree();

    // ✅ TEST: Send PGN 201 using SAME method as PGN 202 (255.255.255.255 global broadcast)
    qDebug() << "🎯 TEST: Sending PGN 201 via SAME broadcast method as PGN 202 (255.255.255.255)";

    // Phase 6.0.24: Direct call in main thread (implementation in agioservice_udp.cpp)
    sendToAllInterfaces(sendIPToModules, "255.255.255.255", 8888);

    qDebug() << "✅ PGN 201 sent via GLOBAL broadcast like PGN 202!";

    // CDC Architecture: Settings saved automatically by SettingsManager
}

bool AgIOService::canReachModuleSubnet(const QString& subnet)
{
    // Phase 6.0.24: Direct call in main thread (implementation in agioservice_udp.cpp)
    return hasInterfaceOnSubnet(subnet);
}

// Phase 6.0.24: scanAllSubnets() implementation moved to agioservice_udp.cpp (line 715)

void AgIOService::updateModuleStatus()
{
    QString newStatus = moduleStatusText();
    // ✅ RECTANGLE PATTERN: Direct access
    if (m_moduleStatusText != newStatus) {
        m_moduleStatusText = newStatus;  // Rectangle Pattern: auto-emits moduleStatusTextChanged()
        // ✅ RECTANGLE PATTERN: Global statusChanged() redundant with specific property signals
    }
}

void AgIOService::updateSerialStatus()
{
    QString newStatus = serialStatusText();
    if (m_serialStatusText != newStatus) {
        m_serialStatusText = newStatus;  // Rectangle Pattern: auto-emits serialStatusTextChanged()
        // ✅ RECTANGLE PATTERN: Global statusChanged() redundant with specific property signals
    }
}

void AgIOService::clearErrorDialog()
{
    // ✅ RECTANGLE PATTERN: Direct access
    if (m_showErrorDialog) {
        m_showErrorDialog = false;
        m_lastErrorMessage = "";
        emit errorOccurred("");
    }
}

// Phase 6.0.24: startModuleDiscovery() implementation moved to agioservice_udp.cpp
// Phase 6.0.24: stopModuleDiscovery() implementation moved to agioservice_udp.cpp

void AgIOService::onAgIOServiceToggled()
{
    SettingsManager* settings = SettingsManager::instance();
    bool isAgIOOn = settings->feature_isAgIOOn();

    qDebug() << "🔧 AgIOService toggled to:" << (isAgIOOn ? "ON" : "OFF");

    if (isAgIOOn) {
        // Start AgIOService - enable all communication workers
        startCommunication();
        qDebug() << "✅ AgIOService started - hardware priority enabled";
    } else {
        // Stop AgIOService - disable all communication workers
        stopCommunication();
        qDebug() << "🛑 AgIOService stopped - manual QML controls enabled";
    }
}

void AgIOService::onSubnetScanCompleted(const QString& activeSubnet)
{
    if (activeSubnet.isEmpty()) {
        qDebug() << "❌ Subnet scan completed - no active modules found";
        m_moduleStatusText = "No AgOpenGPS modules found on network";  // Rectangle Pattern: auto-emits moduleStatusTextChanged()
        emit statusMessageChanged("No modules found - please check module power and network connection");
    } else {
        qDebug() << "✅ Subnet scan completed - active subnet:" << activeSubnet;
        m_moduleStatusText = QString("Module active on subnet %1").arg(activeSubnet);  // Rectangle Pattern: auto-emits moduleStatusTextChanged()
        emit statusMessageChanged("Module configured successfully on subnet " + activeSubnet);
    }

    // ✅ RECTANGLE PATTERN: Global statusChanged() redundant with specific property signals
}

// ===== PHASE 5.2 - Extended Serial Worker slots for 5 new ports =====

// Connection status slots for 5 new ports
void AgIOService::onSerialGPS2Connected(bool connected)
{
    qDebug() << "📰 Serial GPS2" << (connected ? "connected" : "disconnected");

    // Update internal status and emit QML signal
    // Note: GPS2 uses same GPS properties since it's secondary GPS
    // ✅ RECTANGLE PATTERN: Auto-emitted via gpsConnectedChanged(), gpsQualityChanged(), satellitesChanged(), ageChanged()
    // ✅ RECTANGLE PATTERN: Settings changes handled by SettingsManager singleton (no signal needed)
}

void AgIOService::onSerialMachineConnected(bool connected)
{
    qDebug() << "🚜 Serial Machine" << (connected ? "connected" : "disconnected");

    // Update machine connection status (Phase 5.1 property)
    m_machineConnected = connected;  // Rectangle Pattern: auto-emits machineConnectedChanged() (was duplicate m_isMachineConnected)
    // ✅ RECTANGLE PATTERN: Auto-emitted via module status properties (imuConnectedChanged(), steerConnectedChanged(), etc.)
    // ✅ RECTANGLE PATTERN: Settings changes handled by SettingsManager singleton (no signal needed)
}

void AgIOService::onSerialRadioConnected(bool connected)
{
    qDebug() << "📻 Serial Radio" << (connected ? "connected" : "disconnected");

    // Radio connection doesn't have dedicated property, use serial status
    updateSerialStatus();
    // ✅ RECTANGLE PATTERN: Settings changes handled by SettingsManager singleton (no signal needed)
}

void AgIOService::onSerialRTCMConnected(bool connected)
{
    qDebug() << "🛰️ Serial RTCM" << (connected ? "connected" : "disconnected");

    // RTCM affects NTRIP status since it can route corrections
    if (connected) {
        m_ntripStatusText = "RTCM Serial Active";  // Rectangle Pattern: auto-emits ntripStatusTextChanged()
    } else if (!m_ntripEnabled) {
        m_ntripStatusText = "NTRIP Off";  // Rectangle Pattern: auto-emits ntripStatusTextChanged()
    }

    // ✅ RECTANGLE PATTERN: Auto-emitted via ntripConnectedChanged(), ntripStatusChanged(), ntripStatusTextChanged()
    // ✅ RECTANGLE PATTERN: Settings changes handled by SettingsManager singleton (no signal needed)
}

void AgIOService::onSerialToolConnected(bool connected)
{
    qDebug() << "Serial Tool" << (connected ? "connected" : "disconnected");

    // Tool connection uses general serial status
    updateSerialStatus();
    // ✅ RECTANGLE PATTERN: Settings changes handled by SettingsManager singleton (no signal needed)
}

// Data reception slots for 5 new ports
void AgIOService::onSerialMachineDataReceived(const QByteArray& machineData)
{
    // PHASE 6.1 - Real-time module type detection
    QString detectedType = analyzeDataPattern(machineData);
    if (detectedType == "GPS") {
        QString portName = getConnectedPortName("Machine");
        qWarning() << "GPS data detected on Machine port" << portName << "! Auto-disconnecting to prevent errors.";
        emit moduleTypeDetected(portName, "GPS", QString::fromLatin1(machineData));
        emit moduleValidationFailed(portName, "Machine", "GPS");

        // Auto-disconnect to prevent infinite loop
        QMetaObject::invokeMethod(this, [this]() {
            disconnectPort("Machine");
            qDebug() << "Auto-disconnected Machine port due to wrong module type";
        }, Qt::QueuedConnection);
        return;
    }
    else if (detectedType == "Computer") {
        QString portName = getConnectedPortName("Machine");
        qWarning() << "Computer/System data detected on Machine port" << portName << "! Auto-disconnecting to prevent errors.";
        emit moduleTypeDetected(portName, "Computer", QString::fromLatin1(machineData));
        emit moduleValidationFailed(portName, "Machine", "Computer");

        // Auto-disconnect to prevent infinite loop
        QMetaObject::invokeMethod(this, [this]() {
            disconnectPort("Machine");
            qDebug() << "🔌 Auto-disconnected Machine port due to wrong module type";
        }, Qt::QueuedConnection);
        return;
    }

    // Emit signal for QML SerialMonitor (Phase 6.1)
    emit machineDataReceived(QString::fromLatin1(machineData.toHex(' ')));

    m_localCntrMachine = 0;

    // RateControl / Yield / Machine module PGNs (same parsing as UDP)
    processModuleFrame(machineData, "Serial", getConnectedPortName("Machine"));
}

void AgIOService::onSerialRadioDataReceived(const QByteArray& radioData)
{
    // Process radio communication data
    qDebug() << "Radio data received:" << radioData.size() << "bytes";

    // TODO: Parse radio protocol for field communications
    // This would integrate with Phase 6 RadioConfig.qml
}

void AgIOService::onSerialRTCMDataReceived(const QByteArray& rtcmData)
{
    // Process RTCM correction data
    qDebug() << "RTCM data received:" << rtcmData.size() << "bytes";

    // CDC Architecture: Check NTRIP routing from SettingsManager
    auto* settings = SettingsManager::instance();
    // Route RTCM to GPS if configured
    if (settings->nmea_sendToSerial() && m_deviceManager) {
        // Send to main GPS port
        m_deviceManager->sendToDevice("GPS", rtcmData);

        // Update NTRIP raw count for UI
        // ✅ RECTANGLE PATTERN: Direct access for increment
        m_rawTripCount = m_rawTripCount + 1;
        // ✅ RECTANGLE PATTERN: Auto-emitted via ntripConnectedChanged(), ntripStatusChanged(), ntripStatusTextChanged()
    }
}

void AgIOService::onSerialToolDataReceived(const QByteArray& toolData)
{
    // Blockage module port ("Blockage" in QML, "Tool" in DeviceManager)
    emit blockageDataReceived(QString::fromLatin1(toolData.toHex(' ')));
    processModuleFrame(toolData, "Serial", getConnectedPortName("Blockage"));
}

// ===== PHASE 5.3 - Extended Worker slots implementation =====

// NTRIP Worker Phase 5.3 slots for RTCM routing
void AgIOService::onNTRIPRouteRTCMToSerial(const QByteArray& rtcmData)
{
    qDebug() << "Routing RTCM to serial:" << rtcmData.size() << "bytes";

    // Write RTCM corrections to the GPS serial port
    if (m_deviceManager) {
        m_deviceManager->sendToDevice("GPS", rtcmData);
    }

    // Update NTRIP status to show serial routing
    m_ntripStatusText = QString("RTCM→Serial (%1B)").arg(rtcmData.size());  // Rectangle Pattern: auto-emits ntripStatusTextChanged()
    // ✅ RECTANGLE PATTERN: Auto-emitted via ntripConnectedChanged(), ntripStatusChanged(), ntripStatusTextChanged()
}

void AgIOService::onNTRIPBroadcastRTCMToUDP(const QByteArray& rtcmData)
{
    // PHASE 6.0.37 - Use configured subnet broadcast address (from SettingsManager ethernet_ipOne/Two/Three)
    QHostAddress rtcmAddress(m_udpBroadcastAddress);  // e.g., "192.168.1.255"

    qDebug(agioservice) << "Broadcasting RTCM to UDP:" << rtcmData.size() << "bytes"
             << "Address:" << m_udpBroadcastAddress << "Port:" << m_rtcmPort << "(AgOpenGPS NTRIP standard)";

    // PHASE 6.0.37 - Send RTCM corrections via UDP to GPS modules (port 2233 AgOpenGPS standard)
    if (m_udpSocket && m_udpSocket->state() == QAbstractSocket::BoundState) {
        qint64 bytesSent = m_udpSocket->writeDatagram(rtcmData, rtcmAddress, m_rtcmPort);
        if (bytesSent == -1) {
            qWarning(agioservice) << "Failed to send RTCM data via UDP:" << m_udpSocket->errorString();
            m_ntripStatusText = QString("RTCM->UDP Failed");
        } else {
            qDebug() << "RTCM data sent via UDP:" << bytesSent << "bytes";
            m_ntripStatusText = QString("RTCM->UDP (%1B)").arg(bytesSent);
        }
    } else {
        qWarning() << "UDP socket not ready, cannot send RTCM data";
        m_ntripStatusText = QString("RTCM->UDP (Socket Not Ready)");
    }

    // RECTANGLE PATTERN: Auto-emitted via ntripStatusTextChanged()
}

void AgIOService::onNTRIPRTCMPacketProcessed(int size, const QString& destination)
{
    qDebug() << "RTCM packet processed:" << size << "bytes to" << destination;

    // Update detailed NTRIP routing status
    m_ntripStatusText = QString("RTCM Routed: %1B → %2").arg(size).arg(destination);  // Rectangle Pattern: auto-emits ntripStatusTextChanged()
    // ✅ RECTANGLE PATTERN: Auto-emitted via ntripConnectedChanged(), ntripStatusChanged(), ntripStatusTextChanged()
}

// ✅ PHASE 6.1 - SerialMonitor functionality - DeviceManager QML integration
Q_LOGGING_CATEGORY (qlog, "my.qtagopengps")

bool AgIOService::connectPort(const QString& portType, const QString& portName, int baudRate)
{
    if (!m_deviceManager) {
        qWarning() << "DeviceManager not available";
        return false;
    }

    // Map QML moduleType to DeviceManager device types (Phase DeviceInterface)
    bool result = false;
    qDebug(qlog) << "connectPort type:" << portType;
    if (portType == "GPS" || portType == "Gnss") {
        auto* settings = SettingsManager::instance();
        settings->setGnss_SerialPort(portName);
        settings->setGnss_BaudRate(baudRate);
        result = m_deviceManager->connectDevice("GPS", portName, baudRate);
    } else if (portType == "IMU") {
        auto* settings = SettingsManager::instance();
        settings->setImu_SerialPort(portName);
        settings->setImu_BaudRate(baudRate);
        result = m_deviceManager->connectDevice("IMU", portName, baudRate);
    } else if (portType == "Steer") {
        auto* settings = SettingsManager::instance();
        settings->setSteer_SerialPort(portName);
        settings->setSteer_BaudRate(baudRate);
        result = m_deviceManager->connectDevice("AutoSteer", portName, baudRate);
    } else if (portType == "Machine") {
        auto* settings = SettingsManager::instance();
        settings->setMachine_SerialPort(portName);
        settings->setMachine_BaudRate(baudRate);
        result = m_deviceManager->connectDevice("Machine", portName, baudRate);
    } else if (portType == "Blockage") {
        auto* settings = SettingsManager::instance();
        settings->setBlockage_SerialPort(portName);
        settings->setBlockage_BaudRate(baudRate);
        result = m_deviceManager->connectDevice("Tool", portName, baudRate);
    } else {
        result = m_deviceManager->connectDevice(portType, portName, baudRate);
    }

    qDebug() << "SerialPort open request" << portType << portName << baudRate << "→" << result;
    return result;
}

void AgIOService::disconnectPort(const QString& portType)
{
    if (!m_deviceManager) {
        qWarning() << "DeviceManager not available";
        return;
    }

    // Map QML moduleType to DeviceManager device types
    if (portType == "GPS") {
        auto* settings = SettingsManager::instance();
        settings->setGnss_SerialPort("");
        m_deviceManager->disconnectDevice("GPS");
        m_gpsPortConnected = false;
    } else if (portType == "IMU") {
        auto* settings = SettingsManager::instance();
        settings->setImu_SerialPort("");
        m_deviceManager->disconnectDevice("IMU");
    } else if (portType == "Steer") {
        auto* settings = SettingsManager::instance();
        settings->setSteer_SerialPort("");
        m_deviceManager->disconnectDevice("AutoSteer");
        m_steerConnected = false;
    } else if (portType == "Machine") {
        auto* settings = SettingsManager::instance();
        settings->setMachine_SerialPort("");
        m_deviceManager->disconnectDevice("Machine");
        m_machineConnected = false;
    } else if (portType == "Blockage") {
        auto* settings = SettingsManager::instance();
        settings->setBlockage_SerialPort("");
        m_deviceManager->disconnectDevice("Tool");
        m_blockageConnected = false;
    } else {
        m_deviceManager->disconnectDevice(portType);
    }

    qDebug() << "DeviceManager: SerialPort close request" << portType;
}

QStringList AgIOService::getAvailableSerialPorts()
{
    if (!m_deviceManager) {
        qWarning() << "DeviceManager not available";
        return QStringList();
    }

    return m_deviceManager->scanAvailablePorts();
}

bool AgIOService::isSerialPortConnected(const QString& portType)
{
    if (!m_deviceManager) {
        qWarning() << "DeviceManager not available";
        return false;
    }

    return m_deviceManager->isConnected(portType);
}

void AgIOService::writeToSerialPort(const QString& portType, const QString& data)
{
    if (!m_deviceManager) {
        qWarning() << "DeviceManager not available";
        return;
    }

    // Convert QString to QByteArray and add line ending
    QByteArray dataBytes = (data + "\r\n").toUtf8();

    // Map QML moduleType to DeviceManager device types
    QString deviceType = portType;
    if (portType == "Steer") {
        deviceType = "AutoSteer";
    } else if (portType == "Blockage") {
        deviceType = "Tool";
    }

    m_deviceManager->sendToDevice(deviceType, dataBytes);
    qDebug() << "📤 SerialPort write" << portType << ":" << data;
}

QStringList AgIOService::getAvailableSerialPortsForModule(const QString& moduleType)
{
    QStringList allPorts = getAvailableSerialPorts();
    QStringList availablePorts;

    // Get currently used ports for all modules
    QStringList usedPorts;

    // Check each module type and add their used ports
    QStringList moduleTypes = {"GPS", "IMU", "Steer", "Machine", "Blockage"};
    for (const QString& module : moduleTypes) {
        if (module != moduleType && isSerialPortConnected(module)) {
            QString portName = getConnectedPortName(module);
            if (!portName.isEmpty()) {
                usedPorts.append(portName);
            }
        }
    }

    // Filter out used ports
    for (const QString& port : std::as_const(allPorts)) {
        if (!usedPorts.contains(port)) {
            availablePorts.append(port);
        }
    }

    qDebug() << "🔍 Available ports for" << moduleType << ":" << availablePorts << "(excluded:" << usedPorts << ")";
    return availablePorts;
}

QString AgIOService::getPortOwner(const QString& portName)
{
    QStringList moduleTypes = {"GPS", "IMU", "Steer", "Machine", "Blockage"};

    for (const QString& module : moduleTypes) {
        if (isSerialPortConnected(module)) {
            QString connectedPort = getConnectedPortName(module);
            if (connectedPort == portName) {
                return module;
            }
        }
    }

    return QString(); // Port not in use
}

QString AgIOService::getConnectedPortName(const QString& moduleType)
{
    if (!m_deviceManager) {
        return QString();
    }

    // Map QML moduleType to DeviceManager device type
    QString deviceType = moduleType;
    if (moduleType == "Steer") {
        deviceType = "AutoSteer";
    } else if (moduleType == "Blockage") {
        deviceType = "Tool";
    }

    return m_deviceManager->getPortName(deviceType);
}

bool AgIOService::validateModuleType(const QString& portName, const QString& expectedModuleType, int baudRate)
{
    qDebug() << "🔍 Validating module type for port" << portName << "expected:" << expectedModuleType << "baudRate:" << baudRate;

    // Check if port is already in use
    QString owner = getPortOwner(portName);
    if (!owner.isEmpty()) {
        emit portAlreadyInUse(portName, owner);
        return false;
    }

    // Implement automatic module detection based on AgIO source code analysis
    return performQuickModuleDetection(portName, expectedModuleType, baudRate);
}

bool AgIOService::performQuickModuleDetection(const QString& portName, const QString& expectedModuleType, int baudRate)
{
    qDebug() << "🔬 Performing quick module detection for" << expectedModuleType << "on" << portName << "at" << baudRate;

    // Quick validation rules based on AgIO source code analysis:

    // GPS modules: should use NMEA-compatible baud rates
    if (expectedModuleType == "GPS") {
        if (baudRate != 4800 && baudRate != 9600 && baudRate != 38400 && baudRate != 115200) {
            emit moduleValidationFailed(portName, expectedModuleType, "Invalid GPS baud rate");
            return false;
        }
        // GPS modules typically use text-based NMEA format
        // Could temporarily connect and look for '$' patterns if needed
        return true;
    }

    // IMU modules: should use 38400 baud (AgIO standard)
    else if (expectedModuleType == "IMU") {
        if (baudRate != 38400) {
            qWarning() << "⚠️ IMU modules typically use 38400 baud, got" << baudRate;
            // Don't fail, just warn - some IMU modules might use different rates
        }
        // IMU modules use binary format: 0x80, 0x81, 0x7F header
        return true;
    }

    // AutoSteer modules: should use 38400 baud (AgIO standard)
    else if (expectedModuleType == "Steer") {
        if (baudRate != 38400) {
            qWarning() << "⚠️ AutoSteer modules typically use 38400 baud, got" << baudRate;
            // Don't fail, just warn
        }
        // AutoSteer modules use binary format: 0x80, 0x81, 0x7F header
        return true;
    }

    // Machine modules: should use 38400 baud (AgIO standard)
    else if (expectedModuleType == "Machine") {
        if (baudRate != 38400) {
            qWarning() << "⚠️ Machine modules typically use 38400 baud, got" << baudRate;
            // Don't fail, just warn
        }
        // Machine modules use binary format: 0x80, 0x81, 0x7F header
        return true;
    }

    // Blockage modules: similar to Machine modules
    else if (expectedModuleType == "Blockage") {
        if (baudRate != 38400) {
            qWarning() << "⚠️ Blockage modules typically use 38400 baud, got" << baudRate;
        }
        return true;
    }

    // Unknown module type
    else {
        qWarning() << "⚠️ Unknown module type:" << expectedModuleType;
        return true; // Allow unknown types to proceed
    }
}

QString AgIOService::analyzeDataPattern(const QByteArray& data)
{
    if (data.isEmpty()) return "Unknown";

    // Convert to QString for text analysis if needed
    QString textData = QString::fromUtf8(data);

    // Check for NMEA GPS data (text format)
    if (isNMEAGPSData(textData)) {
        return "GPS";
    }

    // Check for AgIO binary protocol (IMU/Steer/Machine)
    if (isAgIOBinaryData(data)) {
        // Further analysis could determine specific module type based on PGN
        return "Module"; // Generic AgIO module (IMU/Steer/Machine)
    }

    // Check for random computer/system data
    if (isRandomComputerData(data)) {
        return "Computer";
    }

    return "Unknown";
}

QString AgIOService::analyzeDataPattern(const QString& data)
{
    if (data.isEmpty()) return "Unknown";

    // Check for NMEA GPS data
    if (isNMEAGPSData(data)) {
        return "GPS";
    }

    // Convert to QByteArray for binary analysis
    QByteArray binaryData = data.toUtf8();
    return analyzeDataPattern(binaryData);
}

bool AgIOService::isNMEAGPSData(const QString& data)
{
    // Based on AgIO source analysis: NMEA sentences start with $ and contain specific patterns
    if (data.contains("$GPGGA") || data.contains("$GNGGA") ||
        data.contains("$GPVTG") || data.contains("$GNVTG") ||
        data.contains("$GPHDT") || data.contains("$GNHDT") ||
        data.contains("$GPRMC") || data.contains("$GNRMC") ||
        data.contains("$PAOGI") || data.contains("$PANDA") ||
        data.contains("$KSXT") || data.contains("$GPHPD")) {
        return true;
    }

    // Generic NMEA detection: starts with $, ends with *XX\r\n
    QRegularExpression nmeaPattern("\\$[A-Z]{2}[A-Z]{3},.+\\*[0-9A-F]{2}");
    if (nmeaPattern.match(data).hasMatch()) {
        return true;
    }

    return false;
}

bool AgIOService::isAgIOBinaryData(const QByteArray& data)
{
    // Based on AgIO source analysis: AgIO modules use 0x80, 0x81, 0x7F header
    if (data.size() >= 3) {
        if ((unsigned char)data[0] == 0x80 &&
            (unsigned char)data[1] == 0x81 &&
            (unsigned char)data[2] == 0x7F) {
            return true;
        }
    }

    // Look for the pattern in the data stream
    for (int i = 0; i <= data.size() - 3; i++) {
        if ((unsigned char)data[i] == 0x80 &&
            (unsigned char)data[i+1] == 0x81 &&
            (unsigned char)data[i+2] == 0x7F) {
            return true;
        }
    }

    return false;
}

bool AgIOService::isRandomComputerData(const QByteArray& data)
{
    if (data.isEmpty()) return false;

    // Check for patterns that suggest computer/system data rather than farm equipment
    QString textData = QString::fromUtf8(data);

    // Common computer/system patterns
    if (textData.contains("USB") || textData.contains("COM") ||
        textData.contains("ERROR") || textData.contains("Windows") ||
        textData.contains("Driver") || textData.contains("Device") ||
        textData.contains("System") || textData.contains("Debug") ||
        textData.contains("AT+") || textData.contains("OK") ||
        textData.contains("CONNECT") || textData.contains("RING")) {
        return true;
    }

    // Check for high concentration of printable ASCII without GPS/AgIO patterns
    int printableCount = 0;
    for (char c : data) {
        if (c >= 32 && c <= 126) printableCount++;
    }

    // If mostly printable but not GPS/AgIO, likely computer data
    if (printableCount > data.size() * 0.8 &&
        !isNMEAGPSData(textData) &&
        !isAgIOBinaryData(data)) {
        return true;
    }

    return false;
}

// =====================================================================================
// PHASE 6.2.1 - Traffic Monitoring Implementation
// =====================================================================================

// Phase 6.0.24: resetTrafficCounters() implementation moved to agioservice_udp.cpp

void AgIOService::enableUDP(bool enable)
{
    // CDC Architecture: Update UDP state directly in SettingsManager
    auto* settings = SettingsManager::instance();
    if (settings->ethernet_isOn() != enable) {
        settings->setEthernet_isOn(enable);

        // Start or stop UDP worker
        if (enable) {
            emit requestStartUDP(m_udpBroadcastAddress, 8888);
            qDebug() << "🚀 UDP enabled and started - broadcast:" << m_udpBroadcastAddress;
        } else {
            emit requestStopUDP();
            qDebug() << "⏹️ UDP disabled and stopped";

            // ✅ PHASE 6.0.21.8: Reset UDP traffic counters when disabling UDP
            // Phase 6.0.24: Direct call in main thread (implementation in agioservice_udp.cpp)
            resetUdpTrafficCounters();
            qDebug() << "🔄 UDP traffic counters reset (UDP disabled)";

            // Immediately update ethernet status when UDP is disabled
            m_ethernetConnected = false;
            // ✅ RECTANGLE PATTERN: Auto-emitted via ethernetConnectedChanged()
        }

        // Notify QML that settings changed
        // ✅ RECTANGLE PATTERN: Settings changes handled by SettingsManager singleton (no signal needed)
    }
}

// Note: getTraffic() moved to header as inline function using .value()

// ✅ CDC Compliance - Async operation result handlers (replaces BlockingQueuedConnection)

void AgIOService::onPortCloseResult(const QString& portType, bool success)
{
    qDebug() << "🔧 AgIOService::onPortCloseResult" << portType << success;

    if (success) {
        qDebug() << "✅ Port closed successfully:" << portType;

        // Update port connection status for QML button logic
        if (portType == "GPS") {
            m_gpsPortConnected = false;
            // ✅ RECTANGLE PATTERN: Auto-emitted via gpsPortConnectedChanged()
        }

    } else {
        qWarning() << "❌ Failed to close port:" << portType;
    }
}

void AgIOService::onPortNameResult(const QString& portType, const QString& portName)
{
    qDebug() << "🔧 AgIOService::onPortNameResult" << portType << portName;

    // Store result or continue workflow as needed
}

void AgIOService::onPortBaudRateResult(const QString& portType, int baudRate)
{
    qDebug() << "🔧 AgIOService::onPortBaudRateResult" << portType << baudRate;

    // Store result or continue workflow as needed
}

void AgIOService::onAvailablePortsResult(const QStringList& ports)
{
    qDebug() << "🔧 AgIOService::onAvailablePortsResult" << ports.size() << "ports found";

    // ✅ Cache the results for immediate access by sync functions
    m_cachedAvailablePorts = ports;
    emit serialPortListChanged();

    // Emit signal for QML bindings
    // ✅ RECTANGLE PATTERN: Auto-emitted via networkInterfacesChanged() property
}

// ============================================================================
// Phase 6.0.21: Data Hub Implementation - Parse and Broadcast
// ============================================================================

// Phase 6.0.21.1 + 6.0.22.9: Unified Data Hub with source tracking and UDP priority
// Phase 6.0.24: onDataReceived() removed - replaced by onUdpDataReady() in agioservice_udp.cpp
// Event-driven UDP reception eliminates need for thread-safe wrapper with mutex
// Serial data still flows through unified data handler (future Phase 2 migration)

// ============================================================================
// Phase 6.0.24: Event-Driven UDP Implementation (Modular Organization)
// ============================================================================
// This file is INCLUDED, not compiled separately
// Pattern follows settingsmanager_implementations.cpp for clean code organization
#include "agioservice_udp.cpp"
