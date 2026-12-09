#include "backend.h"
#include <QCoreApplication>
#include <QFile>
#include <QLoggingCategory>
#include <QProcess>
#include <QStandardPaths>
#include "mainwindowstate.h"
#include "cvehicle.h"
#include "modulecomm.h"
#include "settingsmanager.h"
#include "cyouturn.h"
#include "ctrack.h"

Q_LOGGING_CATEGORY (backend_log, "backend.qtagopengps")

Backend *Backend::s_instance = nullptr;
QMutex Backend::s_mutex;
bool Backend::s_cpp_created = false;

Backend::Backend(QObject *parent)
    : QObject{parent}{
    m_pn = new CNMEA(this);

    m_track = new CTrack(this);
    m_yt = new CYouTurn(this);

    //connect signals through to yt, although this is kind of redundant
    //since qml can access Backend.yt.slot directly
    connect(this, &Backend::manualUTurn, qobject_cast<CYouTurn *>(m_yt), &CYouTurn::manualUTurn);
    connect(this, &Backend::lateral, qobject_cast<CYouTurn *>(m_yt), &CYouTurn::lateral);
    connect(this, &Backend::swapAutoYouTurnDirection, qobject_cast<CYouTurn *>(m_yt), &CYouTurn::swapAutoYouTurnDirection);
    connect(this, &Backend::resetCreatedYouTurn, qobject_cast<CYouTurn *>(m_yt), &CYouTurn::ResetCreatedYouTurn);
    connect(this, &Backend::toggleYouSkip, qobject_cast<CYouTurn *>(m_yt), &CYouTurn::toggleYouSkip);

    //TODO when CTrack is its own singleton, move this to CTrack's constructor
    connect(this, &Backend::contourLock, &(qobject_cast<CTrack *>(m_track)->contour), &CContour::setLockToLine);

    connect(qobject_cast<CTrack *>(m_track), &CTrack::resetCreatedYouTurn, qobject_cast<CYouTurn *>(m_yt), &CYouTurn::ResetCreatedYouTurn, Qt::QueuedConnection);
}

Backend *Backend::instance() {
    QMutexLocker locker(&s_mutex);
    if (!s_instance) {
        s_instance = new Backend();
        qDebug(backend_log) << "Backend singleton created by C++ code.";
        s_cpp_created = true;
        // ensure cleanup on app exit
        QObject::connect(QCoreApplication::instance(), &QCoreApplication::aboutToQuit,
                         s_instance, []() {
                             delete s_instance; s_instance = nullptr;
                         });
    }
    return s_instance;
}

Backend *Backend::create(QQmlEngine *qmlEngine, QJSEngine *jsEngine) {
    Q_UNUSED(jsEngine)

    QMutexLocker locker(&s_mutex);

    if(!s_instance) {
        s_instance = new Backend();
        qDebug(backend_log) << "Backend singleton created by QML engine.";
    } else if (s_cpp_created) {
        qmlEngine->setObjectOwnership(s_instance, QQmlEngine::CppOwnership);
    }

    return s_instance;
}
// ===== USER DATA MANAGEMENT IMPLEMENTATIONS =====
// note: not currently used in QML
/*
void Backend::setDistanceUser(const QString& value) {
    bool ok;
    double distance = value.toDouble(&ok);
    if (ok) {
        set_distanceUser(distance);
    }
}

void Backend::setWorkedAreaTotalUser(const QString& value) {
    bool ok;
    double area = value.toDouble(&ok);
    if (ok) {
        set_workedAreaTotalUser(area);
    }
}
*/

void Backend::toggleHeadlandOn() {
    //This can all be done in Javascript. Should it be there or here?

    //toggle the property
    MainWindowState::instance()->set_isHeadlandOn(! MainWindowState::instance()->isHeadlandOn());


    if (CVehicle::instance()->isHydLiftOn() && !MainWindowState::instance()->isHeadlandOn())
        CVehicle::instance()->setIsHydLiftOn(false);

    if (!MainWindowState::instance()->isHeadlandOn())
    {
        //shut off the hyd lift pgn
        ModuleComm::instance()->setHydLiftPGN(0);
    }
}

void Backend::toggleHydLift() {
    if (MainWindowState::instance()->isHeadlandOn())
    {
        CVehicle::instance()->setIsHydLiftOn(!CVehicle::instance()->isHydLiftOn());
        if (CVehicle::instance()->isHydLiftOn())
        {
        }
        else
        {
            ModuleComm::instance()->setHydLiftPGN(0);
        }
    }
    else
    {
        ModuleComm::instance()->setHydLiftPGN(0);
        CVehicle::instance()->setIsHydLiftOn(false);
    }
}

void Backend::toggleContour() {
     MainWindowState::instance()->set_isContourBtnOn(
        ! MainWindowState::instance()->isContourBtnOn());

    if (MainWindowState::instance()->isContourBtnOn()) {
        m_guidanceLookAheadTime = 0.5;
    }else{
        m_guidanceLookAheadTime = SettingsManager::instance()->as_guidanceLookAheadTime();
    }
}

void Backend::toggleLogNMEA()
{
    m_isLogNMEA = !m_isLogNMEA;
}

bool Backend::canShutdownDevice() const
{
#if defined(Q_OS_ANDROID)
    return QFile::exists(QStringLiteral("/system/bin/su"))
        || QFile::exists(QStringLiteral("/system/xbin/su"))
        || !QStandardPaths::findExecutable("su").isEmpty()
        || QFile::exists(QStringLiteral("/system/bin/reboot"));
#elif defined(Q_OS_WIN)
    return !QStandardPaths::findExecutable("shutdown.exe").isEmpty();
#elif defined(Q_OS_MACOS)
    return !QStandardPaths::findExecutable("osascript").isEmpty();
#else
    return !QStandardPaths::findExecutable("systemctl").isEmpty()
        || !QStandardPaths::findExecutable("poweroff").isEmpty()
        || !QStandardPaths::findExecutable("shutdown").isEmpty();
#endif
}

bool Backend::shutdownDevice()
{
#if defined(Q_OS_ANDROID)
    // Android apps cannot power off through the public API; try root first
    // (su -c reboot -p) and fall back to a direct reboot binary.
    const QStringList suPaths = {"su",
                                 "/system/bin/su",
                                 "/system/xbin/su"};
    for (const QString &su : suPaths) {
        if (QProcess::startDetached(su, {"-c", "reboot -p"}))
            return true;
    }
    return QProcess::startDetached("/system/bin/reboot", {"-p"});
#elif defined(Q_OS_WIN)
    return QProcess::startDetached("shutdown.exe", {"/s", "/t", "0"});
#elif defined(Q_OS_MACOS)
    return QProcess::startDetached("osascript",
                                   {"-e", "tell app \"System Events\" to shut down"});
#else
    // Linux / embedded: systemd first (with --no-ask-password so it fails fast
    // instead of blocking on an authentication agent), then classic tools.
    if (QProcess::startDetached("systemctl", {"poweroff", "--no-ask-password"}))
        return true;
    if (QProcess::startDetached("poweroff", {}))
        return true;
    return QProcess::startDetached("shutdown", {"-h", "now"});
#endif
}
