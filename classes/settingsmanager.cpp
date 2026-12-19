#include "settingsmanager.h"
#include "backend/fieldstore.h"
#include <QCoreApplication>
#include <QMutexLocker>
#include <QDebug>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QStandardPaths>
#include <QDir>
#include <QDataStream>
#include <QIODevice>
#include <QTimer>
#include <QLoggingCategory>

Q_LOGGING_CATEGORY (settingsmanager, "settingsmanager.qtagopengps")

SettingsManager* SettingsManager::s_instance = nullptr;
QMutex SettingsManager::s_mutex;
bool SettingsManager::s_cpp_created = false;

SettingsManager::SettingsManager(QObject *parent) : QObject(parent), m_disableAutoSave(false)
{
    // Initialize QSettings with INI file in Documents directory.
    // QTAOG_SETTINGS_DIR allows tests/portable runs to redirect storage.
    QString settingsDir = qEnvironmentVariable("QTAOG_SETTINGS_DIR");
    if (settingsDir.isEmpty()) {
        QString documentsPath = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
        settingsDir = documentsPath + "/QtAgOpenGPS";
    }
    QDir().mkpath(settingsDir); // Create directory if necessary
    m_qsettings = new QSettings(settingsDir + "/QtAgOpenGPS.ini", QSettings::IniFormat);

    qDebug() << "SettingsManager Phase 6.0.19: Qt6 Pure Architecture";
    qDebug() << "Qt6 Q_OBJECT_BINDABLE_PROPERTY with automatic QSettings persistence";
    qDebug() << "385 properties with direct API compliant Phase 6.0.17";
    qDebug() << "INI file:" << m_qsettings->fileName();

    // Initialize debounce timers for JSON saves
    initDebounceTimers();

    // CRITICAL: Load all property values from QSettings with proper defaults
    initializeFromSettings();

    // Re-open the vehicle profile that was active before the app exited.
    // Settings changes are persisted immediately to the INI, but the active
    // profile pointer itself must also be restored and its profile applied.
    restoreActiveVehicleProfile();

    qDebug() << "SettingsManager: Qt6 Pure initialization complete";
}

SettingsManager::~SettingsManager()
{
    if (m_qsettings) {
        // Phase 0.6: setters only schedule a debounced sync; flush pending
        // INI changes here (QSettings dtor would sync too, be explicit)
        m_qsettings->sync();
        delete m_qsettings;
    }
}

SettingsManager* SettingsManager::instance()
{
    QMutexLocker locker(&s_mutex);
    if (!s_instance) {
        s_instance = new SettingsManager();
        qDebug(settingsmanager) << "Singleton created by C++ code.";
        s_cpp_created = true;
        // ensure cleanup on app exit
        QObject::connect(QCoreApplication::instance(), &QCoreApplication::aboutToQuit,
                         s_instance, []() {
                             delete s_instance; s_instance = nullptr;
                         });
    }
    return s_instance;
}

SettingsManager *SettingsManager::create(QQmlEngine *qmlEngine, QJSEngine *jsEngine) {
    Q_UNUSED(jsEngine)

    QMutexLocker locker(&s_mutex);

    if(!s_instance) {
        s_instance = new SettingsManager();
        qDebug(settingsmanager) << "Singleton created by QML engine.";
    } else if (s_cpp_created) {
        qmlEngine->setObjectOwnership(s_instance, QQmlEngine::CppOwnership);
    }

    return s_instance;
}


// ===== JSON PROFILE SYSTEM (Vehicle/Field profiles) =====

QJsonObject SettingsManager::toJson()
{
    QMutexLocker locker(&m_accessMutex);
    return toJsonUnsafe(false);  // Full backup export, including global settings
}

QJsonObject SettingsManager::toJsonUnsafe(bool profileOnly)
{
    // Export QSettings keys to JSON. With profileOnly=true only vehicle/implement
    // settings are exported, so global/environment settings never leak into
    // vehicle, field or backup profile files.
    QVariant b;
    QStringList keys = m_qsettings->allKeys();
    QString type;
    QString json_value;
    QJsonObject blah;

    for (const auto &key : std::as_const(keys)) {
        if (profileOnly && !isProfileKey(key))
            continue;
        b = m_qsettings->value(key);
        type = b.typeName();

        if (type == "QStringList" || type == "QVariantList" || type == "QJSValue") {
            // Convert list to "@List:value1,value2,value3" format
            QVariantList list = b.toList();
            json_value = "@List:";
            for(int i=0; i < list.length(); i++){
                json_value += list[i].toString();
                if (i < list.length() -1)
                    json_value += ",";
            }
            blah[key] = json_value;
        } else if (type == "QPoint") {
            // Convert QPoint to "@Variant(...)" format
            QByteArray raw_value;
            QDataStream ds(&raw_value, QIODevice::WriteOnly);
            ds << b;
            json_value = QLatin1String("@Variant(");
            json_value += QString::fromLatin1(raw_value.constData(), raw_value.size());
            json_value += ")";
            blah[key] = json_value;
        } else {
            // Direct conversion for basic types (QString, int, double, bool)
            blah[key] = QJsonValue::fromVariant(b);
        }
    }

    return blah;
}

bool SettingsManager::saveJson(QString filename)
{
    qDebug() << "saveJson: Starting for" << filename;

    // Generate JSON with thread-safe scope (conforming to THREADING_PLAN pattern)
    QJsonObject jsonData;
    {
        qDebug() << "saveJson: Acquiring mutex for toJson()";
        QMutexLocker locker(&m_accessMutex);  // Limited scope like setValue()
        qDebug() << "saveJson: Mutex acquired, calling toJson()";
        jsonData = toJsonUnsafe(true);  // Profile files contain only vehicle/implement settings
        qDebug() << "saveJson: toJson() completed, releasing mutex";
    }  // Mutex unlocked here before file I/O
    qDebug() << "saveJson: Mutex released, starting file operations";

    // File I/O operations OUTSIDE mutex scope (no thread conflict)
    // Phase 0.5: atomic write so a crash mid-save cannot corrupt the profile
    QSaveFile savefile(filename);
    qDebug() << "saveJson: Attempting to open file" << filename;
    if (!savefile.open(QIODevice::WriteOnly)) {
        qWarning() << "SettingsManager: Could not save json settings file" << filename;
        return false;
    }
    qDebug() << "saveJson: File opened successfully, writing JSON";

    savefile.write(QJsonDocument(jsonData).toJson());
    if (!savefile.commit()) {
        qWarning() << "SettingsManager: Could not commit json settings file" << filename;
        return false;
    }
    qDebug() << "saveJson: File committed, operation completed successfully";
    return true;
}

bool SettingsManager::loadJson(QString filename)
{
    QFile loadfile(filename);
    if (!loadfile.open(QIODevice::ReadOnly)) {
        qWarning() << "SettingsManager: Could not load json settings file" << filename;
        return false;
    }
    return loadJsonString(QString::fromUtf8(loadfile.readAll()));
}

QString SettingsManager::toJsonString()
{
    QMutexLocker locker(&m_accessMutex);
    return QString::fromUtf8(QJsonDocument(toJsonUnsafe(false)).toJson(QJsonDocument::Compact));
}

QString SettingsManager::toProfileJsonString()
{
    QMutexLocker locker(&m_accessMutex);
    return QString::fromUtf8(QJsonDocument(toJsonUnsafe(true)).toJson(QJsonDocument::Compact));
}

bool SettingsManager::loadJsonString(const QString &json)
{
    // CRITICAL: Disable auto-save during loading to prevent vehicleName corruption
    m_disableAutoSave = true;

    QJsonDocument loaded = QJsonDocument::fromJson(json.toUtf8());
    QJsonObject j = loaded.object();
    QString new_value;
    QVariant v;

    // Process settings updates with limited mutex scope (conforming to THREADING_PLAN pattern)
    {
        QMutexLocker locker(&m_accessMutex);  // Limited scope for settings updates only

        for (const auto &key : j.keys()) {
            // Profile files may have been written by older versions that
            // dumped every QSettings key. Ignore global/environment keys so
            // loading a vehicle (or field) never overwrites them.
            if (!isProfileKey(key))
                continue;

            new_value = j[key].toString();
            if (new_value.startsWith("@Variant(")) {
                // Handle "@Variant(...)" format for complex types like QPoint
                QString payload = new_value.mid(9);
                payload.chop(1); // Remove closing )
                QByteArray raw_value = payload.toLatin1();
                QDataStream ds(&raw_value, QIODevice::ReadOnly);
                ds >> v;
                m_qsettings->setValue(key, v);
            } else if (new_value.startsWith("@List:")) {
                // Handle "@List:value1,value2,value3" format. Keep values as
                // strings: lists include non-numeric entries (key hotkeys).
                QString payload = new_value.mid(6);
                QVariantList varList;
                if (!payload.isEmpty()) {
                    const QStringList parts = payload.split(',');
                    for (const QString &item : parts)
                        varList.append(item.trimmed());
                }
                m_qsettings->setValue(key, varList);
            } else {
                // Direct assignment for basic types
                v = j[key].toVariant();
                m_qsettings->setValue(key, v);
            }
        }

        m_qsettings->sync(); // Force write to disk
    }  // Mutex unlocked here

    // CRITICAL: Synchronize Qt6 properties with QSettings values (without defaults)
    syncPropertiesFromQSettings();

    // Re-enable auto-save after loading is complete
    m_disableAutoSave = false;

    return true;
}

void SettingsManager::setActiveStoreFieldProfile(int fieldId)
{
    m_activeStoreFieldId = fieldId;
    m_activeFieldProfilePath.clear();
    if (fieldId > 0) {
        FieldRecord rec;
        if (FieldStore::instance()->fieldById(fieldId, rec) && !rec.settingsJson.isEmpty())
            loadJsonString(stripFieldProfileKeys(rec.settingsJson));
    }
}

QString SettingsManager::stripFieldProfileKeys(const QString &json)
{
    QJsonObject j = QJsonDocument::fromJson(json.toUtf8()).object();
    for (const QString &key : j.keys()) {
        if (!isProfileKey(key) ||
            key == QLatin1String("gps/simLatitude") ||
            key == QLatin1String("gps/simLongitude") ||
            key == QLatin1String("menu/isSimulatorOn"))
            j.remove(key);
    }
    return QString::fromUtf8(QJsonDocument(j).toJson(QJsonDocument::Compact));
}

int SettingsManager::activeStoreFieldProfile() const
{
    return m_activeStoreFieldId;
}

void SettingsManager::clearActiveStoreFieldProfile()
{
    m_activeStoreFieldId = -1;
}

// ===== ACTIVE VEHICLE PROFILE SYSTEM =====

void SettingsManager::setActiveVehicleProfile(const QString& profilePath)
{
    // Step 1: Save current profile if one is active
    QString currentProfile;
    {
        QMutexLocker locker(&m_accessMutex);
        currentProfile = m_activeVehicleProfilePath;
    }

    if (!currentProfile.isEmpty() && currentProfile != profilePath) {
        qDebug() << "SettingsManager: Saving current vehicle profile before switch:" << currentProfile;
        saveJson(currentProfile);
    }

    // Step 2: Set new profile path and remember it across restarts
    {
        QMutexLocker locker(&m_accessMutex);
        m_activeVehicleProfilePath = profilePath;
        if (profilePath.isEmpty())
            m_qsettings->remove(QStringLiteral("profile/activeVehicle"));
        else
            m_qsettings->setValue(QStringLiteral("profile/activeVehicle"), profilePath);
        scheduleIniSync();
        qDebug() << "SettingsManager: Active vehicle profile set to:" << profilePath;
    }

    // Step 3: Load new profile if it exists
    if (!profilePath.isEmpty()) {
        QFile profileFile(profilePath);
        if (profileFile.exists()) {
            qDebug() << "SettingsManager: Loading new vehicle profile:" << profilePath;
            loadJson(profilePath);

            // The profile file name is the vehicle identity shown in the
            // picker. Older builds could store another profile's name inside
            // the file; normalise it so selecting a file activates that file.
            const QString profileName = QFileInfo(profilePath).fileName();
            if (!profileName.isEmpty() && vehicle_vehicleName() != profileName) {
                qDebug() << "SettingsManager: Fixing vehicleName to match profile file:" << profileName;
                setVehicle_vehicleName(profileName);
            }
        } else {
            qDebug() << "SettingsManager: New vehicle profile file doesn't exist, will be created:" << profilePath;
        }
    }
}

void SettingsManager::saveVehicleProfileAs(const QString &profilePath, const QString &vehicleName)
{
    // Stop a pending debounce from storing these settings into the old profile.
    if (m_vehicleDebounceTimer)
        m_vehicleDebounceTimer->stop();

    {
        QMutexLocker locker(&m_accessMutex);
        m_activeVehicleProfilePath = profilePath;
        if (profilePath.isEmpty())
            m_qsettings->remove(QStringLiteral("profile/activeVehicle"));
        else
            m_qsettings->setValue(QStringLiteral("profile/activeVehicle"), profilePath);
        scheduleIniSync();
        qDebug() << "SettingsManager: Saving new active vehicle profile as:" << profilePath;
    }

    if (!vehicleName.isEmpty() && vehicle_vehicleName() != vehicleName)
        setVehicle_vehicleName(vehicleName);
}

QString SettingsManager::getActiveVehicleProfile() const
{
    QMutexLocker locker(&m_accessMutex);
    return m_activeVehicleProfilePath;
}

void SettingsManager::clearActiveVehicleProfile()
{
    QMutexLocker locker(&m_accessMutex);
    m_activeVehicleProfilePath.clear();
    m_qsettings->remove(QStringLiteral("profile/activeVehicle"));
    scheduleIniSync();
}

void SettingsManager::restoreActiveVehicleProfile()
{
    const QString profilePath = m_qsettings->value(QStringLiteral("profile/activeVehicle")).toString();
    if (profilePath.isEmpty())
        return;

    if (!QFile::exists(profilePath)) {
        qWarning() << "SettingsManager: Active vehicle profile no longer exists:" << profilePath;
        m_qsettings->remove(QStringLiteral("profile/activeVehicle"));
        return;
    }

    {
        QMutexLocker locker(&m_accessMutex);
        m_activeVehicleProfilePath = profilePath;
    }
    qDebug() << "SettingsManager: Restoring active vehicle profile:" << profilePath;
    loadJson(profilePath);

    const QString profileName = QFileInfo(profilePath).fileName();
    if (!profileName.isEmpty() && vehicle_vehicleName() != profileName)
        setVehicle_vehicleName(profileName);
}

void SettingsManager::setActiveFieldProfile(const QString& profilePath)
{
    // Step 1: Save current profile if one is active
    QString currentProfile;
    {
        QMutexLocker locker(&m_accessMutex);
        currentProfile = m_activeFieldProfilePath;
    }

    if (!currentProfile.isEmpty() && currentProfile != profilePath) {
        qDebug() << "SettingsManager: Saving current field profile before switch:" << currentProfile;
        saveJson(currentProfile);
    }

    // Step 2: Set new profile path
    {
        QMutexLocker locker(&m_accessMutex);
        m_activeFieldProfilePath = profilePath;
        qDebug() << "SettingsManager: Active field profile set to:" << profilePath;
    }

    // Step 3: Load new profile if it exists
    if (!profilePath.isEmpty()) {
        QFile profileFile(profilePath);
        if (profileFile.exists()) {
            qDebug() << "SettingsManager: Loading new field profile:" << profilePath;
            loadJson(profilePath);
        } else {
            qDebug() << "SettingsManager: New field profile file doesn't exist, will be created:" << profilePath;
        }
    }
}

QString SettingsManager::getActiveFieldProfile() const
{
    QMutexLocker locker(&m_accessMutex);
    return m_activeFieldProfilePath;
}

void SettingsManager::clearActiveFieldProfile()
{
    QMutexLocker locker(&m_accessMutex);
    m_activeFieldProfilePath.clear();
    qDebug() << "SettingsManager: Active field profile cleared";
}

void SettingsManager::initDebounceTimers()
{
    // Create debounce timers for vehicle and field profiles
    m_vehicleDebounceTimer = new QTimer(this);
    m_vehicleDebounceTimer->setSingleShot(true);
    m_vehicleDebounceTimer->setInterval(500); // 500ms debounce
    connect(m_vehicleDebounceTimer, &QTimer::timeout, this, [this]() {
        QString profilePath = getActiveVehicleProfile();
        if (!profilePath.isEmpty()) {
            m_qsettings->sync();
            saveJson(profilePath);
            qDebug() << "SettingsManager: Debounced auto-save to vehicle profile completed:" << profilePath;
        }
    });

    m_fieldDebounceTimer = new QTimer(this);
    m_fieldDebounceTimer->setSingleShot(true);
    m_fieldDebounceTimer->setInterval(500); // 500ms debounce
    connect(m_fieldDebounceTimer, &QTimer::timeout, this, [this]() {
        // Phase 1: GeoPackage-backed field profile takes precedence over file
        if (m_activeStoreFieldId > 0) {
            m_qsettings->sync();
            FieldStore::instance()->setFieldSettingsJson(m_activeStoreFieldId,
                                                         stripFieldProfileKeys(toProfileJsonString()));
            return;
        }
        QString profilePath = getActiveFieldProfile();
        if (!profilePath.isEmpty()) {
            m_qsettings->sync();
            saveJson(profilePath);
            qDebug() << "SettingsManager: Debounced auto-save to field profile completed:" << profilePath;
        }
    });

    // Phase 0.6: coalesce INI writes instead of sync() in every setter
    m_iniSyncTimer = new QTimer(this);
    m_iniSyncTimer->setSingleShot(true);
    m_iniSyncTimer->setInterval(2000);
    connect(m_iniSyncTimer, &QTimer::timeout, this, [this]() {
        m_qsettings->sync();
    });
}

void SettingsManager::scheduleIniSync()
{
    m_iniSyncTimer->start(); // Restart timer, cancels previous
}

void SettingsManager::saveToActiveProfile()
{
    // Skip auto-save if disabled (during profile loading)
    if (m_disableAutoSave) {
        qDebug() << "🚫 CRITICAL: Auto-save disabled, skipping saveToActiveProfile() - active profile:" << m_activeVehicleProfilePath;
        return;
    }

    // Debounced auto-save to JSON when profiles are active (called from setters)
    if (!m_activeVehicleProfilePath.isEmpty()) {
        qDebug() << "SettingsManager: Debouncing auto-save to vehicle profile:" << m_activeVehicleProfilePath;
        m_vehicleDebounceTimer->start(); // Restart timer, cancels previous
    }

    if (!m_activeFieldProfilePath.isEmpty() || m_activeStoreFieldId > 0) {
        qDebug() << "SettingsManager: Debouncing auto-save to field profile:" << m_activeFieldProfilePath;
        m_fieldDebounceTimer->start(); // Restart timer, cancels previous
    }
}

// LEGACY API AND INTERNAL METHODS REMOVED - Phase 6.0.19 Qt6 Pure Architecture
// setValue(), getValue(), value(), valueIntVec(), setValueIntVec() removed
// sync(), addKey(), saveToQSettings(), getFromQSettings() removed
// toJsonUnsafe(), convertQmlKeyToIniPath() removed
// JSON functionality removed - not part of Qt6 Pure Architecture
//
// Qt6 Pure Architecture: All functionality handled directly by SETTINGS_PROPERTY macros
// Use direct property API: settings->property_name instead of getValue("property_name")
// Use direct setters: settings->setProperty_name(value) instead of setValue("property_name", value)
// Automatic QSettings persistence in every setter via macros

// Synchronize ALL Qt6 properties with current QSettings values (for JSON loading)
void SettingsManager::syncPropertiesFromQSettings()
{
    QMutexLocker locker(&m_accessMutex);

    qDebug() << "SettingsManager: Starting full sync of all properties from QSettings for"
             << m_qsettings->allKeys().size() << "keys";

    // initializeFromSettings() reads every generated property from QSettings
    // (falling back to its configured default when a key is absent). Setting
    // the bindable values directly updates all QML/C++ bindings without
    // triggering per-property setters and without re-saving the profile.
    initializeFromSettings();

    // Group signals are still needed by legacy loadSettings() listeners.
    emit menuGroupChanged();
    emit featureGroupChanged();
    emit abGroupChanged();
    emit ardMacGroupChanged();
    emit ardSteerGroupChanged();
    emit asGroupChanged();
    emit bndGroupChanged();
    emit brandGroupChanged();
    emit camGroupChanged();
    emit colorGroupChanged();
    emit displayGroupChanged();
    emit fGroupChanged();
    emit gpsGroupChanged();
    emit headlandGroupChanged();
    emit imuGroupChanged();
    emit jobMenuGroupChanged();
    emit keyGroupChanged();
    emit sectionGroupChanged();
    emit seedGroupChanged();
    emit soundGroupChanged();
    emit toolGroupChanged();
    emit tramGroupChanged();
    emit vehicleGroupChanged();
    emit windowGroupChanged();
    emit youturnGroupChanged();
    emit coverageGroupChanged();
    emit arduinoGroupChanged();
    emit ntripGroupChanged();
    emit ethernetGroupChanged();
    emit gnssGroupChanged();
    emit serialGroupChanged();
    emit portGroupChanged();
    emit bluetoothGroupChanged();
    emit simGroupChanged();
    emit udpGroupChanged();
    emit nmeaGroupChanged();
    emit relayGroupChanged();
    emit agioGroupChanged();
    emit rateGroupChanged();
    emit serverImportGroupChanged();
    emit yieldGroupChanged();
    emit ploughGroupChanged();
    emit canGroupChanged();
    emit transportGroupChanged();

    qDebug() << "SettingsManager: syncPropertiesFromQSettings() completed";
}

// Include all 385 property implementations (generated by Python script)
#include "settingsmanager_implementations.cpp"

// Include QSettings initialization method (generated by Python script)
#include "settingsmanager_initialize.cpp"

// NOTE: MOC handling is automatic via CMake/qmake - no manual include needed
