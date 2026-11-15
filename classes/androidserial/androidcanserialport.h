#ifndef ANDROIDCANSERIALPORT_H
#define ANDROIDCANSERIALPORT_H

#ifdef ANDROID

#include "deviceinterface.h"

class AndroidCanSerialPort : public DeviceInterface {
public:
    explicit AndroidCanSerialPort();
    ~AndroidCanSerialPort() override;

    bool connect(const QString& deviceIdentifier, const QVariantMap& parameters = {}) override;
    void disconnect() override;
    bool isConnected() const override;
    void send(const QByteArray& data) override;
    QByteArray receive() override;

private:
    static const char* CanBusWrapper_jniClassName;
    bool m_isOpen;

    friend void jniCanBusCallback_OnSetError(JNIEnv* env, jobject thiz, jlong classPtr);
    friend void jniCanBusCallback_OnSendError(JNIEnv* env, jobject thiz, jlong classPtr);
    friend void jniCanBusCallback_OnIdError(JNIEnv* env, jobject thiz, jlong classPtr, jint count);
    friend void jniCanBusCallback_OnReceiveCanbusData(JNIEnv* env, jobject thiz, jlong classPtr, jint ff, jint rtr, jint dlc, jint id, jintArray data);
};

void jniCanBusCallback_OnSetError(JNIEnv* env, jobject thiz, jlong classPtr);
void jniCanBusCallback_OnSendError(JNIEnv* env, jobject thiz, jlong classPtr);
void jniCanBusCallback_OnIdError(JNIEnv* env, jobject thiz, jlong classPtr, jint count);
void jniCanBusCallback_OnReceiveCanbusData(JNIEnv* env, jobject thiz, jlong classPtr, jint ff, jint rtr, jint dlc, jint id, jintArray data);

#endif

#endif // ANDROIDCANSERIALPORT_H
