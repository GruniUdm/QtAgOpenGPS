#include "mainwindowstate.h"
#include <QCoreApplication>
#include <QGuiApplication>
#include <QStyleHints>
#include <chrono>

MainWindowState *MainWindowState::s_instance = nullptr;
QMutex MainWindowState::s_mutex;
bool MainWindowState::s_cpp_created = false;

qint64 MainWindowState::monotonicMs()
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now().time_since_epoch()).count();
}

MainWindowState::MainWindowState(QObject *parent)
    : QObject{parent}
{
    m_autoSteerArmTimer.setSingleShot(true);
    m_autoSteerArmTimer.setTimerType(Qt::PreciseTimer);
    connect(&m_autoSteerArmTimer, &QTimer::timeout, this, [this]() {
        const qint64 now = monotonicMs();
        qint64 remaining = 0;
        {
            QMutexLocker lock(&m_autoSteerArmMutex);
            if (!m_autoSteerArm.isArmed())
                return; // consumed elsewhere; a stale tick must not restart
            if (m_autoSteerArm.isExpired(now)) {
                m_autoSteerArm.cancel();
                set_isAutoSteerArmed(false);
                return;
            }
            // Timer ticked slightly early; wait out the rest of the window.
            remaining = m_autoSteerArm.remainingMs(now);
        }
        m_autoSteerArmTimer.start(int(qMax<qint64>(1, remaining)));
    });

    // Turning autosteer on by any other path must drop a pending arm. Queued
    // because isBtnAutoSteerOn can change from the GPS update thread.
    connect(this, &MainWindowState::isBtnAutoSteerOnChanged, this, [this]() {
        if (isBtnAutoSteerOn() && isAutoSteerArmed())
            QMetaObject::invokeMethod(this, [this]() {
                if (isBtnAutoSteerOn() && isAutoSteerArmed())
                    cancelAutoSteerArm();
            }, Qt::QueuedConnection);
    });
}

void MainWindowState::armAutoSteer()
{
    if (isBtnAutoSteerOn())
        return;
    const qint64 now = monotonicMs();
    qint64 remaining = AutoSteerArm::WindowMs;
    {
        QMutexLocker lock(&m_autoSteerArmMutex);
        if (isBtnAutoSteerOn())
            return;
        m_autoSteerArm.arm(now);
        set_isAutoSteerArmed(true);
        remaining = m_autoSteerArm.remainingMs(now);
    }
    m_autoSteerArmTimer.start(int(qMax<qint64>(1, remaining)));
}

void MainWindowState::cancelAutoSteerArm()
{
    {
        QMutexLocker lock(&m_autoSteerArmMutex);
        const bool wasArmed = m_autoSteerArm.isArmed();
        m_autoSteerArm.cancel();
        if (wasArmed || isAutoSteerArmed())
            set_isAutoSteerArmed(false);
    }
    // Safe: all cancel callers run on the GUI/timer thread (QML, resets,
    // queued signal). tryEngageAutoSteer never touches the QTimer directly.
    m_autoSteerArmTimer.stop();
}

int MainWindowState::doubleClickIntervalMs() const
{
    if (qobject_cast<QGuiApplication*>(QCoreApplication::instance()))
        return QGuiApplication::styleHints()->mouseDoubleClickInterval();
    return 400;
}

bool MainWindowState::tryEngageAutoSteer(double speedKph,
                                         double minSteerSpeedKph,
                                         double maxSteerSpeedKph,
                                         bool guidanceValid,
                                         bool reverse,
                                         bool jobStarted)
{
    QMutexLocker lock(&m_autoSteerArmMutex);
    if (!m_autoSteerArm.isArmed())
        return false;

    const AutoSteerArm::Result result = m_autoSteerArm.evaluate(
                speedKph, minSteerSpeedKph, maxSteerSpeedKph,
                guidanceValid, reverse, jobStarted, monotonicMs());

    if (result == AutoSteerArm::Result::Expired) {
        set_isAutoSteerArmed(false);
        return false;
    }
    if (result == AutoSteerArm::Result::Engage) {
        set_isAutoSteerArmed(false);
        if (!isBtnAutoSteerOn())
            set_isBtnAutoSteerOn(true);
        return true;
    }
    return false;
}

MainWindowState *MainWindowState::instance() {
    QMutexLocker locker(&s_mutex);
    if (!s_instance) {
        s_instance = new MainWindowState();
        s_cpp_created = true;
        // ensure cleanup on app exit
        QObject::connect(QCoreApplication::instance(), &QCoreApplication::aboutToQuit,
                         s_instance, []() {
                         delete s_instance; s_instance = nullptr;
                         });
    }
    return s_instance;
}

MainWindowState *MainWindowState::create(QQmlEngine *qmlEngine, QJSEngine *jsEngine) {
    Q_UNUSED(jsEngine)

    QMutexLocker locker(&s_mutex);

    if(!s_instance) {
        s_instance = new MainWindowState();
    } else if (s_cpp_created) {
        qmlEngine->setObjectOwnership(s_instance, QQmlEngine::CppOwnership);
    }

    return s_instance;

}
