// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
//
// Phase 1 (plan 3.4): GeoPackage-backed field open/save. When the current
// field lives in the shared GeoPackage (m_storeFieldId > 0) the FileOpen/
// FileSave entry points in formgps_saveopen.cpp delegate here instead of
// touching the legacy txt files.
#include "formgps.h"
#include "backend.h"
#include "backendaccess.h"
#include "backend/fieldstore.h"
#include "cnmea.h"
#include "flagsinterface.h"
#include "boundaryinterface.h"
#include "recordedpath.h"
#include "worldgrid.h"
#include "siminterface.h"
#include "camera.h"
#include "mainwindowstate.h"
#include "backend/layerservice.h"
#include "scenegraph/layertypes.h"
#include "backend/yield.h"
#include "classes/settingsmanager.h"
#include "classes/ctram.h"
#include "classes/cheadline.h"
#include "classes/cboundarylist.h"
#include "glm.h"

#include <QColor>
#include <QDate>
#include <QDateTime>
#include <QPointer>
#include <QtConcurrent/QtConcurrentRun>
#include <QtMath>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <cmath>

namespace {

StorePt toStore(const Vec3 &v) { return StorePt{ v.easting, v.northing, v.heading }; }
Vec3 fromStore(const StorePt &p) { return Vec3(p.e, p.n, p.h); }

QVector<StorePt> toStorePts(const QVector<Vec3> &in)
{
    QVector<StorePt> out;
    out.reserve(in.size());
    for (const Vec3 &v : in) out.append(toStore(v));
    return out;
}

QVector<Vec3> fromStorePts(const QVector<StorePt> &in)
{
    QVector<Vec3> out;
    out.reserve(in.size());
    for (const StorePt &p : in) out.append(fromStore(p));
    return out;
}

QVector<QPointF> vec2ToPts(const QVector<Vec2> &in)
{
    QVector<QPointF> out;
    out.reserve(in.size());
    for (const Vec2 &v : in) out.append(QPointF(v.easting, v.northing));
    return out;
}

QVector<Vec2> ptsToVec2(const QVector<QPointF> &in)
{
    QVector<Vec2> out;
    out.reserve(in.size());
    for (const QPointF &p : in) out.append(Vec2(p.x(), p.y()));
    return out;
}

quint32 colorToRgb(const QColor &c) { return c.rgba(); }

// rebuild the ear-clipped polygon exactly like FileOpenField does
void buildFenceLineEar(CBoundaryList &b)
{
    double delta = 0;
    b.fenceLineEar.clear();
    b.fenceLineEar.reserve(b.fenceLine.count());
    for (int i = 0; i < b.fenceLine.count(); i++) {
        if (i == 0) {
            b.fenceLineEar.append(Vec2(b.fenceLine[i].easting, b.fenceLine[i].northing));
            continue;
        }
        delta += (b.fenceLine[i - 1].heading - b.fenceLine[i].heading);
        if (std::fabs(delta) > 0.005) {
            b.fenceLineEar.append(Vec2(b.fenceLine[i].easting, b.fenceLine[i].northing));
            delta = 0;
        }
    }
}

} // namespace

// ===========================================================================
// Open
// ===========================================================================
struct FormGPS::FieldOpenPayload {
    int fieldId = -1;
    int flags = 0;
    int jobId = -1;
    bool ok = false;
    FieldRecord rec;
    QList<TrackRec> tracks;
    QVector<QSharedPointer<PatchTriangleList>> patchList;
    QVector<QSharedPointer<PatchBoundingBox>> patchBB;
    QVector<CoverageTriangle> triangles;
    double workedArea = 0;
    QList<PatchRec> yieldPatches;
    QVector<QSharedPointer<QVector<Vec3>>> contourStrips;
    QList<FlagRec> flagsData;
    QVector<CBoundaryList> boundaryList;
    QList<HeadlandRec> headlands;
    TramRec tram;
    QVector<CRecPathPt> recordedPathPts;
    QVector<CHeadPath> headPaths;
};

FormGPS::LoadColors FormGPS::currentLoadColors() const
{
    SettingsManager *sm = SettingsManager::instance();
    LoadColors c;
    c.dayMode = sm->display_isDayMode();
    c.multiColor = sm->color_isMultiColorSections();
    c.sectionsNotZones = sm->tool_isSectionsNotZones();
    c.sectionDay = sm->display_colorSectionsDay();
    c.sectionColors = QVector<QColor>{
        sm->color_sec01(), sm->color_sec02(), sm->color_sec03(), sm->color_sec04(),
        sm->color_sec05(), sm->color_sec06(), sm->color_sec07(), sm->color_sec08(),
        sm->color_sec09(), sm->color_sec10(), sm->color_sec11(), sm->color_sec12(),
        sm->color_sec13(), sm->color_sec14(), sm->color_sec15(), sm->color_sec16()
    };
    return c;
}

// Worker-side: only reads the GeoPackage (per-thread read connection) and
// builds plain data structures. No GUI singletons or models are touched.
std::shared_ptr<FormGPS::FieldOpenPayload> FormGPS::loadFieldOpenPayload(
    int fieldId, int flags, int jobId, const LoadColors &colors)
{
    auto data = std::make_shared<FieldOpenPayload>();
    data->fieldId = fieldId;
    data->flags = flags;
    data->jobId = jobId;

    FieldStore *store = FieldStore::instance();
    if (!store->fieldById(fieldId, data->rec))
        return data;

    if (flags & LOAD_LINES)
        data->tracks = store->loadTracks(fieldId);

    const bool loadMapping = (flags & LOAD_MAPPING) != 0;
    if (loadMapping) {
        FieldStore::PatchGeometryStats stats;
        if (store->patchGeometryStats(jobId, stats)) {
            data->patchList.reserve(stats.patchCount);
            data->patchBB.reserve(stats.patchCount);
            const qint64 estTris = qMax<qint64>(0, stats.pointCount - 2LL * stats.patchCount);
            data->triangles.reserve(static_cast<qsizetype>(estTris));
        }
    }

    auto sectionColorFor = [&colors](int colorIndex, const QColor &fallback) -> QColor {
        if (colorIndex <= -2)
            return fallback.isValid() ? fallback : colors.sectionDay;
        if (colorIndex >= 0 && colors.multiColor && colors.sectionsNotZones
            && colorIndex < colors.sectionColors.size()) {
            const QColor c = colors.sectionColors[colorIndex];
            if (c.isValid()) return c;
        }
        return colors.sectionDay;
    };

    store->forEachPatch(jobId, [&](PatchRec &p) {
        if (loadMapping) {
            auto tl = QSharedPointer<PatchTriangleList>::create();
            tl->reserve(p.strip.size() + 1);
            auto bb = QSharedPointer<PatchBoundingBox>::create();
            QColor col = sectionColorFor(p.colorIndex, QColor::fromRgba(p.color));
            tl->append(QVector3D(col.redF(), col.greenF(), col.blueF()));
            if (!p.strip.isEmpty()) {
                bb->minx = bb->maxx = (float)p.strip[0].x();
                bb->miny = bb->maxy = (float)p.strip[0].y();
            }
            for (const QPointF &pt : p.strip) {
                tl->append(QVector3D(pt.x(), pt.y(), 0));
                bb->minx = qMin(bb->minx, (float)pt.x());
                bb->maxx = qMax(bb->maxx, (float)pt.x());
                bb->miny = qMin(bb->miny, (float)pt.y());
                bb->maxy = qMax(bb->maxy, (float)pt.y());
            }
            data->patchList.append(tl);
            data->patchBB.append(bb);

            QColor drawCol = col;
            drawCol.setAlpha(colors.dayMode ? 152 : 76);
            const int n = p.strip.size();
            for (int i = 0; i + 2 < n; i++) {
                const QPointF &a = p.strip[i];
                const QPointF &b = p.strip[i + 1];
                const QPointF &c = p.strip[i + 2];
                double cross = a.x() * (b.y() - c.y()) + b.x() * (c.y() - a.y())
                             + c.x() * (a.y() - b.y());
                data->workedArea += std::fabs(cross * 0.5);
                QVector3D v0(a.x(), a.y(), 0), v1(b.x(), b.y(), 0), v2(c.x(), c.y(), 0);
                if (i % 2 == 0) data->triangles.append(CoverageTriangle(v0, v1, v2, drawCol, p.captureMs));
                else data->triangles.append(CoverageTriangle(v1, v0, v2, drawCol, p.captureMs));
            }
        }
        if (p.hasYield)
            data->yieldPatches.append(std::move(p));
        return true;
    });

    {
        const QList<ContourRec> cs = store->loadContours(jobId);
        data->contourStrips.reserve(cs.size());
        for (const ContourRec &c : cs) {
            auto ptList = QSharedPointer<QVector<Vec3>>::create();
            *ptList = fromStorePts(c.pts);
            data->contourStrips.append(ptList);
        }
    }

    if (flags & LOAD_FLAGS)
        data->flagsData = store->loadFlags(fieldId);

    {
        const QList<BoundaryRec> bs = store->loadBoundaries(fieldId);
        data->boundaryList.reserve(bs.size());
        int k = 0;
        for (const BoundaryRec &b : bs) {
            CBoundaryList nb;
            nb.isDriveThru = b.driveThru;
            nb.fenceLine = fromStorePts(b.pts);
            nb.CalculateFenceArea(k);
            buildFenceLineEar(nb);
            data->boundaryList.append(nb);
            k++;
        }
    }

    if (flags & LOAD_HEADLAND)
        data->headlands = store->loadHeadlands(fieldId);

    data->tram = store->loadTram(fieldId);

    {
        const QList<RecPathRec> rps = store->loadRecPaths(jobId);
        for (const RecPathRec &rp : rps) {
            if (rp.name != QLatin1String("RecPath")) continue;
            for (const RecPathPtRec &p : rp.pts)
                data->recordedPathPts.append(CRecPathPt(p.e, p.n, p.heading, p.speed, p.work));
        }
    }

    {
        const QList<HeadlineRec> hls = store->loadHeadlines(fieldId);
        data->headPaths.reserve(hls.size());
        for (const HeadlineRec &h : hls) {
            CHeadPath hp;
            hp.name = h.name;
            hp.moveDistance = h.moveDistance;
            hp.mode = h.mode;
            hp.a_point = h.aPoint;
            hp.trackPts = fromStorePts(h.pts);
            data->headPaths.append(hp);
        }
    }

    data->ok = true;
    return data;
}

// GUI-thread side: move the loaded data into the live singletons, models and
// scene-graph layers.
bool FormGPS::applyFieldOpenPayload(const std::shared_ptr<FieldOpenPayload> &data)
{
    if (!data || !data->ok)
        return false;

    CNMEA &pn = *Backend::instance()->pn();
    WorldGrid &worldGrid = *WorldGrid::instance();
    BACKEND_TRACK(track);
    CContour &ct = track.contour;
    Camera &camera = *Camera::instance();

    const FieldRecord &rec = data->rec;
    const int flags = data->flags;
    const int jobId = data->jobId;

    m_storeFieldId = data->fieldId;
    m_storeJobId = jobId;   // -1 = field-only (no active session)

    JobClose();
    JobNew();
    bnd.loadSettings();

    currentFieldDirectory = rec.name;
    SettingsManager::instance()->setF_currentDir(currentFieldDirectory);

    pn.setLatStart(rec.originLat);
    pn.setLonStart(rec.originLon);
    track.setIdx(rec.activeTrackIndex);

    if (SimInterface::instance()->isRunning()) {
        pn.latitude = pn.latStart();
        pn.longitude = pn.lonStart();
        SettingsManager::instance()->setGps_simLatitude(pn.latStart());
        SettingsManager::instance()->setGps_simLongitude(pn.lonStart());
        SimInterface::instance()->reset();
    }
    pn.SetLocalMetersPerDegree();

    // ---- tracks ----
    if (flags & LOAD_LINES) {
        int savedIdx = track.idx();
        track.gArr.clear();
        for (const TrackRec &t : data->tracks) {
            CTrk k;
            k.name = t.name;
            k.heading = t.heading;
            k.ptA = Vec2(t.ptA.e, t.ptA.n);
            k.ptB = Vec2(t.ptB.e, t.ptB.n);
            k.nudgeDistance = t.nudge;
            k.mode = t.mode;
            k.isVisible = t.visible;
            k.curvePts = fromStorePts(t.curvePts);
            track.gArr.append(k);
        }
        track.reloadModel();
        if (savedIdx >= 0 && savedIdx < track.gArr.count()) track.setIdx(savedIdx);
        else if (track.gArr.count() > 0) track.setIdx(0);
        else track.setIdx(-1);
    }

    // ---- coverage patches ----
    if (flags & LOAD_MAPPING) {
        lock.lockForWrite();
        Backend::instance()->currentField_setDistanceUser(0.0);
        tool.triStrip[0].triangleList = data->patchList.isEmpty()
            ? QSharedPointer<PatchTriangleList>::create() : data->patchList.last();
        tool.triStrip[0].patchList = std::move(data->patchList);
        tool.triStrip[0].patchBoundingBoxList = std::move(data->patchBB);
        tool.patchesBufferDirty = true;
        Backend::instance()->currentField_addWorkedAreaTotal(data->workedArea);
        lock.unlock();

        LayerService::instance()->clearAllLayers();
        if (!data->triangles.isEmpty())
            LayerService::instance()->addTrianglesToDefault(std::move(data->triangles));
    }

    // ---- yield (per-job) ----
    Yield::instance()->loadYieldDataFromStore(jobId, std::move(data->yieldPatches));
    Yield::instance()->recalculateAll();

    // ---- contour (per-job) ----
    {
        lock.lockForWrite();
        ct.ptList = data->contourStrips.isEmpty()
            ? QSharedPointer<QVector<Vec3>>::create() : data->contourStrips.last();
        ct.stripList = std::move(data->contourStrips);
        lock.unlock();
    }

    // ---- flags ----
    if (flags & LOAD_FLAGS) {
        FlagsInterface::instance()->flagModel()->clear();
        lock.lockForWrite();
        for (const FlagRec &f : data->flagsData) {
            FlagModel::Flag flagPt({ f.flagId, f.color, f.lat, f.lon, f.heading, f.e, f.n, f.notes });
            FlagsInterface::instance()->flagModel()->addFlag(flagPt);
        }
        lock.unlock();
        FlagsInterface::instance()->syncCount();
    }

    // ---- boundaries ----
    {
        lock.lockForWrite();
        bnd.bndList = std::move(data->boundaryList);
        calculateMinMax();
        bnd.BuildTurnLines();
        BoundaryInterface::instance()->set_count(bnd.bndList.count());
        lock.unlock();
    }

    // ---- headland ----
    if (flags & LOAD_HEADLAND) {
        lock.lockForWrite();
        for (const HeadlandRec &h : data->headlands) {
            if (bnd.bndList.count() > h.boundaryIndex)
                bnd.bndList[h.boundaryIndex].hdLine = fromStorePts(h.pts);
        }
        lock.unlock();
        MainWindowState::instance()->set_isHeadlandOn(
            bnd.bndList.count() > 0 && bnd.bndList[0].hdLine.count() > 0);
    }

    // ---- tram ----
    {
        lock.lockForWrite();
        tram.tramBndOuterArr = ptsToVec2(data->tram.outer);
        tram.tramBndInnerArr = ptsToVec2(data->tram.inner);
        tram.tramList.clear();
        tram.displayMode = data->tram.outer.isEmpty() ? 0 : 1;
        for (const QVector<QPointF> &line : data->tram.lines) {
            tram.tramArr = QSharedPointer<QVector<Vec2>>::create();
            *tram.tramArr = ptsToVec2(line);
            tram.tramList.append(tram.tramArr);
        }
        FixTramModeButton();
        camera.SetZoom();
        lock.unlock();
    }

    // ---- recorded path (per-job, the unnamed "RecPath" record) ----
    {
        RecordedPath::instance()->recList.clear();
        RecordedPath::instance()->recList = std::move(data->recordedPathPts);
        if (RecordedPath::instance()->recList.count() > 0)
            RecordedPath::instance()->updateInterface();
    }

    // ---- head lines ----
    hdl.tracksArr = std::move(data->headPaths);

    // ---- settings profile ----
    SettingsManager::instance()->setActiveStoreFieldProfile(data->fieldId);

    worldGrid.set_isGeoMap(false);
    BoundaryInterface::instance()->set_count(bnd.bndList.count());
    track.updateInterface();
    return true;
}

bool FormGPS::fileOpenFieldFromStore(int fieldId, int flags, int jobId)
{
    auto data = loadFieldOpenPayload(fieldId, flags, jobId, currentLoadColors());
    return applyFieldOpenPayload(data);
}

bool FormGPS::startStoreFieldOpenAsync(int fieldId, int flags, int jobId,
                                       std::function<void(bool)> onDone)
{
    if (m_fieldOpening)
        return false;
    m_fieldOpening = true;
    emit fieldOpeningChanged();

    const int gen = ++m_fieldOpenRequestId;
    const LoadColors colors = currentLoadColors();
    QPointer<FormGPS> self(this);

    QtConcurrent::run([self, fieldId, flags, jobId, colors, gen, onDone]() {
        auto data = loadFieldOpenPayload(fieldId, flags, jobId, colors);
        if (!self) return;
        QMetaObject::invokeMethod(self.data(), [self, data, gen, onDone]() {
            if (!self || gen != self->m_fieldOpenRequestId) return;
            const bool ok = self->applyFieldOpenPayload(data);
            self->m_fieldOpening = false;
            emit self->fieldOpeningChanged();
            if (onDone) onDone(ok);
        }, Qt::QueuedConnection);
    });
    return true;
}

// ===========================================================================
// Create
// ===========================================================================
bool FormGPS::newFieldOriginOk()
{
    CNMEA &pn = *Backend::instance()->pn();
    if (gpkg::isValidOrigin(pn.latStart(), pn.lonStart()))
        return true;
    qWarning() << "Refusing to create field" << currentFieldDirectory
               << "with invalid origin" << pn.latStart() << pn.lonStart();
    TimedMessageBox(8000, tr("No position"),
                    tr("Field position is unknown (%1, %2). Wait for a GPS fix or set the simulator coordinates, then create the field again.")
                        .arg(pn.latStart(), 0, 'f', 7).arg(pn.lonStart(), 0, 'f', 7));
    return false;
}

// call without holding `lock` (JobClose takes it)
void FormGPS::abortNewField()
{
    JobClose();
    m_storeFieldId = -1;
    m_storeJobId = -1;
    m_newFieldJob = {};
    SettingsManager::instance()->setF_currentDir("Default");
}

int FormGPS::storeCreateField()
{
    CNMEA &pn = *Backend::instance()->pn();
    qDebug() << "storeCreateField:" << currentFieldDirectory
             << "origin" << qSetRealNumberPrecision(10) << pn.latStart() << pn.lonStart();
    FieldRecord rec;
    rec.name = currentFieldDirectory;
    rec.originLat = pn.latStart();
    rec.originLon = pn.lonStart();
    rec.startFixLat = pn.latStart();
    rec.startFixLon = pn.lonStart();
    BACKEND_TRACK(track);
    rec.activeTrackIndex = track.idx();
    int id = FieldStore::instance()->createField(rec);
    m_storeFieldId = id;
    m_storeJobId = -1;
    // A brand-new field starts its first work session so mapping works
    // immediately, using the job details entered in the create dialog
    // (the Open Field dialog can also create further jobs).
    const NewJobInfo job = m_newFieldJob;
    m_newFieldJob = {};
    if (id > 0) {
        storeStartNewJob(job.workType, job.notes, job.taskName);
        FieldStore::instance()->rebuildGisViews(id);
    }
    return id;
}

// ===========================================================================
// Phase 3: job lifecycle
// ===========================================================================
int FormGPS::storeStartNewJob(const QString &workType, const QString &notes, const QString &taskName)
{
    if (m_storeFieldId <= 0) return -1;
    JobRec rec;
    rec.fieldId = m_storeFieldId;
    rec.taskName = FieldStore::instance()->uniqueTaskName(m_storeFieldId, taskName.isEmpty()
        ? QStringLiteral("%1_%2").arg(QDate::currentDate().toString(Qt::ISODate),
                                      workType.isEmpty() ? QStringLiteral("job") : workType)
        : taskName);
    rec.workType = workType;
    rec.notes = notes;
    rec.status = QStringLiteral("in_progress");
    rec.startedAt = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
    rec.lastOpenedAt = rec.startedAt;
    int id = FieldStore::instance()->createJob(m_storeFieldId, rec);
    if (id <= 0) return -1;
    m_storeJobId = id;
    Yield::instance()->setStoreMode(true);
    Yield::instance()->clearRecords();   // no yield overlay/totals from the previous job
    // fresh session: reset stats and coverage buffers
    Backend::instance()->currentField_setDistanceUser(0.0);
    Backend::instance()->currentField_setWorkedAreaTotalUser(0.0);
    {
        QMutexLocker locker(&saveBuffersMutex);
        tool.patchSaveList.clear();
        pendingCoverageChunks.clear();
        contourSaveList.clear();
    }
    return id;
}

bool FormGPS::storeResumeJob(int jobId)
{
    JobRec rec;
    if (!FieldStore::instance()->jobById(jobId, rec)) return false;
    rec.status = QStringLiteral("in_progress");
    rec.endedAt.clear();
    rec.lastOpenedAt = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
    FieldStore::instance()->updateJob(rec);
    m_storeJobId = jobId;
    Yield::instance()->setStoreMode(true);
    return true;
}

void FormGPS::storeCloseJob()
{
    if (m_storeJobId <= 0) return;
    JobRec rec;
    if (FieldStore::instance()->jobById(m_storeJobId, rec)) {
        rec.areaWorked = Backend::instance()->currentField().workedAreaTotal;
        rec.distanceM = Backend::instance()->currentField().distanceUser;
        rec.status = QStringLiteral("done");
        rec.endedAt = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
        FieldStore::instance()->updateJob(rec);
        // one dissolved MULTIPOLYGON per finished job, for GIS/QGIS
        FieldStore::instance()->rebuildCoverage(m_storeJobId);
        FieldStore::instance()->rebuildGisViews(m_storeFieldId);
    }
    m_storeJobId = -1;
}

// ===========================================================================
// Save (live state -> store)
// ===========================================================================
void FormGPS::storeSaveBoundary()
{
    QList<BoundaryRec> recs;
    for (int i = 0; i < bnd.bndList.count(); i++) {
        BoundaryRec r;
        r.driveThru = bnd.bndList[i].isDriveThru;
        r.pts = toStorePts(bnd.bndList[i].fenceLine);
        recs.append(r);
    }
    FieldStore::instance()->saveBoundaries(m_storeFieldId, recs);
    if (!recs.isEmpty()) {
        // recompute area from the first boundary (shoelace)
        const QVector<StorePt> &pts = recs[0].pts;
        double area = -10;
        if (pts.size() >= 4) {
            double a = 0;
            int j = pts.size() - 1;
            for (int i = 0; i < pts.size(); j = i++)
                a += (pts[j].e + pts[i].e) * (pts[j].n - pts[i].n);
            area = std::fabs(a) / 2.0;
        }
        FieldStore::instance()->setFieldArea(m_storeFieldId, area);
    }
    invalidateFieldListCache();
}

void FormGPS::storeSaveTracks()
{
    BACKEND_TRACK(track);
    QList<TrackRec> recs;
    for (const CTrk &k : track.gArr) {
        TrackRec r;
        r.name = k.name;
        r.mode = k.mode;
        r.heading = k.heading;
        r.ptA = StorePt{ k.ptA.easting, k.ptA.northing, 0 };
        r.ptB = StorePt{ k.ptB.easting, k.ptB.northing, 0 };
        r.nudge = k.nudgeDistance;
        r.visible = k.isVisible;
        r.curvePts = toStorePts(k.curvePts);
        recs.append(r);
    }
    FieldStore::instance()->saveTracks(m_storeFieldId, recs);
}

void FormGPS::storeSaveFlags()
{
    QList<FlagRec> recs;
    FlagModel *m = FlagsInterface::instance()->flagModel();
    for (int i = 1; i <= m->count(); i++) {
        FlagModel::Flag f = m->flagAt(i);
        FlagRec r;
        r.lat = f.latitude; r.lon = f.longitude;
        r.e = f.easting; r.n = f.northing;
        r.heading = f.heading;
        r.color = f.color; r.flagId = f.id;
        r.notes = f.notes;
        recs.append(r);
    }
    FieldStore::instance()->saveFlags(m_storeFieldId, recs);
}

QList<PatchRec> FormGPS::takeReadyCoveragePatches(bool force)
{
    if (m_storeJobId <= 0) return {};
    QVector<PatchChunk> all;
    {
        QMutexLocker locker(&saveBuffersMutex);
        all = pendingCoverageChunks;
        pendingCoverageChunks.clear();
        all += tool.patchSaveList;
        tool.patchSaveList.clear();
    }
    if (all.isEmpty()) return {};

    // Hold chunks whose last mapping point is newer than the delay-corrected
    // cut time: their yield window has not arrived yet. 5 s of margin covers
    // the packet repeat interval and ring-buffer jitter.
    const qint64 delayMs = qint64(SettingsManager::instance()->yield_delayTime()) * 1000;
    const qint64 safeMs = QDateTime::currentMSecsSinceEpoch() - delayMs - 5000;
    QVector<PatchChunk> ready, keep;
    ready.reserve(all.size());
    for (const PatchChunk &chunk : all) {
        const qint64 last = chunk.times.isEmpty() ? 0 : chunk.times.last();
        if (force || last <= safeMs) ready.append(chunk);
        else keep.append(chunk);
    }
    if (!keep.isEmpty()) {
        QMutexLocker locker(&saveBuffersMutex);
        pendingCoverageChunks = keep;
    }
    if (ready.isEmpty()) return {};

    QList<PatchRec> recs = Yield::instance()->buildYieldPatches(ready);
    Yield::instance()->addStoredPatches(recs);
    return recs;
}

void FormGPS::storeSaveSections()
{
    if (m_storeJobId <= 0) return;   // field-only: no active session
    const QList<PatchRec> recs = takeReadyCoveragePatches(true);
    if (recs.isEmpty()) return;
    FieldStore::instance()->appendPatches(m_storeJobId, recs);
}

void FormGPS::storeSaveContour()
{
    if (m_storeJobId <= 0) return;   // field-only: no active session
    QVector<QSharedPointer<QVector<Vec3>>> pending;
    {
        QMutexLocker locker(&saveBuffersMutex);
        pending.swap(contourSaveList);
    }
    if (pending.isEmpty()) return;
    QList<ContourRec> recs;
    for (const QSharedPointer<QVector<Vec3>> &s : pending) {
        ContourRec r;
        r.pts = toStorePts(*s);
        recs.append(r);
    }
    FieldStore::instance()->appendContours(m_storeJobId, recs);
}

void FormGPS::storeSaveHeadland()
{
    QList<HeadlandRec> recs;
    for (int i = 0; i < bnd.bndList.count(); i++) {
        if (bnd.bndList[i].hdLine.isEmpty()) continue;
        HeadlandRec r;
        r.boundaryIndex = i;
        r.pts = toStorePts(bnd.bndList[i].hdLine);
        recs.append(r);
    }
    FieldStore::instance()->saveHeadlands(m_storeFieldId, recs);
}

void FormGPS::storeSaveHeadLines()
{
    QList<HeadlineRec> recs;
    for (const CHeadPath &h : hdl.tracksArr) {
        HeadlineRec r;
        r.name = h.name;
        r.mode = h.mode;
        r.moveDistance = h.moveDistance;
        r.aPoint = h.a_point;
        r.pts = toStorePts(h.trackPts);
        recs.append(r);
    }
    FieldStore::instance()->saveHeadlines(m_storeFieldId, recs);
}

void FormGPS::storeSaveTram()
{
    TramRec r;
    r.outer = vec2ToPts(tram.tramBndOuterArr);
    r.inner = vec2ToPts(tram.tramBndInnerArr);
    for (const QSharedPointer<QVector<Vec2>> &line : tram.tramList)
        r.lines.append(vec2ToPts(*line));
    FieldStore::instance()->saveTram(m_storeFieldId, r);
}

void FormGPS::storeSaveRecPath()
{
    if (m_storeJobId <= 0) return;   // field-only: no active session
    RecPathRec r;
    r.name = QStringLiteral("RecPath");
    for (const CRecPathPt &p : RecordedPath::instance()->recList)
        r.pts.append(RecPathPtRec{ p.easting, p.northing, p.heading, p.speed, p.autoBtnState });
    FieldStore::instance()->saveRecPaths(m_storeJobId, { r });
}

void FormGPS::storeSaveElevation()
{
    QByteArray grid;
    {
        QMutexLocker locker(&saveBuffersMutex);
        grid.swap(sbGrid);
    }
    if (grid.isEmpty()) return;
    QList<ElevationRowRec> recs;
    const QStringList lines = QString::fromUtf8(grid).split('\n', Qt::SkipEmptyParts);
    for (const QString &line : lines) {
        QStringList parts = line.split(',');
        if (parts.size() < 6) continue;
        ElevationRowRec r;
        r.e = parts[0].toDouble(); r.n = parts[1].toDouble();
        r.elev = parts[2].toDouble(); r.quality = parts[3].toInt();
        r.heading = parts[4].toDouble(); r.roll = parts[5].toDouble();
        recs.append(r);
    }
    FieldStore::instance()->appendElevation(m_storeFieldId, recs);
}

void FormGPS::storeSaveSettings()
{
    if (m_storeFieldId <= 0) return;
    FieldStore::instance()->setFieldSettingsJson(m_storeFieldId,
        SettingsManager::stripFieldProfileKeys(SettingsManager::instance()->toProfileJsonString()));
    FieldRecord rec;
    if (FieldStore::instance()->fieldById(m_storeFieldId, rec)) {
        BACKEND_TRACK(track);
        rec.activeTrackIndex = track.idx();
        FieldStore::instance()->updateField(rec);
    }
}
// ===========================================================================
// AgShare JSON export (store -> JSON, same schema as getFieldFullJson)
// ===========================================================================
QString FormGPS::storeFieldFullJson(int fieldId)
{
    FieldStore *store = FieldStore::instance();
    FieldRecord rec;
    if (!store->fieldById(fieldId, rec))
        return QStringLiteral("{}");

    gpkg::GeoRef ref = gpkg::makeGeoRef(rec.originLat, rec.originLon);
    auto wgsPt = [&ref](double e, double n, double h) {
        QPointF p = gpkg::toWgs(ref, e, n);
        QJsonArray a;
        a.append(p.y());   // lat
        a.append(p.x());   // lon
        a.append(h);
        return a;
    };
    auto wgsPt2 = [&ref](double e, double n) {
        QPointF p = gpkg::toWgs(ref, e, n);
        QJsonArray a;
        a.append(p.y());
        a.append(p.x());
        return a;
    };

    QJsonObject root;
    root["name"] = rec.name;

    // field metadata
    QJsonObject field;
    field["date"] = rec.created;
    QJsonObject offs;
    offs["easting"] = rec.offsetE;
    offs["northing"] = rec.offsetN;
    field["offsets"] = offs;
    field["convergence"] = rec.convergence;
    QJsonObject fix;
    fix["lat"] = rec.startFixLat;
    fix["lon"] = rec.startFixLon;
    field["startFix"] = fix;
    field["activeTrackIndex"] = rec.activeTrackIndex;
    root["field"] = field;

    // boundary
    const QList<BoundaryRec> bs = store->loadBoundaries(fieldId);
    if (!bs.isEmpty()) {
        QJsonObject boundary;
        QJsonArray polygons;
        bool first = true;
        for (const BoundaryRec &b : bs) {
            QJsonArray pts;
            for (const StorePt &p : b.pts) pts.append(wgsPt(p.e, p.n, p.h));
            if (pts.isEmpty()) continue;
            QJsonObject poly;
            poly["points"] = pts;
            poly["isDriveThru"] = b.driveThru;
            polygons.append(poly);
            if (first) { boundary["isDriveThru"] = b.driveThru; first = false; }
        }
        if (!polygons.isEmpty()) {
            boundary["polygons"] = polygons;
            root["boundary"] = boundary;
        }
    }

    // flags
    const QList<FlagRec> fls = store->loadFlags(fieldId);
    if (!fls.isEmpty()) {
        QJsonArray flags;
        for (const FlagRec &f : fls) {
            QJsonObject flag;
            flag["lat"] = f.lat;
            flag["lon"] = f.lon;
            flag["easting"] = f.e;
            flag["northing"] = f.n;
            flag["heading"] = f.heading;
            flag["color"] = f.color;
            flag["id"] = f.flagId;
            flag["notes"] = f.notes;
            flags.append(flag);
        }
        root["flags"] = flags;
    }

    // tracks
    {
        QJsonArray tracks;
        const QList<TrackRec> trs = store->loadTracks(fieldId);
        for (const TrackRec &t : trs) {
            QJsonObject track;
            track["name"] = t.name;
            track["heading"] = t.heading;
            QJsonObject pta; pta["easting"] = t.ptA.e; pta["northing"] = t.ptA.n;
            QJsonObject ptb; ptb["easting"] = t.ptB.e; ptb["northing"] = t.ptB.n;
            track["ptA"] = pta;
            track["ptB"] = ptb;
            track["nudgeDistance"] = t.nudge;
            track["mode"] = t.mode;
            track["isVisible"] = t.visible;
            QJsonArray curvePts;
            for (const StorePt &p : t.curvePts) curvePts.append(wgsPt(p.e, p.n, p.h));
            track["curvePts"] = curvePts;
            tracks.append(track);
        }
        root["tracks"] = tracks;
    }

    // Phase 3: per-job session data (sections/yield/contour/recPath) lives
    // under a `jobs` array; field-level geometry stays at the root.
    // Coverage is sent as groups keyed by tractor uuid, chunked so a payload
    // never carries more than kSectionsPerGroup strips at once: after a merge
    // the server holds several machines' coverage in one job.
    auto sectionsJson = [&](int jobId) {
        QJsonObject sections;
        const QList<PatchGroupRec> groups = store->loadPatchGroups(jobId);
        if (groups.isEmpty()) return sections;
        auto sectionArray = [](const PatchRec &p) {
            QJsonArray section;
            QColor c = QColor::fromRgba(p.color);
            QJsonArray cv;
            cv.append(c.redF()); cv.append(c.greenF()); cv.append(c.blueF());
            section.append(cv);
            for (const QPointF &pt : p.strip) {
                QJsonArray v;
                v.append(pt.x()); v.append(pt.y()); v.append(0.0);
                section.append(v);
            }
            // Trailing attribute object: old readers treat it as an empty
            // vertex and skip it, new readers get the yield fields here.
            QJsonObject attrs;
            attrs["colorIndex"] = p.colorIndex;
            if (p.captureMs > 0) attrs["captureMs"] = double(p.captureMs);
            attrs["yieldSource"] = p.yieldSource;
            if (p.hasYield) {
                attrs["pulseCount"] = p.pulseCount;
                attrs["periodMs"] = p.periodMs;
                attrs["speedKph"] = p.speedKph;
                attrs["yieldCenHa"] = p.yieldCenHa;
                attrs["massKg"] = p.massKg;
                attrs["areaM2"] = p.areaM2;
                attrs["cropIndex"] = p.cropIndex;
                attrs["yieldDelayMs"] = p.yieldDelayMs;
                attrs["moisture"] = p.moisture;
            }
            section.append(attrs);
            return section;
        };
        QJsonArray groupsArray;
        for (const PatchGroupRec &g : groups) {
            for (int i = 0; i < g.patches.size(); i += FieldStore::kSectionsPerGroup) {
                QJsonArray chunk;
                const int end = qMin(i + FieldStore::kSectionsPerGroup, g.patches.size());
                for (int j = i; j < end; j++)
                    chunk.append(sectionArray(g.patches[j]));
                QJsonObject group;
                group["uuid"] = g.tractorUuid;
                group["sections"] = chunk;
                groupsArray.append(group);
            }
        }
        sections["groups"] = groupsArray;
        return sections;
    };
    auto contourJson = [&](int jobId) {
        QJsonArray arr;
        const QList<ContourRec> cs = store->loadContours(jobId);
        for (const ContourRec &c : cs) {
            QJsonArray pts;
            for (const StorePt &p : c.pts) pts.append(wgsPt(p.e, p.n, p.h));
            QJsonObject strip;
            strip["numPoints"] = (int)c.pts.size();
            strip["points"] = pts;
            arr.append(strip);
        }
        return arr;
    };
    auto recPathJson = [&](int jobId, QJsonObject &recFilesObj) {
        QJsonObject recPath;
        const QList<RecPathRec> rps = store->loadRecPaths(jobId);
        for (const RecPathRec &rp : rps) {
            QJsonArray pts;
            for (const RecPathPtRec &p : rp.pts) {
                QJsonArray pt;
                QPointF w = gpkg::toWgs(ref, p.e, p.n);
                pt.append(w.y()); pt.append(w.x());
                pt.append(p.heading); pt.append(p.speed); pt.append(p.work);
                pts.append(pt);
            }
            QJsonObject obj;
            obj["points"] = pts;
            if (rp.name == QLatin1String("RecPath")) {
                if (!pts.isEmpty()) recPath = obj;
            } else {
                recFilesObj[rp.name + ".rec"] = obj;
            }
        }
        return recPath;
    };

    {
        QJsonArray jobsArr;
        const QList<JobSummary> jobs = store->jobsForField(fieldId);
        for (const JobSummary &js : jobs) {
            JobRec jr;
            store->jobById(js.id, jr);
            QJsonObject job;
            job["uuid"] = jr.uuid;
            job["taskName"] = jr.taskName;
            job["workType"] = jr.workType;
            job["notes"] = jr.notes;
            job["status"] = jr.status;
            job["startedAt"] = jr.startedAt;
            job["endedAt"] = jr.endedAt;
            job["areaWorked"] = jr.areaWorked;
            job["distanceM"] = jr.distanceM;
            QJsonObject sec = sectionsJson(js.id);
            if (!sec.isEmpty()) job["sections"] = sec;
            QJsonArray cont = contourJson(js.id);
            if (!cont.isEmpty()) job["contour"] = cont;
            QJsonObject recFilesObj;
            QJsonObject rp = recPathJson(js.id, recFilesObj);
            if (!rp.isEmpty()) job["recPath"] = rp;
            if (!recFilesObj.isEmpty()) job["recFiles"] = recFilesObj;
            jobsArr.append(job);
        }
        if (!jobsArr.isEmpty()) root["jobs"] = jobsArr;
    }

    // named recorded paths belong to the field (job_id NULL): ship them at the
    // root, the same "recFiles" key the legacy txt export used for .rec files
    {
        QJsonObject recFiles;
        for (const RecPathRec &rp : store->loadNamedRecPaths(fieldId)) {
            QJsonArray pts;
            for (const RecPathPtRec &p : rp.pts) {
                QJsonArray pt;
                QPointF w = gpkg::toWgs(ref, p.e, p.n);
                pt.append(w.y()); pt.append(w.x());
                pt.append(p.heading); pt.append(p.speed); pt.append(p.work);
                pts.append(pt);
            }
            QJsonObject obj;
            obj["points"] = pts;
            recFiles[rp.name + ".rec"] = obj;
        }
        if (!recFiles.isEmpty()) root["recFiles"] = recFiles;
    }

    // headland
    {
        const QList<HeadlandRec> hs = store->loadHeadlands(fieldId);
        if (!hs.isEmpty()) {
            QJsonArray arr;
            for (const HeadlandRec &h : hs) {
                QJsonArray pts;
                for (const StorePt &p : h.pts) pts.append(wgsPt(p.e, p.n, p.h));
                QJsonObject poly;
                poly["points"] = pts;
                arr.append(poly);
            }
            root["headland"] = arr;
        }
    }

    // headLines
    {
        const QList<HeadlineRec> hls = store->loadHeadlines(fieldId);
        if (!hls.isEmpty()) {
            QJsonArray arr;
            for (const HeadlineRec &h : hls) {
                QJsonObject hl;
                hl["name"] = h.name;
                hl["moveDistance"] = h.moveDistance;
                hl["mode"] = h.mode;
                hl["aPoint"] = h.aPoint;
                QJsonArray pts;
                for (const StorePt &p : h.pts) pts.append(wgsPt(p.e, p.n, p.h));
                hl["points"] = pts;
                arr.append(hl);
            }
            root["headLines"] = arr;
        }
    }

    // tram
    {
        TramRec tr = store->loadTram(fieldId);
        if (!tr.outer.isEmpty() || !tr.inner.isEmpty()) {
            QJsonObject tram;
            auto arr2 = [&wgsPt2](const QVector<QPointF> &pts) {
                QJsonArray a;
                for (const QPointF &p : pts) a.append(wgsPt2(p.x(), p.y()));
                return a;
            };
            tram["outer"] = arr2(tr.outer);
            tram["inner"] = arr2(tr.inner);
            QJsonArray lines;
            for (const QVector<QPointF> &line : tr.lines) lines.append(arr2(line));
            tram["lines"] = lines;
            root["tram"] = tram;
        }
    }

    // elevation
    {
        const QList<ElevationRowRec> ers = store->loadElevation(fieldId);
        if (!ers.isEmpty()) {
            QJsonObject elevation;
            QJsonArray hdr;
            hdr << "Latitude" << "Longitude" << "Elevation" << "Quality"
                << "Easting" << "Northing" << "Heading" << "Roll";
            elevation["header"] = hdr;
            QJsonArray rows;
            for (const ElevationRowRec &r : ers) {
                QPointF w = gpkg::toWgs(ref, r.e, r.n);
                QJsonArray row;
                row.append(w.y()); row.append(w.x()); row.append(r.elev);
                row.append(r.quality); row.append(r.e); row.append(r.n);
                row.append(r.heading); row.append(r.roll);
                rows.append(row);
            }
            elevation["rows"] = rows;
            root["elevation"] = elevation;
        }
    }

    return QString::fromUtf8(QJsonDocument(root).toJson(QJsonDocument::Compact));
}

// ===========================================================================
// AgShare JSON import (JSON -> store, same schema as importFieldFromJson)
// ===========================================================================
bool FormGPS::storeImportFieldFromJson(const QString &fieldName, const QJsonObject &root)
{
    FieldStore *store = FieldStore::instance();

    QJsonObject field = root["field"].toObject();
    QJsonObject startFix = field["startFix"].toObject();
    double latStart = startFix["lat"].toDouble();
    double lonStart = startFix["lon"].toDouble();
    if (!gpkg::isValidOrigin(latStart, lonStart)) {
        // missing/zero startFix: anchor on the first boundary vertex instead
        const QJsonArray polys = root["boundary"].toObject()["polygons"].toArray();
        const QJsonArray pts = polys.isEmpty() ? QJsonArray()
                                               : polys[0].toObject()["points"].toArray();
        const QJsonArray p0 = pts.isEmpty() ? QJsonArray() : pts[0].toArray();
        if (p0.size() >= 2) {
            latStart = p0[0].toDouble();
            lonStart = p0[1].toDouble();
        }
        if (!gpkg::isValidOrigin(latStart, lonStart)) {
            qWarning() << "storeImportFieldFromJson:" << fieldName << "has no valid origin, refusing import";
            return false;
        }
        qWarning() << "storeImportFieldFromJson:" << fieldName
                   << "invalid startFix, using first boundary point" << latStart << lonStart;
    }
    gpkg::GeoRef ref = gpkg::makeGeoRef(latStart, lonStart);
    auto toLocal = [&ref](double lat, double lon, double &e, double &n) {
        gpkg::toLocal(ref, lat, lon, e, n);
    };

    FieldRecord rec;
    rec.name = fieldName;
    rec.originLat = latStart;
    rec.originLon = lonStart;
    rec.startFixLat = latStart;
    rec.startFixLon = lonStart;
    rec.convergence = field["convergence"].toDouble();
    QJsonObject offs = field["offsets"].toObject();
    rec.offsetE = offs["easting"].toDouble();
    rec.offsetN = offs["northing"].toDouble();
    rec.created = field["date"].toString();
    rec.activeTrackIndex = field["activeTrackIndex"].toInt(-1);

    // Import into the existing field when the name is already known: its
    // geometry is replaced, but its id survives so the jobs already recorded
    // there (by this or another tractor) stay and can be merged into.
    int id = store->fieldIdByName(fieldName);
    if (id > 0) {
        FieldRecord cur;
        store->fieldById(id, cur);
        rec.id = id;
        rec.created = cur.created;               // keep the original date
        rec.settingsJson = cur.settingsJson;     // and the vehicle/tool profile
        if (!store->updateField(rec)) return false;
    } else {
        id = store->createField(rec);
    }
    if (id <= 0) return false;

    // boundary
    QJsonObject boundary = root["boundary"].toObject();
    QJsonArray bndPolygons = boundary["polygons"].toArray();
    QList<BoundaryRec> bs;
    for (const auto &pv : bndPolygons) {
        QJsonObject poly = pv.toObject();
        BoundaryRec b;
        b.driveThru = poly.contains("isDriveThru") ? poly["isDriveThru"].toBool()
                                                   : boundary["isDriveThru"].toBool();
        for (const auto &ptv : poly["points"].toArray()) {
            QJsonArray pt = ptv.toArray();
            if (pt.size() < 2) continue;
            StorePt sp;
            toLocal(pt[0].toDouble(), pt[1].toDouble(), sp.e, sp.n);
            sp.h = pt.size() > 2 ? pt[2].toDouble() : 0;
            b.pts.append(sp);
        }
        if (!b.pts.isEmpty()) bs.append(b);
    }
    store->saveBoundaries(id, bs);
    if (!bs.isEmpty()) {
        const QVector<StorePt> &pts = bs[0].pts;
        double area = -10;
        if (pts.size() >= 4) {
            double a = 0; int j = pts.size() - 1;
            for (int i = 0; i < pts.size(); j = i++)
                a += (pts[j].e + pts[i].e) * (pts[j].n - pts[i].n);
            area = std::fabs(a) / 2.0;
        }
        store->setFieldArea(id, area);
    }

    // flags
    QList<FlagRec> fls;
    for (const auto &fv : root["flags"].toArray()) {
        QJsonObject fl = fv.toObject();
        FlagRec f;
        f.lat = fl["lat"].toDouble(); f.lon = fl["lon"].toDouble();
        f.e = fl["easting"].toDouble(); f.n = fl["northing"].toDouble();
        f.heading = fl["heading"].toDouble();
        f.color = fl["color"].toInt(); f.flagId = fl["id"].toInt();
        f.notes = fl["notes"].toString();
        fls.append(f);
    }
    store->saveFlags(id, fls);

    // tracks
    QList<TrackRec> trs;
    for (const auto &tv : root["tracks"].toArray()) {
        QJsonObject tk = tv.toObject();
        TrackRec t;
        t.name = tk["name"].toString();
        t.heading = tk["heading"].toDouble();
        QJsonObject pta = tk["ptA"].toObject();
        QJsonObject ptb = tk["ptB"].toObject();
        t.ptA = StorePt{ pta["easting"].toDouble(), pta["northing"].toDouble(), 0 };
        t.ptB = StorePt{ ptb["easting"].toDouble(), ptb["northing"].toDouble(), 0 };
        t.nudge = tk["nudgeDistance"].toDouble();
        t.mode = tk["mode"].toInt();
        t.visible = tk["isVisible"].toBool();
        for (const auto &cpv : tk["curvePts"].toArray()) {
            QJsonArray cp = cpv.toArray();
            if (cp.size() < 2) continue;
            StorePt sp;
            toLocal(cp[0].toDouble(), cp[1].toDouble(), sp.e, sp.n);
            sp.h = cp.size() > 2 ? cp[2].toDouble() : 0;
            t.curvePts.append(sp);
        }
        trs.append(t);
    }
    store->saveTracks(id, trs);

    // Phase 3: per-job parsers (src = a job object, or root for legacy JSON)
    // Sections carry the tractor that recorded them: new payloads group them
    // by uuid, old ones have a flat list and belong to this machine.
    auto parseSections = [](const QJsonObject &src) {
        QList<PatchGroupRec> groups;
        QJsonObject sections = src["sections"].toObject();
        auto parseOne = [](const QJsonArray &section, PatchRec &p) {
            if (section.size() < 4) return false;
            QJsonArray cv = section[0].toArray();
            auto toByte = [](double c) { return c > 1.0 ? qBound(0, (int)std::lround(c), 255)
                                                       : qBound(0, (int)std::lround(c * 255.0), 255); };
            p.color = 0xFF000000u | (toByte(cv[0].toDouble()) << 16)
                    | (toByte(cv[1].toDouble()) << 8) | toByte(cv[2].toDouble());
            for (int i = 1; i < section.size(); i++) {
                if (section[i].isObject()) continue;
                QJsonArray tri = section[i].toArray();
                if (tri.size() < 2) continue;
                p.strip.append(QPointF(tri[0].toDouble(), tri[1].toDouble()));
            }
            if (section.last().isObject()) {
                const QJsonObject a = section.last().toObject();
                p.colorIndex = a.contains("colorIndex") ? a["colorIndex"].toInt() : -2;
                p.captureMs = a.contains("captureMs")
                    ? qint64(a["captureMs"].toDouble()) : 0;
                p.yieldSource = a["yieldSource"].toInt();
                if (a.contains("yieldCenHa")) {
                    p.hasYield = true;
                    p.pulseCount = a["pulseCount"].toInt();
                    p.periodMs = a["periodMs"].toDouble();
                    p.speedKph = a["speedKph"].toDouble();
                    p.yieldCenHa = a["yieldCenHa"].toDouble();
                    p.massKg = a["massKg"].toDouble();
                    p.areaM2 = a["areaM2"].toDouble();
                    p.cropIndex = a["cropIndex"].toInt(-1);
                    p.yieldDelayMs = a["yieldDelayMs"].toInt();
                    p.moisture = a["moisture"].toDouble();
                }
            }
            return !p.strip.isEmpty();
        };
        for (const auto &gv : sections["groups"].toArray()) {
            QJsonObject g = gv.toObject();
            PatchGroupRec rec;
            rec.tractorUuid = g["uuid"].toString();
            if (rec.tractorUuid.isEmpty()) rec.tractorUuid = FieldStore::localTractorUuid();
            for (const auto &sv : g["sections"].toArray()) {
                PatchRec p;
                if (parseOne(sv.toArray(), p)) rec.patches.append(p);
            }
            if (!rec.patches.isEmpty()) groups.append(rec);
        }
        // pre-group format: one flat list, recorded by this machine
        QJsonArray flat = sections["sections"].toArray();
        if (!flat.isEmpty()) {
            PatchGroupRec rec;
            rec.tractorUuid = FieldStore::localTractorUuid();
            for (const auto &sv : flat) {
                PatchRec p;
                if (parseOne(sv.toArray(), p)) rec.patches.append(p);
            }
            if (!rec.patches.isEmpty()) groups.append(rec);
        }
        return groups;
    };
    auto parseYield = [&toLocal](const QJsonObject &src) {
        struct Cmd { int type, index, start, end; double lx, ly, rx, ry; };
        struct Rec {
            int pulse = 0;
            double period = 0, speed = 0, yieldCen = 0, mass = 0;
            qint64 capture = 0;
            QVector<Cmd> cmds;
        };
        auto pt = [&toLocal](const QJsonValue &v, double &e, double &n) {
            const QJsonArray a = v.toArray();
            if (a.size() < 2) return;
            toLocal(a[0].toDouble(), a[1].toDouble(), e, n);   // [lat, lon]
        };

        QVector<Rec> recs;
        const QJsonObject yieldData = src["yieldData"].toObject();
        for (const auto &sv : yieldData["samples"].toArray()) {
            const QJsonObject sj = sv.toObject();
            Rec r;
            r.pulse = sj["pulseCount"].toInt();
            r.capture = sj["captureMs"].toVariant().toLongLong();
            r.period = sj["periodMs"].toDouble();
            r.speed = sj["speedKph"].toDouble();
            r.yieldCen = sj["yieldCenHa"].toDouble();
            r.mass = sj["massKg"].toDouble();
            for (const auto &stv : sj["strips"].toArray()) {
                const QJsonObject st = stv.toObject();
                Cmd c;
                c.type = st["type"].toInt();
                c.index = st["index"].toInt();
                c.start = st["startSection"].toInt();
                c.end = st["endSection"].toInt();
                pt(st["left"], c.lx, c.ly);
                pt(st["right"], c.rx, c.ry);
                r.cmds.append(c);
            }
            recs.append(r);
        }

        struct Prev { double lx = 0, ly = 0, rx = 0, ry = 0; bool has = false; };
        struct Quad {
            int type, index;
            double lx0, ly0, rx0, ry0, lx1, ly1, rx1, ry1;
            double area;
        };
        auto quadArea = [](double lx0, double ly0, double rx0, double ry0,
                           double lx1, double ly1, double rx1, double ry1) {
            const double cross = lx0 * ry0 - rx0 * ly0
                               + rx0 * ry1 - rx1 * ry0
                               + rx1 * ly1 - lx1 * ry1
                               + lx1 * ly0 - lx0 * ly1;
            return std::fabs(cross) * 0.5;
        };

        QList<PatchRec> out;
        QHash<QString, Prev> chains;
        int lastPulse = -1;
        for (const Rec &rec : recs) {
            bool gap = false;
            if (lastPulse >= 0) {
                int diff = rec.pulse - lastPulse;
                if (rec.pulse < lastPulse) diff = rec.pulse + 65536 - lastPulse;
                if (diff > 2) gap = true;
            }
            const bool stopped = rec.period <= 0.0 || rec.speed < 1.0;
            if (gap || stopped) chains.clear();
            lastPulse = rec.pulse;
            if (stopped || rec.cmds.isEmpty()) continue;

            QVector<Quad> quads;
            double totalArea = 0.0;
            for (const Cmd &c : rec.cmds) {
                const QString key = QStringLiteral("%1:%2").arg(c.type).arg(c.index);
                Prev &prev = chains[key];
                if (prev.has) {
                    Quad q;
                    q.type = c.type; q.index = c.index;
                    q.lx0 = prev.lx; q.ly0 = prev.ly; q.rx0 = prev.rx; q.ry0 = prev.ry;
                    q.lx1 = c.lx; q.ly1 = c.ly; q.rx1 = c.rx; q.ry1 = c.ry;
                    q.area = quadArea(q.lx0, q.ly0, q.rx0, q.ry0,
                                      q.lx1, q.ly1, q.rx1, q.ry1);
                    totalArea += q.area;
                    quads.append(q);
                }
                prev.lx = c.lx; prev.ly = c.ly;
                prev.rx = c.rx; prev.ry = c.ry;
                prev.has = true;
            }
            if (quads.isEmpty() || totalArea <= 0.0) continue;

            for (const Quad &q : quads) {
                PatchRec p;
                p.strip = { QPointF(q.lx0, q.ly0), QPointF(q.rx0, q.ry0),
                            QPointF(q.lx1, q.ly1), QPointF(q.rx1, q.ry1) };
                p.hasYield = true;
                p.captureMs = rec.capture;
                p.pulseCount = rec.pulse;
                p.periodMs = rec.period;
                p.speedKph = rec.speed;
                p.yieldCenHa = rec.yieldCen;
                p.areaM2 = q.area;
                p.massKg = rec.mass > 0.0 ? rec.mass * q.area / totalArea
                                          : rec.yieldCen * q.area / 100.0;
                p.colorIndex = q.type == 0 ? q.index : -1;
                p.yieldSource = 2;
                p.cropIndex = -1;
                out.append(p);
            }
        }
        return out;
    };
    auto parseContour = [&toLocal](const QJsonObject &src) {
        QList<ContourRec> cs;
        for (const auto &sv : src["contour"].toArray()) {
            QJsonObject strip = sv.toObject();
            ContourRec c;
            for (const auto &ptv : strip["points"].toArray()) {
                QJsonArray pt = ptv.toArray();
                if (pt.size() < 2) continue;
                StorePt sp;
                toLocal(pt[0].toDouble(), pt[1].toDouble(), sp.e, sp.n);
                sp.h = pt.size() > 2 ? pt[2].toDouble() : 0;
                c.pts.append(sp);
            }
            if (!c.pts.isEmpty()) cs.append(c);
        }
        return cs;
    };

    // headland
    QList<HeadlandRec> hs;
    int hidx = 0;
    for (const auto &pv : root["headland"].toArray()) {
        QJsonObject poly = pv.toObject();
        HeadlandRec h;
        h.boundaryIndex = hidx++;
        for (const auto &ptv : poly["points"].toArray()) {
            QJsonArray pt = ptv.toArray();
            if (pt.size() < 2) continue;
            StorePt sp;
            toLocal(pt[0].toDouble(), pt[1].toDouble(), sp.e, sp.n);
            sp.h = pt.size() > 2 ? pt[2].toDouble() : 0;
            h.pts.append(sp);
        }
        if (!h.pts.isEmpty()) hs.append(h);
    }
    store->saveHeadlands(id, hs);

    // headLines
    QList<HeadlineRec> hls;
    for (const auto &hv : root["headLines"].toArray()) {
        QJsonObject hl = hv.toObject();
        HeadlineRec h;
        h.name = hl["name"].toString();
        h.moveDistance = hl["moveDistance"].toDouble();
        h.mode = hl["mode"].toInt();
        h.aPoint = hl["aPoint"].toInt();
        for (const auto &ptv : hl["points"].toArray()) {
            QJsonArray pt = ptv.toArray();
            if (pt.size() < 2) continue;
            StorePt sp;
            toLocal(pt[0].toDouble(), pt[1].toDouble(), sp.e, sp.n);
            sp.h = pt.size() > 2 ? pt[2].toDouble() : 0;
            h.pts.append(sp);
        }
        hls.append(h);
    }
    store->saveHeadlines(id, hls);

    // tram
    QJsonObject tram = root["tram"].toObject();
    TramRec tr;
    auto pts2 = [&toLocal](const QJsonArray &arr) {
        QVector<QPointF> out;
        for (const auto &ptv : arr) {
            QJsonArray pt = ptv.toArray();
            if (pt.size() < 2) continue;
            double e, n;
            toLocal(pt[0].toDouble(), pt[1].toDouble(), e, n);
            out.append(QPointF(e, n));
        }
        return out;
    };
    tr.outer = pts2(tram["outer"].toArray());
    tr.inner = pts2(tram["inner"].toArray());
    for (const auto &lv : tram["lines"].toArray())
        tr.lines.append(pts2(lv.toArray()));
    store->saveTram(id, tr);

    // recPath + recFiles parser. includeNamedFiles=false leaves the root-level
    // recFiles to the named-path import below (they are field-level, not one
    // job's session data).
    auto parseRecPaths = [&toLocal](const QJsonObject &src, bool includeNamedFiles = true) {
        QList<RecPathRec> rps;
        auto parseRec = [&toLocal](const QJsonObject &obj, const QString &name) {
            RecPathRec rp;
            rp.name = name;
            for (const auto &ptv : obj["points"].toArray()) {
                QJsonArray pt = ptv.toArray();
                if (pt.size() < 5) continue;
                RecPathPtRec p;
                toLocal(pt[0].toDouble(), pt[1].toDouble(), p.e, p.n);
                p.heading = pt[2].toDouble();
                p.speed = pt[3].toDouble();
                p.work = pt[4].toBool();
                rp.pts.append(p);
            }
            return rp;
        };
        QJsonObject recPath = src["recPath"].toObject();
        if (!recPath.isEmpty()) rps.append(parseRec(recPath, QStringLiteral("RecPath")));
        if (includeNamedFiles) {
            QJsonObject recFiles = src["recFiles"].toObject();
            for (auto it = recFiles.begin(); it != recFiles.end(); ++it) {
                QString key = it.key();
                if (key.endsWith(".rec")) key.chop(4);
                rps.append(parseRec(it.value().toObject(), key));
            }
        }
        return rps;
    };

    // root-level recFiles are the field's named recorded paths (job_id NULL)
    if (root.contains(QStringLiteral("recFiles"))) {
        QJsonObject onlyFiles;
        onlyFiles["recFiles"] = root["recFiles"];
        for (const RecPathRec &rp : parseRecPaths(onlyFiles))
            store->saveNamedRecPath(id, rp);
    }

    // Phase 3: create jobs and attach per-job session data. New format has a
    // `jobs` array; legacy JSON has root-level session data -> one default job.
    // importJob merges into an existing job (same uuid, or same task name -
    // two tractors doing the same work), so its rows are appended, never
    // replaced: the other tractor's coverage and paths stay.
    auto importJobData = [&](int jobId, const QJsonObject &src) {
        QList<PatchGroupRec> groups = parseSections(src);
        const QList<PatchRec> yieldPatches = parseYield(src);
        // Old payloads carried yield separately from coverage; it is already a
        // swept-patch map, so prefer it when present.
        if (!yieldPatches.isEmpty()) {
            groups.clear();
            PatchGroupRec g;
            g.tractorUuid = FieldStore::localTractorUuid();
            g.patches = yieldPatches;
            groups.append(g);
        }
        for (const PatchGroupRec &g : groups)
            store->appendPatchesFrom(jobId, g.tractorUuid, g.patches, /*dedup=*/true);
        store->appendContours(jobId, parseContour(src));
        store->saveRecPaths(jobId, parseRecPaths(src), /*replace=*/false);
    };
    QJsonArray jobsArr = root["jobs"].toArray();
    if (!jobsArr.isEmpty()) {
        for (const auto &jv : jobsArr) {
            QJsonObject job = jv.toObject();
            JobRec jr;
            jr.fieldId = id;
            jr.uuid = job["uuid"].toString();
            jr.taskName = job["taskName"].toString();
            jr.workType = job["workType"].toString();
            jr.notes = job["notes"].toString();
            jr.status = job["status"].toString(QStringLiteral("done"));
            jr.startedAt = job["startedAt"].toString();
            jr.endedAt = job["endedAt"].toString();
            jr.lastOpenedAt = jr.startedAt;
            jr.areaWorked = job["areaWorked"].toDouble();
            jr.distanceM = job["distanceM"].toDouble();
            if (jr.taskName.isEmpty())
                jr.taskName = QStringLiteral("imported-%1").arg(QDate::currentDate().toString(Qt::ISODate));
            bool created = false;
            int jobId = store->importJob(id, jr, &created);
            if (jobId <= 0) {
                qWarning() << "storeImportFieldFromJson: could not import job" << jr.taskName;
                continue;
            }
            // a merged job has no area of its own yet; rebuildCoverage when it
            // closes, same as a job created by hand
            importJobData(jobId, job);
        }
    } else {
        // legacy root-level session data
        QList<PatchGroupRec> ps = parseSections(root);
        const QList<PatchRec> yieldPatches = parseYield(root);
        if (!yieldPatches.isEmpty()) {
            ps.clear();
            PatchGroupRec g;
            g.tractorUuid = FieldStore::localTractorUuid();
            g.patches = yieldPatches;
            ps.append(g);
        }
        QList<ContourRec> cs = parseContour(root);
        QList<RecPathRec> rps = parseRecPaths(root, /*includeNamedFiles=*/false);
        if (!ps.isEmpty() || !cs.isEmpty() || !rps.isEmpty()) {
            JobRec jr;
            jr.fieldId = id;
            jr.taskName = QStringLiteral("imported-%1").arg(QDate::currentDate().toString(Qt::ISODate));
            jr.workType = QStringLiteral("Unknown");
            jr.notes = QStringLiteral("Imported from legacy field");
            jr.status = QStringLiteral("done");
            int jobId = store->importJob(id, jr);
            if (jobId > 0) {
                for (const PatchGroupRec &g : ps)
                    store->appendPatchesFrom(jobId, g.tractorUuid, g.patches, /*dedup=*/true);
                store->appendContours(jobId, cs);
                store->saveRecPaths(jobId, rps, /*replace=*/false);
            }
        }
    }

    // elevation
    QList<ElevationRowRec> ers;
    QJsonObject elevation = root["elevation"].toObject();
    for (const auto &rv : elevation["rows"].toArray()) {
        QJsonArray row = rv.toArray();
        if (row.size() < 6) continue;
        ElevationRowRec r;
        // rows are [lat, lon, elev, quality, easting, northing, heading, roll]
        r.e = row[4].toDouble();
        r.n = row[5].toDouble();
        r.elev = row[2].toDouble();
        r.quality = row[3].toInt();
        r.heading = row.size() > 6 ? row[6].toDouble() : 0;
        r.roll = row.size() > 7 ? row[7].toDouble() : 0;
        ers.append(r);
    }
    // the imported elevation grid replaces the one already stored
    store->clearElevation(id);
    store->appendElevation(id, ers);

    // Do NOT set m_storeFieldId here: the currently open field must keep its
    // id so field_open() saves it correctly before switching. FileOpenField
    // sets m_storeFieldId when the imported field is actually opened.
    invalidateFieldListCache();
    return true;
}
