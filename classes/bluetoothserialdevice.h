#ifndef BLUETOOTHSERIALDEVICE_H
#define BLUETOOTHSERIALDEVICE_H

#include "deviceinterface.h"
#include <QBluetoothSocket>
#include <QBluetoothDeviceInfo>
#include <QBluetoothServiceInfo>
#include <QBluetoothUuid>

class BluetoothSerialDevice : public DeviceInterface {
    Q_OBJECT
private:
    QBluetoothSocket *m_socket = nullptr;
    QString m_portName;
    QString m_macAddress;
    QByteArray m_buffer;
    bool m_connected = false;

private slots:
    void onReadyRead();
    void onSocketError();
    void onConnected();
    void onDisconnected();

public:
    explicit BluetoothSerialDevice();
    ~BluetoothSerialDevice() override;

    bool connect(const QString& deviceIdentifier, const QVariantMap& parameters = {}) override;
    void disconnect() override;
    bool isConnected() const override;
    void send(const QByteArray& data) override;
    QByteArray receive() override;

    QString getMacAddress() const { return m_macAddress; }
    QString getDeviceName() const { return m_portName; }

private:
    QString extractMacAddress(const QString& portName);
};

#endif
