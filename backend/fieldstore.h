// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
//
// Phase 1: single shared GeoPackage store for all fields (and, in phase 2,
// satellite tiles). See claudedocs/geopackage_migration_plan.md.
//
// Threading model: one dedicated writer thread owns the only write
// connection (WAL mode). All mutations go through submitWrite()/
// submitWriteSync() and run inside a transaction. Readers use their own
// per-thread connections via withReadDb().
#ifndef FIELDSTORE_H
#define FIELDSTORE_H

#include <QObject>
#include <QPointF>
#include <QVector>
#include <QByteArray>
#include <QString>
#include <QList>
#include <QStringList>
#include <QVariantMap>
#include <QThread>
#include <QMutex>
#include <QWaitCondition>
#include <QSqlDatabase>
#include <functional>

// ---------------------------------------------------------------------------
// GeoPackage geometry codec (GPKG binary header + WKB, little endian) and
// the AOG local-plane <-> WGS84 conversion (same formulas as CNMEA, but pure
// and parameterised by the field origin so any field can be converted).
namespace gpkg {

enum GeomType { Point = 1, LineString = 2, Polygon = 3, MultiPolygon = 6 };

QByteArray encodePoint(double x, double y, int srsId = 4326);
QByteArray encodeLineString(const QVector<QPointF> &pts, int srsId = 4326);
// rings[0] = exterior, further rings = holes; rings are auto-closed
QByteArray encodePolygon(const QVector<QVector<QPointF>> &rings, int srsId = 4326);
// polygons[i] follows the same ring convention as encodePolygon
QByteArray encodeMultiPolygon(const QVector<QVector<QVector<QPointF>>> &polygons, int srsId = 4326);
// decoded geometry: points -> rings[0] has 1 point, lines -> 1 ring,
// polygons -> one ring per ring; MultiPolygon -> every ring of every polygon,
// in order (ring groups are delimited by the polygon part)
bool decode(const QByteArray &blob, GeomType &type, QVector<QVector<QPointF>> &rings, int &srsId);

struct GeoRef {
    double latStart = 0;
    double lonStart = 0;
    double mPerDegreeLat = 0;
};

GeoRef makeGeoRef(double latStart, double lonStart);
double mPerDegreeLon(double lat);
QPointF toWgs(const GeoRef &ref, double easting, double northing); // -> (lon, lat)
void toLocal(const GeoRef &ref, double lat, double lon, double &easting, double &northing);
// false for (0,0)-ish or out-of-range origins (no GPS fix / sim never positioned)
bool isValidOrigin(double lat, double lon);

} // namespace gpkg

// ---------------------------------------------------------------------------
struct FieldRecord {
    int id = -1;
    QString name;
    double originLat = 0, originLon = 0;
    double convergence = 0;
    double offsetE = 0, offsetN = 0;
    double startFixLat = 0, startFixLon = 0;
    int activeTrackIndex = -1;
    double area = -10;          // m^2, -10 = no boundary (legacy convention)
    QString settingsJson;
    QString legacyDir;          // source txt folder for imported fields
    QString created, modified;  // ISO timestamps
};

struct FieldSummary {
    int id = -1;
    QString name;
    double latitude = 0, longitude = 0;
    double area = -10;
    bool hasBoundary = false;
};

// ---------------------------------------------------------------------------
// Entity records. Coordinates are in the AOG local plane (easting/northing,
// metres relative to the field origin); the store converts to WGS84 for the
// GeoPackage geometry columns and back on load. Patch strips keep a lossless
// local-coordinate blob so coverage can be reloaded without re-triangulation.
struct StorePt { double e = 0, n = 0, h = 0; };

struct BoundaryRec { bool driveThru = false; QVector<StorePt> pts; };
struct TrackRec {
    QString name; int mode = 0; double heading = 0;
    StorePt ptA, ptB; double nudge = 0; bool visible = true;
    QVector<StorePt> curvePts;
};
struct FlagRec {
    double lat = 0, lon = 0, e = 0, n = 0, heading = 0;
    int color = 0; int flagId = 0; QString notes;
};
struct PatchRec {
    quint32 color = 0;           // QRgb; legacy fallback / export colour
    QVector<QPointF> strip;      // local e/n vertices, alternating left/right
    bool hasYield = false;       // yield_cen_ha is not NULL
    qint64 captureMs = 0;        // end of the measurement window (delay-corrected)
    int pulseCount = 0;
    int colorIndex = -2;         // -2 legacy, -1 zone, >=0 triStrip/section index
    int cropIndex = -1;
    int yieldSource = 0;         // 0 none, 1 sensor, 2 import
    int yieldDelayMs = 0;
    double periodMs = 0;
    double speedKph = 0;
    double yieldCenHa = 0;
    double massKg = 0;
    double areaM2 = 0;
    double moisture = 0;
};
// One tractor's share of a job's coverage. Grouped by origin machine so an
// export can hand the server each tractor's strips separately: after a merge
// the server holds coverage from several machines in one job.
struct PatchGroupRec { QString tractorUuid; QList<PatchRec> patches; };
struct ContourRec { QVector<StorePt> pts; };
struct HeadlandRec { int boundaryIndex = 0; QVector<StorePt> pts; };
struct HeadlineRec { QString name; int mode = 0; double moveDistance = 0; int aPoint = 0; QVector<StorePt> pts; };
struct TramRec { QVector<QPointF> outer, inner; QVector<QVector<QPointF>> lines; };
struct RecPathPtRec { double e = 0, n = 0, heading = 0, speed = 0; bool work = false; };
struct RecPathRec { QString name; QVector<RecPathPtRec> pts; };
struct ElevationRowRec { double e = 0, n = 0, elev = 0; int quality = 0; double heading = 0, roll = 0; };

// Phase 3: a Job is one work session against a field. Persistent geometry
// (boundary/headland/tracks/flags/tram/headlines/elevation) stays on the
// field; coverage/yield/contours/recpaths are per-job.
struct JobRec {
    int id = -1;
    int fieldId = -1;
    QString uuid;   // stable identity across export/import and server merge
    QString taskName, workType, notes;
    QString startedAt, endedAt, lastOpenedAt;   // ISO timestamps
    QString status = QStringLiteral("in_progress");  // in_progress | done
    double areaWorked = 0;
    double distanceM = 0;
};
struct JobSummary {
    int id = -1;
    int fieldId = -1;
    QString taskName, workType, lastOpenedAt, startedAt, status;
    double areaWorked = 0;
};

class FieldStore : public QObject
{
    Q_OBJECT
public:
    // export paging: how many coverage strips one JSON section group carries
    static constexpr int kSectionsPerGroup = 10;

    static FieldStore *instance();

    // public ctor/dtor so tests (and future per-file stores) can create
    // instances directly; the app uses instance()
    explicit FieldStore(QObject *parent = nullptr);
    ~FieldStore() override;

    // Opens (creating if needed) the GeoPackage, applies pragmas and the
    // full schema, starts the writer thread. Safe to call once at startup.
    bool open(const QString &filePath);
    void close();
    bool isOpen() const;
    QString filePath() const;

    // Queue a mutation on the writer thread; runs in its own transaction.
    void submitWrite(std::function<bool(QSqlDatabase &)> job);
    // Same, but blocks until done; returns the job's result. Must NOT be
    // called from the writer thread itself.
    bool submitWriteSync(std::function<bool(QSqlDatabase &)> job);

    // Run fn with a read-only connection belonging to the calling thread.
    bool withReadDb(const std::function<bool(QSqlDatabase &)> &fn);

    // ---- fields table (synchronous; called on field create/open/list) ----
    int createField(const FieldRecord &rec);          // returns id, -1 on error
    int fieldIdByName(const QString &name);           // -1 if absent
    bool fieldById(int id, FieldRecord &out);
    bool updateField(const FieldRecord &rec);         // by rec.id
    bool deleteField(int id);                         // cascades to children
    QList<FieldSummary> fieldSummaries();
    bool setFieldArea(int id, double area);
    bool setFieldSettingsJson(int id, const QString &json);

    // app-level key/value (migration flags etc.)
    bool setMeta(const QString &key, const QString &value);
    QString meta(const QString &key);

    // ---- Phase 3: jobs (work sessions) ----
    int createJob(int fieldId, const JobRec &rec);
    // Import path: find the job an imported payload entry belongs to, or
    // create it. Matching is by uuid first, then by task name inside the
    // field - two tractors may name the same work identically and their
    // coverage belongs in one job. Reusing a job sums its work totals with
    // rec's and keeps the earliest start / latest end. *created reports
    // whether a new row was inserted.
    int importJob(int fieldId, JobRec rec, bool *created = nullptr);
    QList<JobSummary> jobsForField(int fieldId);   // most-recent first
    bool jobById(int id, JobRec &out);
    bool updateJob(const JobRec &rec);
    bool deleteJob(int id);
    int lastJob(int fieldId);                      // -1 if none
    int ensureDefaultJob(int fieldId);             // migration: imported job
    // base, or base_2, base_3... if the field already has a job named base
    QString uniqueTaskName(int fieldId, const QString &base);
    // distinct non-empty work types used by any job (for suggestions)
    QStringList distinctWorkTypes();

    // Phase 3: friendly layer names for QGIS - one VIEW per field layer and
    // per job coverage, registered in gpkg_contents. fieldId 0 = all fields.
    bool rebuildGisViews(int fieldId = 0);

    // Phase 1 (3.7): consistent backup copy (VACUUM INTO) + integrity check
    bool backupTo(const QString &destPath);
    // Recompute real WGS84 extents/last_change of gpkg_contents, raw tables
    // and registered QGIS views (full scan; called at clean shutdown so the
    // file opens cleanly in QGIS)
    bool refreshGpkgContents();
    bool integrityOk();

    // ---- entities: save* replaces all rows in one transaction, append* adds
    // rows. Field-level entities key by fieldId; per-job entities (patches,
    // contours, recpaths, yield) key by jobId. ----
    bool saveBoundaries(int fieldId, const QList<BoundaryRec> &recs);
    QList<BoundaryRec> loadBoundaries(int fieldId);
    bool saveTracks(int fieldId, const QList<TrackRec> &recs);
    QList<TrackRec> loadTracks(int fieldId);
    bool saveFlags(int fieldId, const QList<FlagRec> &recs);
    QList<FlagRec> loadFlags(int fieldId);
    // dedup only for imports: skips strips this job already holds, so a
    // re-imported payload does not double the coverage. The live recording
    // path leaves it off - there a repeat is real work, not a duplicate.
    bool appendPatches(int jobId, const QList<PatchRec> &recs, bool dedup = false);
    // Same, but the strips are stamped with the machine they came from.
    // Live recording uses appendPatches (local tractor); imports use this so
    // another tractor's coverage keeps its origin.
    bool appendPatchesFrom(int jobId, const QString &tractorUuid,
                           const QList<PatchRec> &recs, bool dedup = false);
    QList<PatchRec> loadPatches(int jobId);
    // Streaming variant for field open: hands each patch to fn in order
    // without ever holding the whole decoded list in memory. fn may move
    // fields it keeps out of rec. Returns false only if the query failed.
    bool forEachPatch(int jobId, const std::function<bool(PatchRec &)> &fn);
    struct PatchGeometryStats { int patchCount = 0; qint64 pointCount = 0; };
    // Cheap length-only query used to reserve the coverage buffers before
    // decoding any strip.
    bool patchGeometryStats(int jobId, PatchGeometryStats &out);
    // Coverage of a job split by the tractor that recorded it, in patch order
    QList<PatchGroupRec> loadPatchGroups(int jobId);
    // This machine's stable id (serverImport/tractorUuid in the ini, created
    // on first use). The app installs the persisted value at startup via
    // setLocalTractorUuid; without it a random id is generated and kept for
    // the life of the process (unit tests, tools).
    static QString localTractorUuid();
    static void setLocalTractorUuid(const QString &uuid);
    bool appendContours(int jobId, const QList<ContourRec> &recs);
    QList<ContourRec> loadContours(int jobId);
    bool saveHeadlands(int fieldId, const QList<HeadlandRec> &recs);
    QList<HeadlandRec> loadHeadlands(int fieldId);
    bool saveHeadlines(int fieldId, const QList<HeadlineRec> &recs);
    QList<HeadlineRec> loadHeadlines(int fieldId);
    bool saveTram(int fieldId, const TramRec &rec);
    TramRec loadTram(int fieldId);
    // replace=false appends, so importing a second tractor's session into a
    // shared job merges its paths instead of dropping the first one's
    bool saveRecPaths(int jobId, const QList<RecPathRec> &recs, bool replace = true);
    QList<RecPathRec> loadRecPaths(int jobId);
    // Named recorded paths belong to the field (job_id NULL): they survive
    // job changes and keep their name. Saving the same name replaces it.
    bool saveNamedRecPath(int fieldId, const RecPathRec &rec);
    QList<RecPathRec> loadNamedRecPaths(int fieldId);
    QStringList namedRecPathNames(int fieldId);
    bool deleteNamedRecPath(int fieldId, const QString &name);
    bool appendElevation(int fieldId, const QList<ElevationRowRec> &recs);
    QList<ElevationRowRec> loadElevation(int fieldId);
    // drop a field's elevation rows (import replaces them wholesale)
    bool clearElevation(int fieldId);

    // delete a job's coverage/contour/yield/recpath rows (deleteAppliedArea)
    bool clearCoverage(int jobId);
    // Phase 3: dissolve the job's coverage patches into one MULTIPOLYGON for
    // GIS (one row per job, rebuilt when the job closes)
    bool rebuildCoverage(int jobId);
    struct CoverageInfo { bool present = false; int patchCount = 0; double areaM2 = 0; };
    CoverageInfo coverageInfo(int jobId);
    // one-time backfill: build coverage for finished jobs that predate it
    int rebuildMissingCoverage();

    // ---- Phase 2: satellite tiles (XYZ in, TMS row stored) ----
    QByteArray tileData(int z, int x, int y);
    void insertTile(int z, int x, int y, const QByteArray &data);
    qint64 tilesSize();
    void trimTiles(qint64 maxBytes);   // FIFO eviction by insertion order
    // one-time import of the legacy QtLocation flat-file tile cache
    int importFlatTileCache(const QString &cacheRoot);

private:
    bool ensureSchema(QSqlDatabase &db);
    // aog_meta.schema_version driven, sequential; also refreshes extents
    bool applyMigrations(QSqlDatabase &db);
    // real WGS84 extents + last_change for gpkg_contents, raw tables and
    // registered views (full scan; only after a migration and at clean shutdown)
    bool refreshContents(QSqlDatabase &db);
    // cheap: mark a table as changed without rescanning its geometries
    static void touchContents(QSqlDatabase &db, const char *table);
    static bool execSql(QSqlDatabase &db, const QString &sql);

    static FieldStore *s_instance;

    QString m_filePath;
    QThread m_writerThread;
    QObject *m_writer = nullptr;      // lives in m_writerThread
    QString m_writeConnName;
    bool m_open = false;

    QMutex m_readConnMutex;
    QStringList m_readConnNames;
};

#endif // FIELDSTORE_H