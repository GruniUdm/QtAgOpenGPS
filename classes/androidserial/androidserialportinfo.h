#ifndef ANDROIDSERIALPORTINFO_H
#define ANDROIDSERIALPORTINFO_H

#include <QString>
#include <QVariantMap>
#include <QList>

#ifdef ANDROID
#include <QSerialPortInfo>
#include <QJniObject>
#include <QJniEnvironment>
#include <QtSerialPort/qserialportglobal.h>

class AndroidSerialPortInfo
{
public:
    AndroidSerialPortInfo();
    AndroidSerialPortInfo(const QSerialPortInfo &other);
    static QList<AndroidSerialPortInfo> availablePorts();
    QString getPortName() const;
    QString getPortDevice() const;

    QString _portName;
    QString _device;
    QString _manufacturer;
    quint16 _productIdentifier;
    bool _hasProductIdentifier;
    quint16 _vendorIdentifier;
    bool _hasVendorIdentifier;
    QString _productName;
    int _channels;
    int _channel;

private:
    QList<QSerialPortInfo> m_portList;
};

#else

class AndroidSerialPortInfo
{
public:
    AndroidSerialPortInfo() {}
    static QList<QVariantMap> availablePorts() { return QList<QVariantMap>(); }
    QString getPortName() const { return QString(); }
    QString getPortDevice() const { return QString(); }
};

#endif

#endif
