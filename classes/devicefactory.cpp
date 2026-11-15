#include "devicefactory.h"
#include "deviceinterface.h"
#include "qtserialdevice.h"
#include "bluetoothserialdevice.h"
#include <QSerialPortInfo>
#include <QDebug>

#ifdef Q_OS_ANDROID
#include "androidserial/androidserialport.h"
#include "androidserial/androidcanserialport.h"
#include "androidserial/androidserialportinfo.h"
#endif

DeviceFactory::DeviceType DeviceFactory::detectDeviceType(const QString& portName) {
    if (portName.startsWith("Bluetooth:", Qt::CaseInsensitive)) {
        return DeviceType::Bluetooth;
    }
    if (portName.contains('(') && portName.contains(')')) {
        return DeviceType::Bluetooth;
    }

#ifdef Q_OS_ANDROID
    if (portName == "ttyHSL3") {
        return DeviceType::AndroidCAN;
    }
    if (portName.startsWith("/dev/bus/usb", Qt::CaseInsensitive) ||
        portName.contains("ttyUSB") ||
        portName.contains("ttyACM")) {
        return DeviceType::AndroidUSB;
    }
#endif

    return DeviceType::Serial;
}

DeviceInterface* DeviceFactory::createDevice(const QString& portName) {
    DeviceType type = detectDeviceType(portName);

    switch (type) {
    case DeviceType::Bluetooth:
        qDebug() << "DeviceFactory: Creating Bluetooth device for" << portName;
        return new BluetoothSerialDevice();

#ifdef Q_OS_ANDROID
    case DeviceType::AndroidCAN:
        qDebug() << "DeviceFactory: Creating Android CAN device for" << portName;
        return new AndroidCanSerialPort();

    case DeviceType::AndroidUSB:
        qDebug() << "DeviceFactory: Creating Android USB device for" << portName;
        return new AndroidSerialPort();
#endif

    case DeviceType::Serial:
    default:
        qDebug() << "DeviceFactory: Creating Serial device for" << portName;
        return new QtSerialDevice();
    }
}

QVariantList DeviceFactory::availablePorts() {
    QVariantList ports;

#ifdef Q_OS_ANDROID
    ports = getPorts_Android();
#else
    ports = getPorts_Desktop();
#endif

    QVariantMap bluetoothSelector; // нужно нормальный список получать и кнопка отдельная наверное не нужна
    bluetoothSelector["portName"] = "BLUETOOTH_DEVICE";
    bluetoothSelector["description"] = "Bluetooth Device";
    bluetoothSelector["source"] = "bluetooth_selector";
    bluetoothSelector["isBluetoothSelector"] = true;
    ports.prepend(bluetoothSelector);

    return ports;
}

QVariantList DeviceFactory::getPorts_Desktop() {
    QVariantList ports;
    const auto serialPorts = QSerialPortInfo::availablePorts();

    for (const QSerialPortInfo& portInfo : serialPorts) {
        QVariantMap port;
        port["portName"] = portInfo.portName();
        port["description"] = portInfo.description();
        port["manufacturer"] = portInfo.manufacturer();
        port["serialNumber"] = portInfo.serialNumber();
        port["vendorId"] = portInfo.hasVendorIdentifier()
            ? QString::number(portInfo.vendorIdentifier(), 16).toUpper()
            : QString();
        port["productId"] = portInfo.hasProductIdentifier()
            ? QString::number(portInfo.productIdentifier(), 16).toUpper()
            : QString();
        port["source"] = "serial";
        port["isBluetooth"] = false;
        port["isBluetoothSelector"] = false;
        ports.append(port);
    }

    return ports;
}

#ifdef Q_OS_ANDROID
QVariantList DeviceFactory::getPorts_Android() {
    QVariantList ports;

    for (const QSerialPortInfo& qtPort : QSerialPortInfo::availablePorts()) {
        QVariantMap port;
        port["portName"] = qtPort.portName();
        port["description"] = qtPort.description();
        port["source"] = "qt";
        port["isBluetooth"] = false;
        port["isBluetoothSelector"] = false;
        ports.append(port);
    }

    for (const AndroidSerialPortInfo& androidPort : AndroidSerialPortInfo::availablePorts()) {
        QVariantMap port;
        port["portName"] = androidPort.getPortName();
        port["description"] = androidPort.getPortDevice();
        port["vendorId"] = androidPort._vendorIdentifier;
        port["productId"] = androidPort._productIdentifier;
        port["source"] = "android";
        port["isBluetooth"] = false;
        port["isBluetoothSelector"] = false;
        ports.append(port);
    }
    return ports;
}
#endif
