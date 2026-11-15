#ifdef ANDROID

#include "androidcanserialport.h"
#include <QJniEnvironment>
#include <QJniObject>
#include <QDebug>
#include <cstdint>

const char* AndroidCanSerialPort::CanBusWrapper_jniClassName = "org/qtagopengps/canbus/CanBusWrapper";

AndroidCanSerialPort::AndroidCanSerialPort()
    : DeviceInterface()
    , m_isOpen(false)
{
    JNINativeMethod methods[] = {
        {"nativeOnSetError", "(J)V", reinterpret_cast<void*>(jniCanBusCallback_OnSetError)},
        {"nativeOnSendError", "(J)V", reinterpret_cast<void*>(jniCanBusCallback_OnSendError)},
        {"nativeOnIdError", "(JI)V", reinterpret_cast<void*>(jniCanBusCallback_OnIdError)},
        {"nativeOnReceiveCanbusData", "(JIIII[I)V", reinterpret_cast<void*>(jniCanBusCallback_OnReceiveCanbusData)}
    };

    QJniEnvironment env;
    QJniObject javaClass(CanBusWrapper_jniClassName);
    jclass objectClass = env->GetObjectClass(javaClass.object<jobject>());

    if (objectClass) {
        env->RegisterNatives(objectClass, methods, sizeof(methods) / sizeof(methods[0]));
        env->DeleteLocalRef(objectClass);
    }

    if (env->ExceptionCheck()) {
        env->ExceptionClear();
    }
}

AndroidCanSerialPort::~AndroidCanSerialPort()
{
    if (m_isOpen) {
        disconnect();
    }
}

bool AndroidCanSerialPort::connect(const QString& deviceIdentifier, const QVariantMap& parameters)
{
    Q_UNUSED(deviceIdentifier)
    const int serialBaudRate = parameters.value("baudRate", 115200).toInt();
    const int canInterface = 0;
    const int canBaudRate = 250000;
    const bool testMode = false;
    const jint result = QJniObject::callStaticMethod<jint>(CanBusWrapper_jniClassName, "initialize", "(IIIZJ)I", canInterface, serialBaudRate, canBaudRate, testMode, reinterpret_cast<jlong>(this));
    qDebug() << "AndroidCanSerialPort connect return: " << result;
    if (result == 0) {
        m_isOpen = true;
        emit connectionStateChanged(true);
        return true;
    }

    emit errorOccurred(QStringLiteral("CAN initialize failed (%1)").arg(result));
    return false;
}

void AndroidCanSerialPort::disconnect()
{
    const jint result = QJniObject::callStaticMethod<jint>(CanBusWrapper_jniClassName, "uninitialize", "()I");
    qDebug() << "AndroidCanSerialPort uninitialize return: " << result;

    m_isOpen = false;
    emit connectionStateChanged(false);
}

bool AndroidCanSerialPort::isConnected() const
{
    return m_isOpen;
}

void AndroidCanSerialPort::send(const QByteArray& data)
{
    Q_UNUSED(data)
    emit errorOccurred(QStringLiteral("CAN send is not implemented in JNI wrapper"));
}

QByteArray AndroidCanSerialPort::receive()
{
    return QByteArray();
}

void jniCanBusCallback_OnSetError(JNIEnv* env, jobject thiz, jlong classPtr)
{
    Q_UNUSED(env)
    Q_UNUSED(thiz)
    if (!classPtr) {
        return;
    }

    AndroidCanSerialPort* port = reinterpret_cast<AndroidCanSerialPort*>(classPtr);
    emit port->errorOccurred(QStringLiteral("CAN setup error"));
}

void jniCanBusCallback_OnSendError(JNIEnv* env, jobject thiz, jlong classPtr)
{
    Q_UNUSED(env)
    Q_UNUSED(thiz)
    if (!classPtr) {
        return;
    }

    AndroidCanSerialPort* port = reinterpret_cast<AndroidCanSerialPort*>(classPtr);
    emit port->errorOccurred(QStringLiteral("CAN send error"));
}

void jniCanBusCallback_OnIdError(JNIEnv* env, jobject thiz, jlong classPtr, jint count)
{
    Q_UNUSED(env)
    Q_UNUSED(thiz)
    if (!classPtr) {
        return;
    }

    AndroidCanSerialPort* port = reinterpret_cast<AndroidCanSerialPort*>(classPtr);
    emit port->errorOccurred(QStringLiteral("CAN ID error: %1").arg(count));
}

void jniCanBusCallback_OnReceiveCanbusData(JNIEnv* env, jobject thiz, jlong classPtr, jint ff, jint rtr, jint dlc, jint id, jintArray data)
{
    Q_UNUSED(thiz)
    Q_UNUSED(ff)
    Q_UNUSED(rtr)
    Q_UNUSED(dlc)

    if (!classPtr || !data) {
        qWarning() << "OnReceiveCanbusData: classPtr or data is null!";
        return;
    }

    AndroidCanSerialPort* port = reinterpret_cast<AndroidCanSerialPort*>(classPtr);

    jint* bytes = env->GetIntArrayElements(data, nullptr);
    jsize len = env->GetArrayLength(data);
    if (!bytes || len <= 0) {
        return;
    }

    if (id == 0x18FFAA20 && len >= 2) {
        uint16_t estCurve = (static_cast<uint16_t>(bytes[0]) << 8) | static_cast<uint16_t>(bytes[1]);
        int steeringPosition = static_cast<int>(estCurve) - 8192;
        float steerAngleActual = static_cast<float>(steeringPosition) / 45.5111111f;
        QString payload = QStringLiteral("SP:%1,SAA:%2\r\n")
                                    .arg(steeringPosition)
                                    .arg(steerAngleActual, 0, 'f', 3);
        emit port->readyRead(payload.toUtf8());
    }

    env->ReleaseIntArrayElements(data, bytes, JNI_ABORT);
}

#endif
