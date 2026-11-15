#include "bluetoothserialdevice.h"
#include <QDebug>
#include <QBluetoothAddress>

static const QBluetoothUuid SERIAL_PORT_UUID(QString("00001101-0000-1000-8000-00805F9B34FB"));

BluetoothSerialDevice::BluetoothSerialDevice() : DeviceInterface() {}

BluetoothSerialDevice::~BluetoothSerialDevice() {
    disconnect();
}

QString BluetoothSerialDevice::extractMacAddress(const QString& portName) {
    QString macAddress;

    if (portName.startsWith("Bluetooth:", Qt::CaseInsensitive)) {
        int start = portName.indexOf('(') + 1;
        int end = portName.indexOf(')');
        if (start > 0 && end > start) {
            macAddress = portName.mid(start, end - start);
        } else {
            macAddress = portName.mid(10).trimmed();
        }
    } else if (portName.contains('(') && portName.contains(')')) {
        int start = portName.indexOf('(') + 1;
        int end = portName.indexOf(')');
        macAddress = portName.mid(start, end - start);
    } else {
        macAddress = portName;
    }

    return macAddress.trimmed();
}

bool BluetoothSerialDevice::connect(const QString& deviceIdentifier, const QVariantMap& parameters) {
    Q_UNUSED(parameters)

    if (m_connected) {
        return true;
    }

    m_portName = deviceIdentifier;
    m_macAddress = extractMacAddress(deviceIdentifier);

    QBluetoothAddress address(m_macAddress);
    if (address.isNull()) {
        qWarning() << "BluetoothSerialDevice: Invalid Bluetooth address:" << m_macAddress;
        emit errorOccurred("Invalid Bluetooth address: " + m_macAddress);
        return false;
    }

    if (m_socket) {
        m_socket->deleteLater();
        m_socket = nullptr;
    }

    m_socket = new QBluetoothSocket(QBluetoothServiceInfo::RfcommProtocol, this);

    QObject::connect(m_socket, &QBluetoothSocket::readyRead, this, &BluetoothSerialDevice::onReadyRead);
    QObject::connect(m_socket, &QBluetoothSocket::connected, this, &BluetoothSerialDevice::onConnected);
    QObject::connect(m_socket, &QBluetoothSocket::disconnected, this, &BluetoothSerialDevice::onDisconnected);
    QObject::connect(m_socket, &QBluetoothSocket::errorOccurred, this, &BluetoothSerialDevice::onSocketError);

    qDebug() << "BluetoothSerialDevice: Connecting to" << m_macAddress;
    m_socket->connectToService(address, SERIAL_PORT_UUID);

    return true;
}

void BluetoothSerialDevice::disconnect() {
    if (m_socket) {
        m_socket->disconnectFromService();
        m_socket->close();
        m_socket->deleteLater();
        m_socket = nullptr;
    }
    m_buffer.clear();
    m_connected = false;
    emit connectionStateChanged(false);
    qDebug() << "BluetoothSerialDevice: Disconnected";
}

bool BluetoothSerialDevice::isConnected() const {
    return m_connected;
}

void BluetoothSerialDevice::send(const QByteArray& data) {
    if (m_socket && m_connected) {
        qint64 bytesWritten = m_socket->write(data);
        if (bytesWritten == -1) {
            qWarning() << "BluetoothSerialDevice: Failed to write data";
            emit errorOccurred("Write error");
        } else if (bytesWritten < data.size()) {
            qWarning() << "BluetoothSerialDevice: Not all data written. Written:" << bytesWritten << "of" << data.size();
        } else {
            qDebug() << "BluetoothSerialDevice: Written" << bytesWritten << "bytes";
        }
    } else {
        qWarning() << "BluetoothSerialDevice: Cannot write - not connected";
        emit errorOccurred("Not connected");
    }
}

QByteArray BluetoothSerialDevice::receive() {
    QByteArray data = m_buffer;
    m_buffer.clear();
    return data;
}

void BluetoothSerialDevice::onReadyRead() {
    if (m_socket) {
        QByteArray data = m_socket->readAll();
        m_buffer.append(data);
        emit readyRead(data);
        qDebug() << "BluetoothSerialDevice: Received" << data.size() << "bytes";
    }
}

void BluetoothSerialDevice::onSocketError() {
    if (m_socket) {
        qWarning() << "BluetoothSerialDevice: Socket error:" << m_socket->errorString();
        emit errorOccurred(m_socket->errorString());
    } else {
        qWarning() << "BluetoothSerialDevice: Socket error - no socket";
        emit errorOccurred("Socket error");
    }

    m_connected = false;
    emit connectionStateChanged(false);
}

void BluetoothSerialDevice::onConnected() {
    qDebug() << "BluetoothSerialDevice: Connected to" << m_portName;
    m_connected = true;
    emit connectionStateChanged(true);
}

void BluetoothSerialDevice::onDisconnected() {
    qDebug() << "BluetoothSerialDevice: Disconnected";
    m_connected = false;
    emit connectionStateChanged(false);
}
