#ifdef ANDROID

#include "androidserialport.h"
#include <QJniObject>
#include <QJniEnvironment>
#include <QCoreApplication>
#include <QDebug>

const char* AndroidSerialPort::UsbSerial_jniClassName = "org/qtproject/jniusbserial/JniUsbSerial";

const int DATA_BITS_8 = 8;
const int PARITY_NONE = 0;
const int STOP_BITS_1 = 1;

AndroidSerialPort::AndroidSerialPort() :
    DeviceInterface(),
    m_isOpen(false),
    m_dataBits(DATA_BITS_8),
    m_parity(PARITY_NONE),
    m_stopBits(STOP_BITS_1)
{
    JNINativeMethod methodsL[] {
        {"nativeDeviceNewData", "(J[B)V", reinterpret_cast<void *>(jniDeviceNewData)},
        {"nativeDeviceException", "(JLjava/lang/String;)V", reinterpret_cast<void *>(jniDeviceException)}
    };
    QJniEnvironment envL;
    QJniObject javaClassL(UsbSerial_jniClassName);
    jclass objectClassL = envL->GetObjectClass(javaClassL.object<jobject>());

    if (javaClassL.isValid()) {
        javaClassL.callMethod<void>(
            "setActivity", "(Landroid/app/Activity;)V",
            QNativeInterface::QAndroidApplication::context().object());
    } else {
        qDebug() << "javaClassL invalid !!!";
    }

    jint valL = envL->RegisterNatives(objectClassL, methodsL, sizeof(methodsL) / sizeof(methodsL[0]));
    envL->DeleteLocalRef(objectClassL);

    if (envL->ExceptionCheck())
        envL->ExceptionClear();

    Q_UNUSED(valL);

    readBuffer.open(QIODevice::ReadWrite);
}

AndroidSerialPort::~AndroidSerialPort()
{
    if (m_isOpen) {
        disconnect();
    }
}

bool AndroidSerialPort::connect(const QString& deviceIdentifier, const QVariantMap& parameters)
{
    const QString portName = deviceIdentifier;
    const int baudRate = parameters.value("baudRate", 115200).toInt();
    m_baudRate = baudRate;

    QStringList strList = portName.split(' ');
    m_portName = strList.at(0);
    if(strList.length() == 2)
        m_channel = strList.at(1).toInt();
    else
        m_channel = 0;

    if (portName.isEmpty()) {
        emit errorOccurred("Port name is empty");
        return false;
    }

    if (callJniOpen()) {
        m_isOpen = true;
        applyPortSettings();
        emit connectionStateChanged(true);
        return true;
    } else {
        emit errorOccurred("Failed to open Android USB serial port");
        return false;
    }
}

void AndroidSerialPort::setPortParameters(int dataBits, int parity, int stopBits)
{
    m_dataBits = dataBits;
    m_parity = parity;
    m_stopBits = stopBits;

    if (m_isOpen) {
        applyPortSettings();
    }
}

void AndroidSerialPort::applyPortSettings()
{
    if (!m_isOpen) return;

    qDebug() << "Applying port settings: baudRate=" << m_baudRate
             << ", dataBits=" << m_dataBits
             << ", parity=" << m_parity
             << ", stopBits=" << m_stopBits;

    QJniObject javaPortName = QJniObject::fromString(m_portName);
    QJniObject::callStaticMethod<void>(
        UsbSerial_jniClassName,
        "setPortParameters",
        "(Ljava/lang/String;IIII)V",
        javaPortName.object<jstring>(),
        m_baudRate,
        m_dataBits,
        m_parity,
        m_stopBits
        );

    QJniEnvironment env;
    if (env->ExceptionCheck()) {
        env->ExceptionClear();
        qWarning() << "Failed to apply port settings";
    } else {
        qDebug() << "Port settings applied successfully";
    }
}

void AndroidSerialPort::disconnect()
{
    if (!m_isOpen)
        return;

    callJniClose();
    m_isOpen = false;
    readBuffer.buffer().clear();
    emit connectionStateChanged(false);
}

bool AndroidSerialPort::isConnected() const
{
    return m_isOpen;
}

void AndroidSerialPort::send(const QByteArray& data)
{
    if (!m_isOpen) {
        emit errorOccurred("Port is not open");
        return;
    }

    qint64 written = callJniWrite(data);
    if (written < 0) {
        emit errorOccurred("Failed to write to Android USB serial port");
    }
}

QByteArray AndroidSerialPort::receive()
{
    QMutexLocker locker(&m_bufferMutex);
    if (readBuffer.size() == 0)
        return QByteArray();

    readBuffer.seek(0);
    QByteArray result = readBuffer.readAll();

    QByteArray remaining = readBuffer.readAll();
    readBuffer.buffer().clear();
    readBuffer.write(remaining);
    readBuffer.seek(0);

    return result;
}

qint64 AndroidSerialPort::bytesAvailable()
{
    QMutexLocker locker(&m_bufferMutex);
    return readBuffer.size();
}

void AndroidSerialPort::setPortName(const QString& name)
{
    m_portName = name;
}

QString AndroidSerialPort::portName() const
{
    return m_portName;
}

bool AndroidSerialPort::callJniOpen()
{
    QJniObject javaPortName = QJniObject::fromString(m_portName);
    jint result = QJniObject::callStaticMethod<jint>(
        UsbSerial_jniClassName,
        "open",
        "(Ljava/lang/String;IJ)I",
        javaPortName.object<jstring>(),
        m_channel,
        reinterpret_cast<jlong>(this)
        );

    QJniEnvironment env;
    if (env->ExceptionCheck()) {
        env->ExceptionClear();
        return false;
    }

    return (result != 0);
}

void AndroidSerialPort::callJniClose()
{
    QJniObject javaPortName = QJniObject::fromString(m_portName);
    QJniObject::callStaticMethod<void>(
        UsbSerial_jniClassName,
        "close",
        "(Ljava/lang/String;)V",
        javaPortName.object<jstring>()
        );
}

qint64 AndroidSerialPort::callJniWrite(const QByteArray& data)
{
    QJniObject javaPortName = QJniObject::fromString(m_portName);
    QJniEnvironment env;

    jbyteArray jarray = env->NewByteArray(data.size());
    env->SetByteArrayRegion(jarray, 0, data.size(), reinterpret_cast<const jbyte*>(data.constData()));

    jint result = QJniObject::callStaticMethod<jint>(
        UsbSerial_jniClassName,
        "write",
        "(Ljava/lang/String;[BI)I",
        javaPortName.object<jstring>(),
        jarray,
        2000
        );

    env->DeleteLocalRef(jarray);

    if (env->ExceptionCheck()) {
        env->ExceptionClear();
        return -1;
    }

    return (result > 0) ? result : -1;
}

void AndroidSerialPort::callJniStartReadThread()
{
    QJniObject javaPortName = QJniObject::fromString(m_portName);
    QJniObject::callStaticMethod<void>(
        UsbSerial_jniClassName,
        "startIoManager",
        "(Ljava/lang/String;J)V",
        javaPortName.object<jstring>(),
        reinterpret_cast<jlong>(this)
        );
}

void AndroidSerialPort::callJniStopReadThread()
{
    QJniObject javaPortName = QJniObject::fromString(m_portName);
    QJniObject::callStaticMethod<void>(
        UsbSerial_jniClassName,
        "stopIoManager",
        "(Ljava/lang/String;)V",
        javaPortName.object<jstring>()
        );
}

void jniDeviceNewData(JNIEnv* env, jobject thiz, jlong classPtr, jbyteArray data)
{
    Q_UNUSED(thiz);

    if (classPtr == 0) {
        qWarning() << "jniDeviceNewData: classPtr is null!";
        return;
    }

    AndroidSerialPort* port = reinterpret_cast<AndroidSerialPort*>(classPtr);

    jbyte* bytes = env->GetByteArrayElements(data, nullptr);
    jsize len = env->GetArrayLength(data);

    if (bytes && len > 0) {
        QByteArray receivedData(reinterpret_cast<const char*>(bytes), len);

        QMutexLocker locker(&port->m_bufferMutex);
        port->readBuffer.open(QIODevice::WriteOnly);
        port->readBuffer.seek(port->readBuffer.size());
        port->readBuffer.write(reinterpret_cast<const char*>(bytes), len);
        port->readBuffer.close();

        emit port->readyRead(receivedData);
    }

    env->ReleaseByteArrayElements(data, bytes, JNI_ABORT);
}

void jniDeviceException(JNIEnv* env, jobject thiz, jlong classPtr, jstring message)
{
    Q_UNUSED(thiz);

    if (classPtr == 0) {
        qWarning() << "jniDeviceException: classPtr is null!";
        return;
    }

    AndroidSerialPort* port = reinterpret_cast<AndroidSerialPort*>(classPtr);

    const char* cstr = env->GetStringUTFChars(message, nullptr);
    QString errorMsg = QString::fromUtf8(cstr);
    env->ReleaseStringUTFChars(message, cstr);

    if (env->ExceptionCheck()) {
        env->ExceptionClear();
    }

    qCritical() << "JNI Exception in AndroidSerialPort:" << errorMsg;

    emit port->errorOccurred(errorMsg.isEmpty() ? QStringLiteral("JNI exception") : errorMsg);
}

#endif
