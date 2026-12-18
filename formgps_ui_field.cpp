// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
//
// GUI to backend field interface
#include "formgps.h"
#include "backend/fieldstore.h"
#include "qmlutil.h"
#include "classes/settingsmanager.h"
#include "classes/ctram.h"
#include "backend/traminterface.h"
#include <QUrl>
#include <QTimer>
#include <QtConcurrent/QtConcurrentRun>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonValue>
#include <QDir>
#include <QSet>
#include <QFile>
#include <QSaveFile>
#include <QTextStream>
#include <QStandardPaths>
#include <QtMath>

#include <iostream>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>
#include <iomanip>

#include "cboundarylist.h"
#include "fieldinterface.h"
#include "siminterface.h"
#include "backend.h"
#include "backendaccess.h"

void FormGPS::field_update_list() {
    // Phase 0.1: serve the cached list instantly; only rescan (off the GUI
    // thread) when something invalidated it. Previously every call walked
    // all field dirs and fully parsed each first boundary polygon.
    {
        QMutexLocker locker(&fieldListCacheMutex);
        if (!fieldListDirty) {
            FieldInterface::instance()->set_field_list(cachedFieldList);
            return;
        }
        if (fieldListScanRunning)
            return; // in-flight scan will publish a fresh list
        fieldListDirty = false;
        fieldListScanRunning = true;
    }

#ifdef __ANDROID__
    QString directoryName = androidDirectory + QCoreApplication::applicationName() + "/Fields";
#else
    QString directoryName = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)
                            + "/" + QCoreApplication::applicationName() + "/Fields";
#endif

    QtConcurrent::run([this, directoryName]() {
        QList<QVariant> fieldList;
        int index = 0;
        QSet<QString> storeNames;

        // Phase 1: the GeoPackage is the primary source (one indexed query)
        const QList<FieldSummary> sums = FieldStore::instance()->fieldSummaries();
        for (const FieldSummary &s : sums) {
            QMap<QString, QVariant> field;
            field["name"] = s.name;
            field["latitude"] = s.latitude;
            field["longitude"] = s.longitude;
            field["hasBoundary"] = s.hasBoundary;
            field["boundaryArea"] = s.area;
            field["index"] = index++;
            fieldList.append(field);
            storeNames.insert(s.name);
        }

        // Legacy fallback: txt fields not yet imported. Once the one-way
        // import has completed the recursive walk is skipped entirely, so
        // opening the field list does not touch the filesystem on every
        // invalidation. While the walk is needed, publish the GeoPackage
        // fields immediately instead of making the user wait for it.
        const bool legacyDone =
            FieldStore::instance()->meta(QStringLiteral("legacy_import_done")) == QLatin1String("1");
        if (!legacyDone) {
            QMetaObject::invokeMethod(this, [fieldList]() {
                FieldInterface::instance()->set_field_list(fieldList);
            }, Qt::QueuedConnection);

            QDirIterator it(directoryName, QStringList() << "Field.txt", QDir::Files, QDirIterator::Subdirectories);
            while (it.hasNext()) {
                QMap<QString, QVariant> field = FileFieldInfo(it.next(), false);
                if (field.contains("latitude") && !storeNames.contains(field["name"].toString())) {
                    field["index"] = index++;
                    fieldList.append(field);
                }
            }
        }

        QMetaObject::invokeMethod(this, [this, fieldList]() {
            bool rescan;
            {
                QMutexLocker locker(&fieldListCacheMutex);
                cachedFieldList = fieldList;
                fieldListScanRunning = false;
                rescan = fieldListDirty; // changed while we were scanning
            }
            FieldInterface::instance()->set_field_list(fieldList);
            if (rescan) field_update_list();
        }, Qt::QueuedConnection);
    });
}

void FormGPS::invalidateFieldListCache()
{
    QMutexLocker locker(&fieldListCacheMutex);
    fieldListDirty = true;
}

void FormGPS::toggleTramDisplay()
{
    // Controls.Designer.cs btnTramDisplayMode_Click(): cycle
    // Off -> All -> Lines -> Outer, or just Off <-> Lines when there is no
    // boundary tram.  The scene-graph tram properties are refreshed on the
    // next GPS fix, so trigger an update right away.
    if (tram.tramList.count() > 0 && tram.tramBndOuterArr.count() == 0)
    {
        if (tram.displayMode != 0) tram.displayMode = 0;
        else tram.displayMode = 2;
    }
    else
    {
        tram.displayMode++;
        if (tram.displayMode > 3) tram.displayMode = 0;
    }
    TramInterface::instance()->set_displayMode(tram.displayMode);

    // The original clears both overrides whenever the tram is switched off
    // (GUI.Designer.cs:221-222, Controls.Designer.cs:1833-1834), otherwise a
    // stale override would keep forcing the lamps on a disabled tram.
    if (tram.displayMode == 0)
    {
        tram.setIsLeftManualOn(false);
        tram.setIsRightManualOn(false);
        emit tramManualChanged();
    }

    TramInterface::instance()->updateTramProperties(tram);
    emit tramDisplayChanged();
}

void FormGPS::field_close() {
    qDebug() << "field_close";

    // Get current field name and set active field profile for saving
    QString currentField = SettingsManager::instance()->f_currentDir();
    if (!currentField.isEmpty() && currentField != "Default" && m_storeFieldId <= 0) {
        QString jsonFilename;
#ifdef __ANDROID__
        jsonFilename = androidDirectory + QCoreApplication::applicationName() + "/Fields/" + currentField + "_settings.json";
#else
        jsonFilename = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)
                      + "/" + QCoreApplication::applicationName() + "/Fields/" + currentField + "_settings.json";
#endif

        // Set active field profile so FileSaveEverythingBeforeClosingField() saves to field JSON
        SettingsManager::instance()->setActiveFieldProfile(jsonFilename);
        qDebug() << "field_close: Set active field profile for saving:" << jsonFilename;
    }

    FileSaveEverythingBeforeClosingField(false);  // Don't save vehicle when closing field

    // Clear field profile after saving
    SettingsManager::instance()->clearActiveFieldProfile();
    SettingsManager::instance()->clearActiveStoreFieldProfile();
    qDebug() << "field_close: Cleared field profile after saving";
}

void FormGPS::field_open(QString field_name) {
    qDebug() << "field_open";

    // Phase 6.0.4: PropertyWrapper completely removed - using Qt 6.8 Q_PROPERTY native architecture

    qDebug() << "✅ field_open: AOGInterface ready, proceeding with field operations";
    if (m_fieldOpening) return;

    FileSaveEverythingBeforeClosingField(false);  // Don't save vehicle when opening field

    FieldStore *store = FieldStore::instance();
    const int storeId = store->fieldIdByName(field_name);
    if (storeId > 0) {
        store->ensureDefaultJob(storeId);
        const int jobId = store->lastJob(storeId);
        startStoreFieldOpenAsync(storeId, -1, jobId, [this, jobId, field_name](bool ok) {
            if (ok) {
                if (jobId > 0) storeResumeJob(jobId);
                return;
            }
            TimedMessageBox(8000, tr("Saved field does not exist."),
                            QString(tr("Cannot find the requested saved field.")) + " " + field_name);
            SettingsManager::instance()->setF_currentDir("Default");
        });
        return;
    }

    if (! FileOpenField(field_name)) {
        TimedMessageBox(8000, tr("Saved field does not exist."), QString(tr("Cannot find the requested saved field.")) + " " +
                                                                field_name);

        SettingsManager::instance()->setF_currentDir("Default");
    } else {
        // Field opened successfully. GeoPackage fields load their settings
        // profile inside fileOpenFieldFromStore; legacy fields use the file.
        if (m_storeFieldId <= 0)
            field_load_json(field_name);
    }
}

void FormGPS::field_new(QString field_name) {
    CNMEA &pn = *Backend::instance()->pn();

    FileSaveEverythingBeforeClosingField(false);  // Don't save vehicle to avoid async deadlock

    currentFieldDirectory = field_name.trimmed();
    SettingsManager::instance()->setF_currentDir(currentFieldDirectory);
    JobNew();
    lock.lockForWrite();

    // Phase 6.3.1: Use PropertyWrapper for safe property access
    pn.setLatStart(pn.latitude);
    // Phase 6.3.1: Use PropertyWrapper for safe property access
    pn.setLonStart(pn.longitude);
    // Phase 6.3.1: Use PropertyWrapper for safe QObject access
    pn.SetLocalMetersPerDegree();

    if (!newFieldOriginOk()) {
        lock.unlock();
        abortNewField();
        return;
    }

    storeCreateField();   // Phase 1: new field lives in the GeoPackage
    if (m_storeFieldId <= 0) {   // legacy fallback only if the store is unavailable
        FileCreateField();
        FileCreateSections();
        FileCreateRecPath();
        FileCreateContour();
        FileCreateElevation();
        FileCreateBoundary();
    }
    fileSaveFlagsNow();
    FileSaveTram();
    lock.unlock();
    invalidateFieldListCache();
}

void FormGPS::field_new_from(QString existing, QString field_name, int flags) {
    BACKEND_TRACK(track);
    CContour &ct = track.contour;

    qDebug() << "field_new_from - REFACTORED: save first, then create with single lock";

    // STEP 1: Save current field WITHOUT any lock (cleaner approach)
    qDebug() << "Saving current field before creating new one";
    FileSaveEverythingBeforeClosingField(false);  // Don't save vehicle to avoid async operations
    qDebug() << "Current field saved, proceeding to create new field";

    // STEP 2: Load existing field BEFORE acquiring lock (FileOpenField has its own locks)
    qDebug() << "Before FileOpenField(" << existing << ")";
    if (! FileOpenField(existing,flags)) { //load whatever is requested from existing field
        TimedMessageBox(8000, tr("Existing field cannot be found"), QString(tr("Cannot find the existing saved field.")) + " " +
                                                                existing);
    }
    qDebug() << "After FileOpenField, acquiring lock for field creation operations";
    if (!newFieldOriginOk()) {
        abortNewField();
        return;
    }

    // STEP 3: Create new field with lock
    lock.lockForWrite();
    qDebug() << "Lock acquired, changing to new name:" << field_name;

    //change to new name
    currentFieldDirectory = field_name;
    qDebug() << "Before SettingsManager setValue";
    SettingsManager::instance()->setF_currentDir(currentFieldDirectory);
    qDebug() << "After SettingsManager setValue";

    storeCreateField();   // Phase 1: new field lives in the GeoPackage
    if (m_storeFieldId <= 0) {   // legacy fallback only if the store is unavailable
        FileCreateField();
        FileCreateSections();
        FileCreateElevation();
        FileSaveABLines();
        FileSaveCurveLines();
    }
    fileSaveFlagsNow();

    {
        QMutexLocker locker(&saveBuffersMutex);
        contourSaveList.clear();
        contourSaveList.append(ct.ptList);
    }
    FileSaveContour();

    FileSaveRecPath();
    FileSaveTram();

    //some how we have to write the existing patches to the disk.
    //FileSaveSections only write pending triangles

    {
        QMutexLocker locker(&saveBuffersMutex);
        for (QSharedPointer<PatchTriangleList> &l : tool.triStrip[0].patchList) {
            PatchChunk chunk;
            chunk.triangles = l;
            chunk.colorIndex = -2;
            tool.patchSaveList.append(chunk);
        }
    }
    FileSaveSections();
    lock.unlock();
    invalidateFieldListCache();
    qDebug() << "field_new_from completed successfully";
}

bool parseDouble(const std::string& input, double& output) {
    std::string cleaned = input;

    // Replace comma with dot for decimal point compatibility
    std::replace(cleaned.begin(), cleaned.end(), ',', '.');

    std::istringstream iss(cleaned);
    iss.imbue(std::locale::classic()); // Ensures '.' is the decimal point

    iss >> output;

    // Check for parsing success and no extra characters
    return !iss.fail() && iss.eof();
}

void FormGPS::FindLatLon(QString filename)
{
    qDebug() << "Finding average Lat/Lon from KML file:" << filename;
    latK = lonK = 0;   // a failed parse must not reuse the previous field's centre

    QFile file(filename);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        qWarning() << "Error opening file:" << file.errorString();
        return;
    }

    QTextStream stream(&file);
    QString line;
    QString coordinates;

    while (!stream.atEnd()) {
        line = stream.readLine().trimmed();

        int startIndex = line.indexOf(QLatin1String("<coordinates>"));
        if (startIndex != -1) {
            // Found <coordinates> tag — extract content
            while (true) {
                int endIndex = line.indexOf(QLatin1String("</coordinates>"));
                if (endIndex == -1) {
                    // No closing tag in this line
                    if (startIndex == -1) {
                        coordinates += line;
                    } else {
                        coordinates += QStringView(line).mid(startIndex + 13); // Skip "<coordinates>"
                    }
                } else {
                    // Closing tag found
                    if (startIndex == -1) {
                        coordinates += QStringView(line).left(endIndex);
                    } else {
                        coordinates += QStringView(line).mid(startIndex + 13, endIndex - (startIndex + 13));
                    }
                    break;
                }

                if (stream.atEnd()) break;
                line = stream.readLine().trimmed();
                startIndex = -1; // reset for continuation lines
            }

            // Split coordinates by whitespace (spaces, tabs, newlines)
            QStringList coordList = coordinates.split(QRegularExpression(QStringLiteral("\\s+")),
                                                      Qt::SkipEmptyParts);

            if (coordList.size() <= 2) {
                qWarning() << "Error reading KML: Too few coordinate points.";
                file.close();
                return;
            }

            double totalLat = 0.0;
            double totalLon = 0.0;
            int validCount = 0;

            for (const QString& coord : std::as_const(coordList)) {
                if (coord.length() < 3) continue;

                int comma1 = coord.indexOf(QLatin1Char(','));
                int comma2 = coord.indexOf(QLatin1Char(','), comma1 + 1);

                if (comma1 == -1 || comma2 == -1) continue;

                QString lonStr = coord.left(comma1);
                QString latStr = coord.mid(comma1 + 1, comma2 - comma1 - 1);

                bool okLon = false, okLat = false;
                double lon = lonStr.toDouble(&okLon);
                double lat = latStr.toDouble(&okLat);

                if (okLon && okLat) {
                    totalLon += lon;
                    totalLat += lat;
                    ++validCount;
                }
            }

            if (validCount > 0) {
                lonK = totalLon / validCount;
                latK = totalLat / validCount;
                qDebug() << "Average Lat:" << latK << "Lon:" << lonK;
            } else {
                qWarning() << "No valid coordinates found in KML.";
            }

            break; // Process only the first <coordinates> block
        }
    }

    file.close();
}

void FormGPS::LoadKMLBoundary(QString filename) {
    CNMEA &pn = *Backend::instance()->pn();

    QFile file(filename);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        qWarning() << "Error opening file:" << file.errorString();
        return;
    }

    QTextStream stream(&file);
    QString line;
    QString coordinates;

    while (!stream.atEnd()) {
        line = stream.readLine().trimmed();

        int startIndex = line.indexOf(QLatin1String("<coordinates>"));
        if (startIndex != -1) {
            // Found opening tag
            while (true) {
                int endIndex = line.indexOf(QLatin1String("</coordinates>"));
                if (endIndex == -1) {
                    if (startIndex == -1) {
                        coordinates += line;
                    } else {
                        coordinates += QStringView(line).mid(startIndex + 13); // Skip "<coordinates>"
                    }
                } else {
                    if (startIndex == -1) {
                        coordinates += QStringView(line).left(endIndex);
                    } else {
                        coordinates += QStringView(line).mid(startIndex + 13, endIndex - (startIndex + 13));
                    }
                    break;
                }

                if (stream.atEnd()) break;
                line = stream.readLine().trimmed();
                startIndex = -1; // reset for subsequent lines
            }

            // Split coordinates by whitespace
            QStringList numberSets = coordinates.split(QRegularExpression(QStringLiteral("\\s+")),
                                                       Qt::SkipEmptyParts);

            if (numberSets.size() > 2) {
                double latK = 0.0, lonK = 0.0;
                CBoundaryList New;

                for (const QString& coord : std::as_const(numberSets)) {
                    if (coord.length() < 3) continue;

                    qDebug() << coord;

                    int comma1 = coord.indexOf(QLatin1Char(','));
                    int comma2 = coord.indexOf(QLatin1Char(','), comma1 + 1);

                    if (comma1 == -1 || comma2 == -1) continue;

                    QString lonStr = coord.left(comma1);
                    QString latStr = coord.mid(comma1 + 1, comma2 - comma1 - 1);

                    bool ok1 = false, ok2 = false;
                    double lonVal = lonStr.toDouble(&ok1);
                    double latVal = latStr.toDouble(&ok2);

                    if (!ok1 || !ok2) continue;

                    latK = latVal;
                    lonK = lonVal;

                    double easting = 0.0, northing = 0.0;
                    pn.ConvertWGS84ToLocal(latK, lonK, northing, easting);
                    Vec3 temp(easting, northing, 0);
                    New.fenceLine.append(temp);
                }

                // Build the boundary: clockwise for outer, counter-clockwise for inner
                New.CalculateFenceArea(bnd.bndList.count());
                New.FixFenceLine(bnd.bndList.count());
                bnd.bndList.append(New);

            } else {
                qWarning() << "Error reading KML: Too few coordinate points.";
                file.close();
                return;
            }

            break; // Process only the first <coordinates> block
        }
    }

    file.close();
}

void FormGPS::field_new_from_KML(QString field_name, QString file_name) {
    CNMEA &pn = *Backend::instance()->pn();

    qDebug() << field_name << " " << file_name;

    //assume the GUI will vet the name a little bit
    field_close();
    //lock.lockForWrite();
    FileSaveEverythingBeforeClosingField(false);  // Don't save vehicle when creating field from KML
    currentFieldDirectory = field_name.trimmed();
    SettingsManager::instance()->setF_currentDir(currentFieldDirectory);
    JobNew();
    // Convert QML file URL to local path using QUrl for robustness
    QUrl fileUrl(file_name);
    QString localPath = fileUrl.toLocalFile();
    if (localPath.isEmpty()) {
        // Fallback for manual parsing if QUrl fails
        file_name.remove("file:///");
        if (file_name.startsWith("/") && file_name.length() > 3 && file_name[2] == ':') {
            file_name.remove(0, 1);
        }
        localPath = file_name;
    }
    file_name = localPath;
    FindLatLon(file_name);

    // Phase 6.3.1: Use PropertyWrapper for safe property access
    pn.setLatStart(latK);
    // Phase 6.3.1: Use PropertyWrapper for safe property access
    pn.setLonStart(lonK);
    if (!newFieldOriginOk()) {
        abortNewField();
        return;
    }
    if (SimInterface::instance()->isRunning())
        {
            pn.latitude = pn.latStart();
            pn.longitude = pn.lonStart();

            SettingsManager::instance()->setGps_simLatitude(pn.latStart());
            SettingsManager::instance()->setGps_simLongitude(pn.lonStart());
            SimInterface::instance()->reset();
        }
    // Phase 6.3.1: Use PropertyWrapper for safe QObject access
    pn.SetLocalMetersPerDegree();


    storeCreateField();   // Phase 1: new field lives in the GeoPackage
    if (m_storeFieldId <= 0) {   // legacy fallback only if the store is unavailable
        FileCreateField();
        FileCreateSections();
        FileCreateRecPath();
        FileCreateContour();
        FileCreateElevation();
        FileSaveABLines();     // Create empty AB lines files
        FileSaveCurveLines();  // Create empty curve lines files
        FileCreateBoundary();
    }
    fileSaveFlagsNow();
    FileSaveTram();
    FileSaveHeadland();

    LoadKMLBoundary(file_name);
    if (m_storeFieldId > 0) storeSaveBoundary();   // persist the loaded boundary now
    invalidateFieldListCache();
    //lock.unlock();
}

void FormGPS::field_new_from_server(QString field_name, QString json_data) {
    CNMEA &pn = *Backend::instance()->pn();

    QJsonDocument doc = QJsonDocument::fromJson(json_data.toUtf8());
    if (!doc.isObject()) {
        qWarning() << "Invalid JSON data from server";
        return;
    }

    QJsonObject obj = doc.object();
    QJsonArray points = obj.value("points").toArray();
    if (points.isEmpty()) {
        qWarning() << "No points in server field data";
        return;
    }

    qDebug() << "Importing field from server:" << field_name << "points:" << points.size();

    field_close();
    FileSaveEverythingBeforeClosingField(false);
    currentFieldDirectory = field_name.trimmed();
    SettingsManager::instance()->setF_currentDir(currentFieldDirectory);
    JobNew();

    // Calculate center lat/lon from points
    double totalLat = 0, totalLon = 0;
    int validCount = 0;
    for (const QJsonValue &val : points) {
        QJsonArray pt = val.toArray();
        if (pt.size() >= 2) {
            totalLat += pt[0].toDouble();
            totalLon += pt[1].toDouble();
            validCount++;
        }
    }

    if (validCount == 0) {
        qWarning() << "No valid coordinates in server field data";
        abortNewField();
        return;
    }

    latK = totalLat / validCount;
    lonK = totalLon / validCount;

    pn.setLatStart(latK);
    pn.setLonStart(lonK);
    if (!newFieldOriginOk()) {
        abortNewField();
        return;
    }
    if (SimInterface::instance()->isRunning()) {
        pn.latitude = pn.latStart();
        pn.longitude = pn.lonStart();
        SettingsManager::instance()->setGps_simLatitude(pn.latStart());
        SettingsManager::instance()->setGps_simLongitude(pn.lonStart());
        SimInterface::instance()->reset();
    }
    pn.SetLocalMetersPerDegree();

    storeCreateField();   // Phase 1: new field lives in the GeoPackage
    if (m_storeFieldId <= 0) {   // legacy fallback only if the store is unavailable
        FileCreateField();
        FileCreateSections();
        FileCreateRecPath();
        FileCreateContour();
        FileCreateElevation();
        FileSaveABLines();
        FileSaveCurveLines();
        FileCreateBoundary();
    }
    fileSaveFlagsNow();
    FileSaveTram();
    FileSaveHeadland();

    LoadGeoJsonBoundary(points);
    if (m_storeFieldId > 0) storeSaveBoundary();   // persist the loaded boundary now
    invalidateFieldListCache();
}

void FormGPS::LoadGeoJsonBoundary(const QJsonArray &points) {
    CNMEA &pn = *Backend::instance()->pn();

    if (points.size() < 3) {
        qWarning() << "Too few points for boundary";
        return;
    }

    double firstLat = 0, firstLon = 0;
    double prevLat = 0, prevLon = 0;
    bool first = true;
    CBoundaryList New;

    for (const QJsonValue &val : points) {
        QJsonArray pt = val.toArray();
        if (pt.size() < 2) continue;

        double lat = pt[0].toDouble();
        double lon = pt[1].toDouble();

        // Reverse winding order if needed - server points might be [lat,lon]
        double easting = 0.0, northing = 0.0;
        pn.ConvertWGS84ToLocal(lat, lon, northing, easting);
        Vec3 temp(easting, northing, 0);
        New.fenceLine.append(temp);

        if (first) {
            firstLat = lat;
            firstLon = lon;
            first = false;
        }
        prevLat = lat;
        prevLon = lon;
    }

    // Close the polygon if not already closed
    if (New.fenceLine.size() > 2) {
        Vec3 firstPt = New.fenceLine.first();
        Vec3 lastPt = New.fenceLine.last();
        if (fabs(firstPt.easting - lastPt.easting) > 0.01 || fabs(firstPt.northing - lastPt.northing) > 0.01) {
            New.fenceLine.append(firstPt);
        }
    }

    New.CalculateFenceArea(bnd.bndList.count());
    New.FixFenceLine(bnd.bndList.count());
    bnd.bndList.append(New);

    qDebug() << "Loaded boundary with" << New.fenceLine.size() << "points, area:" << New.area;
}

void FormGPS::field_delete(QString field_name) {
#ifdef __ANDROID__
    QString directoryName = androidDirectory + QCoreApplication::applicationName() + "/Fields/" + field_name;
#else
    QString directoryName = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)
                            + "/" + QCoreApplication::applicationName() + "/Fields/" + field_name;
#endif

    QDir fieldDir(directoryName);
    bool hadTxt = fieldDir.exists();

    // Phase 1: remove from the GeoPackage (and the legacy folder if present)
    int sid = FieldStore::instance()->fieldIdByName(field_name);
    if (sid > 0) {
        FieldStore::instance()->rebuildGisViews(sid);   // drops the field's views
        FieldStore::instance()->deleteField(sid);
    }

    if (hadTxt) {
        if(!QFile::moveToTrash(directoryName)){
            fieldDir.removeRecursively();
        }
    } else if (sid <= 0) {
        TimedMessageBox(8000,tr("Cannot find saved field"),QString(tr("Cannot find saved field to delete.")) + " " + field_name);
        return;
    }
    invalidateFieldListCache();
    field_update_list();
}

void FormGPS::field_load_json(QString field_name) {
#ifdef __ANDROID__
    QString directoryName = androidDirectory + QCoreApplication::applicationName() + "/Fields";
#else
    QString directoryName = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)
                            + "/" + QCoreApplication::applicationName() + "/Fields";
#endif

    QString jsonFilename = directoryName + "/" + field_name + "_settings.json";

    // Check if JSON profile exists
    if (QFile::exists(jsonFilename)) {
        qDebug() << "Field load JSON starting:" << jsonFilename;
        SettingsManager::instance()->loadJson(jsonFilename);

        // Set as active field profile for auto-saving
        SettingsManager::instance()->setActiveFieldProfile(jsonFilename);
        qDebug() << "Field JSON loaded and set as active profile:" << jsonFilename;
    } else {
        qDebug() << "Field JSON profile not found, using traditional .txt system:" << jsonFilename;
    }
}

QString FormGPS::getFieldBoundaryJson(const QString &fieldName)
{
    // GeoPackage fields have no Boundary.txt: outer boundary straight from the store
    int sid = FieldStore::instance()->fieldIdByName(fieldName);
    if (sid > 0) {
        FieldRecord rec;
        if (!FieldStore::instance()->fieldById(sid, rec)) return "[]";
        const QList<BoundaryRec> bs = FieldStore::instance()->loadBoundaries(sid);
        if (bs.isEmpty() || bs[0].pts.isEmpty()) return "[]";
        const gpkg::GeoRef ref = gpkg::makeGeoRef(rec.originLat, rec.originLon);
        QStringList pts;
        pts.reserve(bs[0].pts.size());
        for (const StorePt &p : bs[0].pts) {
            QPointF w = gpkg::toWgs(ref, p.e, p.n);   // x = lon, y = lat
            pts.append(QString("[%1,%2]").arg(w.y(), 0, 'f', 7).arg(w.x(), 0, 'f', 7));
        }
        return "[" + pts.join(',') + "]";
    }

#ifdef __ANDROID__
    QString dir = androidDirectory + QCoreApplication::applicationName() + "/Fields/" + fieldName;
#else
    QString dir = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)
                  + "/" + QCoreApplication::applicationName() + "/Fields/" + fieldName;
#endif

    QDir fieldDir(dir);
    if (!fieldDir.exists()) return "[]";

    // Find Field.txt (case-insensitive)
    QDir d(dir);
    d.setNameFilters(QStringList() << "Field.txt");
    QString fieldTxt = dir + "/" + (d.count() > 0 ? d[0] : "Field.txt");
    QFile ff(fieldTxt);
    if (!ff.open(QIODevice::ReadOnly)) return "[]";
    QTextStream fr(&ff);
    fr.setLocale(QLocale::C);
    fr.readLine(); fr.readLine(); fr.readLine(); // date, $FieldDir, name
    fr.readLine(); fr.readLine();                // $Offsets, offset values
    fr.readLine(); fr.readLine();                // $Convergence, convergence value
    fr.readLine();                                // $StartFix
    QString startLine = fr.readLine();
    ff.close();
    int comma = startLine.indexOf(',');
    if (comma == -1) return "[]";
    double latStart = QStringView(startLine).left(comma).toDouble();
    double lonStart = QStringView(startLine).mid(comma + 1).toDouble();

    // Compute meters per degree latitude at this latitude
    double degToRad = 0.01745329251994329576923690766743;
    double mPerDegreeLat = 111132.92 - 559.82 * qCos(2.0 * latStart * degToRad)
                          + 1.175 * qCos(4.0 * latStart * degToRad)
                          - 0.0023 * qCos(6.0 * latStart * degToRad);

    // Find Boundary.txt (case-insensitive)
    d.setNameFilters(QStringList() << "Boundary.txt");
    QString boundaryTxt = dir + "/" + (d.count() > 0 ? d[0] : "Boundary.txt");
    QFile bf(boundaryTxt);
    if (!bf.open(QIODevice::ReadOnly)) return "[]";
    QTextStream br(&bf);
    br.setLocale(QLocale::C);
    br.readLine(); // $Boundary header
    if (br.atEnd()) { bf.close(); return "[]"; }

    // Parse first polygon
    QString line = br.readLine(); // isDriveThru
    if (line == "True" || line == "False") {
        if (br.atEnd()) { bf.close(); return "[]"; }
        line = br.readLine(); // point count (or isDriveThru if old format)
        if (line == "True" || line == "False") {
            if (br.atEnd()) { bf.close(); return "[]"; }
            line = br.readLine(); // point count
        }
    }
    int numPoints = line.toInt();
    if (numPoints <= 0) { bf.close(); return "[]"; }

    QString json = "[";
    bool first = true;
    for (int i = 0; i < numPoints && !br.atEnd(); i++) {
        line = br.readLine();
        int c1 = line.indexOf(',');
        int c2 = line.indexOf(',', c1 + 1);
        if (c1 == -1) continue;
        double easting = QStringView(line).left(c1).toDouble();
        double northing = QStringView(line).mid(c1 + 1, c2 - c1 - 1).toDouble();

        // Convert local UTM to WGS84 lat/lon
        double lat = (northing / mPerDegreeLat) + latStart;
        double mPerDegreeLon = 111412.84 * qCos(lat * degToRad)
                             - 93.5 * qCos(3.0 * lat * degToRad)
                             + 0.118 * qCos(5.0 * lat * degToRad);
        double lon = (easting / mPerDegreeLon) + lonStart;

        if (!first) json += ",";
        json += QString("[%1,%2]").arg(lat, 0, 'f', 7).arg(lon, 0, 'f', 7);
        first = false;
    }
    bf.close();
    json += "]";
    return json;
}

static QString fieldDirPath(const QString &fieldName, const QString &androidDir = QString())
{
#ifdef __ANDROID__
    return androidDir + QCoreApplication::applicationName() + "/Fields/" + fieldName;
#else
    Q_UNUSED(androidDir)
    return QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)
           + "/" + QCoreApplication::applicationName() + "/Fields/" + fieldName;
#endif
}

static QJsonObject readFieldTxt(const QString &dir)
{
    QJsonObject field;
    QDir d(dir);
    d.setNameFilters(QStringList() << "Field.txt");
    QString path = dir + "/" + (d.count() > 0 ? d[0] : "Field.txt");
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return field;
    QTextStream r(&f);
    r.setLocale(QLocale::C);
    field["date"] = r.readLine(); // date
    r.readLine(); // $FieldDir
    r.readLine(); // name
    r.readLine(); // $Offsets
    QString offsetLine = r.readLine();
    int comma = offsetLine.indexOf(',');
    if (comma != -1) {
        QJsonObject offs;
        offs["easting"] = QStringView(offsetLine).left(comma).toDouble();
        offs["northing"] = QStringView(offsetLine).mid(comma + 1).toDouble();
        field["offsets"] = offs;
    }
    r.readLine(); // Convergence
    field["convergence"] = r.readLine().toDouble();
    r.readLine(); // $StartFix
    QString fixLine = r.readLine();
    comma = fixLine.indexOf(',');
    if (comma != -1) {
        QJsonObject fix;
        fix["lat"] = QStringView(fixLine).left(comma).toDouble();
        fix["lon"] = QStringView(fixLine).mid(comma + 1).toDouble();
        field["startFix"] = fix;
    }
    // optional $ActiveTrackIndex
    if (!r.atEnd()) {
        r.readLine(); // $ActiveTrackIndex
        if (!r.atEnd())
            field["activeTrackIndex"] = r.readLine().toInt();
    }
    f.close();
    return field;
}

static QJsonObject readBoundary(const QString &dir, double latStart, double lonStart)
{
    Q_UNUSED(latStart)
    Q_UNUSED(lonStart)
    QJsonObject obj;
    QDir d(dir);
    d.setNameFilters(QStringList() << "Boundary.txt");
    QString path = dir + "/" + (d.count() > 0 ? d[0] : "Boundary.txt");
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return obj;
    QTextStream r(&f);
    r.setLocale(QLocale::C);
    r.readLine(); // $Boundary

    QJsonArray polygons;
    bool firstBlock = true;
    while (!r.atEnd()) {
        QString line = r.readLine().trimmed();
        if (line.isEmpty()) continue;

        bool isDriveThru = false;
        if (line == "True" || line == "False") {
            isDriveThru = (line == "True");
            if (r.atEnd()) break;
            line = r.readLine().trimmed();
        }
        int numPoints = line.toInt();
        if (numPoints <= 0) continue;

        QJsonArray pts;
        for (int i = 0; i < numPoints && !r.atEnd(); i++) {
            line = r.readLine();
            int c1 = line.indexOf(',');
            if (c1 == -1) continue;
            int c2 = line.indexOf(',', c1 + 1);
            double easting = QStringView(line).left(c1).toDouble();
            double northing = (c2 == -1)
                ? QStringView(line).mid(c1 + 1).toDouble()
                : QStringView(line).mid(c1 + 1, c2 - c1 - 1).toDouble();
            double height = (c2 == -1) ? 0.0 : line.mid(c2 + 1).toDouble();
            double lat, lon;
            Backend::instance()->pn()->ConvertLocalToWGS84(northing, easting, lat, lon);
            QJsonArray pt;
            pt.append(lat);
            pt.append(lon);
            pt.append(height);
            pts.append(pt);
        }
        if (pts.isEmpty()) continue;

        QJsonObject poly;
        poly["points"] = pts;
        poly["isDriveThru"] = isDriveThru;
        polygons.append(poly);

        if (firstBlock) {
            obj["isDriveThru"] = isDriveThru;
            firstBlock = false;
        }
    }
    f.close();

    if (!polygons.isEmpty())
        obj["polygons"] = polygons;
    return obj;
}

int FormGPS::getFieldBoundaryCount(const QString &fieldName)
{
    int sid = FieldStore::instance()->fieldIdByName(fieldName);
    if (sid > 0)
        return FieldStore::instance()->loadBoundaries(sid).size();

    QString dir = fieldDirPath(fieldName, androidDirectory);
    QDir d(dir);
    d.setNameFilters(QStringList() << "Boundary.txt");
    QString path = dir + "/" + (d.count() > 0 ? d[0] : "Boundary.txt");
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return 0;
    QTextStream r(&f);
    r.setLocale(QLocale::C);
    r.readLine(); // $Boundary

    int blocks = 0;
    while (!r.atEnd()) {
        QString line = r.readLine().trimmed();
        if (line.isEmpty()) continue;
        if (line == "True" || line == "False") {
            if (r.atEnd()) break;
            line = r.readLine().trimmed();
        }
        int numPoints = line.toInt();
        if (numPoints <= 0) continue;
        for (int i = 0; i < numPoints && !r.atEnd(); i++)
            r.readLine();
        blocks++;
    }
    f.close();
    return blocks;
}

static QJsonArray readFlags(const QString &dir)
{
    QJsonArray arr;
    QDir d(dir);
    d.setNameFilters(QStringList() << "Flags.txt");
    QString path = dir + "/" + (d.count() > 0 ? d[0] : "Flags.txt");
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return arr;
    QTextStream r(&f);
    r.setLocale(QLocale::C);
    r.readLine(); // $Flags
    if (r.atEnd()) { f.close(); return arr; }
    int count = r.readLine().toInt();
    for (int i = 0; i < count && !r.atEnd(); i++) {
        QString line = r.readLine();
        QStringList parts = line.split(',');
        if (parts.size() < 6) continue;
        QJsonObject flag;
        flag["lat"] = parts[0].toDouble();
        flag["lon"] = parts[1].toDouble();
        flag["easting"] = parts[2].toDouble();
        flag["northing"] = parts[3].toDouble();
        int idx = 4;
        if (parts.size() >= 8) {
            flag["heading"] = parts[idx++].toDouble();
            flag["color"] = parts[idx++].toInt();
            flag["id"] = parts[idx++].toInt();
            flag["notes"] = (idx < parts.size()) ? parts[idx] : "";
        } else {
            flag["heading"] = 0;
            flag["color"] = parts[idx++].toInt();
            flag["id"] = parts[idx++].toInt();
            flag["notes"] = "";
        }
        arr.append(flag);
    }
    f.close();
    return arr;
}

static QJsonArray readTracks(const QString &dir)
{
    QJsonArray arr;
    QDir d(dir);
    d.setNameFilters(QStringList() << "TrackLines.txt");
    QString path = dir + "/" + (d.count() > 0 ? d[0] : "TrackLines.txt");
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return arr;
    QTextStream r(&f);
    r.setLocale(QLocale::C);
    r.readLine(); // $TrackLines

    while (!r.atEnd()) {
        QJsonObject track;
        QString name = r.readLine();
        if (name.isEmpty() || name.startsWith('$')) continue;
        track["name"] = name;

        if (r.atEnd()) break;
        track["heading"] = r.readLine().toDouble();

        // ptA
        QString line = r.readLine();
        qDebug() << "readTracks ptA raw:" << line;
        int c1 = line.indexOf(',');
        if (c1 != -1) {
            QJsonObject pta;
            pta["easting"] = QStringView(line).left(c1).toDouble();
            int c2 = line.indexOf(',', c1 + 1);
            pta["northing"] = (c2 != -1) ? QStringView(line).mid(c1 + 1, c2 - c1 - 1).toDouble()
                                         : line.mid(c1 + 1).trimmed().toDouble();
            track["ptA"] = pta;
            qDebug() << "readTracks ptA easting:" << pta["easting"].toDouble() << "northing:" << pta["northing"].toDouble();
        }
        // ptB
        if (r.atEnd()) break;
        line = r.readLine();
        qDebug() << "readTracks ptB raw:" << line;
        c1 = line.indexOf(',');
        if (c1 != -1) {
            QJsonObject ptb;
            ptb["easting"] = QStringView(line).left(c1).toDouble();
            int c2 = line.indexOf(',', c1 + 1);
            ptb["northing"] = (c2 != -1) ? QStringView(line).mid(c1 + 1, c2 - c1 - 1).toDouble()
                                         : line.mid(c1 + 1).trimmed().toDouble();
            track["ptB"] = ptb;
            qDebug() << "readTracks ptB easting:" << ptb["easting"].toDouble() << "northing:" << ptb["northing"].toDouble();
        }

        if (r.atEnd()) break;
        track["nudgeDistance"] = r.readLine().toDouble();

        if (r.atEnd()) break;
        track["mode"] = r.readLine().toInt();

        if (r.atEnd()) break;
        line = r.readLine();
        track["isVisible"] = (line == "True");

        if (r.atEnd()) break;
        int numCurve = r.readLine().toInt();
        QJsonArray curvePts;
        for (int j = 0; j < numCurve && !r.atEnd(); j++) {
            line = r.readLine();
            c1 = line.indexOf(',');
            int c2 = line.indexOf(',', c1 + 1);
            if (c1 == -1) continue;
            double ce = QStringView(line).left(c1).toDouble();
            double cn = QStringView(line).mid(c1 + 1, c2 - c1 - 1).toDouble();
            double ch = line.mid(c2 + 1).toDouble();
            double lat, lon;
            Backend::instance()->pn()->ConvertLocalToWGS84(cn, ce, lat, lon);
            QJsonArray cp;
            cp.append(lat);
            cp.append(lon);
            cp.append(ch);
            curvePts.append(cp);
        }
        track["curvePts"] = curvePts;
        arr.append(track);
    }
    f.close();
    return arr;
}

static QJsonObject readSections(const QString &dir)
{
    QJsonObject obj;
    QDir d(dir);
    d.setNameFilters(QStringList() << "Sections.txt");
    QString path = dir + "/" + (d.count() > 0 ? d[0] : "Sections.txt");
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return obj;
    QTextStream r(&f);
    r.setLocale(QLocale::C);
    QJsonArray sectionsArray;
    while (!r.atEnd()) {
        QString line = r.readLine().trimmed();
        if (line.isEmpty()) continue;
        bool ok;
        int count = line.toInt(&ok);
        if (!ok || count <= 0 || count > 10000) continue;
        QJsonArray section;
        for (int j = 0; j < count && !r.atEnd(); j++) {
            line = r.readLine();
            int c1 = line.indexOf(',');
            int c2 = line.indexOf(',', c1 + 1);
            if (c1 == -1) continue;
            QJsonArray v;
            v.append(QStringView(line).left(c1).toDouble());
            v.append(QStringView(line).mid(c1 + 1, c2 - c1 - 1).toDouble());
            v.append(line.mid(c2 + 1).toDouble());
            section.append(v);
        }
        sectionsArray.append(section);
    }
    f.close();
    obj["sections"] = sectionsArray;
    return obj;
}

static QJsonObject readYieldData(const QString &dir)
{
    QJsonObject obj;
    QDir d(dir);
    d.setNameFilters(QStringList() << "YieldData.txt");
    QString path = dir + "/" + (d.count() > 0 ? d[0] : "YieldData.txt");
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return obj;
    QTextStream r(&f);
    r.setLocale(QLocale::C);

    QString header = r.readLine();
    if (header != "$YieldData") {
        f.close();
        return obj;
    }

    bool ok = false;
    int count = r.readLine().toInt(&ok);
    if (!ok || count <= 0) {
        f.close();
        return obj;
    }

    QJsonArray samples;
    for (int i = 0; i < count && !r.atEnd(); ++i) {
        QString line = r.readLine();
        const QStringList parts = line.split(',');
        if (parts.size() < 8) continue;

        const double yieldCenHa = parts[5].toDouble();
        const double patchAreaM2 = parts[6].toDouble();

        QJsonObject rec;
        rec["pulseCount"] = parts[0].toInt();
        rec["captureMs"] = parts[4].toLongLong();
        rec["periodMs"] = parts[1].toDouble();
        rec["lowTimeMs"] = parts[2].toDouble();
        rec["speedKph"] = parts[3].toDouble();
        rec["yieldCenHa"] = yieldCenHa;
        // the text format never stored mass; it is derived the same way the
        // live path does: yieldCenHa = massKg / areaM2 * 100
        rec["massKg"] = patchAreaM2 > 0.0 ? yieldCenHa * patchAreaM2 / 100.0 : 0.0;
        rec["areaM2"] = patchAreaM2;

        const int stripCount = parts[7].toInt();
        QJsonArray strips;
        for (int j = 0; j < stripCount && !r.atEnd(); ++j) {
            QString stripLine = r.readLine();
            const QStringList sp = stripLine.split(',');
            if (sp.size() < 11) continue;
            const double le = sp[4].toDouble(), ln = sp[5].toDouble();
            const double re = sp[7].toDouble(), rn = sp[8].toDouble();
            double llat, llon, rlat, rlon;
            Backend::instance()->pn()->ConvertLocalToWGS84(ln, le, llat, llon);
            Backend::instance()->pn()->ConvertLocalToWGS84(rn, re, rlat, rlon);

            QJsonObject strip;
            strip["type"] = sp[0].toInt();
            strip["index"] = sp[1].toInt();
            strip["startSection"] = sp[2].toInt();
            strip["endSection"] = sp[3].toInt();
            QJsonArray left;  left.append(llat);  left.append(llon);
            QJsonArray right; right.append(rlat); right.append(rlon);
            strip["left"] = left;
            strip["right"] = right;
            strips.append(strip);
        }
        rec["strips"] = strips;
        samples.append(rec);
    }
    f.close();

    if (!samples.isEmpty())
        obj["samples"] = samples;
    return obj;
}

static QJsonArray readContour(const QString &dir)
{
    QJsonArray arr;
    QDir d(dir);
    d.setNameFilters(QStringList() << "Contour.txt");
    QString path = dir + "/" + (d.count() > 0 ? d[0] : "Contour.txt");
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return arr;
    QTextStream r(&f);
    r.setLocale(QLocale::C);
    r.readLine(); // $Contour
    while (!r.atEnd()) {
        int numPts = r.readLine().toInt();
        if (numPts <= 0) continue;
        QJsonObject strip;
        QJsonArray pts;
        for (int j = 0; j < numPts && !r.atEnd(); j++) {
            QString line = r.readLine();
            int c1 = line.indexOf(',');
            int c2 = line.indexOf(',', c1 + 1);
            if (c1 == -1) continue;
            double ce = QStringView(line).left(c1).toDouble();
            double cn = QStringView(line).mid(c1 + 1, c2 - c1 - 1).toDouble();
            double ch = line.mid(c2 + 1).toDouble();
            double lat, lon;
            Backend::instance()->pn()->ConvertLocalToWGS84(cn, ce, lat, lon);
            QJsonArray pt;
            pt.append(lat);
            pt.append(lon);
            pt.append(ch);
            pts.append(pt);
        }
        strip["numPoints"] = numPts;
        strip["points"] = pts;
        arr.append(strip);
    }
    f.close();
    return arr;
}

static QJsonArray readHeadland(const QString &dir)
{
    QJsonArray arr;
    QDir d(dir);
    d.setNameFilters(QStringList() << "Headland.txt");
    QString path = dir + "/" + (d.count() > 0 ? d[0] : "Headland.txt");
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return arr;
    QTextStream r(&f);
    r.setLocale(QLocale::C);
    r.readLine(); // $Headland
    while (!r.atEnd()) {
        int numPts = r.readLine().toInt();
        if (numPts <= 0) continue;
        QJsonObject poly;
        QJsonArray pts;
        for (int j = 0; j < numPts && !r.atEnd(); j++) {
            QString line = r.readLine();
            int c1 = line.indexOf(',');
            int c2 = line.indexOf(',', c1 + 1);
            if (c1 == -1) continue;
            double ce = QStringView(line).left(c1).toDouble();
            double cn = QStringView(line).mid(c1 + 1, c2 - c1 - 1).toDouble();
            double ch = line.mid(c2 + 1).toDouble();
            double lat, lon;
            Backend::instance()->pn()->ConvertLocalToWGS84(cn, ce, lat, lon);
            QJsonArray pt;
            pt.append(lat);
            pt.append(lon);
            pt.append(ch);
            pts.append(pt);
        }
        poly["points"] = pts;
        arr.append(poly);
    }
    f.close();
    return arr;
}

static QJsonArray readHeadLines(const QString &dir)
{
    QJsonArray arr;
    QDir d(dir);
    d.setNameFilters(QStringList() << "HeadLines.txt");
    QString path = dir + "/" + (d.count() > 0 ? d[0] : "HeadLines.txt");
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return arr;
    QTextStream r(&f);
    r.setLocale(QLocale::C);
    r.readLine(); // $HeadLines
    while (!r.atEnd()) {
        QString name = r.readLine().trimmed();
        if (name.isEmpty() || name.startsWith('$')) continue;
        QJsonObject hl;
        hl["name"] = name;
        if (r.atEnd()) break;
        hl["moveDistance"] = r.readLine().toDouble();
        if (r.atEnd()) break;
        hl["mode"] = r.readLine().toInt();
        if (r.atEnd()) break;
        hl["aPoint"] = r.readLine().toInt();
        if (r.atEnd()) break;
        int numPts = r.readLine().toInt();
        QJsonArray pts;
        for (int j = 0; j < numPts && !r.atEnd(); j++) {
            QString line = r.readLine();
            int c1 = line.indexOf(',');
            int c2 = line.indexOf(',', c1 + 1);
            if (c1 == -1) continue;
            double ce = QStringView(line).left(c1).toDouble();
            double cn = QStringView(line).mid(c1 + 1, c2 - c1 - 1).toDouble();
            double ch = line.mid(c2 + 1).toDouble();
            double lat, lon;
            Backend::instance()->pn()->ConvertLocalToWGS84(cn, ce, lat, lon);
            QJsonArray pt;
            pt.append(lat);
            pt.append(lon);
            pt.append(ch);
            pts.append(pt);
        }
        hl["points"] = pts;
        arr.append(hl);
    }
    f.close();
    return arr;
}

static QJsonObject readTram(const QString &dir)
{
    QJsonObject obj;
    QDir d(dir);
    d.setNameFilters(QStringList() << "Tram.txt");
    QString path = dir + "/" + (d.count() > 0 ? d[0] : "Tram.txt");
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return obj;
    QTextStream r(&f);
    r.setLocale(QLocale::C);
    r.readLine(); // $Tram

    auto readVec2Arr = [](QTextStream &s, int count) {
        QJsonArray arr;
        for (int i = 0; i < count && !s.atEnd(); i++) {
            QString line = s.readLine();
            int c1 = line.indexOf(',');
            if (c1 == -1) continue;
            double ce = QStringView(line).left(c1).toDouble();
            double cn = line.mid(c1 + 1).toDouble();
            double lat, lon;
            Backend::instance()->pn()->ConvertLocalToWGS84(cn, ce, lat, lon);
            QJsonArray pt;
            pt.append(lat);
            pt.append(lon);
            arr.append(pt);
        }
        return arr;
    };

    if (r.atEnd()) { f.close(); return obj; }
    int outerCount = r.readLine().toInt();
    obj["outer"] = readVec2Arr(r, outerCount);

    if (r.atEnd()) { f.close(); return obj; }
    int innerCount = r.readLine().toInt();
    obj["inner"] = readVec2Arr(r, innerCount);

    if (!r.atEnd()) {
        int lineCount = r.readLine().toInt();
        QJsonArray lines;
        for (int i = 0; i < lineCount && !r.atEnd(); i++) {
            int ptCount = r.readLine().toInt();
            lines.append(readVec2Arr(r, ptCount));
        }
        obj["lines"] = lines;
    }
    f.close();
    return obj;
}

static QJsonObject readRecPath(const QString &dir, const QString &filename)
{
    QJsonObject obj;
    QDir d(dir);
    d.setNameFilters(QStringList() << filename);
    QString path = dir + "/" + (d.count() > 0 ? d[0] : filename);
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return obj;
    QTextStream r(&f);
    r.setLocale(QLocale::C);
    r.readLine(); // $RecPath
    if (r.atEnd()) { f.close(); return obj; }
    int numPts = r.readLine().toInt();
    QJsonArray pts;
    for (int i = 0; i < numPts && !r.atEnd(); i++) {
        QString line = r.readLine();
        QStringList parts = line.split(',');
        if (parts.size() < 5) continue;
        double ce = parts[0].toDouble();
        double cn = parts[1].toDouble();
        double heading = parts[2].toDouble();
        double speed = parts[3].toDouble();
        bool autoBtn = (parts[4] == "True" || parts[4] == "1");
        double lat, lon;
        Backend::instance()->pn()->ConvertLocalToWGS84(cn, ce, lat, lon);
        QJsonArray pt;
        pt.append(lat);
        pt.append(lon);
        pt.append(heading);
        pt.append(speed);
        pt.append(autoBtn);
        pts.append(pt);
    }
    f.close();
    obj["points"] = pts;
    return obj;
}

static QJsonObject readElevation(const QString &dir)
{
    QJsonObject obj;
    QDir d(dir);
    d.setNameFilters(QStringList() << "Elevation.txt");
    QString path = dir + "/" + (d.count() > 0 ? d[0] : "Elevation.txt");
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return obj;
    QTextStream r(&f);
    r.setLocale(QLocale::C);

    // Skip header lines
    r.readLine(); // date
    r.readLine(); // $FieldDir
    r.readLine(); // name
    r.readLine(); // $Offsets
    r.readLine(); // 0,0
    r.readLine(); // Convergence
    r.readLine(); // 0
    r.readLine(); // $StartFix
    r.readLine(); // lat,lon

    // Read column header
    QString headerLine = r.readLine();
    QStringList headers;
    // Parse: Latitude,Longitude,Elevation,Quality,Easting,Northing,Heading,Roll
    // But they're not comma-separated properly sometimes
    if (headerLine.contains(',')) {
        headers = headerLine.split(',');
        QJsonArray hdr;
        for (const auto &h : headers)
            hdr.append(h.trimmed());
        obj["header"] = hdr;
    }

    QJsonArray rows;
    while (!r.atEnd()) {
        QString line = r.readLine().trimmed();
        if (line.isEmpty()) continue;
        QStringList parts = line.split(',');
        if (parts.size() < 6) continue;
        QJsonArray row;
        row.append(parts[0].toDouble()); // lat
        row.append(parts[1].toDouble()); // lon
        row.append(parts[2].toDouble()); // elevation
        row.append(parts[3].toInt());    // quality
        row.append(parts[4].toDouble()); // easting
        row.append(parts[5].toDouble()); // northing
        row.append((parts.size() > 6) ? parts[6].toDouble() : 0); // heading
        row.append((parts.size() > 7) ? parts[7].toDouble() : 0); // roll
        rows.append(row);
    }
    f.close();
    obj["rows"] = rows;
    return obj;
}

QString FormGPS::getFieldFullJson(const QString &fieldName)
{
    // Phase 1 (3.6): export from the GeoPackage when the field lives there
    int sid = FieldStore::instance()->fieldIdByName(fieldName);
    if (sid > 0)
        return storeFieldFullJson(sid);

    QString dir = fieldDirPath(fieldName, androidDirectory);
    QDir fieldDir(dir);
    if (!fieldDir.exists()) return "{}";

    QJsonObject root;
    root["name"] = fieldName;

    // Field metadata
    QJsonObject field = readFieldTxt(dir);
    root["field"] = field;

    CNMEA *pn = Backend::instance()->pn();

    // Save current reference frame and switch to field's frame for coordinate conversions
    double savedLatStart = pn->latStart();
    double savedLonStart = pn->lonStart();

    double latStart = 0, lonStart = 0;
    if (field.contains("startFix")) {
        latStart = field["startFix"].toObject()["lat"].toDouble();
        lonStart = field["startFix"].toObject()["lon"].toDouble();
        pn->setLatStart(latStart);
        pn->setLonStart(lonStart);
        pn->SetLocalMetersPerDegree();
    }

    // Boundary
    QJsonObject boundary = readBoundary(dir, latStart, lonStart);
    if (!boundary.isEmpty())
        root["boundary"] = boundary;

    // Flags (no coordinate conversion needed)
    QJsonArray flags = readFlags(dir);
    if (!flags.isEmpty())
        root["flags"] = flags;

    // Tracks (curvePts need conversion)
    QJsonArray tracks = readTracks(dir);
    root["tracks"] = tracks;

    // Sections (no coordinate conversion needed - local coords)
    QJsonObject sections = readSections(dir);
    if (!sections.isEmpty())
        root["sections"] = sections;

    // Yield data (no coordinate conversion needed - local coords)
    QJsonObject yieldData = readYieldData(dir);
    if (!yieldData.isEmpty())
        root["yieldData"] = yieldData;

    // Contour
    QJsonArray contour = readContour(dir);
    if (!contour.isEmpty())
        root["contour"] = contour;

    // Headland
    QJsonArray headland = readHeadland(dir);
    if (!headland.isEmpty())
        root["headland"] = headland;

    // HeadLines
    QJsonArray headLines = readHeadLines(dir);
    if (!headLines.isEmpty())
        root["headLines"] = headLines;

    // Tram
    QJsonObject tram = readTram(dir);
    if (!tram.isEmpty())
        root["tram"] = tram;

    // RecPath
    QJsonObject recPath = readRecPath(dir, "RecPath.txt");
    if (!recPath.isEmpty())
        root["recPath"] = recPath;

    // RecFiles
    QDir recDir(dir);
    QStringList recFilters;
    recFilters << "*.rec";
    recDir.setNameFilters(recFilters);
    QStringList recFiles = recDir.entryList();
    if (!recFiles.isEmpty()) {
        QJsonObject recFilesObj;
        for (const auto &rf : recFiles) {
            QJsonObject rec = readRecPath(dir, rf);
            if (!rec.isEmpty())
                recFilesObj[rf] = rec;
        }
        if (!recFilesObj.isEmpty())
            root["recFiles"] = recFilesObj;
    }

    // Elevation (no coordinate conversion needed)
    QJsonObject elevation = readElevation(dir);
    if (!elevation.isEmpty())
        root["elevation"] = elevation;

    // Restore original reference frame
    pn->setLatStart(savedLatStart);
    pn->setLonStart(savedLonStart);
    pn->SetLocalMetersPerDegree();

    QJsonDocument doc(root);
    QString result = QString::fromUtf8(doc.toJson(QJsonDocument::Compact));

    // File log: export coordinates
    {
        QFile log("/tmp/aog_debug.txt");
        if (log.open(QIODevice::Append | QIODevice::Text)) {
            QTextStream l(&log);
            l.setLocale(QLocale::C);
            l << "=== EXPORT === field=" << fieldName << "\n";
            QJsonObject fld = root["field"].toObject();
            QJsonObject fix = fld["startFix"].toObject();
            l << "startFix lat=" << qSetRealNumberPrecision(10) << fix["lat"].toDouble()
              << " lon=" << fix["lon"].toDouble() << "\n";
            QJsonArray tr = root["tracks"].toArray();
            for (int i = 0; i < tr.size() && i < 3; i++) {
                QJsonObject t = tr[i].toObject();
                QJsonObject pta = t["ptA"].toObject();
                QJsonObject ptb = t["ptB"].toObject();
                l << "  track[" << i << "] name=" << t["name"].toString()
                  << " ptA=" << pta["easting"].toDouble() << "," << pta["northing"].toDouble()
                  << " ptB=" << ptb["easting"].toDouble() << "," << ptb["northing"].toDouble()
                  << "\n";
            }
            log.close();
        }
        // Save full JSON for upload
        QFile jf("/tmp/aog_export.json");
        if (jf.open(QIODevice::WriteOnly)) {
            jf.write(doc.toJson(QJsonDocument::Compact));
            jf.close();
        }
    }

    return result;
}

bool FormGPS::importFieldFromJson(const QString &fieldName, const QString &jsonData)
{
    QJsonParseError err;
    QJsonDocument doc = QJsonDocument::fromJson(jsonData.toUtf8(), &err);
    if (err.error != QJsonParseError::NoError) {
        qWarning() << "importFieldFromJson: JSON parse error" << err.errorString();
        return false;
    }
    QJsonObject root = doc.object();

    // Phase 1 (3.6): import straight into the GeoPackage
    if (FieldStore::instance()->isOpen())
        return storeImportFieldFromJson(fieldName, root);

    // File log: import coordinates
    {
        QFile log("/tmp/aog_debug.txt");
        if (log.open(QIODevice::Append | QIODevice::Text)) {
            QTextStream l(&log);
            l.setLocale(QLocale::C);
            l << "=== IMPORT === field=" << fieldName << "\n";
            QJsonObject fld = root["field"].toObject();
            QJsonObject fix = fld["startFix"].toObject();
            l << "startFix lat=" << qSetRealNumberPrecision(10) << fix["lat"].toDouble()
              << " lon=" << fix["lon"].toDouble() << "\n";
            QJsonArray tr = root["tracks"].toArray();
            for (int i = 0; i < tr.size() && i < 3; i++) {
                QJsonObject t = tr[i].toObject();
                QJsonObject pta = t["ptA"].toObject();
                QJsonObject ptb = t["ptB"].toObject();
                l << "  track[" << i << "] name=" << t["name"].toString()
                  << " ptA=" << pta["easting"].toDouble() << "," << pta["northing"].toDouble()
                  << " ptB=" << ptb["easting"].toDouble() << "," << ptb["northing"].toDouble()
                  << "\n";
            }
            log.close();
        }
        // Save full JSON received from server
        QFile jf("/tmp/aog_import.json");
        if (jf.open(QIODevice::WriteOnly)) {
            jf.write(doc.toJson(QJsonDocument::Compact));
            jf.close();
        }
    }

    QString dir = fieldDirPath(fieldName, androidDirectory);

    // Create directory
    QDir fieldDir(dir);
    if (!fieldDir.exists() && !fieldDir.mkpath(dir)) {
        qWarning() << "importFieldFromJson: failed to create directory" << dir;
        return false;
    }

    CNMEA *pn = Backend::instance()->pn();

    // Set field's coordinate reference frame from JSON before any conversions
    QJsonObject field = root["field"].toObject();
    QJsonObject startFix = field["startFix"].toObject();
    if (!startFix.isEmpty()) {
        double fieldLat = startFix["lat"].toDouble();
        double fieldLon = startFix["lon"].toDouble();
        pn->setLatStart(fieldLat);
        pn->setLonStart(fieldLon);
        if (SimInterface::instance()->isRunning()) {
            pn->latitude = fieldLat;
            pn->longitude = fieldLon;
        }
        pn->SetLocalMetersPerDegree();
    }

    // Helper: convert [lat, lon, h] to easting, northing
    auto toUTM = [pn](double lat, double lon, double &easting, double &northing) {
        pn->ConvertWGS84ToLocal(lat, lon, northing, easting);
    };

    // ===== Field.txt =====
    QSaveFile fieldFile(dir + "/Field.txt");
    if (fieldFile.open(QIODevice::WriteOnly)) {
        QTextStream w(&fieldFile);
        w.setLocale(QLocale::C);
        w.setRealNumberNotation(QTextStream::FixedNotation);
        w << field["date"].toString("") << Qt::endl;
        w << "$FieldDir" << Qt::endl;
        w << fieldName << Qt::endl;
        w << "$Offsets" << Qt::endl;
        QJsonObject offs = field["offsets"].toObject();
        w << qSetRealNumberPrecision(3) << offs["easting"].toDouble() << ","
          << offs["northing"].toDouble() << Qt::endl;
        w << "Convergence" << Qt::endl;
        w << qSetRealNumberPrecision(6) << field["convergence"].toDouble() << Qt::endl;
        w << "$StartFix" << Qt::endl;
        QJsonObject fix = field["startFix"].toObject();
        w << qSetRealNumberPrecision(7) << fix["lat"].toDouble() << ","
          << fix["lon"].toDouble() << Qt::endl;
        if (field.contains("activeTrackIndex")) {
            w << "$ActiveTrackIndex" << Qt::endl;
            w << field["activeTrackIndex"].toInt() << Qt::endl;
        }
        w.flush();
        fieldFile.commit();
    }

    // ===== Boundary.txt =====
    QJsonObject boundary = root["boundary"].toObject();
    QJsonArray bndPolygons = boundary["polygons"].toArray();
    if (!bndPolygons.isEmpty()) {
        QSaveFile bndFile(dir + "/Boundary.txt");
        if (bndFile.open(QIODevice::WriteOnly)) {
            QTextStream w(&bndFile);
            w.setLocale(QLocale::C);
            w.setRealNumberNotation(QTextStream::FixedNotation);
            w << "$Boundary" << Qt::endl;

            for (int pidx = 0; pidx < bndPolygons.size(); pidx++) {
                QJsonObject poly = bndPolygons[pidx].toObject();
                bool driveThru = poly.contains("isDriveThru")
                    ? poly["isDriveThru"].toBool()
                    : boundary["isDriveThru"].toBool();
                QJsonArray pts = poly["points"].toArray();
                QVector<QJsonArray> validPts;
                for (const auto &ptv : pts) {
                    QJsonArray pt = ptv.toArray();
                    if (pt.size() >= 2) validPts.append(pt);
                }
                if (validPts.isEmpty()) continue;

                w << (driveThru ? "True" : "False") << Qt::endl;
                w << validPts.size() << Qt::endl;
                for (const QJsonArray &pt : validPts) {
                    double easting, northing;
                    toUTM(pt[0].toDouble(), pt[1].toDouble(), easting, northing);
                    double height = (pt.size() > 2) ? pt[2].toDouble() : 0;
                    w << qSetRealNumberPrecision(3) << easting << ","
                      << qSetRealNumberPrecision(3) << northing << ","
                      << qSetRealNumberPrecision(5) << height << Qt::endl;
                }
            }
            w.flush();
            bndFile.commit();
        }
    }

    // ===== Flags.txt =====
    QJsonArray flags = root["flags"].toArray();
    if (!flags.isEmpty()) {
        QSaveFile flFile(dir + "/Flags.txt");
        if (flFile.open(QIODevice::WriteOnly)) {
            QTextStream w(&flFile);
            w.setLocale(QLocale::C);
            w.setRealNumberNotation(QTextStream::FixedNotation);
            w << "$Flags" << Qt::endl;
            w << flags.size() << Qt::endl;
            for (const auto &fv : flags) {
                QJsonObject fl = fv.toObject();
                w << qSetRealNumberPrecision(7) << fl["lat"].toDouble() << ","
                  << qSetRealNumberPrecision(7) << fl["lon"].toDouble() << ","
                  << qSetRealNumberPrecision(3) << fl["easting"].toDouble() << ","
                  << qSetRealNumberPrecision(3) << fl["northing"].toDouble() << ","
                  << qSetRealNumberPrecision(6) << fl["heading"].toDouble() << ","
                  << fl["color"].toInt() << ","
                  << fl["id"].toInt() << ","
                  << fl["notes"].toString() << Qt::endl;
            }
            w.flush();
            flFile.commit();
        }
    }

    // ===== TrackLines.txt =====
    QJsonArray tracks = root["tracks"].toArray();
    if (!tracks.isEmpty()) {
        QSaveFile trFile(dir + "/TrackLines.txt");
        if (trFile.open(QIODevice::WriteOnly)) {
            QTextStream w(&trFile);
            w.setLocale(QLocale::C);
            w.setRealNumberNotation(QTextStream::FixedNotation);
            w << "$TrackLines" << Qt::endl;
            for (const auto &tv : tracks) {
                QJsonObject tk = tv.toObject();
                w << tk["name"].toString() << Qt::endl;
                w << qSetRealNumberPrecision(6) << tk["heading"].toDouble() << Qt::endl;

                QJsonObject pta = tk["ptA"].toObject();
                {
                    QFile log("/tmp/aog_debug.txt");
                    if (log.open(QIODevice::Append | QIODevice::Text)) {
                        QTextStream l(&log);
                        l.setLocale(QLocale::C);
                        l << "  WRITE ptA=" << pta["easting"].toDouble() << "," << pta["northing"].toDouble() << "\n";
                    }
                }
                w << qSetRealNumberPrecision(3) << pta["easting"].toDouble() << ","
                  << qSetRealNumberPrecision(3) << pta["northing"].toDouble() << "," << Qt::endl;

                QJsonObject ptb = tk["ptB"].toObject();
                {
                    QFile log("/tmp/aog_debug.txt");
                    if (log.open(QIODevice::Append | QIODevice::Text)) {
                        QTextStream l(&log);
                        l.setLocale(QLocale::C);
                        l << "  WRITE ptB=" << ptb["easting"].toDouble() << "," << ptb["northing"].toDouble() << "\n";
                    }
                }
                w << qSetRealNumberPrecision(3) << ptb["easting"].toDouble() << ","
                  << qSetRealNumberPrecision(3) << ptb["northing"].toDouble() << "," << Qt::endl;

                w << qSetRealNumberPrecision(3) << tk["nudgeDistance"].toDouble() << Qt::endl;
                w << tk["mode"].toInt() << Qt::endl;
                w << (tk["isVisible"].toBool() ? "True" : "False") << Qt::endl;

                QJsonArray curvePts = tk["curvePts"].toArray();
                w << curvePts.size() << Qt::endl;
                for (const auto &cpv : curvePts) {
                    QJsonArray cp = cpv.toArray();
                    if (cp.size() < 2) continue;
                    double easting, northing;
                    toUTM(cp[0].toDouble(), cp[1].toDouble(), easting, northing);
                    double heading = (cp.size() > 2) ? cp[2].toDouble() : 0;
                    w << qSetRealNumberPrecision(3) << easting << ","
                      << qSetRealNumberPrecision(3) << northing << ","
                      << qSetRealNumberPrecision(3) << heading << Qt::endl;
                }
            }
            w.flush();
            trFile.commit();
        }
    }

    // ===== Contour.txt =====
    QJsonArray contour = root["contour"].toArray();
    if (!contour.isEmpty()) {
        QSaveFile coFile(dir + "/Contour.txt");
        if (coFile.open(QIODevice::WriteOnly)) {
            QTextStream w(&coFile);
            w.setLocale(QLocale::C);
            w.setRealNumberNotation(QTextStream::FixedNotation);
            w << "$Contour" << Qt::endl;
            for (const auto &sv : contour) {
                QJsonObject strip = sv.toObject();
                QJsonArray pts = strip["points"].toArray();
                w << pts.size() << Qt::endl;
                for (const auto &ptv : pts) {
                    QJsonArray pt = ptv.toArray();
                    if (pt.size() < 2) continue;
                    double easting, northing;
                    toUTM(pt[0].toDouble(), pt[1].toDouble(), easting, northing);
                    double heading = (pt.size() > 2) ? pt[2].toDouble() : 0;
                    w << qSetRealNumberPrecision(3) << easting << ","
                      << qSetRealNumberPrecision(3) << northing << ","
                      << qSetRealNumberPrecision(5) << heading << Qt::endl;
                }
            }
            w.flush();
            coFile.commit();
        }
    }

    // ===== Headland.txt =====
    QJsonArray headland = root["headland"].toArray();
    if (!headland.isEmpty()) {
        QSaveFile hdFile(dir + "/Headland.txt");
        if (hdFile.open(QIODevice::WriteOnly)) {
            QTextStream w(&hdFile);
            w.setLocale(QLocale::C);
            w.setRealNumberNotation(QTextStream::FixedNotation);
            w << "$Headland" << Qt::endl;
            for (const auto &pv : headland) {
                QJsonObject poly = pv.toObject();
                QJsonArray pts = poly["points"].toArray();
                w << pts.size() << Qt::endl;
                for (const auto &ptv : pts) {
                    QJsonArray pt = ptv.toArray();
                    if (pt.size() < 2) continue;
                    double easting, northing;
                    toUTM(pt[0].toDouble(), pt[1].toDouble(), easting, northing);
                    double heading = (pt.size() > 2) ? pt[2].toDouble() : 0;
                    w << qSetRealNumberPrecision(3) << easting << ","
                      << qSetRealNumberPrecision(3) << northing << ","
                      << qSetRealNumberPrecision(5) << heading << Qt::endl;
                }
            }
            w.flush();
            hdFile.commit();
        }
    }

    // ===== HeadLines.txt =====
    QJsonArray headLines = root["headLines"].toArray();
    if (!headLines.isEmpty()) {
        QSaveFile hlFile(dir + "/HeadLines.txt");
        if (hlFile.open(QIODevice::WriteOnly)) {
            QTextStream w(&hlFile);
            w.setLocale(QLocale::C);
            w.setRealNumberNotation(QTextStream::FixedNotation);
            w << "$HeadLines" << Qt::endl;
            for (const auto &hv : headLines) {
                QJsonObject hl = hv.toObject();
                w << hl["name"].toString() << Qt::endl;
                w << qSetRealNumberPrecision(3) << hl["moveDistance"].toDouble() << Qt::endl;
                w << hl["mode"].toInt() << Qt::endl;
                w << hl["aPoint"].toInt() << Qt::endl;
                QJsonArray pts = hl["points"].toArray();
                w << pts.size() << Qt::endl;
                for (const auto &ptv : pts) {
                    QJsonArray pt = ptv.toArray();
                    if (pt.size() < 2) continue;
                    double easting, northing;
                    toUTM(pt[0].toDouble(), pt[1].toDouble(), easting, northing);
                    double heading = (pt.size() > 2) ? pt[2].toDouble() : 0;
                    w << qSetRealNumberPrecision(3) << easting << ","
                      << qSetRealNumberPrecision(3) << northing << ","
                      << qSetRealNumberPrecision(5) << heading << Qt::endl;
                }
            }
            w.flush();
            hlFile.commit();
        }
    }

    // ===== Sections.txt =====
    // New payloads group coverage by tractor uuid; the flat text file does not
    // record origin, so all groups are written in order.
    QJsonObject sections = root["sections"].toObject();
    QJsonArray sectionsArr = sections["sections"].toArray();
    if (sectionsArr.isEmpty()) {
        for (const auto &gv : sections["groups"].toArray())
            for (const auto &sv : gv.toObject()["sections"].toArray())
                sectionsArr.append(sv);
    }
    if (!sectionsArr.isEmpty()) {
        QSaveFile seFile(dir + "/Sections.txt");
        if (seFile.open(QIODevice::WriteOnly)) {
            QTextStream w(&seFile);
            w.setLocale(QLocale::C);
            w.setRealNumberNotation(QTextStream::FixedNotation);
            for (const auto &sv : sectionsArr) {
                QJsonArray section = sv.toArray();
                w << section.size() << Qt::endl;
                for (const auto &tv : section) {
                    QJsonArray tri = tv.toArray();
                    if (tri.size() < 3) continue;
                    w << qSetRealNumberPrecision(3) << tri[0].toDouble() << ","
                      << qSetRealNumberPrecision(3) << tri[1].toDouble() << ","
                      << qSetRealNumberPrecision(3) << tri[2].toDouble() << Qt::endl;
                }
            }
            w.flush();
            seFile.commit();
        }
    }

    // ===== YieldData.txt =====
    QJsonObject yieldData = root["yieldData"].toObject();
    QJsonArray ySamples = yieldData["samples"].toArray();
    if (!ySamples.isEmpty()) {
        QSaveFile ydFile(dir + "/YieldData.txt");
        if (ydFile.open(QIODevice::WriteOnly | QIODevice::Text)) {
            QTextStream w(&ydFile);
            w.setLocale(QLocale::C);
            w.setRealNumberNotation(QTextStream::FixedNotation);
            w << "$YieldData" << Qt::endl;
            w << ySamples.size() << Qt::endl;
            for (const auto &sv : ySamples) {
                QJsonObject rec = sv.toObject();
                QJsonArray strips = rec["strips"].toArray();
                w << rec["pulseCount"].toInt() << ","
                  << qSetRealNumberPrecision(6) << rec["periodMs"].toDouble() << ","
                  << qSetRealNumberPrecision(6) << rec["lowTimeMs"].toDouble() << ","
                  << qSetRealNumberPrecision(6) << rec["speedKph"].toDouble() << ","
                  << rec["captureMs"].toVariant().toLongLong() << ","
                  << qSetRealNumberPrecision(6) << rec["yieldCenHa"].toDouble() << ","
                  << qSetRealNumberPrecision(6) << rec["areaM2"].toDouble() << ","
                  << strips.size() << Qt::endl;
                for (const auto &stv : strips) {
                    QJsonObject strip = stv.toObject();
                    // geometry arrives as WGS84 [lat, lon]; the text legacy
                    // format keeps local metres, so convert back on the way out
                    const QJsonArray left = strip["left"].toArray();
                    const QJsonArray right = strip["right"].toArray();
                    double le = 0, ln = 0, re = 0, rn = 0;
                    if (left.size() >= 2) {
                        double nord = 0;
                        Backend::instance()->pn()->ConvertWGS84ToLocal(
                            left[0].toDouble(), left[1].toDouble(), nord, le);
                        ln = nord;
                    }
                    if (right.size() >= 2) {
                        double nord = 0;
                        Backend::instance()->pn()->ConvertWGS84ToLocal(
                            right[0].toDouble(), right[1].toDouble(), nord, re);
                        rn = nord;
                    }
                    w << strip["type"].toInt() << ","
                      << strip["index"].toInt() << ","
                      << strip["startSection"].toInt() << ","
                      << strip["endSection"].toInt() << ","
                      << qSetRealNumberPrecision(6) << le << ","
                      << qSetRealNumberPrecision(6) << ln << ",0,"
                      << qSetRealNumberPrecision(6) << re << ","
                      << qSetRealNumberPrecision(6) << rn << ",0,0" << Qt::endl;
                }
            }
            w.flush();
            ydFile.commit();
        }
    }

    // ===== Tram.txt =====
    QJsonObject tram = root["tram"].toObject();
    QJsonArray tramOuter = tram["outer"].toArray();
    QJsonArray tramInner = tram["inner"].toArray();
    QJsonArray tramLines = tram["lines"].toArray();
    if (!tramOuter.isEmpty() || !tramInner.isEmpty()) {
        QSaveFile tmFile(dir + "/Tram.txt");
        if (tmFile.open(QIODevice::WriteOnly)) {
            QTextStream w(&tmFile);
            w.setLocale(QLocale::C);
            w.setRealNumberNotation(QTextStream::FixedNotation);
            w << "$Tram" << Qt::endl;
            w << tramOuter.size() << Qt::endl;
            for (const auto &ptv : tramOuter) {
                QJsonArray pt = ptv.toArray();
                if (pt.size() < 2) continue;
                double easting, northing;
                toUTM(pt[0].toDouble(), pt[1].toDouble(), easting, northing);
                w << qSetRealNumberPrecision(3) << easting << ","
                  << qSetRealNumberPrecision(3) << northing << Qt::endl;
            }
            w << tramInner.size() << Qt::endl;
            for (const auto &ptv : tramInner) {
                QJsonArray pt = ptv.toArray();
                if (pt.size() < 2) continue;
                double easting, northing;
                toUTM(pt[0].toDouble(), pt[1].toDouble(), easting, northing);
                w << qSetRealNumberPrecision(3) << easting << ","
                  << qSetRealNumberPrecision(3) << northing << Qt::endl;
            }
            w << tramLines.size() << Qt::endl;
            for (const auto &lv : tramLines) {
                QJsonArray line = lv.toArray();
                w << line.size() << Qt::endl;
                for (const auto &ptv : line) {
                    QJsonArray pt = ptv.toArray();
                    if (pt.size() < 2) continue;
                    double easting, northing;
                    toUTM(pt[0].toDouble(), pt[1].toDouble(), easting, northing);
                    w << qSetRealNumberPrecision(3) << easting << ","
                      << qSetRealNumberPrecision(3) << northing << Qt::endl;
                }
            }
            w.flush();
            tmFile.commit();
        }
    }

    // ===== RecPath.txt and .rec files =====
    QJsonObject recPath = root["recPath"].toObject();
    QJsonArray recPts = recPath["points"].toArray();
    if (!recPts.isEmpty()) {
        auto writeRecFile = [&](const QString &filename, const QJsonArray &pts) {
            QSaveFile rf(dir + "/" + filename);
            if (!rf.open(QIODevice::WriteOnly)) return;
            QTextStream w(&rf);
            w.setLocale(QLocale::C);
            w.setRealNumberNotation(QTextStream::FixedNotation);
            w << "$RecPath" << Qt::endl;
            w << pts.size() << Qt::endl;
            for (const auto &ptv : pts) {
                QJsonArray pt = ptv.toArray();
                if (pt.size() < 5) continue;
                double easting, northing;
                toUTM(pt[0].toDouble(), pt[1].toDouble(), easting, northing);
                w << qSetRealNumberPrecision(3) << easting << ","
                  << qSetRealNumberPrecision(3) << northing << ","
                  << qSetRealNumberPrecision(5) << pt[2].toDouble() << ","
                  << qSetRealNumberPrecision(2) << pt[3].toDouble() << ","
                  << (pt[4].toBool() ? "True" : "False") << Qt::endl;
            }
            w.flush();
            rf.commit();
        };
        writeRecFile("RecPath.txt", recPts);
    }

    QJsonObject recFiles = root["recFiles"].toObject();
    for (auto it = recFiles.begin(); it != recFiles.end(); ++it) {
        QJsonObject rec = it.value().toObject();
        QJsonArray pts = rec["points"].toArray();
        if (!pts.isEmpty()) {
            // Need writeRecFile from above; it's in the same scope so it's fine
            auto writeRecFile2 = [&](const QString &filename, const QJsonArray &pts) {
                QSaveFile rf(dir + "/" + filename);
                if (!rf.open(QIODevice::WriteOnly)) return;
                QTextStream w(&rf);
                w.setLocale(QLocale::C);
                w.setRealNumberNotation(QTextStream::FixedNotation);
                w << "$RecPath" << Qt::endl;
                w << pts.size() << Qt::endl;
                for (const auto &ptv : pts) {
                    QJsonArray pt = ptv.toArray();
                    if (pt.size() < 5) continue;
                    double easting, northing;
                    toUTM(pt[0].toDouble(), pt[1].toDouble(), easting, northing);
                    w << qSetRealNumberPrecision(3) << easting << ","
                      << qSetRealNumberPrecision(3) << northing << ","
                      << qSetRealNumberPrecision(5) << pt[2].toDouble() << ","
                      << qSetRealNumberPrecision(2) << pt[3].toDouble() << ","
                      << (pt[4].toBool() ? "True" : "False") << Qt::endl;
                }
                w.flush();
                rf.commit();
            };
            writeRecFile2(it.key(), pts);
        }
    }

    // ===== Elevation.txt =====
    QJsonObject elevation = root["elevation"].toObject();
    QJsonArray elevRows = elevation["rows"].toArray();
    if (!elevRows.isEmpty()) {
        QSaveFile elFile(dir + "/Elevation.txt");
        if (elFile.open(QIODevice::WriteOnly)) {
            QTextStream w(&elFile);
            w.setLocale(QLocale::C);
            w.setRealNumberNotation(QTextStream::FixedNotation);
            QJsonObject fieldInfo = root["field"].toObject();
            w << fieldInfo["date"].toString() << Qt::endl;
            w << "$FieldDir" << Qt::endl;
            w << fieldName << Qt::endl;
            w << "$Offsets" << Qt::endl;
            w << "0,0" << Qt::endl;
            w << "Convergence" << Qt::endl;
            w << "0" << Qt::endl;
            w << "$StartFix" << Qt::endl;
            QJsonObject fix = fieldInfo["startFix"].toObject();
            w << qSetRealNumberPrecision(7) << fix["lat"].toDouble() << ","
              << fix["lon"].toDouble() << Qt::endl;
            w << "Latitude,Longitude,Elevation,Quality,Easting,Northing,Heading,Roll" << Qt::endl;
            for (const auto &rv : elevRows) {
                QJsonArray row = rv.toArray();
                if (row.size() < 6) continue;
                w << qSetRealNumberPrecision(2) << row[0].toDouble() << ","
                  << qSetRealNumberPrecision(2) << row[1].toDouble() << ","
                  << qSetRealNumberPrecision(2) << row[2].toDouble() << ","
                  << row[3].toInt() << ","
                  << qSetRealNumberPrecision(3) << row[4].toDouble() << ","
                  << qSetRealNumberPrecision(3) << row[5].toDouble() << ","
                  << qSetRealNumberPrecision(5) << ((row.size() > 6) ? row[6].toDouble() : 0.0) << ","
                  << qSetRealNumberPrecision(5) << ((row.size() > 7) ? row[7].toDouble() : 0.0) << Qt::endl;
            }
            w.flush();
            elFile.commit();
        }
    }

    // Update field list
    invalidateFieldListCache();
    field_update_list();

    return true;
}
