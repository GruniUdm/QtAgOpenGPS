#ifndef BLUETOOTHSCANNER_H
#define BLUETOOTHSCANNER_H

#include <QObject>
#include <QBluetoothDeviceDiscoveryAgent>
#include <QBluetoothDeviceInfo>
#include <QVariantList>

class BluetoothScanner : public QObject {
    Q_OBJECT
public:
    explicit BluetoothScanner(QObject *parent = nullptr);
    ~BluetoothScanner();

    Q_INVOKABLE void startDiscovery();
    Q_INVOKABLE void stopDiscovery();
    Q_INVOKABLE QVariantList getDiscoveredDevices();

signals:
    void deviceDiscovered(QVariantMap device);
    void discoveryFinished();
    void discoveryError(QString error);

private slots:
    void onDeviceDiscovered(const QBluetoothDeviceInfo& device);
    void onDiscoveryFinished();
    void onDiscoveryError(QBluetoothDeviceDiscoveryAgent::Error error);

private:
    QBluetoothDeviceDiscoveryAgent* m_discoveryAgent;
    QList<QBluetoothDeviceInfo> m_discoveredDevices;
    QVariantList m_devicesList;
};

#endif
