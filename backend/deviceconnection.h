#ifndef DEVICECONNECTION_H
#define DEVICECONNECTION_H

#include <QObject>
#include <QString>
#include <QByteArray>

class DeviceInterface;

class DeviceConnection : public QObject {
    Q_OBJECT

public:
    explicit DeviceConnection(const QString& deviceType, QObject* parent = nullptr);
    ~DeviceConnection() override;

    bool open(const QString& portName, int baudRate);
    void close();
    bool isConnected() const;
    void send(const QByteArray& data);

signals:
    void readyRead(const QString& deviceType, const QByteArray& data);
    void errorOccurred(const QString& deviceType, const QString& error);
    void connectionStateChanged(const QString& deviceType, bool connected);

private:
    QString m_deviceType;
    QString m_portName;
    int m_baudRate;
    DeviceInterface* m_device;
};

#endif // DEVICECONNECTION_H
