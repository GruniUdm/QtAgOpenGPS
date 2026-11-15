#include <jni.h>

#ifndef _Java_org_qtagopengps_service_SerialControllert
#define _Java_org_qtagopengps_service_SerialController
#ifdef __cplusplus
extern "C" {
#endif
/*
 * Class:     org_qtagopengps_service_SerialController
 * Method:    open
 * Signature: (Ljava/lang/String;II)Ljava/io/FileDescriptor;
 */
JNIEXPORT jobject JNICALL Java_org_qtagopengps_service_SerialController_open
  (JNIEnv *, jclass, jstring, jint, jint);

/*
 * Class:     org_qtagopengps_service_SerialController
 * Method:    close
 * Signature: ()V
 */
JNIEXPORT void Java_org_qtagopengps_service_SerialController_close
  (JNIEnv *, jobject);

#ifdef __cplusplus
}
#endif
#endif
