#include "devicemanager.h"
#include <QDebug>
#include <QCoreApplication>
#include <QDebug>
#include <QLoggingCategory>

Q_LOGGING_CATEGORY (DeviceManagerLog, "my.qtagopengps")

const QString DeviceManager::PORT_GPS = "Gnss";
const QString DeviceManager::PORT_IMU = "IMU";
const QString DeviceManager::PORT_AUTOSTEER = "AutoSteer";
const QString DeviceManager::PORT_GPS2 = "GPS2";
const QString DeviceManager::PORT_MACHINE = "Machine";
const QString DeviceManager::PORT_RADIO = "Radio";
const QString DeviceManager::PORT_RTCM = "RTCM";
const QString DeviceManager::PORT_TOOL = "Tool";

DeviceManager* DeviceManager::s_instance = nullptr;
QMutex DeviceManager::s_mutex;
bool DeviceManager::s_cpp_created = false;

DeviceManager::DeviceManager(QObject* parent)
    : QObject(parent)
    , m_connectionTimer(nullptr)
    , m_isRunning(false)
    , m_bluetoothScanner(nullptr)
    , m_bluetoothDiscoveryActive(false) {

    qDebug() << "DeviceManager created";

    m_bluetoothScanner = new BluetoothScanner(this);
    connect(m_bluetoothScanner, &BluetoothScanner::deviceDiscovered, this, &DeviceManager::onBluetoothDeviceDiscovered);
    connect(m_bluetoothScanner, &BluetoothScanner::discoveryFinished, this, &DeviceManager::onBluetoothDiscoveryFinished);
    connect(m_bluetoothScanner, &BluetoothScanner::discoveryError, this, &DeviceManager::onBluetoothDiscoveryError);
}

DeviceManager::~DeviceManager() {
    stopWorker();
    stopBluetoothDiscovery();
    disconnectAll();
    qDebug() << "DeviceManager destroyed";
}

DeviceManager* DeviceManager::instance() {
    QMutexLocker locker(&s_mutex);
    if (!s_instance) {
        s_instance = new DeviceManager();
        s_cpp_created = true;
    }
    return s_instance;
}

DeviceManager* DeviceManager::create(QQmlEngine* qmlEngine, QJSEngine* jsEngine) {
    Q_UNUSED(qmlEngine)
    Q_UNUSED(jsEngine)
    return instance();
}

bool DeviceManager::connectDevice(const QString& deviceType, const QString& portName, int baudRate) {
    qDebug(DeviceManagerLog) << "DeviceManager::connectDevice";
    if (m_devices.contains(deviceType)) {
        disconnectDevice(deviceType);
    }

    DeviceConnection* connection = new DeviceConnection(deviceType, this);

    connect(connection, &DeviceConnection::readyRead, this, &DeviceManager::onDeviceReadyRead);
    connect(connection, &DeviceConnection::errorOccurred, this, &DeviceManager::onDeviceError);
    connect(connection, &DeviceConnection::connectionStateChanged, this, &DeviceManager::onDeviceConnectionStateChanged);

    if (connection->open(portName, baudRate)) {
        qDebug(DeviceManagerLog) << "portName: " << portName << "baudRate: " << baudRate << "connection->open - OK!";
        m_devices[deviceType] = connection;
        m_devicePorts[deviceType] = portName;
        m_deviceBaudRates[deviceType] = baudRate;
        m_deviceBuffers[deviceType] = QByteArray();
        m_deviceConnected[deviceType] = true;
        emitSpecificConnectionSignal(deviceType, true);
        return true;
    }
    qDebug(DeviceManagerLog) << "portName: " << portName << "baudRate: " << baudRate << "connection->open - FALSE!";

    connection->deleteLater();
    return false;
}

void DeviceManager::disconnectDevice(const QString& deviceType) {
    qDebug(DeviceManagerLog) << "DeviceManager::disconnectDevice";
    if (m_devices.contains(deviceType)) {
        DeviceConnection* connection = m_devices.take(deviceType);
        connection->close();
        connection->deleteLater();
        m_devicePorts.remove(deviceType);
        m_deviceBaudRates.remove(deviceType);
        m_deviceBuffers.remove(deviceType);
        m_deviceConnected[deviceType] = false;
        emitSpecificConnectionSignal(deviceType, false);
    }
}

void DeviceManager::disconnectAll() {
    QStringList types = m_devices.keys();
    for (const QString& type : types) {
        disconnectDevice(type);
    }
}

bool DeviceManager::isConnected(const QString& deviceType) const {
    if (m_devices.contains(deviceType)) {
        return m_devices.value(deviceType)->isConnected();
    }
    return false;
}

QString DeviceManager::getPortName(const QString& deviceType) const {
    return m_devicePorts.value(deviceType);
}

void DeviceManager::sendToDevice(const QString& deviceType, const QByteArray& data) {
    if (m_devices.contains(deviceType)) {
        m_devices.value(deviceType)->send(data);
    }
}

QStringList DeviceManager::scanAvailablePorts() {
    QStringList portNames;
    const QVariantList ports = DeviceFactory::availablePorts();
    for (const QVariant& portVariant : ports) {
        const QVariantMap port = portVariant.toMap();
        const QString portName = port.value("portName").toString();
        if (!portName.isEmpty()) {
            portNames << portName;
        }
    }
    for (const QVariant& deviceVariant : std::as_const(m_bluetoothDevices)) {
        const QVariantMap device = deviceVariant.toMap();
        const QString btPortName = device.value("portName").toString();
        if (!btPortName.isEmpty() && !portNames.contains(btPortName)) {
            portNames << btPortName;
        }
    }
    return portNames;
}

void DeviceManager::startWorker() {
    qDebug() << "DeviceManager::startWorker";
    if (m_isRunning) return;
    m_isRunning = true;
    m_connectionTimer = new QTimer(this);
    m_connectionTimer->setSingleShot(false);
    m_connectionTimer->setInterval(5000);
    connect(m_connectionTimer, &QTimer::timeout, this, &DeviceManager::checkConnections);
    m_connectionTimer->start();
    emit workerStarted();
}

void DeviceManager::stopWorker() {
    qDebug() << "DeviceManager::stopWorker";
    if (!m_isRunning) return;
    m_isRunning = false;
    if (m_connectionTimer) {
        m_connectionTimer->stop();
        delete m_connectionTimer;
        m_connectionTimer = nullptr;
    }
    emit workerStopped();
}

void DeviceManager::scanAvailablePortsAsync() {
    emit availablePortsResult(scanAvailablePorts());
}

bool DeviceManager::isValidNMEASentence(const QString& sentence) {
    if (sentence.length() < 7) return false;
    if (!sentence.startsWith('$')) return false;
    if (!sentence.contains('*')) return false;

    int checksumIndex = sentence.lastIndexOf('*');
    if (checksumIndex == -1 || checksumIndex >= sentence.length() - 2) return false;

    QString datapart = sentence.mid(1, checksumIndex - 1);
    QString providedChecksum = sentence.mid(checksumIndex + 1, 2);
    QString calculatedChecksum = calculateNMEAChecksum(datapart);

    return (providedChecksum.toUpper() == calculatedChecksum.toUpper());
}

QString DeviceManager::calculateNMEAChecksum(const QString& sentence) {
    uint8_t checksum = 0;
    for (const QChar& ch : sentence) {
        checksum ^= ch.toLatin1();
    }
    return QString("%1").arg(checksum, 2, 16, QChar('0')).toUpper();
}

void DeviceManager::onDeviceReadyRead(const QString& deviceType, const QByteArray& data) {

    if (!m_deviceBuffers.contains(deviceType)) {
        m_deviceBuffers[deviceType] = QByteArray();
    }
    m_deviceBuffers[deviceType].append(data);

    processDeviceBuffer(deviceType);
}

void DeviceManager::onDeviceError(const QString& deviceType, const QString& error) {
    QString portName = m_devicePorts.value(deviceType, deviceType);
    emit deviceError(deviceType, error);
    emit serialError(portName, error);

    if (error.contains("disconnected") || error.contains("not found")) {
        disconnectDevice(deviceType);
    }
}

void DeviceManager::onDeviceConnectionStateChanged(const QString& deviceType, bool connected) {
    m_deviceConnected[deviceType] = connected;
    emitSpecificConnectionSignal(deviceType, connected);
}

void DeviceManager::checkConnections() {
    for (auto it = m_devices.begin(); it != m_devices.end(); ++it) {
        const QString& deviceType = it.key();
        DeviceConnection* device = it.value();

        if (device && !device->isConnected() && m_deviceConnected.value(deviceType, false)) {
            m_deviceConnected[deviceType] = false;
            emitSpecificConnectionSignal(deviceType, false);
        }
    }
}

void DeviceManager::processDeviceBuffer(const QString& deviceType) {
    if (!m_deviceBuffers.contains(deviceType)) return;

    QByteArray& buffer = m_deviceBuffers[deviceType];
    if (deviceType == PORT_GPS || deviceType == PORT_GPS2 || deviceType == "GPS") {
        QStringList sentences = extractNMEASentences(buffer);
        for (const QString& sentence : std::as_const(sentences)) {
            if (isValidNMEASentence(sentence)) {
                emit gpsDataReceived(sentence);
                emit deviceDataReceived(deviceType, sentence.toUtf8());
            }
        }
    } else if (deviceType == PORT_RTCM) {
        if (buffer.size() >= 3) {
            emit rtcmDataReceived(buffer);
            emit deviceDataReceived(deviceType, buffer);
            buffer.clear();
        }
    } else {
        // AgOpenGPS binary PGN protocol modules (AutoSteer, IMU, Machine, Tool, Radio)
        // Frames: 0x80 0x81 <source> <pgn> <len> <data[len]> <crc>
        // Binary frames have no '\n' so the old newline filter never emitted them
        const QList<QByteArray> pgnFrames = extractPGNFrames(buffer);
        for (const QByteArray& frame : std::as_const(pgnFrames)) {
            emitSpecificDataSignal(deviceType, frame);
            emit deviceDataReceived(deviceType, frame);
        }
        // Legacy newline-based parsing for text/NMEA-style data on module ports
        while (buffer.contains('\n')) {
            int index = buffer.indexOf('\n');
            QByteArray line = buffer.left(index);
            buffer.remove(0, index + 1);
            if (line.endsWith('\r')) {
                line.chop(1);
            }
            if (!line.isEmpty()) {
                emitSpecificDataSignal(deviceType, line);
                emit deviceDataReceived(deviceType, line);
            }
        }
    }
}

// Extract complete AgOpenGPS PGN frames from a binary serial buffer.
// Frame layout: 0x80 0x81 <source> <pgn> <len> <data[len]> <crc>  (total 6 + len bytes)
// Garbage before a frame header is discarded, partial frames are kept in the buffer.
QList<QByteArray> DeviceManager::extractPGNFrames(QByteArray& buffer)
{
    QList<QByteArray> frames;

    while (true) {
        int headerIndex = -1;
        for (int i = 0; i < buffer.size() - 1; ++i) {
            if (static_cast<quint8>(buffer[i]) == 0x80 &&
                static_cast<quint8>(buffer[i + 1]) == 0x81) {
                headerIndex = i;
                break;
            }
        }

        if (headerIndex < 0) {
            // No header found - keep only the last byte (could be start of 0x80 0x81 pair)
            if (buffer.size() > 1) {
                buffer.remove(0, buffer.size() - 1);
            }
            break;
        }

        // Drop bytes before the frame header
        if (headerIndex > 0) {
            buffer.remove(0, headerIndex);
        }

        if (buffer.size() < 6) break;  // Need at least 80 81 src pgn len crc (len = 0)

        int dataLength = static_cast<quint8>(buffer[4]);
        int frameSize = 6 + dataLength;
        if (buffer.size() < frameSize) break;  // Wait for the rest of the frame

        QByteArray frame = buffer.left(frameSize);
        buffer.remove(0, frameSize);
        frames.append(frame);
    }

    return frames;
}

QStringList DeviceManager::extractNMEASentences(QByteArray& buffer) {
    QStringList sentences;
    while (buffer.contains('\n')) {
        int index = buffer.indexOf('\n');
        QByteArray line = buffer.left(index);
        buffer.remove(0, index + 1);
        if (line.endsWith('\r')) {
            line.chop(1);
        }
        QString sentence = QString::fromLatin1(line);
        if (!sentence.isEmpty()) {
            sentences << sentence;
        }
    }
    return sentences;
}

void DeviceManager::emitSpecificConnectionSignal(const QString& deviceType, bool connected) {
    if (deviceType.contains(PORT_GPS) || deviceType.contains("GPS")) {
        emit gpsConnected(connected);
    } else if (deviceType == PORT_IMU) {
        emit imuConnected(connected);
    } else if (deviceType == PORT_AUTOSTEER) {
        emit autosteerConnected(connected);
    } else if (deviceType == PORT_GPS2) {
        emit gps2Connected(connected);
    } else if (deviceType == PORT_MACHINE) {
        emit machineConnected(connected);
    } else if (deviceType == PORT_RADIO) {
        emit radioConnected(connected);
    } else if (deviceType == PORT_RTCM) {
        emit rtcmConnected(connected);
    } else if (deviceType == PORT_TOOL) {
        emit toolConnected(connected);
    }
}

void DeviceManager::emitSpecificDataSignal(const QString& deviceType, const QByteArray& data) {
    if (deviceType == PORT_IMU) {
        emit imuDataReceived(data);
    } else if (deviceType == PORT_AUTOSTEER) {
        emit autosteerResponseReceived(data);
    } else if (deviceType == PORT_GPS2) {
        emit gps2DataReceived(QString::fromLatin1(data));
    } else if (deviceType == PORT_MACHINE) {
        emit machineDataReceived(data);
    } else if (deviceType == PORT_RADIO) {
        emit radioDataReceived(data);
    } else if (deviceType == PORT_TOOL) {
        emit toolDataReceived(data);
    }
}

void DeviceManager::startBluetoothDiscovery() {
    if (m_bluetoothScanner && !m_bluetoothDiscoveryActive) {
        qDebug() << "DeviceManager: Starting Bluetooth discovery";
        m_bluetoothDiscoveryActive = true;
        m_bluetoothDevices.clear();
        emit bluetoothDiscoveryStarted(); // не используется похоже!
        m_bluetoothScanner->startDiscovery();
    }
}

void DeviceManager::stopBluetoothDiscovery() {
    if (m_bluetoothScanner && m_bluetoothDiscoveryActive) {
        qDebug() << "DeviceManager: Stopping Bluetooth discovery";
        m_bluetoothScanner->stopDiscovery();
        m_bluetoothDiscoveryActive = false;
        emit bluetoothDiscoveryStopped();
    }
}

void DeviceManager::onBluetoothDeviceDiscovered(const QVariantMap& device) {
    qDebug() << "DeviceManager: Bluetooth device discovered:" << device["deviceName"].toString();
    m_bluetoothDevices.append(device);
    emit bluetoothDevicesUpdated(m_bluetoothDevices);
    emit availablePortsChanged();
}

void DeviceManager::onBluetoothDiscoveryFinished() {
    qDebug() << "DeviceManager: Bluetooth discovery finished";
    m_bluetoothDiscoveryActive = false;
    m_bluetoothDevices = m_bluetoothScanner->getDiscoveredDevices();
    emit bluetoothDevicesUpdated(m_bluetoothDevices);
    emit bluetoothDiscoveryFinished();
}

void DeviceManager::onBluetoothDiscoveryError(const QString& error) {
    qWarning() << "DeviceManager: Bluetooth discovery error:" << error;
    m_bluetoothDiscoveryActive = false;
    emit bluetoothDiscoveryError(error);
}
