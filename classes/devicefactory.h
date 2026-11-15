#ifndef DEVICEFACTORY_H
#define DEVICEFACTORY_H

#include <QString>
#include <QVariantList>
#include <QVariantMap>

class DeviceInterface;

class DeviceFactory {
public:
    enum class DeviceType {
        Serial,
        Bluetooth,
        AndroidUSB,
        AndroidCAN,
        Unknown
    };

    static DeviceType detectDeviceType(const QString& portName);
    static DeviceInterface* createDevice(const QString& portName);
    static QVariantList availablePorts();

private:
    static QVariantList getPorts_Desktop();
    static QVariantList getPorts_Android();

};

#endif
