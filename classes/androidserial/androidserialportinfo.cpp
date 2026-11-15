#ifdef ANDROID

#include "androidserialportinfo.h"
#include <QJniObject>
#include <QJniEnvironment>
#include <QDebug>

static char UsbSerial_jniClassName[] {"org/qtproject/jniusbserial/JniUsbSerial"};

AndroidSerialPortInfo::AndroidSerialPortInfo() {}

AndroidSerialPortInfo::AndroidSerialPortInfo(const QSerialPortInfo &other)
{
    _portName = other.portName();
    _device = other.systemLocation();
    _manufacturer = other.manufacturer();
    _productIdentifier = other.productIdentifier();
    _hasProductIdentifier = other.hasProductIdentifier();
    _vendorIdentifier = other.vendorIdentifier();
    _hasVendorIdentifier = other.hasProductIdentifier();
    _productName = other.description() + " " + other.serialNumber();
}

QList<AndroidSerialPortInfo> AndroidSerialPortInfo::availablePorts(){
    QList<AndroidSerialPortInfo> serialPortInfoList;

    QJniObject activity = QNativeInterface::QAndroidApplication::context();
    if (!activity.isValid()) {
        qWarning() << "Android context is invalid! Activity not ready.";
        return serialPortInfoList;
    }

    QJniEnvironment env;

    QJniObject javaClassL(UsbSerial_jniClassName);
    jclass objectClassL = env->GetObjectClass(javaClassL.object<jobject>());

    if (javaClassL.isValid()) {
        javaClassL.callMethod<void>(
            "setActivity", "(Landroid/app/Activity;)V",
            QNativeInterface::QAndroidApplication::context().object());
    } else {
        qDebug() << "javaClassL invalid !!!";
    }

    if (env->ExceptionCheck()) {
        env->ExceptionDescribe();
        env->ExceptionClear();
        env->DeleteLocalRef(objectClassL);
        return serialPortInfoList;
    }

    env->DeleteLocalRef(objectClassL);

    qDebug() << "Activity successfully set in Java class";

    QJniObject resultL = QJniObject::callStaticObjectMethod(UsbSerial_jniClassName,
                                                            "availableDevicesInfo",
                                                            "()[Ljava/lang/String;");

    if (!resultL.isValid()){
        qDebug() << "!resultL.isValid()" << !resultL.isValid();
        return serialPortInfoList;
    }

    QJniEnvironment envL;
    jobjectArray objArrayL = resultL.object<jobjectArray>();
    int countL = envL->GetArrayLength(objArrayL);

    for (int iL=0; iL<countL; iL++)
    {
        AndroidSerialPortInfo infoL;
        jstring stringL = (jstring)(envL->GetObjectArrayElement(objArrayL, iL));
        const char *rawStringL = envL->GetStringUTFChars(stringL, 0);
        QStringList strListL = QString::fromUtf8(rawStringL).split(QStringLiteral(":"));
        envL->ReleaseStringUTFChars(stringL, rawStringL);

        infoL._portName = strListL[0] + " " + strListL[7];
        infoL._device = strListL[1];
        infoL._manufacturer = strListL[2];
        infoL._productIdentifier = strListL[3].toInt();
        infoL._hasProductIdentifier = (infoL._productIdentifier != 0)? true: false;
        infoL._vendorIdentifier = strListL[4].toInt();
        infoL._hasVendorIdentifier = (infoL._vendorIdentifier != 0)? true: false;

        if(strListL[6].toInt() > 1) {
            infoL._productName = strListL[5] + " Port " + strListL[7];
        }
        else {
            infoL._productName = strListL[5];
        }

        infoL._channels = strListL[6].toInt();
        infoL._channel = strListL[7].toInt();

        qDebug() << "Java._portName" << infoL._portName;
        qDebug() << "Java._device" << infoL._device;
        qDebug() << "Java._manufacturer" << infoL._manufacturer;
        qDebug() << "Java._productIdentifier" << infoL._productIdentifier;
        qDebug() << "Java._vendorIdentifier" << infoL._vendorIdentifier;
        qDebug() << "Java._productName" << infoL._productName;
        qDebug() << "Java._channels" << infoL._channels;
        qDebug() << "Java._channel" << infoL._channel;

        serialPortInfoList.append(infoL);
    }

    return serialPortInfoList;
}

QString AndroidSerialPortInfo::getPortName() const
{
    return _portName;
}

QString AndroidSerialPortInfo::getPortDevice() const
{
    return _productName.isEmpty() ? _portName : _productName;
}

#endif
