#ifndef DEVICEMANAGER_H
#define DEVICEMANAGER_H

#include <QObject>
#include <QQmlEngine>
#include <QMutex>
#include <QMap>
#include <QTimer>
#include <QSerialPortInfo>
#include <QVariantList>
#include "deviceconnection.h"
#include "bluetoothscanner.h"
#include "devicefactory.h"

class DeviceManager : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    static const QString PORT_GPS;
    static const QString PORT_IMU;
    static const QString PORT_AUTOSTEER;
    static const QString PORT_GPS2;
    static const QString PORT_MACHINE;
    static const QString PORT_RADIO;
    static const QString PORT_RTCM;
    static const QString PORT_TOOL;

public:
    static DeviceManager* instance();
    static DeviceManager* create(QQmlEngine* qmlEngine, QJSEngine* jsEngine);

    Q_INVOKABLE bool connectDevice(const QString& deviceType, const QString& portName, int baudRate = 115200);
    Q_INVOKABLE void disconnectDevice(const QString& deviceType);
    Q_INVOKABLE void disconnectAll();
    Q_INVOKABLE bool isConnected(const QString& deviceType) const;
    Q_INVOKABLE QString getPortName(const QString& deviceType) const;

    Q_INVOKABLE void sendToDevice(const QString& deviceType, const QByteArray& data);
    Q_INVOKABLE QStringList scanAvailablePorts();

    void startWorker();
    void stopWorker();

    Q_INVOKABLE void scanAvailablePortsAsync();

    bool isValidNMEASentence(const QString& sentence);
    QString calculateNMEAChecksum(const QString& sentence);

    Q_INVOKABLE void startBluetoothDiscovery();
    Q_INVOKABLE void stopBluetoothDiscovery();

signals:
    void deviceError(const QString& deviceType, const QString& error);
    void deviceDataReceived(const QString& deviceType, const QByteArray& data);

    void availablePortsChanged();
    void workerStarted();
    void workerStopped();

    void availablePortsResult(const QStringList& ports);

    void gpsConnected(bool connected);
    void imuConnected(bool connected);
    void autosteerConnected(bool connected);
    void gps2Connected(bool connected);
    void machineConnected(bool connected);
    void radioConnected(bool connected);
    void rtcmConnected(bool connected);
    void toolConnected(bool connected);

    void gpsDataReceived(const QString& nmea);
    void imuDataReceived(const QByteArray& data);
    void autosteerResponseReceived(const QByteArray& data);
    void gps2DataReceived(const QString& nmea);
    void machineDataReceived(const QByteArray& data);
    void radioDataReceived(const QByteArray& data);
    void rtcmDataReceived(const QByteArray& data);
    void toolDataReceived(const QByteArray& data);

    void serialError(const QString& portName, const QString& error);

    void bluetoothDevicesUpdated(const QVariantList& devices);
    void bluetoothDiscoveryFinished();
    void bluetoothDiscoveryError(const QString& error);
    void bluetoothDiscoveryStarted();
    void bluetoothDiscoveryStopped();

private slots:
    void onDeviceReadyRead(const QString& deviceType, const QByteArray& data);
    void onDeviceError(const QString& deviceType, const QString& error);
    void onDeviceConnectionStateChanged(const QString& deviceType, bool connected);
    void checkConnections();
    void onBluetoothDeviceDiscovered(const QVariantMap& device);
    void onBluetoothDiscoveryFinished();
    void onBluetoothDiscoveryError(const QString& error);

private:
    explicit DeviceManager(QObject* parent = nullptr);
    ~DeviceManager() override;
    DeviceManager(const DeviceManager&) = delete;
    DeviceManager& operator=(const DeviceManager&) = delete;

    static DeviceManager* s_instance;
    static QMutex s_mutex;
    static bool s_cpp_created;

    QMap<QString, DeviceConnection*> m_devices;
    QMap<QString, QString> m_devicePorts;
    QMap<QString, int> m_deviceBaudRates;
    QMap<QString, QByteArray> m_deviceBuffers;
    QMap<QString, bool> m_deviceConnected;

    QTimer* m_connectionTimer;
    bool m_isRunning;

    BluetoothScanner* m_bluetoothScanner;
    QVariantList m_bluetoothDevices;
    bool m_bluetoothDiscoveryActive;

    void processDeviceBuffer(const QString& deviceType);
    QStringList extractNMEASentences(QByteArray& buffer);
    QList<QByteArray> extractPGNFrames(QByteArray& buffer);
    void emitSpecificConnectionSignal(const QString& deviceType, bool connected);
    void emitSpecificDataSignal(const QString& deviceType, const QByteArray& data);
};

#endif // DEVICEMANAGER_H
