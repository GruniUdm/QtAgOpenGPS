#include "bluetoothscanner.h"
#include <QDebug>
#include <QBluetoothAddress>
#include <QLoggingCategory>
#ifdef Q_OS_ANDROID
#include <QBluetoothPermission>
#include <QLocationPermission>
#include <QCoreApplication>
#endif

Q_LOGGING_CATEGORY (BluetoothScannerLog, "my.qtagopengps")

BluetoothScanner::BluetoothScanner(QObject *parent)
    : QObject(parent)
    , m_discoveryAgent(nullptr) {
    m_discoveryAgent = new QBluetoothDeviceDiscoveryAgent(this);

    connect(m_discoveryAgent, &QBluetoothDeviceDiscoveryAgent::deviceDiscovered,
            this, &BluetoothScanner::onDeviceDiscovered);
    connect(m_discoveryAgent, &QBluetoothDeviceDiscoveryAgent::finished,
            this, &BluetoothScanner::onDiscoveryFinished);
    connect(m_discoveryAgent, &QBluetoothDeviceDiscoveryAgent::errorOccurred,
            this, &BluetoothScanner::onDiscoveryError);
}

BluetoothScanner::~BluetoothScanner() {
    stopDiscovery();
}

void BluetoothScanner::startDiscovery() {
    if (!m_discoveryAgent) {
        emit discoveryError("Bluetooth discovery agent not available");
        return;
    }

#ifdef Q_OS_ANDROID
    if (qApp) {
        QBluetoothPermission btPermission;
        btPermission.setCommunicationModes(QBluetoothPermission::Access);
        if (qApp->checkPermission(btPermission) != Qt::PermissionStatus::Granted) {
            emit discoveryError("Bluetooth permission not granted");
            return;
        }

        QLocationPermission locationPermission;
        locationPermission.setAccuracy(QLocationPermission::Precise);
        locationPermission.setAvailability(QLocationPermission::WhenInUse);
        if (qApp->checkPermission(locationPermission) != Qt::PermissionStatus::Granted) {
            emit discoveryError("Location permission not granted");
            return;
        }
    }
#endif

    qDebug(BluetoothScannerLog) << "BluetoothScanner: Starting discovery...";

    m_discoveredDevices.clear();
    m_devicesList.clear();

    if (m_discoveryAgent->isActive()) {
        m_discoveryAgent->stop();
    }

    m_discoveryAgent->start(QBluetoothDeviceDiscoveryAgent::ClassicMethod);
}

void BluetoothScanner::stopDiscovery() {
    if (m_discoveryAgent && m_discoveryAgent->isActive()) {
        m_discoveryAgent->stop();
        qDebug(BluetoothScannerLog) << "BluetoothScanner: Discovery stopped";
    }
}

QVariantList BluetoothScanner::getDiscoveredDevices() {
    return m_devicesList;
}

void BluetoothScanner::onDeviceDiscovered(const QBluetoothDeviceInfo& device) {
    qDebug(BluetoothScannerLog) << "BluetoothScanner: Device discovered:"
             << "Name:" << device.name()
             << "Address:" << device.address().toString()
             << "CoreConfigurations:" << device.coreConfigurations();

    QVariantMap deviceInfo;
    deviceInfo["portName"] = QString("Bluetooth: %1 (%2)").arg(device.name()).arg(device.address().toString());
    deviceInfo["deviceName"] = device.name();
    deviceInfo["address"] = device.address().toString();
    deviceInfo["vendorId"] = "Bluetooth";
    deviceInfo["productId"] = device.address().toString();
    deviceInfo["source"] = "bluetooth";
    deviceInfo["isBluetooth"] = true;

    m_discoveredDevices.append(device);
    m_devicesList.append(deviceInfo);

    emit deviceDiscovered(deviceInfo);
}

void BluetoothScanner::onDiscoveryFinished() {
    qDebug(BluetoothScannerLog) << "BluetoothScanner: Discovery finished. Found" << m_discoveredDevices.size() << "devices";
    emit discoveryFinished();
}

void BluetoothScanner::onDiscoveryError(QBluetoothDeviceDiscoveryAgent::Error error) {
    QString errorString;
    switch (error) {
    case QBluetoothDeviceDiscoveryAgent::NoError: errorString = "No Error"; break;
    case QBluetoothDeviceDiscoveryAgent::InputOutputError: errorString = "Input Output Error"; break;
    case QBluetoothDeviceDiscoveryAgent::PoweredOffError: errorString = "Bluetooth is powered off"; break;
    case QBluetoothDeviceDiscoveryAgent::InvalidBluetoothAdapterError: errorString = "Invalid Bluetooth Adapter"; break;
    case QBluetoothDeviceDiscoveryAgent::UnsupportedPlatformError: errorString = "Unsupported Platform"; break;
    case QBluetoothDeviceDiscoveryAgent::UnsupportedDiscoveryMethod: errorString = "Unsupported Discovery Method"; break;
    case QBluetoothDeviceDiscoveryAgent::UnknownError:
    default: errorString = "Unknown Error"; break;
    }

    qWarning(BluetoothScannerLog) << "BluetoothScanner: Discovery error"
               << "code=" << static_cast<int>(error)
               << "enumText=" << errorString
               << "qtErrorString=" << (m_discoveryAgent ? m_discoveryAgent->errorString() : QString("n/a"));

    emit discoveryError(errorString);
}

