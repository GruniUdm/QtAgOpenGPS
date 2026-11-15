#ifndef ANDROIDSERIALPORT_H
#define ANDROIDSERIALPORT_H

#ifdef ANDROID

#include "deviceinterface.h"
#include <QBuffer>
#include <QMutex>
#include <QJniObject>

class AndroidSerialPort : public DeviceInterface {
public:
    explicit AndroidSerialPort();
    ~AndroidSerialPort() override;

    bool connect(const QString& deviceIdentifier, const QVariantMap& parameters = {}) override;
    void disconnect() override;
    bool isConnected() const override;
    void send(const QByteArray& data) override;
    QByteArray receive() override;
    qint64 bytesAvailable();

    void setPortName(const QString& name);
    QString portName() const;
    void setPortParameters(int dataBits, int parity, int stopBits);

private:
    QString m_portName;
    int m_channel;
    int m_baudRate;
    bool m_isOpen;
    QBuffer readBuffer;
    QMutex m_bufferMutex;
    static const char* UsbSerial_jniClassName;

    int m_dataBits;
    int m_parity;
    int m_stopBits;

    bool callJniOpen();
    void callJniClose();
    qint64 callJniWrite(const QByteArray& data);
    void callJniStartReadThread();
    void callJniStopReadThread();
    void applyPortSettings();

    friend void jniDeviceNewData(JNIEnv* env, jobject thiz, jlong classPtr, jbyteArray data);
    friend void jniDeviceException(JNIEnv* env, jobject thiz, jlong classPtr, jstring message);
};

void jniDeviceNewData(JNIEnv* env, jobject thiz, jlong classPtr, jbyteArray data);
void jniDeviceException(JNIEnv* env, jobject thiz, jlong classPtr, jstring message);

#endif

#endif
