#include "androidpermissionflow.h"

#ifdef Q_OS_ANDROID

#include <QCoreApplication>
#include <QGuiApplication>
#include <QDebug>
#include <QLoggingCategory>
#include <QJniObject>
#include <QJniEnvironment>
#include <QtCore/qnativeinterface.h>
#include <QPermissions>
#include <QLocationPermission>
#include <QBluetoothPermission>

namespace {
Q_LOGGING_CATEGORY(permissionLog, "permissions.qtagopengps")

QJniObject activity()
{
    return QJniObject::callStaticObjectMethod(
        "org/qtproject/qt/android/QtNative", "activity", "()Landroid/app/Activity;");
}

QString packageName()
{
    QJniObject act = activity();
    if (!act.isValid())
        return QStringLiteral("org.qtagopengps.qtagopengps");
    QJniObject name = act.callObjectMethod("getPackageName", "()Ljava/lang/String;");
    return name.toString();
}
}

int AndroidPermissionFlow::sdkInt()
{
    return QJniObject::getStaticField<jint>("android/os/Build$VERSION", "SDK_INT");
}

bool AndroidPermissionFlow::checkJniPermission(const QString &permission)
{
    QJniObject act = activity();
    if (!act.isValid())
        return false;
    jint res = act.callMethod<jint>("checkSelfPermission", "(Ljava/lang/String;)I",
                                    QJniObject::fromString(permission).object<jstring>());
    return res == 0;
}

bool AndroidPermissionFlow::isExternalStorageManager()
{
    return QJniObject::callStaticMethod<jboolean>(
        "android/os/Environment", "isExternalStorageManager", "()Z");
}

bool AndroidPermissionFlow::isIgnoringBatteryOptimizations()
{
    QJniObject act = activity();
    if (!act.isValid())
        return false;
    QJniObject powerManager = act.callObjectMethod(
        "getSystemService", "(Ljava/lang/String;)Ljava/lang/Object;",
        QJniObject::getStaticObjectField("android/content/Context", "POWER_SERVICE",
                                         "Ljava/lang/String;").object());
    if (!powerManager.isValid())
        return false;
    return powerManager.callMethod<jboolean>(
        "isIgnoringBatteryOptimizations", "(Ljava/lang/String;)Z",
        QJniObject::fromString(packageName()).object<jstring>());
}

void AndroidPermissionFlow::openSettings(const QString &action)
{
    QNativeInterface::QAndroidApplication::runOnAndroidMainThread([action]() {
        QJniObject act = activity();
        if (!act.isValid())
            return;
        QJniObject intent("android/content/Intent", "(Ljava/lang/String;)V",
                          QJniObject::fromString(action).object());
        QJniObject uri = QJniObject::callStaticObjectMethod(
            "android/net/Uri", "parse", "(Ljava/lang/String;)Landroid/net/Uri;",
            QJniObject::fromString("package:" + packageName()).object());
        intent.callObjectMethod("setData", "(Landroid/net/Uri;)Landroid/content/Intent;",
                                uri.object());
        act.callMethod<void>("startActivity", "(Landroid/content/Intent;)V", intent.object());
    });
}

void AndroidPermissionFlow::requestJniPermissions(const QStringList &permissions)
{
    QNativeInterface::QAndroidApplication::runOnAndroidMainThread([permissions]() {
        QJniObject act = activity();
        if (!act.isValid())
            return;
        QJniEnvironment env;
        jobjectArray array = env->NewObjectArray(permissions.size(),
                                                 env->FindClass("java/lang/String"), nullptr);
        for (int i = 0; i < permissions.size(); ++i) {
            jstring str = env->NewStringUTF(permissions[i].toUtf8().constData());
            env->SetObjectArrayElement(array, i, str);
            env->DeleteLocalRef(str);
        }
        act.callMethod<void>("requestPermissions", "([Ljava/lang/String;I)V", array, 1001);
        env->DeleteLocalRef(array);
    });
}

AndroidPermissionFlow::AndroidPermissionFlow(QObject *parent)
    : QObject(parent)
{
    const int sdk = sdkInt();

    QLocationPermission whenInUse;
    whenInUse.setAccuracy(QLocationPermission::Precise);
    whenInUse.setAvailability(QLocationPermission::WhenInUse);

    Step locationStep;
    locationStep.name = QStringLiteral("Location (when in use)");
    locationStep.isQtPermission = true;
    locationStep.qtPermission = whenInUse;
    locationStep.granted = [whenInUse]() {
        return qApp->checkPermission(whenInUse) == Qt::PermissionStatus::Granted;
    };
    locationStep.request = [whenInUse](std::function<void()> done) {
        qApp->requestPermission(whenInUse, [done](const QPermission &) { done(); });
    };
    m_steps.append(locationStep);

    // Android only allows requesting background location after the foreground
    // one is granted, which is why it is a separate later step.
    if (sdk >= 30) {
        QLocationPermission background;
        background.setAccuracy(QLocationPermission::Precise);
        background.setAvailability(QLocationPermission::Always);

        Step backgroundStep;
        backgroundStep.name = QStringLiteral("Location (background)");
        backgroundStep.isQtPermission = true;
        backgroundStep.qtPermission = background;
        backgroundStep.granted = [background]() {
            return qApp->checkPermission(background) == Qt::PermissionStatus::Granted;
        };
        backgroundStep.request = [background](std::function<void()> done) {
            qApp->requestPermission(background, [done](const QPermission &) { done(); });
        };
        m_steps.append(backgroundStep);
    }

    if (sdk >= 33) {
        const QString notifPerm = QStringLiteral("android.permission.POST_NOTIFICATIONS");
        Step notifStep;
        notifStep.name = QStringLiteral("Notifications");
        notifStep.granted = [notifPerm]() { return checkJniPermission(notifPerm); };
        notifStep.request = [this, notifPerm](std::function<void()> done) {
            requestJniPermissions({notifPerm});
            waitForResume([notifPerm]() { return checkJniPermission(notifPerm); }, done);
        };
        m_steps.append(notifStep);
    }

    QBluetoothPermission bluetooth;
    bluetooth.setCommunicationModes(QBluetoothPermission::Access);
    Step btStep;
    btStep.name = QStringLiteral("Bluetooth");
    btStep.isQtPermission = true;
    btStep.qtPermission = bluetooth;
    btStep.granted = [bluetooth]() {
        return qApp->checkPermission(bluetooth) == Qt::PermissionStatus::Granted;
    };
    btStep.request = [bluetooth](std::function<void()> done) {
        qApp->requestPermission(bluetooth, [done](const QPermission &) { done(); });
    };
    m_steps.append(btStep);

    Step storageStep;
    storageStep.name = QStringLiteral("Storage");
    storageStep.granted = [sdk]() {
        if (sdk >= 30)
            return isExternalStorageManager();
        return checkJniPermission(QStringLiteral("android.permission.READ_EXTERNAL_STORAGE"))
            && checkJniPermission(QStringLiteral("android.permission.WRITE_EXTERNAL_STORAGE"));
    };
    storageStep.request = [this, sdk, granted = storageStep.granted](std::function<void()> done) {
        if (sdk >= 30)
            openSettings(QStringLiteral("android.settings.MANAGE_APP_ALL_FILES_ACCESS_PERMISSION"));
        else
            requestJniPermissions({QStringLiteral("android.permission.READ_EXTERNAL_STORAGE"),
                                   QStringLiteral("android.permission.WRITE_EXTERNAL_STORAGE")});
        waitForResume(granted, done);
    };
    m_steps.append(storageStep);

    Step batteryStep;
    batteryStep.name = QStringLiteral("Battery optimization exemption");
    batteryStep.granted = []() { return isIgnoringBatteryOptimizations(); };
    batteryStep.request = [this, granted = batteryStep.granted](std::function<void()> done) {
        openSettings(QStringLiteral("android.settings.REQUEST_IGNORE_BATTERY_OPTIMIZATIONS"));
        waitForResume(granted, done);
    };
    m_steps.append(batteryStep);

    m_pollTimer.setInterval(1000);
    connect(&m_pollTimer, &QTimer::timeout, this, [this]() {
        if (m_waitingGranted && m_waitingGranted())
            finishWait();
    });

    // Returning to the foreground ends the wait even when the permission was
    // not granted: the user chose to back out, and blocking the flow forever
    // would leave the remaining steps unasked.
    connect(qApp, &QGuiApplication::applicationStateChanged, this,
            [this](Qt::ApplicationState state) {
        if (!m_waitingDone)
            return;
        if (state != Qt::ApplicationActive) {
            m_leftActive = true;
        } else if (m_leftActive) {
            finishWait();
        }
    });
}

void AndroidPermissionFlow::waitForResume(const std::function<bool()> &granted,
                                          const std::function<void()> &done)
{
    m_waitingGranted = granted;
    m_waitingDone = done;
    m_leftActive = false;
    m_pollTimer.start();
}

void AndroidPermissionFlow::finishWait()
{
    m_pollTimer.stop();
    m_waitingGranted = nullptr;
    auto done = m_waitingDone;
    m_waitingDone = nullptr;
    if (done)
        done();
}

void AndroidPermissionFlow::runNext()
{
    while (m_currentStep < m_steps.size()) {
        const Step &step = m_steps[m_currentStep];
        const bool granted = step.granted();
        // A Qt permission already denied is final: asking again returns the
        // same answer without showing a dialog, so skip it.
        const bool denied = step.isQtPermission
            && qApp->checkPermission(step.qtPermission) == Qt::PermissionStatus::Denied;
        if (granted || denied) {
            qCDebug(permissionLog) << step.name << (granted ? "already granted" : "denied, skipping");
            ++m_currentStep;
            continue;
        }
        qCDebug(permissionLog) << "Requesting permission:" << step.name;
        step.request([this]() {
            ++m_currentStep;
            runNext();
        });
        return;
    }
    qCDebug(permissionLog) << "Permission flow completed";
    showPersistentNotification();
}

void AndroidPermissionFlow::start()
{
    static bool started = false;
    if (started)
        return;
    started = true;
    static AndroidPermissionFlow *flow = new AndroidPermissionFlow(qApp);
    QTimer::singleShot(500, flow, []() { flow->runNext(); });
}

void AndroidPermissionFlow::showPersistentNotification()
{
    QNativeInterface::QAndroidApplication::runOnAndroidMainThread([]() {
        QJniObject act = activity();
        if (!act.isValid())
            return;

        QJniObject notificationManager = act.callObjectMethod(
            "getSystemService", "(Ljava/lang/String;)Ljava/lang/Object;",
            QJniObject::getStaticObjectField("android/content/Context", "NOTIFICATION_SERVICE",
                                             "Ljava/lang/String;").object());
        if (!notificationManager.isValid())
            return;

        const jint sdk = sdkInt();
        QJniObject channelId = QJniObject::fromString("qtagopengps_service");

        if (sdk >= 26) {
            QJniObject channel("android/app/NotificationChannel",
                "(Ljava/lang/String;Ljava/lang/CharSequence;I)V",
                channelId.object<jstring>(),
                QJniObject::fromString("QtAgOpenGPS Service").object<jstring>(),
                2);
            channel.callMethod<void>("setDescription", "(Ljava/lang/String;)V",
                QJniObject::fromString("Shows when QtAgOpenGPS is running").object<jstring>());
            notificationManager.callMethod<void>("createNotificationChannel",
                "(Landroid/app/NotificationChannel;)V", channel.object());
        }

        QJniObject builder;
        if (sdk >= 26) {
            builder = QJniObject("android/app/Notification$Builder",
                "(Landroid/content/Context;Ljava/lang/String;)V",
                act.object(), channelId.object<jstring>());
        } else {
            builder = QJniObject("android/app/Notification$Builder",
                "(Landroid/content/Context;)V", act.object());
        }

        builder.callObjectMethod("setContentTitle",
            "(Ljava/lang/CharSequence;)Landroid/app/Notification$Builder;",
            QJniObject::fromString("QtAgOpenGPS Running").object());
        builder.callObjectMethod("setContentText",
            "(Ljava/lang/CharSequence;)Landroid/app/Notification$Builder;",
            QJniObject::fromString("GPS guidance active").object());

        QJniObject appInfo = act.callObjectMethod("getApplicationInfo",
            "()Landroid/content/pm/ApplicationInfo;");
        builder.callObjectMethod("setSmallIcon", "(I)Landroid/app/Notification$Builder;",
                                 appInfo.getField<jint>("icon"));
        builder.callObjectMethod("setOngoing", "(Z)Landroid/app/Notification$Builder;", true);

        QJniObject notification = builder.callObjectMethod("build", "()Landroid/app/Notification;");
        notificationManager.callMethod<void>("notify", "(ILandroid/app/Notification;)V",
                                             1, notification.object());
    });
}

#else

// Desktop and other platforms have nothing to ask for.
void AndroidPermissionFlow::start() {}
void AndroidPermissionFlow::showPersistentNotification() {}

#endif // Q_OS_ANDROID
