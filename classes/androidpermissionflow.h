#pragma once

#include <QObject>
#include <QTimer>
#include <QVector>
#include <QPermission>
#include <functional>

// Runs the Android runtime-permission requests one step at a time, in the
// order the app needs them: location, background location, notifications,
// Bluetooth, all-files storage access and the battery-optimization exemption.
//
// Started only after the operator accepts the terms of use for this run, so
// the system dialogs do not pop up over the agreement screen. Nothing here is
// persisted: every launch asks again for whatever is still missing.
class AndroidPermissionFlow : public QObject
{
    Q_OBJECT
public:
    // Idempotent: the first call creates the flow and starts it.
    static void start();

    // Kept separate from start() so callers that only want the notification
    // (e.g. at boot) do not trigger the permission dialogs.
    static void showPersistentNotification();

private:
    explicit AndroidPermissionFlow(QObject *parent = nullptr);

    struct Step {
        QString name;
        std::function<bool()> granted;
        std::function<void(std::function<void()> done)> request;
        QPermission qtPermission;
        bool isQtPermission = false;
    };

    void runNext();
    // Waits for a settings screen or a JNI permission dialog: polls the
    // predicate once a second and also re-checks when the app comes back to
    // the foreground after the user left for another activity.
    void waitForResume(const std::function<bool()> &granted, const std::function<void()> &done);
    void finishWait();
    void openSettings(const QString &action);
    void requestJniPermissions(const QStringList &permissions);

    static bool checkJniPermission(const QString &permission);
    static bool isExternalStorageManager();
    static bool isIgnoringBatteryOptimizations();
    static int sdkInt();

    QVector<Step> m_steps;
    int m_currentStep = 0;
    QTimer m_pollTimer;
    std::function<bool()> m_waitingGranted;
    std::function<void()> m_waitingDone;
    bool m_leftActive = false;
};
