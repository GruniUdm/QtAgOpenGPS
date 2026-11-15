#include "deviceconnection.h"

#include "deviceinterface.h"
#include "devicefactory.h"
#include <QVariantMap>
#include <QDebug>
#include <QLoggingCategory>

Q_LOGGING_CATEGORY (DeviceConnectionLog, "my.qtagopengps")

DeviceConnection::DeviceConnection(const QString& deviceType, QObject* parent)
    : QObject(parent)
    , m_deviceType(deviceType)
    , m_baudRate(115200)
    , m_device(nullptr) {
}

DeviceConnection::~DeviceConnection() {
    close();
}

bool DeviceConnection::open(const QString& portName, int baudRate) {
    close();
    qDebug(DeviceConnectionLog) << "DeviceConnection::open";
    m_portName = portName;
    m_baudRate = baudRate;
    m_device = DeviceFactory::createDevice(portName);
    if (!m_device) {
        emit errorOccurred(m_deviceType, QStringLiteral("Failed to create device for %1").arg(portName));
        return false;
    }

    connect(m_device, &DeviceInterface::readyRead, this, [this](const QByteArray& data) { emit readyRead(m_deviceType, data); });
    connect(m_device, &DeviceInterface::errorOccurred, this, [this](const QString& error) { emit errorOccurred(m_deviceType, error); });
    connect(m_device, &DeviceInterface::connectionStateChanged, this, [this](bool connected) { emit connectionStateChanged(m_deviceType, connected); });

    QVariantMap params;
    params["baudRate"] = baudRate;

    if (m_device->connect(portName, params)) {
        return true;
    }

    delete m_device;
    m_device = nullptr;
    return false;
}

void DeviceConnection::close() {
    qDebug(DeviceConnectionLog) << "DeviceConnection::close";
    if (!m_device) {
        return;
    }

    m_device->disconnect();
    delete m_device;
    m_device = nullptr;
}

bool DeviceConnection::isConnected() const {
    return m_device && m_device->isConnected();
}

void DeviceConnection::send(const QByteArray& data) {
    if (m_device) {
        m_device->send(data);
    }
}
