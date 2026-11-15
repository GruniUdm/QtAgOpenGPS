#include <QtGlobal>
#include "cvehicle.h"
#include <QOpenGLContext>
#include <QOpenGLFunctions>
#include <QRgb>
#include <QQmlEngine>
#include <QJSEngine>
#include <QStandardPaths>
#include <QDir>
#include <QCoreApplication>
#include "classes/settingsmanager.h"
#include "cboundary.h"
#include "qmlutil.h"
#include "ctool.h"
#include "glm.h"
#include "glutils.h"
#include "cnmea.h"
#include "cabline.h"
#include "cabcurve.h"
#include "ccontour.h"
#include "ctrack.h"
#include "modulecomm.h"
#include "vehicleproperties.h"
#include "boundaryinterface.h"
#include <QLoggingCategory>

Q_LOGGING_CATEGORY (cvehicle, "cvehicle.qtagopengps")

// SomcoSoftware approach: Qt manages the singleton automatically

CVehicle* CVehicle::s_instance = nullptr;
QMutex CVehicle::s_mutex;
bool CVehicle::s_cpp_created = false;

CVehicle* CVehicle::instance()
{
    QMutexLocker locker(&s_mutex);
    if (!s_instance) {
        s_instance = new CVehicle();
        qDebug(cvehicle) << "Singleton created by C++ code.";
        s_cpp_created = true;
        // ensure cleanup on app exit
        QObject::connect(QCoreApplication::instance(), &QCoreApplication::aboutToQuit,
                         s_instance, []() {
                             delete s_instance; s_instance = nullptr;
                         });
    }
    return s_instance;
}

CVehicle *CVehicle::create(QQmlEngine *qmlEngine, QJSEngine *jsEngine) {
    Q_UNUSED(jsEngine)

    QMutexLocker locker(&s_mutex);

    if(!s_instance) {
        s_instance = new CVehicle();
        qDebug(cvehicle) << "Singleton created by QML engine.";
    } else if (s_cpp_created) {
        qmlEngine->setObjectOwnership(s_instance, QQmlEngine::CppOwnership);
    }

    return s_instance;
}

CVehicle::CVehicle(QObject* parent)
    : QObject(parent)
{
    // Initialize Qt 6.8 Q_OBJECT_BINDABLE_PROPERTY members
    m_isHydLiftOn = false;
    m_hydLiftDown = false;
    m_isChangingDirection = false;
    m_isReverse = false;
    m_leftTramState = 0;
    m_rightTramState = 0;
    m_vehicleList = QList<QVariant>{};

    // Create scene graph properties object
    m_vehicleProperties = new VehicleProperties(this);

    // Bind vehicle properties to SettingsManager
    auto *settings = SettingsManager::instance();

    m_vehicleProperties->bindable_type().setBinding(
        settings->bindablevehicle_vehicleType().makeBinding()
    );
    m_vehicleProperties->bindable_wheelBase().setBinding([settings]() {
        return static_cast<float>(settings->vehicle_wheelbase());
    });
    m_vehicleProperties->bindable_trackWidth().setBinding([settings]() {
        return static_cast<float>(settings->vehicle_trackWidth());
    });
    m_vehicleProperties->bindable_drawbarLength().setBinding([settings]() {
        if (settings->tool_isToolFront())
            return 0.0f;
        if (settings->tool_isToolRearFixed())
            return 0.0f;
        return static_cast<float>(settings->vehicle_hitchLength());
    });
    m_vehicleProperties->bindable_threePtLength().setBinding([settings]() {
        if (settings->tool_isToolFront())
            return 0.0f;
        if (settings->tool_isToolRearFixed())
            return static_cast<float>(settings->vehicle_hitchLength());
        return 0.0f;
    });
    m_vehicleProperties->bindable_frontHitchLength().setBinding([settings]() {
        if (settings->tool_isToolFront())
            return static_cast<float>(settings->vehicle_hitchLength());
        else
            return 0.0f;
    });
    m_vehicleProperties->bindable_antennaOffset().setBinding([settings]() {
        return static_cast<float>(settings->vehicle_antennaOffset());
    });
    m_vehicleProperties->bindable_antennaForward().setBinding([settings]() {
        return static_cast<float>(settings->vehicle_antennaPivot());
    });
    m_vehicleProperties->bindable_svennArrow().setBinding(
        settings->bindabledisplay_isSvennArrowOn().makeBinding()
    );
    m_vehicleProperties->bindable_isVehicleImage().setBinding(
        settings->bindabledisplay_isVehicleImage().makeBinding()
    );
    m_vehicleProperties->bindable_steerAngle().setBinding(
        ModuleComm::instance()->bindable_actualSteerAngleDegrees().makeBinding()
        );

    m_vehicleProperties->bindable_markBoundary().setBinding([]() {
        float markBoundary = 0;

        if (BoundaryInterface::instance()->isBndBeingMade()) {
            markBoundary = BoundaryInterface::instance()->createBndOffset();

            if (!BoundaryInterface::instance()->isDrawRightSide()) {
                markBoundary = -markBoundary;
            }

        }
        return markBoundary;
    });

}


QRect find_bounding_box(int viewport_height, QVector3D p1, QVector3D p2, QVector3D p3, QVector3D p4) {
    float x_min = glm::FLOAT_MAX;
    float x_max = glm::FLOAT_MIN;
    float y_min = glm::FLOAT_MAX;
    float y_max = glm::FLOAT_MIN;

    if(p1.x() < x_min) x_min = p1.x();
    if(p1.x() > x_max) x_max = p1.x();
    if(p1.y() < y_min) y_min = p1.y();
    if(p1.y() > y_max) y_max = p1.y();

    if(p2.x() < x_min) x_min = p2.x();
    if(p2.x() > x_max) x_max = p2.x();
    if(p2.y() < y_min) y_min = p2.y();
    if(p2.y() > y_max) y_max = p2.y();

    if(p3.x() < x_min) x_min = p3.x();
    if(p3.x() > x_max) x_max = p3.x();
    if(p3.y() < y_min) y_min = p3.y();
    if(p3.y() > y_max) y_max = p3.y();

    if(p4.x() < x_min) x_min = p4.x();
    if(p4.x() > x_max) x_max = p4.x();
    if(p4.y() < y_min) y_min = p4.y();
    if(p4.y() > y_max) y_max = p4.y();

    return QRect(x_min, viewport_height - y_max, x_max-x_min, y_max-y_min);
}

void CVehicle::loadSettings()
{
    vehicleType = SettingsManager::instance()->vehicle_vehicleType();

    isPivotBehindAntenna = SettingsManager::instance()->vehicle_isPivotBehindAntenna();
    isSteerAxleAhead = SettingsManager::instance()->vehicle_isSteerAxleAhead();

    antennaHeight = SettingsManager::instance()->vehicle_antennaHeight();
    antennaPivot = SettingsManager::instance()->vehicle_antennaPivot();
    antennaOffset = SettingsManager::instance()->vehicle_antennaOffset();

    trackWidth = SettingsManager::instance()->vehicle_trackWidth();
    wheelbase = SettingsManager::instance()->vehicle_wheelbase();

    maxAngularVelocity = SettingsManager::instance()->vehicle_maxAngularVelocity();
    maxSteerAngle = SettingsManager::instance()->vehicle_maxSteerAngle();
    slowSpeedCutoff = SettingsManager::instance()->vehicle_slowSpeedCutoff();
    panicStopSpeed = SettingsManager::instance()->vehicle_panicStopSpeed();

    //hydLiftLookAheadTime = SettingsManager::instance()->vehicle_hydraulicLiftLookAhead();

    goalPointLookAhead = SettingsManager::instance()->vehicle_goalPointLookAhead();
    goalPointLookAheadHold = SettingsManager::instance()->vehicle_goalPointLookAheadHold();
    goalPointLookAheadMult = SettingsManager::instance()->vehicle_goalPointLookAheadMult();
    goalPointAcquireFactor = SettingsManager::instance()->vehicle_goalPointAcquireFactor();

    stanleyDistanceErrorGain = SettingsManager::instance()->vehicle_stanleyDistanceErrorGain();
    stanleyHeadingErrorGain = SettingsManager::instance()->vehicle_stanleyHeadingErrorGain();
    stanleyIntegralGainAB = SettingsManager::instance()->vehicle_stanleyIntegralGainAB();
    stanleyIntegralDistanceAwayTriggerAB = SettingsManager::instance()->vehicle_stanleyIntegralDistanceAwayTriggerAB();
    purePursuitIntegralGain = SettingsManager::instance()->vehicle_purePursuitIntegralGainAB();

    //how far from line before it becomes Hold
    modeXTE = SettingsManager::instance()->as_modeXTE();

    //how long before hold is activated
    modeTime = SettingsManager::instance()->as_modeTime();

    functionSpeedLimit = SettingsManager::instance()->as_functionSpeedLimit();
    maxSteerSpeed = SettingsManager::instance()->as_maxSteerSpeed();
    minSteerSpeed = SettingsManager::instance()->as_minSteerSpeed();

    uturnCompensation = SettingsManager::instance()->as_uTurnCompensation();
}

void CVehicle::saveSettings()
{
    // Save all vehicle settings to SettingsManager (mirror of loadSettings)
    SettingsManager::instance()->setVehicle_vehicleType(vehicleType);

    SettingsManager::instance()->setVehicle_isPivotBehindAntenna(isPivotBehindAntenna);
    SettingsManager::instance()->setVehicle_isSteerAxleAhead(isSteerAxleAhead);

    SettingsManager::instance()->setVehicle_antennaHeight(antennaHeight);
    SettingsManager::instance()->setVehicle_antennaPivot(antennaPivot);
    SettingsManager::instance()->setVehicle_antennaOffset(antennaOffset);

    SettingsManager::instance()->setVehicle_trackWidth(trackWidth);
    SettingsManager::instance()->setVehicle_wheelbase(wheelbase);

    SettingsManager::instance()->setVehicle_maxAngularVelocity(maxAngularVelocity);
    SettingsManager::instance()->setVehicle_maxSteerAngle(maxSteerAngle);
    SettingsManager::instance()->setVehicle_slowSpeedCutoff(slowSpeedCutoff);
    SettingsManager::instance()->setVehicle_panicStopSpeed(panicStopSpeed);

    //SettingsManager::instance()->setVehicle_hydraulicLiftLookAhead(hydLiftLookAheadTime);

    // ⚡ PHASE 6.0.20 FIX 3: Do NOT overwrite Pure Pursuit settings
    // These are already updated by QML → SettingsManager directly
    // Writing member variables (loaded at startup) would overwrite QML changes
    // REMOVED: setVehicle_goalPointLookAhead(goalPointLookAhead);
    // REMOVED: setVehicle_goalPointLookAheadHold(goalPointLookAheadHold);
    // REMOVED: setVehicle_goalPointLookAheadMult(goalPointLookAheadMult);

    SettingsManager::instance()->setVehicle_stanleyDistanceErrorGain(stanleyDistanceErrorGain);
    SettingsManager::instance()->setVehicle_stanleyHeadingErrorGain(stanleyHeadingErrorGain);
    SettingsManager::instance()->setVehicle_stanleyIntegralGainAB(stanleyIntegralGainAB);
    SettingsManager::instance()->setVehicle_stanleyIntegralDistanceAwayTriggerAB(stanleyIntegralDistanceAwayTriggerAB);
    // ⚡ PHASE 6.0.20 FIX 3: Do NOT overwrite purePursuitIntegralGainAB
    // REMOVED: setVehicle_purePursuitIntegralGainAB(purePursuitIntegralGain);

    SettingsManager::instance()->setAs_maxSteerSpeed(maxSteerSpeed);
    SettingsManager::instance()->setAs_minSteerSpeed(minSteerSpeed);
    SettingsManager::instance()->setAs_uTurnCompensation(uturnCompensation);

    // Qt6 Pure Architecture: All setters auto-sync to INI immediately via macros
}


//called from various Classes, always needs current speed
double CVehicle::UpdateGoalPointDistance()
{
    ensureSettingsLoaded();  // Qt 6.8 MIGRATION: Lazy load settings

    // ⚡ PHASE 6.0.20 FIX 1: Load directly from SettingsManager for real-time updates
    // Member variables are not updated when QML changes settings → read fresh values
    double goalPointLookAhead = SettingsManager::instance()->vehicle_goalPointLookAhead();
    double goalPointLookAheadHold = SettingsManager::instance()->vehicle_goalPointLookAheadHold();
    double goalPointLookAheadMult = SettingsManager::instance()->vehicle_goalPointLookAheadMult();
    double modeXTE = SettingsManager::instance()->as_modeXTE();
    double modeTime = SettingsManager::instance()->as_modeTime();

    double xTE = fabs(m_modeActualXTE);

    // Match original C# (CVehicle.cs:105-139): smooth hold/acquire interpolation
    double goalPointDistance = m_avgSpeed * 0.05 * goalPointLookAheadMult;

    double lookAheadHold = goalPointLookAheadHold;
    double lookAheadAcquire = goalPointLookAheadHold * goalPointAcquireFactor;

    if (xTE <= 0.1)
    {
        goalPointDistance *= lookAheadHold;
        goalPointDistance += lookAheadHold;
    }
    else if (xTE > 0.1 && xTE < 0.4)
    {
        xTE -= 0.1;

        lookAheadHold = (1 - (xTE / 0.3)) * (lookAheadHold - lookAheadAcquire);
        lookAheadHold += lookAheadAcquire;

        goalPointDistance *= lookAheadHold;
        goalPointDistance += lookAheadHold;
    }
    else
    {
        goalPointDistance *= lookAheadAcquire;
        goalPointDistance += lookAheadAcquire;
    }

    if (goalPointDistance < 2) goalPointDistance = 2;
    goalDistance = goalPointDistance;

    return goalPointDistance;


}

void CVehicle::AverageTheSpeed(double newSpeed) {
    // Phase 6.0.34: Fixed formula to match C# original (CNMEA.cs:50)
    // C#: mf.avgSpeed = (mf.avgSpeed * 0.75) + (speed * 0.25);
    // BEFORE (WRONG): avgSpeed = newSpeed * 0.75 + avgSpeed * 0.25;  // Inverted weights!
    m_avgSpeed = m_avgSpeed * 0.75 + newSpeed * 0.25;  // ✅ CORRECTED: 75% old + 25% new
}

// ===== Qt 6.8 QProperty Migration =====
// Qt 6.8 FIX: External implementations for Qt 6.8 QObject + QML_ELEMENT compatibility
void CVehicle::setIsHydLiftOn(bool value) {
    m_isHydLiftOn = value;
}

void CVehicle::setHydLiftDown(bool value) {
    m_hydLiftDown = value;
}

void CVehicle::setIsChangingDirection(bool value) {
    m_isChangingDirection = value;
}

void CVehicle::setIsReverse(bool value) {
    m_isReverse = value;
}

void CVehicle::setLeftTramState(int value) {
    m_leftTramState = value;
}

void CVehicle::setRightTramState(int value) {
    m_rightTramState = value;
}

void CVehicle::setVehicleList(const QList<QVariant>& value) {
    m_vehicleList = value;
}

void CVehicle::setIsInFreeDriveMode(bool new_mode) {
    m_isInFreeDriveMode = new_mode;
}

void CVehicle::setDriveFreeSteerAngle(double new_angle) {
    m_driveFreeSteerAngle = new_angle;
}

// ===== Qt 6.8 Rectangle Pattern Getters =====
bool CVehicle::isHydLiftOn() const {
    return m_isHydLiftOn;
}

bool CVehicle::hydLiftDown() const {
    return m_hydLiftDown;
}

bool CVehicle::isChangingDirection() const {
    return m_isChangingDirection;
}

bool CVehicle::isReverse() const {
    return m_isReverse;
}

int CVehicle::leftTramState() const {
    return m_leftTramState;
}

int CVehicle::rightTramState() const {
    return m_rightTramState;
}

bool CVehicle::isInFreeDriveMode() const {
    return m_isInFreeDriveMode;
}

double CVehicle::driveFreeSteerAngle() const {
    return m_driveFreeSteerAngle;
}

QList<QVariant> CVehicle::vehicleList() const {
    return m_vehicleList;
}

// ===== Qt 6.8 Rectangle Pattern Bindables =====
QBindable<bool> CVehicle::bindableIsHydLiftOn() {
    return QBindable<bool>(&m_isHydLiftOn);
}

QBindable<bool> CVehicle::bindableHydLiftDown() {
    return QBindable<bool>(&m_hydLiftDown);
}

QBindable<bool> CVehicle::bindableIsChangingDirection() {
    return QBindable<bool>(&m_isChangingDirection);
}

QBindable<bool> CVehicle::bindableIsReverse() {
    return QBindable<bool>(&m_isReverse);
}

QBindable<int> CVehicle::bindableLeftTramState() {
    return QBindable<int>(&m_leftTramState);
}

QBindable<int> CVehicle::bindableRightTramState() {
    return QBindable<int>(&m_rightTramState);
}

QBindable<QList<QVariant>> CVehicle::bindableVehicleList() {
    return QBindable<QList<QVariant>>(&m_vehicleList);
}

QBindable<bool> CVehicle::bindableIsInFreeDriveMode() {
    return QBindable<bool>(&m_isInFreeDriveMode);
}

QBindable<double> CVehicle::bindableDriveFreeSteerAngle() {
    return QBindable<double>(&m_driveFreeSteerAngle);
}

// ===== Thread-Safe Vehicle Management (Phase 1 Architecture) =====
// CVehicle emits signals that are connected to FormGPS slots thread-safely
// Q_INVOKABLE wrappers in .h emit signals for QML access

// Removed QML_SINGLETON factory function - using qmlRegisterSingletonInstance instead
