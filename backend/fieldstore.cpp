// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
#include "fieldstore.h"

#include <QSqlQuery>
#include <QSqlError>
#include <QSqlRecord>
#include <QDataStream>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QSemaphore>
#include <QDateTime>
#include <QDate>
#include <QDebug>
#include <QtMath>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QUuid>
#include <QSet>
#include <QHash>
#include <cmath>

#include <clipper2/clipper.h>
#include <cstring>
#include <QtEndian>

// ===========================================================================
// gpkg codec
// ===========================================================================
namespace gpkg {

static const quint8 kMagic0 = 'G';
static const quint8 kMagic1 = 'P';
static const quint8 kVersion = 0;
// GeoPackageBinaryHeader flags: bit0 = little-endian header, bits1-3 =
// envelope indicator (0, none), bit4 = empty geometry. The WKB follows, so
// the empty bit must stay clear.
static const quint8 kFlags = 0x01;

QByteArray encodePoint(double x, double y, int srsId)
{
    QByteArray ba;
    QDataStream ds(&ba, QIODevice::WriteOnly);
    ds.setByteOrder(QDataStream::LittleEndian);
    ds << kMagic0 << kMagic1 << kVersion << kFlags;
    ds << (qint32)srsId;
    ds << (quint8)1;          // WKB little endian
    ds << (quint32)Point;
    ds << x << y;
    return ba;
}

QByteArray encodeLineString(const QVector<QPointF> &pts, int srsId)
{
    QByteArray ba;
    QDataStream ds(&ba, QIODevice::WriteOnly);
    ds.setByteOrder(QDataStream::LittleEndian);
    ds << kMagic0 << kMagic1 << kVersion << kFlags;
    ds << (qint32)srsId;
    ds << (quint8)1;
    ds << (quint32)LineString;
    ds << (quint32)pts.size();
    for (const QPointF &p : pts) ds << p.x() << p.y();
    return ba;
}

QByteArray encodePolygon(const QVector<QVector<QPointF>> &rings, int srsId)
{
    QByteArray ba;
    QDataStream ds(&ba, QIODevice::WriteOnly);
    ds.setByteOrder(QDataStream::LittleEndian);
    ds << kMagic0 << kMagic1 << kVersion << kFlags;
    ds << (qint32)srsId;
    ds << (quint8)1;
    ds << (quint32)Polygon;
    ds << (quint32)rings.size();
    for (const QVector<QPointF> &ring : rings) {
        QVector<QPointF> closed = ring;
        if (!closed.isEmpty() && closed.first() != closed.last())
            closed.append(closed.first());
        ds << (quint32)closed.size();
        for (const QPointF &p : closed) ds << p.x() << p.y();
    }
    return ba;
}

QByteArray encodeMultiPolygon(const QVector<QVector<QVector<QPointF>>> &polygons, int srsId)
{
    QByteArray ba;
    QDataStream ds(&ba, QIODevice::WriteOnly);
    ds.setByteOrder(QDataStream::LittleEndian);
    ds << kMagic0 << kMagic1 << kVersion << kFlags;
    ds << (qint32)srsId;
    ds << (quint8)1;              // WKB byte order of the MultiPolygon
    ds << (quint32)MultiPolygon;
    ds << (quint32)polygons.size();
    for (const QVector<QVector<QPointF>> &rings : polygons) {
        ds << (quint8)1;          // every part repeats the byte order
        ds << (quint32)Polygon;
        ds << (quint32)rings.size();
        for (const QVector<QPointF> &ring : rings) {
            QVector<QPointF> closed = ring;
            if (!closed.isEmpty() && closed.first() != closed.last())
                closed.append(closed.first());
            ds << (quint32)closed.size();
            for (const QPointF &p : closed) ds << p.x() << p.y();
        }
    }
    return ba;
}

namespace {

inline quint32 readU32LE(const uchar *p)
{
    quint32 v;
    std::memcpy(&v, p, sizeof(v));
    return qFromLittleEndian(v);
}

inline qint32 readI32LE(const uchar *p)
{
    qint32 v;
    std::memcpy(&v, p, sizeof(v));
    return qFromLittleEndian(v);
}

inline double readF64LE(const uchar *p)
{
    quint64 v;
    std::memcpy(&v, p, sizeof(v));
    v = qFromLittleEndian(v);
    double d;
    std::memcpy(&d, &v, sizeof(d));
    return d;
}

// Fast path for the blobs this application writes: GeoPackage header with a
// little-endian, envelope-less WKB Point/LineString/Polygon. Avoids
// QDataStream operator>> overhead per coordinate, which dominated coverage
// load time on weak CPUs.
// Returns 1 = decoded, 0 = invalid/truncated, -1 = not applicable (fall back).
int decodeFastLE(const QByteArray &blob, GeomType &type,
                 QVector<QVector<QPointF>> &rings, int &srsId)
{
    const int size = blob.size();
    if (size < 8) return -1;
    const uchar *d = reinterpret_cast<const uchar *>(blob.constData());
    if (d[0] != kMagic0 || d[1] != kMagic1) return -1;
    const quint8 flags = d[3];
    const bool headerLE = (flags & 0x01) || ((flags & 0x11) == 0x10);
    const int envInd = (flags >> 1) & 0x07;
    if (!headerLE || envInd != 0) return -1;
    if (size < 13) return 0;

    int pos = 8;
    srsId = readI32LE(d + pos);
    pos += 4;
    if (pos >= size) return 0;
    const quint8 wkbOrder = d[pos++];
    if (wkbOrder != 1) return -1;   // big-endian WKB: use the generic decoder
    if (pos + 4 > size) return 0;
    const quint32 wkbType = readU32LE(d + pos);
    pos += 4;
    if (wkbType != Point && wkbType != LineString && wkbType != Polygon)
        return -1;                  // MultiPolygon etc. are rare here

    auto readPoint = [&](QPointF &out) -> bool {
        if (pos + 16 > size) return false;
        out = QPointF(readF64LE(d + pos), readF64LE(d + pos + 8));
        pos += 16;
        return true;
    };

    if (wkbType == Point) {
        type = Point;
        QPointF p;
        if (!readPoint(p)) return 0;
        rings.append(QVector<QPointF>{ p });
        return 1;
    }

    auto readRing = [&](quint32 n, QVector<QPointF> &out) -> bool {
        // Each point is 16 bytes; bound the allocation by the blob size.
        if (static_cast<quint64>(n) > static_cast<quint64>(size - pos) / 16)
            return false;
        out.resize(static_cast<int>(n));
        for (quint32 i = 0; i < n; ++i) {
            if (pos + 16 > size) return false;
            out[static_cast<int>(i)] = QPointF(readF64LE(d + pos), readF64LE(d + pos + 8));
            pos += 16;
        }
        return true;
    };

    if (wkbType == LineString) {
        type = LineString;
        if (pos + 4 > size) return 0;
        const quint32 n = readU32LE(d + pos);
        pos += 4;
        QVector<QPointF> pts;
        if (!readRing(n, pts)) return 0;
        rings.append(std::move(pts));
        return 1;
    }

    type = Polygon;
    if (pos + 4 > size) return 0;
    const quint32 nr = readU32LE(d + pos);
    pos += 4;
    if (static_cast<quint64>(nr) > static_cast<quint64>(size - pos) / 4)
        return 0;
    rings.reserve(static_cast<int>(nr));
    for (quint32 r = 0; r < nr; ++r) {
        if (pos + 4 > size) return 0;
        const quint32 n = readU32LE(d + pos);
        pos += 4;
        QVector<QPointF> ring;
        if (!readRing(n, ring)) return 0;
        rings.append(std::move(ring));
    }
    return 1;
}

} // namespace

bool decode(const QByteArray &blob, GeomType &type, QVector<QVector<QPointF>> &rings, int &srsId)
{
    rings.clear();
    const int fast = decodeFastLE(blob, type, rings, srsId);
    if (fast >= 0) {
        if (fast == 0) rings.clear();
        return fast == 1;
    }
    rings.clear();
    if (blob.size() < 8) return false;
    QDataStream ds(blob);
    ds.setByteOrder(QDataStream::LittleEndian);
    quint8 m0, m1, ver, flags;
    ds >> m0 >> m1 >> ver >> flags;
    if (m0 != kMagic0 || m1 != kMagic1) return false;

    // Older AOG builds wrote flags=0x10 for a little-endian header with no
    // envelope and real WKB; accept that legacy combination as well.
    const bool legacyFlags = (flags & 0x11) == 0x10;
    ds.setByteOrder((flags & 0x01) || legacyFlags ? QDataStream::LittleEndian
                                                  : QDataStream::BigEndian);
    qint32 srs; ds >> srs;
    srsId = srs;
    int envInd = (flags >> 1) & 0x07;
    static const int envDoubles[] = {0, 4, 6, 6, 8};
    if (envInd > 4) return false;
    for (int i = 0; i < envDoubles[envInd]; i++) { double t; ds >> t; }

    quint8 wkbOrder; ds >> wkbOrder;
    ds.setByteOrder(wkbOrder == 1 ? QDataStream::LittleEndian : QDataStream::BigEndian);
    quint32 wkbType; ds >> wkbType;

    auto readPts = [&ds](quint32 n) {
        QVector<QPointF> pts;
        pts.reserve(n);
        for (quint32 i = 0; i < n; i++) { double x, y; ds >> x >> y; pts.append(QPointF(x, y)); }
        return pts;
    };

    if (wkbType == Point) {
        type = Point;
        double x, y; ds >> x >> y;
        rings.append({ QPointF(x, y) });
    } else if (wkbType == LineString) {
        type = LineString;
        quint32 n; ds >> n;
        rings.append(readPts(n));
    } else if (wkbType == Polygon) {
        type = Polygon;
        quint32 nr; ds >> nr;
        for (quint32 r = 0; r < nr; r++) { quint32 n; ds >> n; rings.append(readPts(n)); }
    } else if (wkbType == MultiPolygon) {
        type = MultiPolygon;
        quint32 np; ds >> np;
        for (quint32 p = 0; p < np; p++) {
            quint8 partOrder; ds >> partOrder;
            ds.setByteOrder(partOrder == 1 ? QDataStream::LittleEndian : QDataStream::BigEndian);
            quint32 partType; ds >> partType;
            if (partType != Polygon) return false;
            quint32 nr; ds >> nr;
            for (quint32 r = 0; r < nr; r++) { quint32 n; ds >> n; rings.append(readPts(n)); }
            ds.setByteOrder(wkbOrder == 1 ? QDataStream::LittleEndian : QDataStream::BigEndian);
        }
    } else {
        return false;
    }
    return ds.status() == QDataStream::Ok;
}

static constexpr double kDeg2Rad = 0.01745329251994329576923690766743;

double mPerDegreeLon(double lat)
{
    // one cos per point instead of three: cos(3x) and cos(5x) via Chebyshev
    const double c = std::cos(lat * kDeg2Rad);
    const double c2 = c * c;
    const double c3 = c * (4.0 * c2 - 3.0);
    const double c5 = c * (16.0 * c2 * c2 - 20.0 * c2 + 5.0);
    return 111412.84 * c - 93.5 * c3 + 0.118 * c5;
}

GeoRef makeGeoRef(double latStart, double lonStart)
{
    GeoRef r;
    r.latStart = latStart;
    r.lonStart = lonStart;
    r.mPerDegreeLat = 111132.92 - 559.82 * std::cos(2.0 * latStart * kDeg2Rad)
                    + 1.175 * std::cos(4.0 * latStart * kDeg2Rad)
                    - 0.0023 * std::cos(6.0 * latStart * kDeg2Rad);
    return r;
}

QPointF toWgs(const GeoRef &ref, double easting, double northing)
{
    double lat = northing / ref.mPerDegreeLat + ref.latStart;
    double lon = easting / mPerDegreeLon(lat) + ref.lonStart;
    return QPointF(lon, lat);   // x = lon, y = lat
}

void toLocal(const GeoRef &ref, double lat, double lon, double &easting, double &northing)
{
    northing = (lat - ref.latStart) * ref.mPerDegreeLat;
    easting = (lon - ref.lonStart) * mPerDegreeLon(lat);
}

bool isValidOrigin(double lat, double lon)
{
    if (!std::isfinite(lat) || !std::isfinite(lon)) return false;
    if (std::fabs(lat) > 90.0 || std::fabs(lon) > 180.0) return false;
    return std::fabs(lat) > 1e-6 || std::fabs(lon) > 1e-6;
}

} // namespace gpkg

// ===========================================================================
// FieldStore
// ===========================================================================
FieldStore *FieldStore::s_instance = nullptr;

FieldStore *FieldStore::instance()
{
    if (!s_instance) s_instance = new FieldStore();
    return s_instance;
}

namespace {
bool tableExists(QSqlDatabase &db, const QString &table);
bool dropLegacyYieldTables(QSqlDatabase &db);
}

FieldStore::FieldStore(QObject *parent) : QObject(parent) {}

FieldStore::~FieldStore() { close(); }

bool FieldStore::execSql(QSqlDatabase &db, const QString &sql)
{
    QSqlQuery q(db);
    if (!q.exec(sql)) {
        qWarning() << "FieldStore SQL error:" << q.lastError().text() << "\n  " << sql.left(160);
        return false;
    }
    return true;
}

bool FieldStore::open(const QString &filePath)
{
    if (m_open) return true;
    m_filePath = filePath;
    const bool existed = QFileInfo::exists(filePath);
    QDir().mkpath(QFileInfo(filePath).absolutePath());
    m_writeConnName = QStringLiteral("aog_fs_writer");

    m_writer = new QObject();
    m_writer->moveToThread(&m_writerThread);
    m_writerThread.start();

    bool connOk = false;
    QMetaObject::invokeMethod(m_writer, [this, &connOk]() {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), m_writeConnName);
        db.setDatabaseName(m_filePath);
        connOk = db.open();
        if (connOk) {
            execSql(db, QStringLiteral("PRAGMA journal_mode=WAL;"));
            execSql(db, QStringLiteral("PRAGMA synchronous=NORMAL;"));
            execSql(db, QStringLiteral("PRAGMA foreign_keys=ON;"));
            execSql(db, QStringLiteral("PRAGMA busy_timeout=5000;"));
        } else {
            qWarning() << "FieldStore: cannot open" << m_filePath << db.lastError().text();
        }
    }, Qt::BlockingQueuedConnection);

    if (!connOk) {
        m_writerThread.quit(); m_writerThread.wait();
        delete m_writer; m_writer = nullptr;
        return false;
    }
    m_open = true;

    if (!submitWriteSync([this](QSqlDatabase &db) { return ensureSchema(db); })) {
        close();
        return false;
    }
    if (!submitWriteSync([](QSqlDatabase &db) { return dropLegacyYieldTables(db); })) {
        qWarning() << "FieldStore: could not drop retired yield tables";
    }
    // A full PRAGMA quick_check scans the whole file (including the satellite
    // tile cache) and used to block startup for seconds on weak devices. The
    // check is still available through integrityOk() for maintenance/diagnostics,
    // but it is no longer part of the synchronous open path.
    Q_UNUSED(existed);
    return true;
}

void FieldStore::close()
{
    if (!m_open) return;
    m_open = false;

    if (m_writer) {
        QMetaObject::invokeMethod(m_writer, [this]() {
            { QSqlDatabase db = QSqlDatabase::database(m_writeConnName); db.close(); }
            QSqlDatabase::removeDatabase(m_writeConnName);
        }, Qt::BlockingQueuedConnection);
        m_writerThread.quit();
        m_writerThread.wait();
        delete m_writer; m_writer = nullptr;
    }

    QMutexLocker locker(&m_readConnMutex);
    for (const QString &name : m_readConnNames) {
        { QSqlDatabase db = QSqlDatabase::database(name); if (db.isOpen()) db.close(); }
        QSqlDatabase::removeDatabase(name);
    }
    m_readConnNames.clear();
}

bool FieldStore::isOpen() const { return m_open; }
QString FieldStore::filePath() const { return m_filePath; }

void FieldStore::submitWrite(std::function<bool(QSqlDatabase &)> job)
{
    if (!m_open) return;
    QMetaObject::invokeMethod(m_writer, [this, job]() {
        QSqlDatabase db = QSqlDatabase::database(m_writeConnName);
        db.transaction();
        if (job(db)) db.commit(); else db.rollback();
    }, Qt::QueuedConnection);
}

bool FieldStore::submitWriteSync(std::function<bool(QSqlDatabase &)> job)
{
    if (!m_open) return false;
    if (QThread::currentThread() == &m_writerThread) {
        QSqlDatabase db = QSqlDatabase::database(m_writeConnName);
        db.transaction();
        bool ok = job(db);
        if (ok) db.commit(); else db.rollback();
        return ok;
    }
    QSemaphore sem;
    bool result = false;
    QMetaObject::invokeMethod(m_writer, [this, job, &sem, &result]() {
        QSqlDatabase db = QSqlDatabase::database(m_writeConnName);
        db.transaction();
        result = job(db);
        if (result) db.commit(); else db.rollback();
        sem.release();
    }, Qt::QueuedConnection);
    sem.acquire();
    return result;
}

bool FieldStore::withReadDb(const std::function<bool(QSqlDatabase &)> &fn)
{
    if (!m_open) return false;
    QString name = QStringLiteral("aog_fs_read_%1").arg((quintptr)QThread::currentThreadId());
    QSqlDatabase db;
    if (QSqlDatabase::contains(name)) {
        db = QSqlDatabase::database(name);
    } else {
        db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), name);
        db.setDatabaseName(m_filePath);
        if (!db.open()) {
            qWarning() << "FieldStore read open:" << db.lastError().text();
            QSqlDatabase::removeDatabase(name);
            return false;
        }
        execSql(db, QStringLiteral("PRAGMA foreign_keys=ON;"));
        execSql(db, QStringLiteral("PRAGMA busy_timeout=5000;"));
        execSql(db, QStringLiteral("PRAGMA query_only=ON;"));
        // Read-side tuning: moderate page cache, in-memory temp structures and
        // a small mmap window speed up the many sequential geometry reads on
        // weak devices without a large RAM footprint.
        execSql(db, QStringLiteral("PRAGMA cache_size=-4096;"));
        execSql(db, QStringLiteral("PRAGMA temp_store=MEMORY;"));
        execSql(db, QStringLiteral("PRAGMA mmap_size=16777216;"));
        QMutexLocker locker(&m_readConnMutex);
        m_readConnNames.append(name);
    }
    return fn(db);
}

// ---------------------------------------------------------------------------
// Schema
// ---------------------------------------------------------------------------
struct Srs { int id; const char *name; const char *org; int orgId; const char *def; };
static const Srs kSrsTable[] = {
        { -1, "Undefined cartesian SRS", "NONE", -1, "undefined" },
        { 0, "Undefined geographic SRS", "NONE", 0, "undefined" },
        { 4326, "WGS 84 geodetic", "EPSG", 4326,
          "GEOGCS[\"WGS 84\",DATUM[\"WGS_1984\",SPHEROID[\"WGS 84\",6378137,298.257223563,"
          "AUTHORITY[\"EPSG\",\"7030\"]],AUTHORITY[\"EPSG\",\"6326\"]],"
          "PRIMEM[\"Greenwich\",0,AUTHORITY[\"EPSG\",\"8901\"]],"
          "UNIT[\"degree\",0.0174532925199433,AUTHORITY[\"EPSG\",\"9122\"]],"
          "AUTHORITY[\"EPSG\",\"4326\"]]" },
        { 3857, "WGS 84 / Pseudo-Mercator", "EPSG", 3857,
          "PROJCS[\"WGS 84 / Pseudo-Mercator\",GEOGCS[\"WGS 84\",DATUM[\"WGS_1984\","
          "SPHEROID[\"WGS 84\",6378137,298.257223563]]],PRIMEM[\"Greenwich\",0],"
          "UNIT[\"degree\",0.0174532925199433]],PROJECTION[\"Mercator_1SP\"],"
          "PARAMETER[\"central_meridian\",0],PARAMETER[\"scale_factor\",1],"
          "PARAMETER[\"false_easting\",0],PARAMETER[\"false_northing\",0],"
          "UNIT[\"metre\",1]]" },
    };

static QString newJobUuid()
{
    return QUuid::createUuid().toString(QUuid::WithoutBraces);
}

// The machine running us, as stamped on coverage strips. SettingsManager owns
// the persisted value (serverImport/tractorUuid) and installs it at startup;
// this static keeps the store usable without a SettingsManager instance, as
// the unit tests and tools link only the store.
static QString s_localTractorUuid;
static QMutex s_localTractorUuidMutex;

QString FieldStore::localTractorUuid()
{
    QMutexLocker locker(&s_localTractorUuidMutex);
    if (s_localTractorUuid.isEmpty())
        s_localTractorUuid = newJobUuid();
    return s_localTractorUuid;
}

void FieldStore::setLocalTractorUuid(const QString &uuid)
{
    QMutexLocker locker(&s_localTractorUuidMutex);
    if (!uuid.isEmpty())
        s_localTractorUuid = uuid;
}

bool FieldStore::ensureSchema(QSqlDatabase &db)
{
    // application_id / user_version identify a GeoPackage 1.3 file
    QSqlQuery pragma(db);
    pragma.exec(QStringLiteral("PRAGMA application_id;"));
    qint32 appId = 0;
    if (pragma.next()) appId = pragma.value(0).toInt();
    if (appId == 0) {
        if (!execSql(db, QStringLiteral("PRAGMA application_id=0x47504B47;"))) return false;
    } else if (appId != 0x47504B47) {
        qWarning() << "FieldStore: file is not a GeoPackage (application_id mismatch)";
        return false;
    }
    if (!execSql(db, QStringLiteral("PRAGMA user_version=10300;"))) return false;

    static const char *kSchema = R"SQL(
CREATE TABLE IF NOT EXISTS gpkg_spatial_ref_sys (
  srs_name TEXT NOT NULL, srs_id INTEGER NOT NULL PRIMARY KEY,
  organization TEXT NOT NULL, organization_coordsys_id INTEGER NOT NULL,
  definition TEXT NOT NULL, description TEXT);
CREATE TABLE IF NOT EXISTS gpkg_contents (
  table_name TEXT NOT NULL PRIMARY KEY, data_type TEXT NOT NULL,
  identifier TEXT UNIQUE, description TEXT DEFAULT '',
  last_change DATETIME NOT NULL DEFAULT (strftime('%Y-%m-%dT%H:%M:%fZ','now')),
  min_x DOUBLE, min_y DOUBLE, max_x DOUBLE, max_y DOUBLE, srs_id INTEGER,
  CONSTRAINT fk_gc_srs FOREIGN KEY (srs_id) REFERENCES gpkg_spatial_ref_sys(srs_id));
CREATE TABLE IF NOT EXISTS gpkg_geometry_columns (
  table_name TEXT NOT NULL, column_name TEXT NOT NULL,
  geometry_type_name TEXT NOT NULL, srs_id INTEGER NOT NULL,
  z TINYINT NOT NULL, m TINYINT NOT NULL,
  CONSTRAINT pk_gc PRIMARY KEY (table_name, column_name),
  CONSTRAINT uk_gc_tn UNIQUE (table_name),
  CONSTRAINT fk_gc_tn FOREIGN KEY (table_name) REFERENCES gpkg_contents(table_name),
  CONSTRAINT fk_gc_srs FOREIGN KEY (srs_id) REFERENCES gpkg_spatial_ref_sys(srs_id));
CREATE TABLE IF NOT EXISTS fields (
  id INTEGER PRIMARY KEY AUTOINCREMENT, name TEXT NOT NULL UNIQUE, geom BLOB,
  created TEXT, modified TEXT,
  origin_lat DOUBLE, origin_lon DOUBLE, convergence DOUBLE DEFAULT 0,
  offset_e DOUBLE DEFAULT 0, offset_n DOUBLE DEFAULT 0,
  start_fix_lat DOUBLE, start_fix_lon DOUBLE,
  active_track_index INTEGER DEFAULT -1, area DOUBLE DEFAULT -10,
  settings_json TEXT, legacy_dir TEXT);
CREATE TABLE IF NOT EXISTS jobs (
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  field_id INTEGER NOT NULL REFERENCES fields(id) ON DELETE CASCADE,
  uuid TEXT,
  task_name TEXT NOT NULL, work_type TEXT DEFAULT '', notes TEXT DEFAULT '',
  started_at TEXT, ended_at TEXT, last_opened_at TEXT,
  status TEXT NOT NULL DEFAULT 'in_progress',
  area_worked REAL DEFAULT 0, distance_m REAL DEFAULT 0,
  UNIQUE(field_id, task_name));
CREATE TABLE IF NOT EXISTS boundaries (
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  field_id INTEGER NOT NULL REFERENCES fields(id) ON DELETE CASCADE,
  sort_order INTEGER, drive_thru INTEGER DEFAULT 0, npts INTEGER, geom BLOB, headings TEXT);
CREATE TABLE IF NOT EXISTS headlands (
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  field_id INTEGER NOT NULL REFERENCES fields(id) ON DELETE CASCADE,
  boundary_index INTEGER, npts INTEGER, geom BLOB, headings TEXT);
CREATE TABLE IF NOT EXISTS headlines (
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  field_id INTEGER NOT NULL REFERENCES fields(id) ON DELETE CASCADE,
  name TEXT, mode INTEGER, move_distance DOUBLE, a_point INTEGER, geom BLOB);
CREATE TABLE IF NOT EXISTS tracks (
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  field_id INTEGER NOT NULL REFERENCES fields(id) ON DELETE CASCADE,
  sort_order INTEGER, name TEXT, kind INTEGER, heading DOUBLE,
  pt_a_e DOUBLE, pt_a_n DOUBLE, pt_b_e DOUBLE, pt_b_n DOUBLE,
  nudge DOUBLE, mode INTEGER, visible INTEGER DEFAULT 1, geom BLOB, headings TEXT);
CREATE TABLE IF NOT EXISTS flags (
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  field_id INTEGER NOT NULL REFERENCES fields(id) ON DELETE CASCADE,
  sort_order INTEGER, geom BLOB, color INTEGER, flag_id INTEGER,
  heading DOUBLE, notes TEXT);
CREATE TABLE IF NOT EXISTS tram (
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  field_id INTEGER NOT NULL REFERENCES fields(id) ON DELETE CASCADE,
  kind TEXT, geom BLOB);
CREATE TABLE IF NOT EXISTS tram_lines (
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  field_id INTEGER NOT NULL REFERENCES fields(id) ON DELETE CASCADE,
  line_index INTEGER, geom BLOB);
CREATE TABLE IF NOT EXISTS patches (
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  field_id INTEGER NOT NULL REFERENCES fields(id) ON DELETE CASCADE,
  job_id INTEGER REFERENCES jobs(id) ON DELETE CASCADE,
  tractor_uuid TEXT, patch_index INTEGER, color INTEGER, geom BLOB, strip BLOB,
  pulse_count INTEGER, capture_ms INTEGER, period_ms REAL, speed_kph REAL,
  yield_cen_ha REAL, mass_kg REAL, area_m2 REAL, crop_index INTEGER,
  color_index INTEGER, yield_source INTEGER DEFAULT 0, yield_delay_ms INTEGER,
  moisture REAL);
CREATE TABLE IF NOT EXISTS contours (
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  field_id INTEGER NOT NULL REFERENCES fields(id) ON DELETE CASCADE,
  job_id INTEGER REFERENCES jobs(id) ON DELETE CASCADE,
  strip_index INTEGER, geom BLOB, headings TEXT);
CREATE TABLE IF NOT EXISTS recpaths (
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  field_id INTEGER NOT NULL REFERENCES fields(id) ON DELETE CASCADE,
  job_id INTEGER REFERENCES jobs(id) ON DELETE CASCADE,
  name TEXT, geom BLOB, speeds TEXT, work_flags TEXT, headings TEXT,
  npts INTEGER, length_m REAL);
CREATE TABLE IF NOT EXISTS coverage (
  job_id INTEGER PRIMARY KEY REFERENCES jobs(id) ON DELETE CASCADE,
  field_id INTEGER NOT NULL REFERENCES fields(id) ON DELETE CASCADE,
  patch_count INTEGER DEFAULT 0, area_m2 REAL, updated_at TEXT, geom BLOB);
CREATE TABLE IF NOT EXISTS elevation (
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  field_id INTEGER NOT NULL REFERENCES fields(id) ON DELETE CASCADE,
  row_index INTEGER, e DOUBLE, n DOUBLE, elev DOUBLE,
  quality INTEGER, heading DOUBLE, roll DOUBLE);
CREATE TABLE IF NOT EXISTS gpkg_tile_matrix_set (
  table_name TEXT NOT NULL PRIMARY KEY, srs_id INTEGER NOT NULL,
  min_x DOUBLE NOT NULL, min_y DOUBLE NOT NULL,
  max_x DOUBLE NOT NULL, max_y DOUBLE NOT NULL,
  CONSTRAINT fk_gtms_tn FOREIGN KEY (table_name) REFERENCES gpkg_contents(table_name),
  CONSTRAINT fk_gtms_srs FOREIGN KEY (srs_id) REFERENCES gpkg_spatial_ref_sys(srs_id));
CREATE TABLE IF NOT EXISTS gpkg_tile_matrix (
  table_name TEXT NOT NULL, zoom_level INTEGER NOT NULL,
  matrix_width INTEGER NOT NULL, matrix_height INTEGER NOT NULL,
  tile_width INTEGER NOT NULL, tile_height INTEGER NOT NULL,
  pixel_x_size DOUBLE NOT NULL, pixel_y_size DOUBLE NOT NULL,
  CONSTRAINT pk_ttm PRIMARY KEY (table_name, zoom_level),
  CONSTRAINT fk_ttm_tn FOREIGN KEY (table_name) REFERENCES gpkg_contents(table_name));
CREATE TABLE IF NOT EXISTS tiles (
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  zoom_level INTEGER NOT NULL, tile_column INTEGER NOT NULL, tile_row INTEGER NOT NULL,
  tile_data BLOB, UNIQUE (zoom_level, tile_column, tile_row));
CREATE TABLE IF NOT EXISTS aog_meta (key TEXT PRIMARY KEY, value TEXT);
CREATE TABLE IF NOT EXISTS aog_gis_views (
  name TEXT PRIMARY KEY, field_id INTEGER NOT NULL, job_id INTEGER,
  base_table TEXT, created TEXT);
CREATE INDEX IF NOT EXISTS idx_boundaries_field ON boundaries(field_id);
CREATE INDEX IF NOT EXISTS idx_headlands_field ON headlands(field_id);
CREATE INDEX IF NOT EXISTS idx_headlines_field ON headlines(field_id);
CREATE INDEX IF NOT EXISTS idx_tracks_field ON tracks(field_id);
CREATE INDEX IF NOT EXISTS idx_flags_field ON flags(field_id);
CREATE INDEX IF NOT EXISTS idx_tram_field ON tram(field_id);
CREATE INDEX IF NOT EXISTS idx_tram_lines_field ON tram_lines(field_id);
CREATE INDEX IF NOT EXISTS idx_patches_field ON patches(field_id);
CREATE INDEX IF NOT EXISTS idx_contours_field ON contours(field_id);
CREATE INDEX IF NOT EXISTS idx_recpaths_field ON recpaths(field_id);
CREATE INDEX IF NOT EXISTS idx_elevation_field ON elevation(field_id);
CREATE INDEX IF NOT EXISTS idx_jobs_field ON jobs(field_id);
CREATE INDEX IF NOT EXISTS idx_jobs_field_opened ON jobs(field_id, last_opened_at DESC, id DESC);
)SQL";

    const QStringList stmts = QString::fromLatin1(kSchema).split(';', Qt::SkipEmptyParts);
    for (const QString &s : stmts) {
        QString t = s.trimmed();
        if (!t.isEmpty() && !execSql(db, t)) return false;
    }

    // Migration: add job_id to pre-existing per-job tables (SQLite has no
    // ALTER TABLE ... ADD COLUMN IF NOT EXISTS, so check table_info first).
    for (const char *table : { "patches", "contours", "recpaths" }) {
        QSqlQuery info(db);
        info.exec(QStringLiteral("PRAGMA table_info(%1)").arg(QLatin1String(table)));
        bool hasJobId = false;
        while (info.next())
            if (info.value(1).toString() == QLatin1String("job_id")) hasJobId = true;
        if (!hasJobId) {
            if (!execSql(db, QStringLiteral("ALTER TABLE %1 ADD COLUMN job_id INTEGER REFERENCES jobs(id) ON DELETE CASCADE")
                                 .arg(QLatin1String(table))))
                return false;
        }
    }
    // job_id indexes must come after the ALTER migration above
    for (const char *table : { "patches", "contours", "recpaths" }) {
        if (!execSql(db, QStringLiteral("CREATE INDEX IF NOT EXISTS idx_%1_job ON %1(job_id)")
                             .arg(QLatin1String(table))))
            return false;
    }

    // Migration: patches.tractor_uuid (which machine recorded a strip). Older
    // files predate the column; everything in them was recorded here, so the
    // whole table is stamped with this machine's id.
    {
        QSqlQuery info(db);
        info.exec(QStringLiteral("PRAGMA table_info(patches)"));
        bool hasTractor = false;
        while (info.next())
            if (info.value(1).toString() == QLatin1String("tractor_uuid")) hasTractor = true;
        if (!hasTractor) {
            if (!execSql(db, QStringLiteral("ALTER TABLE patches ADD COLUMN tractor_uuid TEXT")))
                return false;
            QSqlQuery upd(db);
            upd.prepare(QStringLiteral("UPDATE patches SET tractor_uuid=?"));
            upd.addBindValue(localTractorUuid());
            if (!upd.exec()) { qWarning() << "FieldStore migration patches.tractor_uuid:" << upd.lastError().text(); return false; }
        }
        QSqlQuery orphan(db);
        orphan.prepare(QStringLiteral("UPDATE patches SET tractor_uuid=? WHERE tractor_uuid IS NULL OR tractor_uuid=''"));
        orphan.addBindValue(localTractorUuid());
        if (!orphan.exec()) return false;
    }
    if (!execSql(db, QStringLiteral("CREATE INDEX IF NOT EXISTS idx_patches_tractor ON patches(job_id, tractor_uuid)")))
        return false;

    // Migration: jobs.uuid (stable identity for export/import). Older files
    // have no column; add it and backfill one UUID per existing job.
    {
        QSqlQuery info(db);
        info.exec(QStringLiteral("PRAGMA table_info(jobs)"));
        bool hasUuid = false;
        while (info.next())
            if (info.value(1).toString() == QLatin1String("uuid")) hasUuid = true;
        if (!hasUuid) {
            if (!execSql(db, QStringLiteral("ALTER TABLE jobs ADD COLUMN uuid TEXT")))
                return false;
        }
    }
    {
        QList<int> missing;
        QSqlQuery sel(db);
        if (sel.exec(QStringLiteral("SELECT id FROM jobs WHERE uuid IS NULL OR uuid=''"))) {
            while (sel.next()) missing.append(sel.value(0).toInt());
        }
        for (int jobId : missing) {
            QSqlQuery upd(db);
            upd.prepare(QStringLiteral("UPDATE jobs SET uuid=? WHERE id=?"));
            upd.addBindValue(newJobUuid());
            upd.addBindValue(jobId);
            if (!upd.exec()) { qWarning() << "FieldStore migration jobs.uuid:" << upd.lastError().text(); return false; }
        }
    }
    if (!execSql(db, QStringLiteral("CREATE UNIQUE INDEX IF NOT EXISTS idx_jobs_uuid ON jobs(uuid)")))
        return false;

    // required SRS rows
    for (const Srs &sr : kSrsTable) {
        QSqlQuery q(db);
        q.prepare(QStringLiteral("INSERT OR IGNORE INTO gpkg_spatial_ref_sys"
                                 "(srs_name,srs_id,organization,organization_coordsys_id,definition)"
                                 " VALUES(?,?,?,?,?)"));
        q.addBindValue(QString::fromLatin1(sr.name));
        q.addBindValue(sr.id);
        q.addBindValue(QString::fromLatin1(sr.org));
        q.addBindValue(sr.orgId);
        q.addBindValue(QString::fromLatin1(sr.def));
        if (!q.exec()) { qWarning() << "FieldStore srs:" << q.lastError().text(); return false; }
    }

    // register feature tables in gpkg_contents + gpkg_geometry_columns
    struct Feat { const char *table; const char *geomType; };
    static const Feat kFeat[] = {
        { "fields", "POINT" }, { "boundaries", "POLYGON" }, { "headlands", "POLYGON" },
        { "headlines", "LINESTRING" }, { "tracks", "LINESTRING" }, { "flags", "POINT" },
        { "tram", "LINESTRING" }, { "tram_lines", "LINESTRING" }, { "patches", "POLYGON" },
        { "contours", "LINESTRING" }, { "recpaths", "LINESTRING" },
        { "coverage", "MULTIPOLYGON" },
    };
    for (const Feat &f : kFeat) {
        QSqlQuery c(db);
        c.prepare(QStringLiteral("INSERT OR IGNORE INTO gpkg_contents"
                                 "(table_name,data_type,identifier,srs_id) VALUES(?,?,?,4326)"));
        c.addBindValue(QString::fromLatin1(f.table));
        c.addBindValue(QStringLiteral("features"));
        c.addBindValue(QString::fromLatin1(f.table));
        if (!c.exec()) { qWarning() << "FieldStore contents:" << c.lastError().text(); return false; }
        QSqlQuery g(db);
        g.prepare(QStringLiteral("INSERT OR IGNORE INTO gpkg_geometry_columns"
                                 "(table_name,column_name,geometry_type_name,srs_id,z,m)"
                                 " VALUES(?,?,?,?,0,0)"));
        g.addBindValue(QString::fromLatin1(f.table));
        g.addBindValue(QStringLiteral("geom"));
        g.addBindValue(QString::fromLatin1(f.geomType));
        g.addBindValue(4326);
        if (!g.exec()) { qWarning() << "FieldStore geomcols:" << g.lastError().text(); return false; }
    }
    // attribute-only tables
    for (const char *t : { "jobs", "elevation", "aog_meta" }) {
        QSqlQuery c(db);
        c.prepare(QStringLiteral("INSERT OR IGNORE INTO gpkg_contents"
                                 "(table_name,data_type,identifier) VALUES(?,?,?)"));
        c.addBindValue(QString::fromLatin1(t));
        c.addBindValue(QStringLiteral("attributes"));
        c.addBindValue(QString::fromLatin1(t));
        if (!c.exec()) return false;
    }

    // tiles registration (phase 2 uses these)
    {
        QSqlQuery c(db);
        c.prepare(QStringLiteral("INSERT OR IGNORE INTO gpkg_contents"
                                 "(table_name,data_type,identifier,srs_id,min_x,min_y,max_x,max_y)"
                                 " VALUES(?,?,?,?,?,?,?,?)"));
        c.addBindValue(QStringLiteral("tiles"));
        c.addBindValue(QStringLiteral("tiles"));
        c.addBindValue(QStringLiteral("tiles"));
        c.addBindValue(3857);
        c.addBindValue(-20037508.342789244);
        c.addBindValue(-20037508.342789244);
        c.addBindValue(20037508.342789244);
        c.addBindValue(20037508.342789244);
        if (!c.exec()) return false;

        QSqlQuery ms(db);
        ms.prepare(QStringLiteral("INSERT OR IGNORE INTO gpkg_tile_matrix_set"
                                  "(table_name,srs_id,min_x,min_y,max_x,max_y) VALUES(?,?,?,?,?,?)"));
        ms.addBindValue(QStringLiteral("tiles"));
        ms.addBindValue(3857);
        ms.addBindValue(-20037508.342789244);
        ms.addBindValue(-20037508.342789244);
        ms.addBindValue(20037508.342789244);
        ms.addBindValue(20037508.342789244);
        if (!ms.exec()) return false;

        for (int z = 0; z <= 22; z++) {
            QSqlQuery m(db);
            m.prepare(QStringLiteral("INSERT OR IGNORE INTO gpkg_tile_matrix"
                                     "(table_name,zoom_level,matrix_width,matrix_height,"
                                     "tile_width,tile_height,pixel_x_size,pixel_y_size)"
                                     " VALUES(?,?,?,?,?,?,?,?)"));
            m.addBindValue(QStringLiteral("tiles"));
            m.addBindValue(z);
            m.addBindValue(1 << z);
            m.addBindValue(1 << z);
            m.addBindValue(256);
            m.addBindValue(256);
            double px = 40075016.685578488 / (256.0 * (1 << z));
            m.addBindValue(px);
            m.addBindValue(px);
            if (!m.exec()) return false;
        }
    }

    return applyMigrations(db);
}

// ---------------------------------------------------------------------------
// Schema version (aog_meta.schema_version) and sequential migrations.
// PRAGMA user_version stays untouched: it belongs to GeoPackage (10300).
// ---------------------------------------------------------------------------
static int schemaVersion(QSqlDatabase &db)
{
    QSqlQuery q(db);
    if (q.exec(QStringLiteral("SELECT value FROM aog_meta WHERE key='schema_version'"))
        && q.next())
        return q.value(0).toInt();
    return 0;
}

static bool setSchemaVersion(QSqlDatabase &db, int version)
{
    QSqlQuery q(db);
    q.prepare(QStringLiteral("INSERT INTO aog_meta(key,value) VALUES('schema_version',?)"
                             " ON CONFLICT(key) DO UPDATE SET value=excluded.value"));
    q.addBindValue(QString::number(version));
    return q.exec();
}

namespace {

gpkg::GeoRef fieldGeoRef(QSqlDatabase &db, int fieldId);   // defined below

bool tableExists(QSqlDatabase &db, const QString &table)
{
    QSqlQuery q(db);
    q.prepare(QStringLiteral("SELECT 1 FROM sqlite_master WHERE type='table' AND name=?"));
    q.addBindValue(table);
    return q.exec() && q.next();
}

// v3 cleanup: retire the separate yield tables in their own transaction. This
// runs after ensureSchema() has committed, so no statement from the backfill
// can still hold a table lock (SQLite returns SQLITE_LOCKED otherwise).
bool dropLegacyYieldTables(QSqlDatabase &db)
{
    auto run = [&db](const QString &sql) {
        QSqlQuery q(db);
        return q.exec(sql);
    };
    // Always clear stale registrations, even if a previous run already managed
    // to drop one of the tables.
    run(QStringLiteral("DELETE FROM gpkg_geometry_columns WHERE table_name='yield_strips'"));
    run(QStringLiteral("DELETE FROM gpkg_contents WHERE table_name IN ('yield_samples','yield_strips')"));
    return run(QStringLiteral("DROP TABLE IF EXISTS yield_strips"))
        && run(QStringLiteral("DROP TABLE IF EXISTS yield_samples"));
}

double quadAreaM2(const QPointF &l0, const QPointF &r0,
                  const QPointF &l1, const QPointF &r1)
{
    const double cross = l0.x() * r0.y() - r0.x() * l0.y()
                       + r0.x() * r1.y() - r1.x() * r0.y()
                       + r1.x() * l1.y() - l1.x() * r1.y()
                       + l1.x() * l0.y() - l0.x() * l1.y();
    return std::fabs(cross) * 0.5;
}

// v3 helper: rewrite legacy yield_samples/yield_strips rows into patches.
// Each pair of consecutive cross-sections becomes one swept quad with the
// measurement attributes of the second sample attached.
bool backfillYieldToPatches(QSqlDatabase &db)
{
    QSqlQuery q(db);
    if (!q.exec(QStringLiteral(
            "SELECT s.id,s.job_id,s.pulse_count,s.capture_ms,s.period_ms,s.speed_kph,"
            "s.yield_cen_ha,s.mass_kg,s.area_m2,j.field_id"
            " FROM yield_samples s JOIN jobs j ON j.id=s.job_id"
            " ORDER BY s.job_id,s.sample_index")))
        return false;

    struct Prev { QPointF l, r; bool has = false; };
    QHash<QString, Prev> chains;
    QHash<int, int> lastPulse, nextIndex, lastType, lastIndex;
    QHash<int, gpkg::GeoRef> refs;

    auto chainKey = [](int job, int type, int index) {
        return QStringLiteral("%1:%2:%3").arg(job).arg(type).arg(index);
    };
    auto resetJob = [&](int job) {
        const QString prefix = QString::number(job) + QLatin1Char(':');
        for (auto it = chains.begin(); it != chains.end(); ) {
            if (it.key().startsWith(prefix)) it = chains.erase(it);
            else ++it;
        }
    };
    auto refFor = [&](int fieldId) -> gpkg::GeoRef {
        auto it = refs.constFind(fieldId);
        if (it != refs.constEnd()) return it.value();
        gpkg::GeoRef ref = fieldGeoRef(db, fieldId);
        refs.insert(fieldId, ref);
        return ref;
    };

    while (q.next()) {
        const int sampleId = q.value(0).toInt();
        const int jobId = q.value(1).toInt();
        const int pulse = q.value(2).toInt();
        const qint64 capture = q.value(3).toLongLong();
        const double period = q.value(4).toDouble();
        const double speed = q.value(5).toDouble();
        const double yieldCen = q.value(6).toDouble();
        const double sampleMass = q.value(7).toDouble();
        const int fieldId = q.value(9).toInt();

        bool gap = false;
        if (lastPulse.contains(jobId)) {
            const int prev = lastPulse.value(jobId);
            int diff = pulse - prev;
            if (pulse < prev) diff = pulse + 65536 - prev;   // 16-bit wrap
            if (diff > 2) gap = true;
        }
        const bool stopped = period <= 0.0 || speed < 1.0;
        if (gap || stopped) resetJob(jobId);
        lastPulse.insert(jobId, pulse);
        if (stopped || fieldId <= 0) continue;

        QSqlQuery sq(db);
        sq.prepare(QStringLiteral("SELECT strip_type,strip_index,start_section,end_section,geom"
                                  " FROM yield_strips WHERE sample_id=? ORDER BY sort_order"));
        sq.addBindValue(sampleId);
        if (!sq.exec()) continue;

        struct Quad { int type, index, start, end; QVector<QPointF> pts; };
        QVector<Quad> quads;
        QVector<double> areas;
        const gpkg::GeoRef ref = refFor(fieldId);

        while (sq.next()) {
            gpkg::GeomType gt; QVector<QVector<QPointF>> rings; int srs = 0;
            if (!gpkg::decode(sq.value(4).toByteArray(), gt, rings, srs)
                || rings.isEmpty() || rings[0].size() < 2)
                continue;
            const QVector<QPointF> &line = rings[0];
            double e = 0, n = 0;
            QPointF l, r;
            gpkg::toLocal(ref, line[0].y(), line[0].x(), e, n); l = QPointF(e, n);
            gpkg::toLocal(ref, line[1].y(), line[1].x(), e, n); r = QPointF(e, n);

            const int type = sq.value(0).toInt();
            const int index = sq.value(1).toInt();
            Prev &prev = chains[chainKey(jobId, type, index)];
            if (!prev.has) {
                prev.l = l; prev.r = r; prev.has = true;
                continue;
            }
            Quad quad;
            quad.type = type;
            quad.index = index;
            quad.start = sq.value(2).toInt();
            quad.end = sq.value(3).toInt();
            quad.pts = { prev.l, prev.r, l, r };
            quads.append(quad);
            areas.append(quadAreaM2(prev.l, prev.r, l, r));
            prev.l = l; prev.r = r;
        }
        sq.finish();
        if (quads.isEmpty()) continue;

        double totalArea = 0.0;
        for (double a : areas) totalArea += a;
        if (totalArea <= 0.0) continue;

        if (!nextIndex.contains(jobId)) {
            QSqlQuery mx(db);
            mx.prepare(QStringLiteral("SELECT COALESCE(MAX(patch_index),-1)+1 FROM patches WHERE job_id=?"));
            mx.addBindValue(jobId);
            int start = 0;
            if (mx.exec() && mx.next()) start = mx.value(0).toInt();
            nextIndex.insert(jobId, start);
        }

        for (int i = 0; i < quads.size(); ++i) {
            const Quad &quad = quads[i];
            const double area = areas[i];
            double mass = sampleMass * area / totalArea;
            if (sampleMass <= 0.0 && yieldCen > 0.0)
                mass = yieldCen * area / 100.0;

            QVector<QPointF> outline = { quad.pts[0], quad.pts[2], quad.pts[3], quad.pts[1] };
            QVector<QPointF> wgs;
            wgs.reserve(outline.size());
            for (const QPointF &p : outline)
                wgs.append(gpkg::toWgs(ref, p.x(), p.y()));
            const int colorIndex = quad.type == 0 ? quad.index : -1;
            const int patchIndex = nextIndex[jobId]++;

            QSqlQuery ins(db);
            ins.prepare(QStringLiteral(
                "INSERT INTO patches(field_id,job_id,tractor_uuid,patch_index,color,geom,strip,"
                "pulse_count,capture_ms,period_ms,speed_kph,yield_cen_ha,mass_kg,area_m2,"
                "crop_index,color_index,yield_source,yield_delay_ms,moisture)"
                " VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)"));
            ins.addBindValue(fieldId);
            ins.addBindValue(jobId);
            ins.addBindValue(FieldStore::localTractorUuid());
            ins.addBindValue(patchIndex);
            ins.addBindValue(0);
            ins.addBindValue(gpkg::encodePolygon({ wgs }, 4326));
            ins.addBindValue(gpkg::encodeLineString(quad.pts, -1));
            ins.addBindValue(pulse);
            ins.addBindValue(capture);
            ins.addBindValue(period);
            ins.addBindValue(speed);
            ins.addBindValue(yieldCen);
            ins.addBindValue(mass);
            ins.addBindValue(area);
            ins.addBindValue(QVariant());
            ins.addBindValue(colorIndex);
            ins.addBindValue(1);
            ins.addBindValue(0);
            ins.addBindValue(QVariant());
            if (!ins.exec()) {
                qWarning() << "FieldStore migration v3 backfill:" << ins.lastError().text();
                return false;
            }
        }
    }
    q.finish();
    return true;
}

} // namespace

bool FieldStore::applyMigrations(QSqlDatabase &db)
{
    const int startVersion = schemaVersion(db);
    int version = startVersion;

    // v1: rewrite the EPSG:4326 definition. Older files carry a malformed
    // WKT (missing closure of DATUM) that GDAL refuses to parse; it was
    // masked because organization='EPSG' let GDAL use its own database.
    if (version < 1) {
        for (const Srs &sr : kSrsTable) {
            if (sr.id != 4326) continue;
            QSqlQuery q(db);
            q.prepare(QStringLiteral("UPDATE gpkg_spatial_ref_sys SET definition=?,"
                                     "srs_name=?,organization=?,organization_coordsys_id=?"
                                     " WHERE srs_id=4326"));
            q.addBindValue(QString::fromLatin1(sr.def));
            q.addBindValue(QString::fromLatin1(sr.name));
            q.addBindValue(QString::fromLatin1(sr.org));
            q.addBindValue(sr.orgId);
            if (!q.exec()) { qWarning() << "FieldStore migration v1:" << q.lastError().text(); return false; }
        }
        version = 1;
    }

    // v2: geometry headers from older builds carry flags=0x10, which per the
    // GeoPackage spec means "empty geometry, big-endian". The blobs are
    // actually little-endian with real WKB; set bit0 and clear bit4.
    if (version < 2) {
        struct GeomColumn { const char *table; const char *column; };
        static const GeomColumn kGeomColumns[] = {
            { "fields", "geom" }, { "boundaries", "geom" }, { "headlands", "geom" },
            { "headlines", "geom" }, { "tracks", "geom" }, { "flags", "geom" },
            { "tram", "geom" }, { "tram_lines", "geom" },
            { "patches", "geom" }, { "patches", "strip" },
            { "contours", "geom" }, { "recpaths", "geom" },
            { "coverage", "geom" },
        };
        for (const GeomColumn &gc : kGeomColumns) {
            QSqlQuery q(db);
            q.prepare(QStringLiteral("UPDATE %1 SET %2=substr(%2,1,3)||x'01'||substr(%2,5)"
                                     " WHERE substr(%2,1,2)=x'4750' AND substr(%2,4,1)=x'10'"
                                     " AND length(%2)>13")
                          .arg(QLatin1String(gc.table), QLatin1String(gc.column)));
            if (!q.exec()) {
                qWarning() << "FieldStore migration v2:" << q.lastError().text();
                return false;
            }
        }
        version = 2;
    }

    // v3: yield lives in the patches attributes; the separate yield tables are
    // retired. Old rows are converted on a best-effort basis, then dropped.
    if (version < 3) {
        QSet<QString> patchColumns;
        QSqlQuery info(db);
        if (info.exec(QStringLiteral("PRAGMA table_info(patches)")))
            while (info.next()) patchColumns.insert(info.value(1).toString());
        info.finish();

        struct NewColumn { const char *name; const char *decl; };
        static const NewColumn kNewColumns[] = {
            { "pulse_count",    "INTEGER" },
            { "capture_ms",     "INTEGER" },
            { "period_ms",      "REAL" },
            { "speed_kph",      "REAL" },
            { "yield_cen_ha",   "REAL" },
            { "mass_kg",        "REAL" },
            { "area_m2",        "REAL" },
            { "crop_index",     "INTEGER" },
            { "color_index",    "INTEGER" },
            { "yield_source",   "INTEGER DEFAULT 0" },
            { "yield_delay_ms", "INTEGER" },
            { "moisture",       "REAL" },
        };
        for (const NewColumn &c : kNewColumns) {
            if (patchColumns.contains(QString::fromLatin1(c.name))) continue;
            if (!execSql(db, QStringLiteral("ALTER TABLE patches ADD COLUMN %1 %2")
                                  .arg(QLatin1String(c.name), QLatin1String(c.decl))))
                return false;
        }
        if (!execSql(db, QStringLiteral(
                "CREATE INDEX IF NOT EXISTS idx_patches_window ON patches(job_id, capture_ms)")))
            return false;

        if (tableExists(db, QStringLiteral("yield_samples"))
            && tableExists(db, QStringLiteral("yield_strips"))) {
            if (!backfillYieldToPatches(db)) return false;
        }
        // The retired tables are dropped after this transaction commits; see
        // dropLegacyYieldTables(). Dropping them here can hit SQLITE_LOCKED
        // while the backfill's read statements are still being finalized.
        version = 3;
    }

    // v4: drop patches that cannot be drawn or attributed. A strip with fewer
    // than two cross-sections left a 2-byte GPKG header instead of a polygon,
    // and patches of a field that no longer exists (written before patches were
    // per-job, with foreign keys off) have nothing to belong to.
    if (version < 4) {
        if (!execSql(db, QStringLiteral(
                "DELETE FROM patches WHERE geom IS NULL OR length(geom) <= 2")))
            return false;
        if (!execSql(db, QStringLiteral(
                "DELETE FROM patches WHERE field_id NOT IN (SELECT id FROM fields)")))
            return false;
        if (!execSql(db, QStringLiteral(
                "DELETE FROM patches WHERE job_id IS NOT NULL"
                " AND job_id NOT IN (SELECT id FROM jobs)")))
            return false;
        version = 4;
    }

    // v5: recorded paths carry their size in the table (npts, length_m), so
    // QGIS and the field views show point count and length as attributes
    // instead of an opaque geometry blob. Old rows are backfilled from geom.
    if (version < 5) {
        QSet<QString> recColumns;
        QSqlQuery info(db);
        if (info.exec(QStringLiteral("PRAGMA table_info(recpaths)")))
            while (info.next()) recColumns.insert(info.value(1).toString());
        info.finish();

        struct NewColumn { const char *name; const char *decl; };
        static const NewColumn kRecColumns[] = {
            { "npts",     "INTEGER" },
            { "length_m", "REAL" },
        };
        for (const NewColumn &c : kRecColumns) {
            if (recColumns.contains(QString::fromLatin1(c.name))) continue;
            if (!execSql(db, QStringLiteral("ALTER TABLE recpaths ADD COLUMN %1 %2")
                                  .arg(QLatin1String(c.name), QLatin1String(c.decl))))
                return false;
        }

        struct RecRow { int id; int fieldId; QByteArray geom; };
        QVector<RecRow> rows;
        {
            QSqlQuery sel(db);
            if (sel.exec(QStringLiteral("SELECT id, field_id, geom FROM recpaths WHERE npts IS NULL")))
                while (sel.next())
                    rows.append({ sel.value(0).toInt(), sel.value(1).toInt(),
                                  sel.value(2).toByteArray() });
        }
        QHash<int, gpkg::GeoRef> refs;
        for (const RecRow &r : rows) {
            if (!refs.contains(r.fieldId))
                refs.insert(r.fieldId, fieldGeoRef(db, r.fieldId));
            const gpkg::GeoRef ref = refs.value(r.fieldId);

            gpkg::GeomType t;
            QVector<QVector<QPointF>> rings;
            int srs = 0;
            int npts = 0;
            double length = 0, prevE = 0, prevN = 0;
            if (gpkg::decode(r.geom, t, rings, srs) && !rings.isEmpty()) {
                for (const QPointF &w : rings[0]) {
                    double e = 0, n = 0;
                    gpkg::toLocal(ref, w.y(), w.x(), e, n);
                    if (npts > 0) length += std::hypot(e - prevE, n - prevN);
                    prevE = e; prevN = n; npts++;
                }
            }
            QSqlQuery up(db);
            up.prepare(QStringLiteral("UPDATE recpaths SET npts=?, length_m=? WHERE id=?"));
            up.addBindValue(npts);
            up.addBindValue(length);
            up.addBindValue(r.id);
            if (!up.exec()) return false;
        }
        version = 5;
    }

    if (version != startVersion && !setSchemaVersion(db, version)) return false;
    // Extents / last_change must be refreshed only when a migration changed
    // the data layout. Running it on every open decoded every geometry (and
    // every GIS view) at startup, which dominated launch time on weak devices.
    if (version != startVersion)
        return refreshContents(db);
    return true;
}

// ---------------------------------------------------------------------------
// gpkg_contents maintenance: real extents (WGS84) and last_change.
// ---------------------------------------------------------------------------
// Tables whose gpkg_contents row is kept up to date.
static const char *const kExtentTables[] = {
    "fields", "boundaries", "headlands", "headlines", "tracks", "flags",
    "tram", "tram_lines", "patches", "contours", "recpaths", "coverage",
};

void FieldStore::touchContents(QSqlDatabase &db, const char *table)
{
    QSqlQuery q(db);
    q.prepare(QStringLiteral("UPDATE gpkg_contents SET last_change=strftime('%Y-%m-%dT%H:%M:%fZ','now')"
                             " WHERE table_name=?"));
    q.addBindValue(QString::fromLatin1(table));
    q.exec();
}

static QString sqlQuote(const QString &identifier)
{
    const QChar q(34);   // double quote
    QString escaped = identifier;
    escaped.replace(q, QString(q) + q);
    return QString(q) + escaped + q;
}

// Full scan: decode every geometry and store the real WGS84 envelope.
// Only used when a migration changed the data layout and at clean shutdown -
// too expensive to run on every save.
bool FieldStore::refreshContents(QSqlDatabase &db)
{
    auto refreshSource = [&](const QString &name) -> bool {
        gpkg::GeomType t;
        double minX = 0, minY = 0, maxX = 0, maxY = 0;
        bool any = false;
        QSqlQuery q(db);
        q.prepare(QStringLiteral("SELECT geom FROM %1").arg(sqlQuote(name)));
        if (!q.exec()) return true;   // source vanished: nothing to update
        while (q.next()) {
            QVector<QVector<QPointF>> rings; int srs = 0;
            if (!gpkg::decode(q.value(0).toByteArray(), t, rings, srs)) continue;
            for (const QVector<QPointF> &ring : rings)
                for (const QPointF &p : ring) {
                    if (!any) { minX = maxX = p.x(); minY = maxY = p.y(); any = true; }
                    else {
                        minX = qMin(minX, p.x()); maxX = qMax(maxX, p.x());
                        minY = qMin(minY, p.y()); maxY = qMax(maxY, p.y());
                    }
                }
        }
        QSqlQuery u(db);
        u.prepare(QStringLiteral("UPDATE gpkg_contents SET last_change=strftime('%Y-%m-%dT%H:%M:%fZ','now'),"
                                 "min_x=?,min_y=?,max_x=?,max_y=? WHERE table_name=?"));
        if (any) {
            u.addBindValue(minX); u.addBindValue(minY); u.addBindValue(maxX); u.addBindValue(maxY);
        } else {
            for (int i = 0; i < 4; i++) u.addBindValue(QVariant(QMetaType(QMetaType::Double)));
        }
        u.addBindValue(name);
        if (!u.exec()) { qWarning() << "refreshContents:" << name << u.lastError().text(); return false; }
        return true;
    };

    for (const char *table : kExtentTables) {
        if (!refreshSource(QString::fromLatin1(table))) return false;
    }
    // Friendly QGIS views need real extents too: with a NULL envelope QGIS
    // treats the layer as empty and skips drawing it entirely.
    QSqlQuery v(db);
    if (v.exec(QStringLiteral("SELECT name FROM aog_gis_views"))) {
        while (v.next()) {
            if (!refreshSource(v.value(0).toString())) return false;
        }
    }
    return true;
}

// ---------------------------------------------------------------------------
// fields CRUD
// ---------------------------------------------------------------------------
static QString nowIso() { return QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs); }

// ISO-8601 timestamps sort lexicographically; an empty side loses either way.
static QString pickEarlier(const QString &a, const QString &b)
{
    if (a.isEmpty()) return b;
    if (b.isEmpty()) return a;
    return b < a ? b : a;
}

static QString pickLater(const QString &a, const QString &b)
{
    if (a.isEmpty()) return b;
    if (b.isEmpty()) return a;
    return a < b ? b : a;
}

int FieldStore::createField(const FieldRecord &rec)
{
    int newId = -1;
    submitWriteSync([&](QSqlDatabase &db) {
        QSqlQuery q(db);
        q.prepare(QStringLiteral(
            "INSERT INTO fields(name,geom,created,modified,origin_lat,origin_lon,convergence,"
            "offset_e,offset_n,start_fix_lat,start_fix_lon,active_track_index,area,settings_json,legacy_dir)"
            " VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)"));
        q.addBindValue(rec.name);
        q.addBindValue(gpkg::encodePoint(rec.originLon, rec.originLat));
        q.addBindValue(rec.created.isEmpty() ? nowIso() : rec.created);
        q.addBindValue(nowIso());
        q.addBindValue(rec.originLat);
        q.addBindValue(rec.originLon);
        q.addBindValue(rec.convergence);
        q.addBindValue(rec.offsetE);
        q.addBindValue(rec.offsetN);
        q.addBindValue(rec.startFixLat);
        q.addBindValue(rec.startFixLon);
        q.addBindValue(rec.activeTrackIndex);
        q.addBindValue(rec.area);
        q.addBindValue(rec.settingsJson);
        q.addBindValue(rec.legacyDir);
        if (!q.exec()) { qWarning() << "FieldStore createField:" << q.lastError().text(); return false; }
        newId = q.lastInsertId().toInt();
        return true;
    });
    return newId;
}

int FieldStore::fieldIdByName(const QString &name)
{
    int id = -1;
    withReadDb([&](QSqlDatabase &db) {
        QSqlQuery q(db);
        q.prepare(QStringLiteral("SELECT id FROM fields WHERE name=?"));
        q.addBindValue(name);
        if (q.exec() && q.next()) id = q.value(0).toInt();
        return true;
    });
    return id;
}

bool FieldStore::fieldById(int id, FieldRecord &out)
{
    bool found = false;
    withReadDb([&](QSqlDatabase &db) {
        QSqlQuery q(db);
        q.prepare(QStringLiteral("SELECT * FROM fields WHERE id=?"));
        q.addBindValue(id);
        if (!q.exec() || !q.next()) return false;
        out.id = q.value("id").toInt();
        out.name = q.value("name").toString();
        out.created = q.value("created").toString();
        out.modified = q.value("modified").toString();
        out.originLat = q.value("origin_lat").toDouble();
        out.originLon = q.value("origin_lon").toDouble();
        out.convergence = q.value("convergence").toDouble();
        out.offsetE = q.value("offset_e").toDouble();
        out.offsetN = q.value("offset_n").toDouble();
        out.startFixLat = q.value("start_fix_lat").toDouble();
        out.startFixLon = q.value("start_fix_lon").toDouble();
        out.activeTrackIndex = q.value("active_track_index").toInt();
        out.area = q.value("area").toDouble();
        out.settingsJson = q.value("settings_json").toString();
        out.legacyDir = q.value("legacy_dir").toString();
        found = true;
        return true;
    });
    return found;
}

bool FieldStore::updateField(const FieldRecord &rec)
{
    return submitWriteSync([&](QSqlDatabase &db) {
        QSqlQuery q(db);
        q.prepare(QStringLiteral(
            "UPDATE fields SET name=?,geom=?,modified=?,origin_lat=?,origin_lon=?,convergence=?,"
            "offset_e=?,offset_n=?,start_fix_lat=?,start_fix_lon=?,active_track_index=?,area=?,"
            "settings_json=?,legacy_dir=? WHERE id=?"));
        q.addBindValue(rec.name);
        q.addBindValue(gpkg::encodePoint(rec.originLon, rec.originLat));
        q.addBindValue(nowIso());
        q.addBindValue(rec.originLat);
        q.addBindValue(rec.originLon);
        q.addBindValue(rec.convergence);
        q.addBindValue(rec.offsetE);
        q.addBindValue(rec.offsetN);
        q.addBindValue(rec.startFixLat);
        q.addBindValue(rec.startFixLon);
        q.addBindValue(rec.activeTrackIndex);
        q.addBindValue(rec.area);
        q.addBindValue(rec.settingsJson);
        q.addBindValue(rec.legacyDir);
        q.addBindValue(rec.id);
        if (!q.exec()) { qWarning() << "FieldStore updateField:" << q.lastError().text(); return false; }
        return true;
    });
}

bool FieldStore::deleteField(int id)
{
    return submitWriteSync([&](QSqlDatabase &db) {
        QSqlQuery q(db);
        q.prepare(QStringLiteral("DELETE FROM fields WHERE id=?"));
        q.addBindValue(id);
        if (!q.exec()) { qWarning() << "FieldStore deleteField:" << q.lastError().text(); return false; }
        return true;
    });
}

QList<FieldSummary> FieldStore::fieldSummaries()
{
    QList<FieldSummary> out;
    withReadDb([&](QSqlDatabase &db) {
        QSqlQuery q(db);
        if (!q.exec(QStringLiteral("SELECT id,name,start_fix_lat,start_fix_lon,origin_lat,origin_lon,area"
                                   " FROM fields ORDER BY name")))
            return false;
        while (q.next()) {
            FieldSummary s;
            s.id = q.value(0).toInt();
            s.name = q.value(1).toString();
            double sfLat = q.value(2).toDouble(), sfLon = q.value(3).toDouble();
            s.latitude = sfLat != 0 ? sfLat : q.value(4).toDouble();
            s.longitude = sfLon != 0 ? sfLon : q.value(5).toDouble();
            s.area = q.value(6).toDouble();
            s.hasBoundary = s.area > 0;
            out.append(s);
        }
        return true;
    });
    return out;
}

bool FieldStore::setFieldArea(int id, double area)
{
    return submitWriteSync([&](QSqlDatabase &db) {
        QSqlQuery q(db);
        q.prepare(QStringLiteral("UPDATE fields SET area=?,modified=? WHERE id=?"));
        q.addBindValue(area);
        q.addBindValue(nowIso());
        q.addBindValue(id);
        return q.exec();
    });
}

bool FieldStore::setFieldSettingsJson(int id, const QString &json)
{
    return submitWriteSync([&](QSqlDatabase &db) {
        QSqlQuery q(db);
        q.prepare(QStringLiteral("UPDATE fields SET settings_json=?,modified=? WHERE id=?"));
        q.addBindValue(json);
        q.addBindValue(nowIso());
        q.addBindValue(id);
        return q.exec();
    });
}

bool FieldStore::setMeta(const QString &key, const QString &value)
{
    return submitWriteSync([&](QSqlDatabase &db) {
        QSqlQuery q(db);
        q.prepare(QStringLiteral("INSERT INTO aog_meta(key,value) VALUES(?,?)"
                                 " ON CONFLICT(key) DO UPDATE SET value=excluded.value"));
        q.addBindValue(key);
        q.addBindValue(value);
        return q.exec();
    });
}

QString FieldStore::meta(const QString &key)
{
    QString v;
    withReadDb([&](QSqlDatabase &db) {
        QSqlQuery q(db);
        q.prepare(QStringLiteral("SELECT value FROM aog_meta WHERE key=?"));
        q.addBindValue(key);
        if (q.exec() && q.next()) v = q.value(0).toString();
        return true;
    });
    return v;
}

// ===========================================================================
// Phase 3: jobs (work sessions)
// ===========================================================================
int FieldStore::importJob(int fieldId, JobRec rec, bool *created)
{
    int jobId = -1;
    bool wasCreated = false;
    submitWriteSync([&](QSqlDatabase &db) {
        // 1) same uuid -> the very same job coming back (e.g. re-import from
        // the server); 2) same task name within the field -> the same work
        // recorded by another tractor. Either way the payload merges.
        QSqlQuery sel(db);
        bool found = false;
        if (!rec.uuid.isEmpty()) {
            sel.prepare(QStringLiteral("SELECT id FROM jobs WHERE uuid=?"));
            sel.addBindValue(rec.uuid);
            if (sel.exec() && sel.next()) { jobId = sel.value(0).toInt(); found = true; }
        }
        if (!found && !rec.taskName.isEmpty()) {
            QSqlQuery byName(db);
            byName.prepare(QStringLiteral("SELECT id FROM jobs WHERE field_id=? AND task_name=?"));
            byName.addBindValue(fieldId);
            byName.addBindValue(rec.taskName);
            if (byName.exec() && byName.next()) { jobId = byName.value(0).toInt(); found = true; }
        }

        if (found) {
            // keep the earliest start and the latest end, sum the work totals
            QSqlQuery cur(db);
            cur.prepare(QStringLiteral("SELECT uuid,started_at,ended_at,last_opened_at,"
                                       "area_worked,distance_m FROM jobs WHERE id=?"));
            cur.addBindValue(jobId);
            if (!cur.exec() || !cur.next()) { jobId = -1; return false; }
            const QString exUuid = cur.value(0).toString();
            const QString exStart = cur.value(1).toString();
            const QString exEnd = cur.value(2).toString();
            const double exArea = cur.value(4).toDouble();
            const double exDist = cur.value(5).toDouble();

            QSqlQuery upd(db);
            upd.prepare(QStringLiteral("UPDATE jobs SET started_at=?,ended_at=?,"
                                       "area_worked=?,distance_m=? WHERE id=?"));
            upd.addBindValue(pickEarlier(exStart, rec.startedAt));
            upd.addBindValue(pickLater(exEnd, rec.endedAt));
            upd.addBindValue(exArea + rec.areaWorked);
            upd.addBindValue(exDist + rec.distanceM);
            upd.addBindValue(jobId);
            if (!upd.exec()) { qWarning() << "importJob update:" << upd.lastError().text(); jobId = -1; return false; }

            // the merged job carries its own uuid; adopt the imported one only
            // when the existing row has none (files written before uuid)
            if (exUuid.isEmpty() && !rec.uuid.isEmpty()) {
                QSqlQuery setUuid(db);
                setUuid.prepare(QStringLiteral("UPDATE jobs SET uuid=? WHERE id=?"));
                setUuid.addBindValue(rec.uuid);
                setUuid.addBindValue(jobId);
                if (!setUuid.exec()) { jobId = -1; return false; }
            }
            return true;
        }

        QSqlQuery q(db);
        q.prepare(QStringLiteral(
            "INSERT INTO jobs(field_id,uuid,task_name,work_type,notes,started_at,ended_at,"
            "last_opened_at,status,area_worked,distance_m) VALUES(?,?,?,?,?,?,?,?,?,?,?)"));
        q.addBindValue(fieldId);
        q.addBindValue(rec.uuid.isEmpty() ? newJobUuid() : rec.uuid);
        q.addBindValue(rec.taskName);
        q.addBindValue(rec.workType);
        q.addBindValue(rec.notes);
        q.addBindValue(rec.startedAt.isEmpty() ? nowIso() : rec.startedAt);
        q.addBindValue(rec.endedAt);
        q.addBindValue(rec.lastOpenedAt.isEmpty() ? nowIso() : rec.lastOpenedAt);
        q.addBindValue(rec.status);
        q.addBindValue(rec.areaWorked);
        q.addBindValue(rec.distanceM);
        if (!q.exec()) { qWarning() << "importJob insert:" << q.lastError().text(); return false; }
        jobId = q.lastInsertId().toInt();
        wasCreated = true;
        return true;
    });
    if (created) *created = wasCreated;
    return jobId;
}

int FieldStore::createJob(int fieldId, const JobRec &rec)
{
    int newId = -1;
    submitWriteSync([&](QSqlDatabase &db) {
        QSqlQuery q(db);
        q.prepare(QStringLiteral(
            "INSERT INTO jobs(field_id,uuid,task_name,work_type,notes,started_at,ended_at,"
            "last_opened_at,status,area_worked,distance_m) VALUES(?,?,?,?,?,?,?,?,?,?,?)"));
        q.addBindValue(fieldId);
        q.addBindValue(rec.uuid.isEmpty() ? newJobUuid() : rec.uuid);
        q.addBindValue(rec.taskName);
        q.addBindValue(rec.workType);
        q.addBindValue(rec.notes);
        q.addBindValue(rec.startedAt.isEmpty() ? nowIso() : rec.startedAt);
        q.addBindValue(rec.endedAt);
        q.addBindValue(rec.lastOpenedAt.isEmpty() ? nowIso() : rec.lastOpenedAt);
        q.addBindValue(rec.status);
        q.addBindValue(rec.areaWorked);
        q.addBindValue(rec.distanceM);
        if (!q.exec()) { qWarning() << "createJob:" << q.lastError().text(); return false; }
        newId = q.lastInsertId().toInt();
        return true;
    });
    return newId;
}

QList<JobSummary> FieldStore::jobsForField(int fieldId)
{
    QList<JobSummary> out;
    withReadDb([&](QSqlDatabase &db) {
        QSqlQuery q(db);
        q.prepare(QStringLiteral("SELECT id,field_id,task_name,work_type,last_opened_at,status,area_worked,started_at"
                                 " FROM jobs WHERE field_id=? ORDER BY last_opened_at DESC, id DESC"));
        q.addBindValue(fieldId);
        if (!q.exec()) return false;
        while (q.next()) {
            JobSummary s;
            s.id = q.value(0).toInt();
            s.fieldId = q.value(1).toInt();
            s.taskName = q.value(2).toString();
            s.workType = q.value(3).toString();
            s.lastOpenedAt = q.value(4).toString();
            s.status = q.value(5).toString();
            s.areaWorked = q.value(6).toDouble();
            s.startedAt = q.value(7).toString();
            out.append(s);
        }
        return true;
    });
    return out;
}

bool FieldStore::jobById(int id, JobRec &out)
{
    bool found = false;
    withReadDb([&](QSqlDatabase &db) {
        QSqlQuery q(db);
        q.prepare(QStringLiteral("SELECT * FROM jobs WHERE id=?"));
        q.addBindValue(id);
        if (!q.exec() || !q.next()) return false;
        out.id = q.value("id").toInt();
        out.fieldId = q.value("field_id").toInt();
        out.uuid = q.value("uuid").toString();
        out.taskName = q.value("task_name").toString();
        out.workType = q.value("work_type").toString();
        out.notes = q.value("notes").toString();
        out.startedAt = q.value("started_at").toString();
        out.endedAt = q.value("ended_at").toString();
        out.lastOpenedAt = q.value("last_opened_at").toString();
        out.status = q.value("status").toString();
        out.areaWorked = q.value("area_worked").toDouble();
        out.distanceM = q.value("distance_m").toDouble();
        found = true;
        return true;
    });
    return found;
}

bool FieldStore::updateJob(const JobRec &rec)
{
    return submitWriteSync([&](QSqlDatabase &db) {
        QSqlQuery q(db);
        q.prepare(QStringLiteral(
            "UPDATE jobs SET task_name=?,work_type=?,notes=?,started_at=?,ended_at=?,"
            "last_opened_at=?,status=?,area_worked=?,distance_m=? WHERE id=?"));
        q.addBindValue(rec.taskName);
        q.addBindValue(rec.workType);
        q.addBindValue(rec.notes);
        q.addBindValue(rec.startedAt);
        q.addBindValue(rec.endedAt);
        q.addBindValue(rec.lastOpenedAt);
        q.addBindValue(rec.status);
        q.addBindValue(rec.areaWorked);
        q.addBindValue(rec.distanceM);
        q.addBindValue(rec.id);
        if (!q.exec()) { qWarning() << "updateJob:" << q.lastError().text(); return false; }
        return true;
    });
}

bool FieldStore::deleteJob(int id)
{
    return submitWriteSync([&](QSqlDatabase &db) {
        QSqlQuery q(db);
        q.prepare(QStringLiteral("DELETE FROM jobs WHERE id=?"));
        q.addBindValue(id);
        if (!q.exec()) { qWarning() << "deleteJob:" << q.lastError().text(); return false; }
        return true;
    });
}

QString FieldStore::uniqueTaskName(int fieldId, const QString &base)
{
    QStringList taken;
    withReadDb([&](QSqlDatabase &db) {
        QSqlQuery q(db);
        q.prepare(QStringLiteral("SELECT task_name FROM jobs WHERE field_id=?"));
        q.addBindValue(fieldId);
        if (!q.exec()) return false;
        while (q.next()) taken.append(q.value(0).toString());
        return true;
    });
    if (!taken.contains(base)) return base;
    for (int n = 2; ; n++) {
        QString candidate = QStringLiteral("%1_%2").arg(base).arg(n);
        if (!taken.contains(candidate)) return candidate;
    }
}

QStringList FieldStore::distinctWorkTypes()
{
    QStringList out;
    withReadDb([&](QSqlDatabase &db) {
        QSqlQuery q(db);
        if (!q.exec(QStringLiteral("SELECT DISTINCT work_type FROM jobs"
                                   " WHERE work_type<>'' AND work_type<>'Unknown' ORDER BY work_type")))
            return false;
        while (q.next()) out.append(q.value(0).toString());
        return true;
    });
    return out;
}

int FieldStore::lastJob(int fieldId)
{
    int id = -1;
    withReadDb([&](QSqlDatabase &db) {
        QSqlQuery q(db);
        q.prepare(QStringLiteral("SELECT id FROM jobs WHERE field_id=? ORDER BY last_opened_at DESC, id DESC LIMIT 1"));
        q.addBindValue(fieldId);
        if (q.exec() && q.next()) id = q.value(0).toInt();
        return true;
    });
    return id;
}

int FieldStore::ensureDefaultJob(int fieldId)
{
    // Named recorded paths (job_id NULL) belong to the field by design and must
    // never be adopted into a job. Only legacy session rows are adopted: orphan
    // coverage/contours and the pre-Phase-3 "RecPath" row.
    auto adoptOrphans = [&](int jobId) {
        submitWriteSync([&](QSqlDatabase &db) {
            for (const char *t : { "patches", "contours" }) {
                QSqlQuery q(db);
                q.prepare(QStringLiteral("UPDATE %1 SET job_id=? WHERE field_id=? AND job_id IS NULL")
                              .arg(QLatin1String(t)));
                q.addBindValue(jobId);
                q.addBindValue(fieldId);
                if (!q.exec()) return false;
            }
            QSqlQuery r(db);
            r.prepare(QStringLiteral("UPDATE recpaths SET job_id=? WHERE field_id=? AND job_id IS NULL"
                                     " AND name='RecPath'"));
            r.addBindValue(jobId);
            r.addBindValue(fieldId);
            return r.exec();
        });
    };

    // If the field already has jobs, nothing to migrate.
    int existing = lastJob(fieldId);
    if (existing > 0) {
        adoptOrphans(existing);
        return existing;
    }
    // Does the field have session data at all? Named field paths alone do not
    // justify a synthetic "imported" job.
    bool hasData = false;
    withReadDb([&](QSqlDatabase &db) {
        QSqlQuery q(db);
        q.prepare(QStringLiteral(
            "SELECT (SELECT 1 FROM patches WHERE field_id=? LIMIT 1),"
            " (SELECT 1 FROM contours WHERE field_id=? LIMIT 1),"
            " (SELECT 1 FROM recpaths WHERE field_id=? AND job_id IS NULL"
            "  AND name='RecPath' LIMIT 1)"));
        for (int i = 0; i < 3; i++) q.addBindValue(fieldId);
        if (q.exec() && q.next())
            hasData = !q.value(0).isNull() || !q.value(1).isNull() || !q.value(2).isNull();
        return true;
    });
    if (!hasData) return -1;

    JobRec rec;
    rec.fieldId = fieldId;
    rec.taskName = QStringLiteral("imported-%1").arg(QDate::currentDate().toString(Qt::ISODate));
    rec.workType = QStringLiteral("Unknown");
    rec.notes = QStringLiteral("Imported from legacy field");
    rec.status = QStringLiteral("done");
    rec.startedAt = nowIso();
    rec.endedAt = nowIso();
    rec.lastOpenedAt = nowIso();
    int id = createJob(fieldId, rec);
    if (id > 0)
        adoptOrphans(id);
    return id;
}

// ---------------------------------------------------------------------------
// QGIS layer names. GeoPackage has no folders, so the field name and an
// ordinal prefix are baked into each layer name; QGIS then sorts them into
// visual groups. Names are only cosmetic: the raw tables stay visible.
// ---------------------------------------------------------------------------
namespace {

struct GisLayer {
    const char *table;      // source table (field- or job-scoped)
    const char *suffix;     // "<Field> · <suffix>"
    const char *geomType;
    const char *columns;
};

// field-level layers, in display order
const GisLayer kFieldLayers[] = {
    { "boundaries", "1 Boundary",   "POLYGON",
      "id, field_id, sort_order, drive_thru, npts, geom" },
    { "headlands",  "2 Headland",   "POLYGON",
      "id, field_id, boundary_index, npts, geom" },
    { "tracks",     "3 Tracks",     "LINESTRING",
      "id, field_id, sort_order, name, mode, heading, geom" },
    { "headlines",  "4 Headlines",  "LINESTRING",
      "id, field_id, name, mode, move_distance, geom" },
    { "flags",      "5 Flags",      "POINT",
      "id, field_id, sort_order, color, flag_id, notes, geom" },
    { "tram",       "6 Tramlines",  "LINESTRING",
      "id, field_id, kind, geom" },
    { "tram_lines", "7 Tramlines all", "LINESTRING",
      "id, field_id, line_index, geom" },
    // Named paths have job_id NULL (they belong to the field); session paths
    // carry the job. The names are resolved here so QGIS shows readable
    // attributes instead of bare ids.
    { "recpaths",   "9 Recorded paths", "LINESTRING",
      "id, field_id,"
      " (SELECT name FROM fields WHERE id=field_id) AS field,"
      " job_id, (SELECT task_name FROM jobs WHERE id=job_id) AS job,"
      " name AS path, npts, round(length_m, 1) AS length_m,"
      " (job_id IS NULL) AS field_path, geom" },
};

// layer names are identifiers in SQL and file names to the user: drop what
// breaks either; letters/digits, space, dash, underscore, dot, parentheses
QString sanitizeLayerName(const QString &raw)
{
    QString out;
    out.reserve(raw.size());
    for (const QChar c : raw) {
        if (c.isLetterOrNumber() || c == QLatin1Char(' ') || c == QLatin1Char('-')
            || c == QLatin1Char('_') || c == QLatin1Char('.') || c == QLatin1Char('(')
            || c == QLatin1Char(')'))
            out.append(c);
        else
            out.append(QLatin1Char(' '));
    }
    out = out.simplified();
    return out.isEmpty() ? QStringLiteral("field") : out;
}

} // namespace

bool FieldStore::rebuildGisViews(int fieldId)
{
    return submitWriteSync([&](QSqlDatabase &db) {
        // 1) load the fields to rebuild
        struct FieldRow { int id; QString name; };
        QVector<FieldRow> fields;
        {
            QSqlQuery q(db);
            q.prepare(fieldId > 0 ? QStringLiteral("SELECT id,name FROM fields WHERE id=?")
                                  : QStringLiteral("SELECT id,name FROM fields ORDER BY name"));
            if (fieldId > 0) q.addBindValue(fieldId);
            if (!q.exec()) return false;
            while (q.next()) fields.append({ q.value(0).toInt(), q.value(1).toString() });
        }

        // 2) drop the old views of those fields (registry is the source of truth)
        {
            QSqlQuery q(db);
            q.prepare(fieldId > 0 ? QStringLiteral("SELECT name FROM aog_gis_views WHERE field_id=?")
                                  : QStringLiteral("SELECT name FROM aog_gis_views"));
            if (fieldId > 0) q.addBindValue(fieldId);
            if (!q.exec()) return false;
            QStringList old;
            while (q.next()) old.append(q.value(0).toString());
            for (const QString &name : old) {
                const QString quoted = sqlQuote(name);
                execSql(db, QStringLiteral("DROP VIEW IF EXISTS %1").arg(quoted));
                QSqlQuery d(db);
                d.prepare(QStringLiteral("DELETE FROM gpkg_geometry_columns WHERE table_name=?"));
                d.addBindValue(name); d.exec();
                d.prepare(QStringLiteral("DELETE FROM gpkg_contents WHERE table_name=?"));
                d.addBindValue(name); d.exec();
            }
            QSqlQuery d(db);
            d.prepare(fieldId > 0 ? QStringLiteral("DELETE FROM aog_gis_views WHERE field_id=?")
                                  : QStringLiteral("DELETE FROM aog_gis_views"));
            if (fieldId > 0) d.addBindValue(fieldId);
            if (!d.exec()) return false;
        }

        auto registerLayer = [&](const QString &name, const QString &source,
                                 const QString &geomType, const QString &description,
                                 int fid, int jid) -> bool {
            QSqlQuery c(db);
            c.prepare(QStringLiteral("INSERT OR REPLACE INTO gpkg_contents"
                                     "(table_name,data_type,identifier,description,srs_id)"
                                     " VALUES(?,'features',?,?,4326)"));
            c.addBindValue(name); c.addBindValue(name); c.addBindValue(description);
            if (!c.exec()) return false;
            QSqlQuery g(db);
            g.prepare(QStringLiteral("INSERT OR REPLACE INTO gpkg_geometry_columns"
                                     "(table_name,column_name,geometry_type_name,srs_id,z,m)"
                                     " VALUES(?,'geom',?,4326,0,0)"));
            g.addBindValue(name); g.addBindValue(geomType);
            if (!g.exec()) return false;
            QSqlQuery r(db);
            r.prepare(QStringLiteral("INSERT OR REPLACE INTO aog_gis_views(name,field_id,job_id,base_table,created)"
                                     " VALUES(?,?,?,?,?)"));
            r.addBindValue(name); r.addBindValue(fid);
            r.addBindValue(jid > 0 ? QVariant(jid) : QVariant());
            r.addBindValue(source); r.addBindValue(nowIso());
            return r.exec();
        };

        for (const FieldRow &f : fields) {
            const QString prefix = sanitizeLayerName(f.name);
            for (const GisLayer &l : kFieldLayers) {
                // skip layers that would be empty: less clutter in QGIS
                QSqlQuery cnt(db);
                cnt.prepare(QStringLiteral("SELECT 1 FROM %1 WHERE field_id=? LIMIT 1")
                                .arg(QLatin1String(l.table)));
                cnt.addBindValue(f.id);
                if (!cnt.exec() || !cnt.next()) continue;

                const QString name = QStringLiteral("%1 · %2").arg(prefix, QString::fromUtf8(l.suffix));
                const QString quoted = sqlQuote(name);
                const QString viewSql = QStringLiteral("CREATE VIEW %1 AS SELECT %2 FROM %3 WHERE field_id=%4")
                    .arg(quoted, QString::fromUtf8(l.columns),
                         QLatin1String(l.table)).arg(f.id);
                if (!execSql(db, viewSql)) continue;
                if (!registerLayer(name, QString::fromLatin1(l.table),
                                   QString::fromLatin1(l.geomType),
                                   QStringLiteral("Field \"%1\"").arg(f.name), f.id, -1))
                    return false;
            }

            // One layer per job, holding that job's coverage patches: a polygon
            // per section per yield frame, with the yield attributes. The
            // dissolved coverage stays internal (area/overview) and is not a
            // separate QGIS layer, so a job is one structure and not a job layer
            // plus a patches layer.
            QSqlQuery jobs(db);
            jobs.prepare(QStringLiteral("SELECT j.id, j.task_name, j.work_type,"
                                        " COUNT(p.id), COALESCE(SUM(p.area_m2), 0)"
                                        " FROM jobs j JOIN patches p ON p.job_id = j.id"
                                        " WHERE j.field_id=?"
                                        " GROUP BY j.id ORDER BY j.last_opened_at, j.id"));
            jobs.addBindValue(f.id);
            if (!jobs.exec()) return false;
            while (jobs.next()) {
                const int jid = jobs.value(0).toInt();
                const QString task = jobs.value(1).toString();
                const QString wt = jobs.value(2).toString();
                const int patchCount = jobs.value(3).toInt();
                const double area = jobs.value(4).toDouble();
                const QString name = QStringLiteral("%1 · 8 Job %2")
                    .arg(prefix, sanitizeLayerName(task));
                const QString quoted = sqlQuote(name);
                const QString viewSql = QStringLiteral(
                    "CREATE VIEW %1 AS SELECT p.id, p.job_id, p.field_id, p.patch_index,"
                    " p.color, p.pulse_count, p.capture_ms, p.period_ms, p.speed_kph,"
                    " p.yield_cen_ha, p.mass_kg, p.area_m2, p.crop_index, p.color_index,"
                    " p.yield_source, p.yield_delay_ms, p.geom"
                    " FROM patches p WHERE p.job_id=%2").arg(quoted).arg(jid);
                if (!execSql(db, viewSql)) continue;
                const QString desc = QStringLiteral("Field %1, job %2%3, %4 patches, %5 m2")
                    .arg(f.name, task,
                         wt.isEmpty() ? QString() : QStringLiteral(" (%1)").arg(wt))
                    .arg(patchCount)
                    .arg(area, 0, 'f', 0);
                if (!registerLayer(name, QStringLiteral("patches"), QStringLiteral("POLYGON"),
                                   desc, f.id, jid))
                    return false;
            }
        }

        // 3) extents of the new layers + the raw tables they read from
        return refreshContents(db);
    });
}

bool FieldStore::refreshGpkgContents()
{
    return submitWriteSync([this](QSqlDatabase &db) { return refreshContents(db); });
}

bool FieldStore::backupTo(const QString &destPath)
{
    if (!m_open) return false;
    QFile::remove(destPath);   // VACUUM INTO refuses an existing output file
    QString escaped = destPath;
    escaped.replace(QLatin1Char('\''), QLatin1String("''"));
    const QString sql = QStringLiteral("VACUUM INTO '%1'").arg(escaped);
    QSemaphore sem;
    bool ok = false;
    // VACUUM cannot run inside a transaction, so bypass submitWriteSync
    QMetaObject::invokeMethod(m_writer, [this, sql, &sem, &ok]() {
        QSqlDatabase db = QSqlDatabase::database(m_writeConnName);
        QSqlQuery q(db);
        ok = q.exec(sql);
        if (!ok) qWarning() << "FieldStore backup failed:" << q.lastError().text();
        sem.release();
    }, Qt::QueuedConnection);
    sem.acquire();
    return ok;
}

bool FieldStore::integrityOk()
{
    bool ok = false;
    withReadDb([&](QSqlDatabase &db) {
        QSqlQuery q(db);
        if (q.exec(QStringLiteral("PRAGMA quick_check;")) && q.next())
            ok = (q.value(0).toString() == QLatin1String("ok"));
        return true;
    });
    return ok;
}
// ===========================================================================
// Entity helpers
// ===========================================================================
namespace {

gpkg::GeoRef fieldGeoRef(QSqlDatabase &db, int fieldId)
{
    QSqlQuery q(db);
    q.prepare(QStringLiteral("SELECT origin_lat,origin_lon FROM fields WHERE id=?"));
    q.addBindValue(fieldId);
    if (q.exec() && q.next())
        return gpkg::makeGeoRef(q.value(0).toDouble(), q.value(1).toDouble());
    return gpkg::makeGeoRef(0, 0);
}

int jobFieldId(QSqlDatabase &db, int jobId)
{
    QSqlQuery q(db);
    q.prepare(QStringLiteral("SELECT field_id FROM jobs WHERE id=?"));
    q.addBindValue(jobId);
    if (q.exec() && q.next()) return q.value(0).toInt();
    return -1;
}

QByteArray headingsToJson(const QVector<StorePt> &pts)
{
    QJsonArray a;
    for (const StorePt &p : pts) a.append(p.h);
    return QJsonDocument(a).toJson(QJsonDocument::Compact);
}

// Fast parser for the flat numeric array written by headingsToJson().
// Avoids building a full QJsonDocument/QJsonValue tree for every point.
static bool parseHeadingsFast(const QByteArray &json, QVector<double> &out)
{
    out.clear();
    const char *p = json.constData();
    const char *end = p + json.size();
    auto skipWs = [&]() {
        while (p < end && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')) ++p;
    };
    skipWs();
    if (p >= end || *p != '[') return false;
    ++p;
    skipWs();
    if (p < end && *p == ']') {
        ++p;
        skipWs();
        return p == end;
    }
    while (p < end) {
        skipWs();
        bool neg = false;
        if (p < end && (*p == '-' || *p == '+')) { neg = (*p == '-'); ++p; }
        if (p >= end || *p < '0' || *p > '9') return false;
        double intPart = 0.0;
        while (p < end && *p >= '0' && *p <= '9') {
            intPart = intPart * 10.0 + double(*p - '0');
            ++p;
        }
        double frac = 0.0, scale = 1.0;
        if (p < end && *p == '.') {
            ++p;
            while (p < end && *p >= '0' && *p <= '9') {
                frac = frac * 10.0 + double(*p - '0');
                scale *= 10.0;
                ++p;
            }
        }
        double value = intPart + frac / scale;
        if (p < end && (*p == 'e' || *p == 'E')) {
            ++p;
            bool expNeg = false;
            if (p < end && (*p == '-' || *p == '+')) { expNeg = (*p == '-'); ++p; }
            if (p >= end || *p < '0' || *p > '9') return false;
            int exp = 0;
            while (p < end && *p >= '0' && *p <= '9') {
                if (exp < 1000) exp = exp * 10 + int(*p - '0');
                ++p;
            }
            value *= std::pow(10.0, expNeg ? -exp : exp);
        }
        out.append(neg ? -value : value);
        skipWs();
        if (p >= end) return false;
        if (*p == ',') { ++p; continue; }
        if (*p == ']') {
            ++p;
            skipWs();
            return p == end;
        }
        return false;
    }
    return false;
}

QVector<double> headingsFromJson(const QByteArray &json)
{
    QVector<double> out;
    if (json.isEmpty()) return out;
    if (parseHeadingsFast(json, out)) return out;
    // Fallback for older/unexpected JSON (pretty-printed or non-numeric).
    out.clear();
    const QJsonArray a = QJsonDocument::fromJson(json).array();
    out.reserve(a.size());
    for (const QJsonValue &v : a) out.append(v.toDouble());
    return out;
}

// WGS84 geometry blob -> local points (headings restored from JSON if given)
QVector<StorePt> blobToPts(const QByteArray &blob, const gpkg::GeoRef &ref,
                           const QVector<double> &headings, int npts = -1)
{
    QVector<StorePt> out;
    gpkg::GeomType t; QVector<QVector<QPointF>> rings; int srs;
    if (!gpkg::decode(blob, t, rings, srs) || rings.isEmpty()) return out;
    const QVector<QPointF> &pts = rings[0];
    int count = (npts >= 0 && npts <= pts.size()) ? npts : pts.size();
    out.reserve(count);
    for (int i = 0; i < count; i++) {
        StorePt sp;
        gpkg::toLocal(ref, pts[i].y(), pts[i].x(), sp.e, sp.n);
        sp.h = i < headings.size() ? headings[i] : 0;
        out.append(sp);
    }
    return out;
}

QByteArray ptsToLineBlob(const QVector<StorePt> &pts, const gpkg::GeoRef &ref)
{
    QVector<QPointF> wgs;
    wgs.reserve(pts.size());
    for (const StorePt &p : pts) wgs.append(gpkg::toWgs(ref, p.e, p.n));
    return gpkg::encodeLineString(wgs, 4326);
}

QByteArray ptsToPolygonBlob(const QVector<StorePt> &pts, const gpkg::GeoRef &ref)
{
    QVector<QPointF> wgs;
    wgs.reserve(pts.size());
    for (const StorePt &p : pts) wgs.append(gpkg::toWgs(ref, p.e, p.n));
    return gpkg::encodePolygon({ wgs }, 4326);
}

QVector<QPointF> localToWgsPts(const QVector<QPointF> &local, const gpkg::GeoRef &ref)
{
    QVector<QPointF> wgs;
    wgs.reserve(local.size());
    for (const QPointF &p : local) wgs.append(gpkg::toWgs(ref, p.x(), p.y()));
    return wgs;
}

QVector<QPointF> wgsBlobToLocalPts(const QByteArray &blob, const gpkg::GeoRef &ref)
{
    QVector<QPointF> out;
    gpkg::GeomType t; QVector<QVector<QPointF>> rings; int srs;
    if (!gpkg::decode(blob, t, rings, srs) || rings.isEmpty()) return out;
    out.reserve(rings[0].size());
    for (const QPointF &p : rings[0]) {
        double e, n;
        gpkg::toLocal(ref, p.y(), p.x(), e, n);
        out.append(QPointF(e, n));
    }
    return out;
}

// triangle-strip outline polygon (one side forward, other side reversed)
QVector<QPointF> stripOutline(const QVector<QPointF> &strip)
{
    QVector<QPointF> a, b;
    for (int i = 0; i < strip.size(); i++) {
        if (i % 2 == 0) a.append(strip[i]); else b.append(strip[i]);
    }
    QVector<QPointF> outline = a;
    for (int i = b.size() - 1; i >= 0; i--) outline.append(b[i]);
    return outline;
}

} // namespace

// ===========================================================================
// boundaries / headlands
// ===========================================================================
bool FieldStore::saveBoundaries(int fieldId, const QList<BoundaryRec> &recs)
{
    return submitWriteSync([&](QSqlDatabase &db) {
        gpkg::GeoRef ref = fieldGeoRef(db, fieldId);
        QSqlQuery del(db);
        del.prepare(QStringLiteral("DELETE FROM boundaries WHERE field_id=?"));
        del.addBindValue(fieldId);
        if (!del.exec()) return false;
        int order = 0;
        for (const BoundaryRec &r : recs) {
            QSqlQuery q(db);
            q.prepare(QStringLiteral("INSERT INTO boundaries(field_id,sort_order,drive_thru,npts,geom,headings)"
                                     " VALUES(?,?,?,?,?,?)"));
            q.addBindValue(fieldId);
            q.addBindValue(order++);
            q.addBindValue(r.driveThru ? 1 : 0);
            q.addBindValue(r.pts.size());
            q.addBindValue(ptsToPolygonBlob(r.pts, ref));
            q.addBindValue(headingsToJson(r.pts));
            if (!q.exec()) { qWarning() << "saveBoundaries:" << q.lastError().text(); return false; }
        }
                touchContents(db, "boundaries");
return true;
    });
}

QList<BoundaryRec> FieldStore::loadBoundaries(int fieldId)
{
    QList<BoundaryRec> out;
    withReadDb([&](QSqlDatabase &db) {
        gpkg::GeoRef ref = fieldGeoRef(db, fieldId);
        QSqlQuery q(db);
        q.prepare(QStringLiteral("SELECT drive_thru,npts,geom,headings FROM boundaries"
                                 " WHERE field_id=? ORDER BY sort_order"));
        q.addBindValue(fieldId);
        if (!q.exec()) return false;
        while (q.next()) {
            BoundaryRec r;
            r.driveThru = q.value(0).toInt() != 0;
            r.pts = blobToPts(q.value(2).toByteArray(), ref,
                              headingsFromJson(q.value(3).toByteArray()), q.value(1).toInt());
            out.append(r);
        }
        return true;
    });
    return out;
}

bool FieldStore::saveHeadlands(int fieldId, const QList<HeadlandRec> &recs)
{
    return submitWriteSync([&](QSqlDatabase &db) {
        gpkg::GeoRef ref = fieldGeoRef(db, fieldId);
        QSqlQuery del(db);
        del.prepare(QStringLiteral("DELETE FROM headlands WHERE field_id=?"));
        del.addBindValue(fieldId);
        if (!del.exec()) return false;
        for (const HeadlandRec &r : recs) {
            QSqlQuery q(db);
            q.prepare(QStringLiteral("INSERT INTO headlands(field_id,boundary_index,npts,geom,headings)"
                                     " VALUES(?,?,?,?,?)"));
            q.addBindValue(fieldId);
            q.addBindValue(r.boundaryIndex);
            q.addBindValue(r.pts.size());
            q.addBindValue(ptsToPolygonBlob(r.pts, ref));
            q.addBindValue(headingsToJson(r.pts));
            if (!q.exec()) return false;
        }
                touchContents(db, "headlands");
return true;
    });
}

QList<HeadlandRec> FieldStore::loadHeadlands(int fieldId)
{
    QList<HeadlandRec> out;
    withReadDb([&](QSqlDatabase &db) {
        gpkg::GeoRef ref = fieldGeoRef(db, fieldId);
        QSqlQuery q(db);
        q.prepare(QStringLiteral("SELECT boundary_index,npts,geom,headings FROM headlands"
                                 " WHERE field_id=? ORDER BY id"));
        q.addBindValue(fieldId);
        if (!q.exec()) return false;
        while (q.next()) {
            HeadlandRec r;
            r.boundaryIndex = q.value(0).toInt();
            r.pts = blobToPts(q.value(2).toByteArray(), ref,
                              headingsFromJson(q.value(3).toByteArray()), q.value(1).toInt());
            out.append(r);
        }
        return true;
    });
    return out;
}

// ===========================================================================
// tracks / flags
// ===========================================================================
bool FieldStore::saveTracks(int fieldId, const QList<TrackRec> &recs)
{
    return submitWriteSync([&](QSqlDatabase &db) {
        gpkg::GeoRef ref = fieldGeoRef(db, fieldId);
        QSqlQuery del(db);
        del.prepare(QStringLiteral("DELETE FROM tracks WHERE field_id=?"));
        del.addBindValue(fieldId);
        if (!del.exec()) return false;
        int order = 0;
        for (const TrackRec &r : recs) {
            QSqlQuery q(db);
            q.prepare(QStringLiteral("INSERT INTO tracks(field_id,sort_order,name,kind,heading,"
                                     "pt_a_e,pt_a_n,pt_b_e,pt_b_n,nudge,mode,visible,geom,headings)"
                                     " VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?)"));
            q.addBindValue(fieldId);
            q.addBindValue(order++);
            q.addBindValue(r.name);
            q.addBindValue(r.mode);
            q.addBindValue(r.heading);
            q.addBindValue(r.ptA.e); q.addBindValue(r.ptA.n);
            q.addBindValue(r.ptB.e); q.addBindValue(r.ptB.n);
            q.addBindValue(r.nudge);
            q.addBindValue(r.mode);
            q.addBindValue(r.visible ? 1 : 0);
            q.addBindValue(ptsToLineBlob(r.curvePts, ref));
            q.addBindValue(headingsToJson(r.curvePts));
            if (!q.exec()) { qWarning() << "saveTracks:" << q.lastError().text(); return false; }
        }
                touchContents(db, "tracks");
return true;
    });
}

QList<TrackRec> FieldStore::loadTracks(int fieldId)
{
    QList<TrackRec> out;
    withReadDb([&](QSqlDatabase &db) {
        gpkg::GeoRef ref = fieldGeoRef(db, fieldId);
        QSqlQuery q(db);
        q.prepare(QStringLiteral("SELECT name,kind,heading,pt_a_e,pt_a_n,pt_b_e,pt_b_n,nudge,mode,visible,geom,headings"
                                 " FROM tracks WHERE field_id=? ORDER BY sort_order"));
        q.addBindValue(fieldId);
        if (!q.exec()) return false;
        while (q.next()) {
            TrackRec r;
            r.name = q.value(0).toString();
            r.mode = q.value(1).toInt();
            r.heading = q.value(2).toDouble();
            r.ptA.e = q.value(3).toDouble(); r.ptA.n = q.value(4).toDouble();
            r.ptB.e = q.value(5).toDouble(); r.ptB.n = q.value(6).toDouble();
            r.nudge = q.value(7).toDouble();
            r.mode = q.value(8).toInt();
            r.visible = q.value(9).toInt() != 0;
            r.curvePts = blobToPts(q.value(10).toByteArray(), ref,
                                   headingsFromJson(q.value(11).toByteArray()));
            out.append(r);
        }
        return true;
    });
    return out;
}

bool FieldStore::saveFlags(int fieldId, const QList<FlagRec> &recs)
{
    return submitWriteSync([&](QSqlDatabase &db) {
        QSqlQuery del(db);
        del.prepare(QStringLiteral("DELETE FROM flags WHERE field_id=?"));
        del.addBindValue(fieldId);
        if (!del.exec()) return false;
        int order = 0;
        for (const FlagRec &r : recs) {
            QSqlQuery q(db);
            q.prepare(QStringLiteral("INSERT INTO flags(field_id,sort_order,geom,color,flag_id,heading,notes)"
                                     " VALUES(?,?,?,?,?,?,?)"));
            q.addBindValue(fieldId);
            q.addBindValue(order++);
            q.addBindValue(gpkg::encodePoint(r.lon, r.lat, 4326));
            q.addBindValue(r.color);
            q.addBindValue(r.flagId);
            q.addBindValue(r.heading);
            q.addBindValue(r.notes);
            if (!q.exec()) return false;
        }
                touchContents(db, "flags");
return true;
    });
}

QList<FlagRec> FieldStore::loadFlags(int fieldId)
{
    QList<FlagRec> out;
    withReadDb([&](QSqlDatabase &db) {
        gpkg::GeoRef ref = fieldGeoRef(db, fieldId);
        QSqlQuery q(db);
        q.prepare(QStringLiteral("SELECT geom,color,flag_id,heading,notes FROM flags"
                                 " WHERE field_id=? ORDER BY sort_order"));
        q.addBindValue(fieldId);
        if (!q.exec()) return false;
        while (q.next()) {
            FlagRec r;
            gpkg::GeomType t; QVector<QVector<QPointF>> rings; int srs;
            if (gpkg::decode(q.value(0).toByteArray(), t, rings, srs) && !rings.isEmpty()) {
                r.lon = rings[0][0].x(); r.lat = rings[0][0].y();
            }
            gpkg::toLocal(ref, r.lat, r.lon, r.e, r.n);
            r.color = q.value(1).toInt();
            r.flagId = q.value(2).toInt();
            r.heading = q.value(3).toDouble();
            r.notes = q.value(4).toString();
            out.append(r);
        }
        return true;
    });
    return out;
}

// ===========================================================================
// patches / contours (append-only hot paths)
// ===========================================================================
// Column order shared by loadPatches/loadPatchGroups.
static PatchRec patchFromRow(const QSqlQuery &q, int off)
{
    PatchRec r;
    r.color = q.value(off + 0).toUInt();
    gpkg::GeomType t; QVector<QVector<QPointF>> rings; int srs = 0;
    if (gpkg::decode(q.value(off + 1).toByteArray(), t, rings, srs) && !rings.isEmpty())
        r.strip = rings[0];
    const QVariant pulse = q.value(off + 2);
    const QVariant period = q.value(off + 4);
    const QVariant speed = q.value(off + 5);
    const QVariant yield = q.value(off + 6);
    r.hasYield = !yield.isNull();
    r.pulseCount = pulse.isNull() ? 0 : pulse.toInt();
    r.captureMs = q.value(off + 3).isNull() ? 0 : q.value(off + 3).toLongLong();
    r.periodMs = period.isNull() ? 0.0 : period.toDouble();
    r.speedKph = speed.isNull() ? 0.0 : speed.toDouble();
    r.yieldCenHa = yield.isNull() ? 0.0 : yield.toDouble();
    r.massKg = q.value(off + 7).isNull() ? 0.0 : q.value(off + 7).toDouble();
    r.areaM2 = q.value(off + 8).isNull() ? 0.0 : q.value(off + 8).toDouble();
    r.cropIndex = q.value(off + 9).isNull() ? -1 : q.value(off + 9).toInt();
    r.colorIndex = q.value(off + 10).isNull() ? -2 : q.value(off + 10).toInt();
    r.yieldSource = q.value(off + 11).isNull() ? 0 : q.value(off + 11).toInt();
    r.yieldDelayMs = q.value(off + 12).isNull() ? 0 : q.value(off + 12).toInt();
    r.moisture = q.value(off + 13).isNull() ? 0.0 : q.value(off + 13).toDouble();
    return r;
}

static const char *const kPatchColumns =
    "color,strip,pulse_count,capture_ms,period_ms,speed_kph,yield_cen_ha,mass_kg,"
    "area_m2,crop_index,color_index,yield_source,yield_delay_ms,moisture";

bool FieldStore::appendPatches(int jobId, const QList<PatchRec> &recs, bool dedup)
{
    return appendPatchesFrom(jobId, localTractorUuid(), recs, dedup);
}

bool FieldStore::appendPatchesFrom(int jobId, const QString &tractorUuid,
                                   const QList<PatchRec> &recs, bool dedup)
{
    if (recs.isEmpty()) return true;
    const QString tractor = tractorUuid.isEmpty() ? localTractorUuid() : tractorUuid;
    return submitWriteSync([&](QSqlDatabase &db) {
        int fieldId = jobFieldId(db, jobId);
        gpkg::GeoRef ref = fieldGeoRef(db, fieldId);
        QSqlQuery cnt(db);
        cnt.prepare(QStringLiteral("SELECT COALESCE(MAX(patch_index),-1) FROM patches WHERE job_id=?"));
        cnt.addBindValue(jobId);
        int idx = 0;
        if (cnt.exec() && cnt.next()) idx = cnt.value(0).toInt() + 1;
        // strips are stored losslessly as their own blob, so "already here" is
        // a plain comparison against what this job holds
        QSet<QByteArray> seen;
        if (dedup) {
            QSqlQuery ex(db);
            ex.prepare(QStringLiteral("SELECT strip FROM patches WHERE job_id=?"));
            ex.addBindValue(jobId);
            if (ex.exec())
                while (ex.next()) seen.insert(ex.value(0).toByteArray());
        }
        for (const PatchRec &r : recs) {
            // A strip needs at least two cross-sections (four points) to form a
            // polygon; anything shorter used to be written as a 2-byte GPKG
            // header, which QGIS reports as an invalid feature.
            if (r.strip.size() < 4) continue;
            QByteArray stripBlob = gpkg::encodeLineString(r.strip, -1);
            if (dedup) {
                if (seen.contains(stripBlob)) continue;
                seen.insert(stripBlob);
            }
            const bool hasYield = r.hasYield;
            QSqlQuery q(db);
            q.prepare(QStringLiteral("INSERT INTO patches(field_id,job_id,tractor_uuid,patch_index,color,geom,strip,"
                                     "pulse_count,capture_ms,period_ms,speed_kph,yield_cen_ha,mass_kg,area_m2,"
                                     "crop_index,color_index,yield_source,yield_delay_ms,moisture)"
                                     " VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)"));
            q.addBindValue(fieldId);
            q.addBindValue(jobId);
            q.addBindValue(tractor);
            q.addBindValue(idx++);
            q.addBindValue((int)r.color);
            q.addBindValue(gpkg::encodePolygon({ localToWgsPts(stripOutline(r.strip), ref) }, 4326));
            // lossless local strip (srs -1 = undefined cartesian)
            q.addBindValue(stripBlob);
            q.addBindValue(hasYield ? QVariant(r.pulseCount) : QVariant());
            q.addBindValue(r.captureMs > 0 ? QVariant(r.captureMs) : QVariant());
            q.addBindValue(hasYield ? QVariant(r.periodMs) : QVariant());
            q.addBindValue(hasYield ? QVariant(r.speedKph) : QVariant());
            q.addBindValue(hasYield ? QVariant(r.yieldCenHa) : QVariant());
            q.addBindValue(hasYield ? QVariant(r.massKg) : QVariant());
            q.addBindValue((hasYield || r.areaM2 > 0.0) ? QVariant(r.areaM2) : QVariant());
            q.addBindValue(r.cropIndex >= 0 ? QVariant(r.cropIndex) : QVariant());
            q.addBindValue(r.colorIndex > -2 ? QVariant(r.colorIndex) : QVariant());
            q.addBindValue(r.yieldSource);
            q.addBindValue(hasYield ? QVariant(r.yieldDelayMs) : QVariant());
            q.addBindValue(hasYield ? QVariant(r.moisture) : QVariant());
            if (!q.exec()) { qWarning() << "appendPatches:" << q.lastError().text(); return false; }
        }
                touchContents(db, "patches");
return true;
    });
}

QList<PatchRec> FieldStore::loadPatches(int jobId)
{
    QList<PatchRec> out;
    withReadDb([&](QSqlDatabase &db) {
        QSqlQuery q(db);
        q.prepare(QStringLiteral("SELECT %1 FROM patches WHERE job_id=? ORDER BY patch_index")
                      .arg(QLatin1String(kPatchColumns)));
        q.addBindValue(jobId);
        if (!q.exec()) return false;
        while (q.next())
            out.append(patchFromRow(q, 0));
        return true;
    });
    return out;
}

bool FieldStore::forEachPatch(int jobId, const std::function<bool(PatchRec &)> &fn)
{
    bool ok = false;
    withReadDb([&](QSqlDatabase &db) {
        QSqlQuery q(db);
        q.prepare(QStringLiteral("SELECT %1 FROM patches WHERE job_id=? ORDER BY patch_index")
                      .arg(QLatin1String(kPatchColumns)));
        q.addBindValue(jobId);
        if (!q.exec()) return false;
        while (q.next()) {
            PatchRec rec = patchFromRow(q, 0);
            if (!fn(rec)) return false;
        }
        ok = true;
        return true;
    });
    return ok;
}

bool FieldStore::patchGeometryStats(int jobId, PatchGeometryStats &out)
{
    out = PatchGeometryStats{};
    bool ok = false;
    withReadDb([&](QSqlDatabase &db) {
        // A strip is our GPKG LineString blob: 17-byte header + 16 bytes per
        // point. length(blob) reads only the size, not the payload.
        QSqlQuery q(db);
        q.prepare(QStringLiteral(
            "SELECT COUNT(*),"
            " COALESCE(SUM(CASE WHEN strip IS NOT NULL AND length(strip) >= 17"
            "                  THEN (length(strip) - 17) / 16 ELSE 0 END), 0)"
            " FROM patches WHERE job_id=?"));
        q.addBindValue(jobId);
        if (!q.exec() || !q.next()) return false;
        out.patchCount = q.value(0).toInt();
        out.pointCount = q.value(1).toLongLong();
        ok = true;
        return true;
    });
    return ok;
}

QList<PatchGroupRec> FieldStore::loadPatchGroups(int jobId)
{
    QList<PatchGroupRec> out;
    withReadDb([&](QSqlDatabase &db) {
        QSqlQuery q(db);
        q.prepare(QStringLiteral("SELECT tractor_uuid,%1 FROM patches"
                                 " WHERE job_id=? ORDER BY patch_index")
                      .arg(QLatin1String(kPatchColumns)));
        q.addBindValue(jobId);
        if (!q.exec()) return false;
        // one group per tractor, in the order the tractors first appear
        QHash<QString, int> at;
        while (q.next()) {
            QString tractor = q.value(0).toString();
            if (tractor.isEmpty()) tractor = localTractorUuid();
            int i = at.value(tractor, -1);
            if (i < 0) { i = out.size(); at.insert(tractor, i); out.append(PatchGroupRec{ tractor, {} }); }
            out[i].patches.append(patchFromRow(q, 1));
        }
        return true;
    });
    return out;
}

bool FieldStore::appendContours(int jobId, const QList<ContourRec> &recs)
{
    if (recs.isEmpty()) return true;
    return submitWriteSync([&](QSqlDatabase &db) {
        int fieldId = jobFieldId(db, jobId);
        gpkg::GeoRef ref = fieldGeoRef(db, fieldId);
        QSqlQuery cnt(db);
        cnt.prepare(QStringLiteral("SELECT COALESCE(MAX(strip_index),-1) FROM contours WHERE job_id=?"));
        cnt.addBindValue(jobId);
        int idx = 0;
        if (cnt.exec() && cnt.next()) idx = cnt.value(0).toInt() + 1;
        for (const ContourRec &r : recs) {
            QSqlQuery q(db);
            q.prepare(QStringLiteral("INSERT INTO contours(field_id,job_id,strip_index,geom,headings)"
                                     " VALUES(?,?,?,?,?)"));
            q.addBindValue(fieldId);
            q.addBindValue(jobId);
            q.addBindValue(idx++);
            q.addBindValue(ptsToLineBlob(r.pts, ref));
            q.addBindValue(headingsToJson(r.pts));
            if (!q.exec()) return false;
        }
                touchContents(db, "contours");
return true;
    });
}

QList<ContourRec> FieldStore::loadContours(int jobId)
{
    QList<ContourRec> out;
    withReadDb([&](QSqlDatabase &db) {
        int fieldId = jobFieldId(db, jobId);
        gpkg::GeoRef ref = fieldGeoRef(db, fieldId);
        QSqlQuery q(db);
        q.prepare(QStringLiteral("SELECT geom,headings FROM contours WHERE job_id=? ORDER BY strip_index"));
        q.addBindValue(jobId);
        if (!q.exec()) return false;
        while (q.next()) {
            ContourRec r;
            r.pts = blobToPts(q.value(0).toByteArray(), ref, headingsFromJson(q.value(1).toByteArray()));
            out.append(r);
        }
        return true;
    });
    return out;
}

// ===========================================================================
// headlines / tram / recpaths
// ===========================================================================
bool FieldStore::saveHeadlines(int fieldId, const QList<HeadlineRec> &recs)
{
    return submitWriteSync([&](QSqlDatabase &db) {
        gpkg::GeoRef ref = fieldGeoRef(db, fieldId);
        QSqlQuery del(db);
        del.prepare(QStringLiteral("DELETE FROM headlines WHERE field_id=?"));
        del.addBindValue(fieldId);
        if (!del.exec()) return false;
        for (const HeadlineRec &r : recs) {
            QSqlQuery q(db);
            q.prepare(QStringLiteral("INSERT INTO headlines(field_id,name,mode,move_distance,a_point,geom)"
                                     " VALUES(?,?,?,?,?,?)"));
            q.addBindValue(fieldId);
            q.addBindValue(r.name);
            q.addBindValue(r.mode);
            q.addBindValue(r.moveDistance);
            q.addBindValue(r.aPoint);
            q.addBindValue(ptsToLineBlob(r.pts, ref));
            if (!q.exec()) return false;
        }
                touchContents(db, "headlines");
return true;
    });
}

QList<HeadlineRec> FieldStore::loadHeadlines(int fieldId)
{
    QList<HeadlineRec> out;
    withReadDb([&](QSqlDatabase &db) {
        gpkg::GeoRef ref = fieldGeoRef(db, fieldId);
        QSqlQuery q(db);
        q.prepare(QStringLiteral("SELECT name,mode,move_distance,a_point,geom FROM headlines"
                                 " WHERE field_id=? ORDER BY id"));
        q.addBindValue(fieldId);
        if (!q.exec()) return false;
        while (q.next()) {
            HeadlineRec r;
            r.name = q.value(0).toString();
            r.mode = q.value(1).toInt();
            r.moveDistance = q.value(2).toDouble();
            r.aPoint = q.value(3).toInt();
            r.pts = blobToPts(q.value(4).toByteArray(), ref, {});
            out.append(r);
        }
        return true;
    });
    return out;
}

bool FieldStore::saveTram(int fieldId, const TramRec &rec)
{
    return submitWriteSync([&](QSqlDatabase &db) {
        gpkg::GeoRef ref = fieldGeoRef(db, fieldId);
        QSqlQuery del(db);
        del.prepare(QStringLiteral("DELETE FROM tram WHERE field_id=?"));
        del.addBindValue(fieldId);
        if (!del.exec()) return false;
        del.prepare(QStringLiteral("DELETE FROM tram_lines WHERE field_id=?"));
        del.addBindValue(fieldId);
        if (!del.exec()) return false;
        auto insertPart = [&](const char *kind, const QVector<QPointF> &pts) {
            QSqlQuery q(db);
            q.prepare(QStringLiteral("INSERT INTO tram(field_id,kind,geom) VALUES(?,?,?)"));
            q.addBindValue(fieldId);
            q.addBindValue(QString::fromLatin1(kind));
            q.addBindValue(gpkg::encodeLineString(localToWgsPts(pts, ref), 4326));
            return q.exec();
        };
        if (!insertPart("outer", rec.outer)) return false;
        if (!insertPart("inner", rec.inner)) return false;
        int idx = 0;
        for (const QVector<QPointF> &line : rec.lines) {
            QSqlQuery q(db);
            q.prepare(QStringLiteral("INSERT INTO tram_lines(field_id,line_index,geom) VALUES(?,?,?)"));
            q.addBindValue(fieldId);
            q.addBindValue(idx++);
            q.addBindValue(gpkg::encodeLineString(localToWgsPts(line, ref), 4326));
            if (!q.exec()) return false;
        }
        touchContents(db, "tram");
        touchContents(db, "tram_lines");
        return true;
    });
}

TramRec FieldStore::loadTram(int fieldId)
{
    TramRec out;
    withReadDb([&](QSqlDatabase &db) {
        gpkg::GeoRef ref = fieldGeoRef(db, fieldId);
        QSqlQuery q(db);
        q.prepare(QStringLiteral("SELECT kind,geom FROM tram WHERE field_id=? ORDER BY id"));
        q.addBindValue(fieldId);
        if (q.exec()) {
            while (q.next()) {
                QVector<QPointF> pts = wgsBlobToLocalPts(q.value(1).toByteArray(), ref);
                if (q.value(0).toString() == QLatin1String("outer")) out.outer = pts;
                else out.inner = pts;
            }
        }
        QSqlQuery l(db);
        l.prepare(QStringLiteral("SELECT geom FROM tram_lines WHERE field_id=? ORDER BY line_index"));
        l.addBindValue(fieldId);
        if (l.exec()) {
            while (l.next())
                out.lines.append(wgsBlobToLocalPts(l.value(0).toByteArray(), ref));
        }
        return true;
    });
    return out;
}

// straight-line length of a path in the field's local metre plane
static double recPathLengthM(const QVector<RecPathPtRec> &pts)
{
    double len = 0;
    for (int i = 1; i < pts.size(); i++)
        len += std::hypot(pts[i].e - pts[i - 1].e, pts[i].n - pts[i - 1].n);
    return len;
}

bool FieldStore::saveRecPaths(int jobId, const QList<RecPathRec> &recs, bool replace)
{
    return submitWriteSync([&](QSqlDatabase &db) {
        int fieldId = jobFieldId(db, jobId);
        gpkg::GeoRef ref = fieldGeoRef(db, fieldId);
        if (replace) {
            QSqlQuery del(db);
            del.prepare(QStringLiteral("DELETE FROM recpaths WHERE job_id=?"));
            del.addBindValue(jobId);
            if (!del.exec()) return false;
        }
        for (const RecPathRec &r : recs) {
            QVector<StorePt> pts;
            QJsonArray speeds, works, headings;
            pts.reserve(r.pts.size());
            for (const RecPathPtRec &p : r.pts) {
                pts.append({ p.e, p.n, p.heading });
                speeds.append(p.speed);
                works.append(p.work);
                headings.append(p.heading);
            }
            QSqlQuery q(db);
            q.prepare(QStringLiteral("INSERT INTO recpaths(field_id,job_id,name,geom,speeds,work_flags,headings,"
                                     "npts,length_m) VALUES(?,?,?,?,?,?,?,?,?)"));
            q.addBindValue(fieldId);
            q.addBindValue(jobId);
            q.addBindValue(r.name);
            q.addBindValue(ptsToLineBlob(pts, ref));
            q.addBindValue(QJsonDocument(speeds).toJson(QJsonDocument::Compact));
            q.addBindValue(QJsonDocument(works).toJson(QJsonDocument::Compact));
            q.addBindValue(QJsonDocument(headings).toJson(QJsonDocument::Compact));
            q.addBindValue(r.pts.size());
            q.addBindValue(recPathLengthM(r.pts));
            if (!q.exec()) { qWarning() << "saveRecPaths:" << q.lastError().text(); return false; }
        }
        touchContents(db, "recpaths");
        return true;
    });
}

QList<RecPathRec> FieldStore::loadRecPaths(int jobId)
{
    QList<RecPathRec> out;
    withReadDb([&](QSqlDatabase &db) {
        int fieldId = jobFieldId(db, jobId);
        gpkg::GeoRef ref = fieldGeoRef(db, fieldId);
        QSqlQuery q(db);
        q.prepare(QStringLiteral("SELECT name,geom,speeds,work_flags,headings FROM recpaths"
                                 " WHERE job_id=? ORDER BY id"));
        q.addBindValue(jobId);
        if (!q.exec()) return false;
        while (q.next()) {
            RecPathRec r;
            r.name = q.value(0).toString();
            QVector<StorePt> pts = blobToPts(q.value(1).toByteArray(), ref,
                                             headingsFromJson(q.value(4).toByteArray()));
            const QJsonArray speeds = QJsonDocument::fromJson(q.value(2).toByteArray()).array();
            const QJsonArray works = QJsonDocument::fromJson(q.value(3).toByteArray()).array();
            r.pts.reserve(pts.size());
            for (int i = 0; i < pts.size(); i++) {
                RecPathPtRec p;
                p.e = pts[i].e; p.n = pts[i].n; p.heading = pts[i].h;
                p.speed = i < speeds.size() ? speeds[i].toDouble() : 0;
                p.work = i < works.size() ? works[i].toBool() : false;
                r.pts.append(p);
            }
            out.append(r);
        }
        return true;
    });
    return out;
}

// ---------------------------------------------------------------------------
// named recorded paths (field-level: job_id NULL)
// ---------------------------------------------------------------------------
bool FieldStore::saveNamedRecPath(int fieldId, const RecPathRec &rec)
{
    return submitWriteSync([&](QSqlDatabase &db) {
        gpkg::GeoRef ref = fieldGeoRef(db, fieldId);

        // one row per name: saving over an existing path replaces it
        QSqlQuery del(db);
        del.prepare(QStringLiteral("DELETE FROM recpaths WHERE field_id=? AND job_id IS NULL AND name=?"));
        del.addBindValue(fieldId);
        del.addBindValue(rec.name);
        if (!del.exec()) return false;

        QVector<StorePt> pts;
        QJsonArray speeds, works, headings;
        pts.reserve(rec.pts.size());
        for (const RecPathPtRec &p : rec.pts) {
            pts.append({ p.e, p.n, p.heading });
            speeds.append(p.speed);
            works.append(p.work);
            headings.append(p.heading);
        }

        QSqlQuery q(db);
        q.prepare(QStringLiteral("INSERT INTO recpaths(field_id,job_id,name,geom,speeds,work_flags,headings,"
                                 "npts,length_m) VALUES(?,NULL,?,?,?,?,?,?,?)"));
        q.addBindValue(fieldId);
        q.addBindValue(rec.name);
        q.addBindValue(ptsToLineBlob(pts, ref));
        q.addBindValue(QJsonDocument(speeds).toJson(QJsonDocument::Compact));
        q.addBindValue(QJsonDocument(works).toJson(QJsonDocument::Compact));
        q.addBindValue(QJsonDocument(headings).toJson(QJsonDocument::Compact));
        q.addBindValue(rec.pts.size());
        q.addBindValue(recPathLengthM(rec.pts));
        if (!q.exec()) { qWarning() << "saveNamedRecPath:" << q.lastError().text(); return false; }
        touchContents(db, "recpaths");
        return true;
    });
}

QList<RecPathRec> FieldStore::loadNamedRecPaths(int fieldId)
{
    QList<RecPathRec> out;
    withReadDb([&](QSqlDatabase &db) {
        gpkg::GeoRef ref = fieldGeoRef(db, fieldId);
        QSqlQuery q(db);
        q.prepare(QStringLiteral("SELECT name,geom,speeds,work_flags,headings FROM recpaths"
                                 " WHERE field_id=? AND job_id IS NULL ORDER BY name"));
        q.addBindValue(fieldId);
        if (!q.exec()) return false;
        while (q.next()) {
            RecPathRec r;
            r.name = q.value(0).toString();
            const QVector<double> headings = headingsFromJson(q.value(4).toByteArray());
            const QVector<StorePt> pts = blobToPts(q.value(1).toByteArray(), ref, headings);
            const QJsonArray speeds = QJsonDocument::fromJson(q.value(2).toByteArray()).array();
            const QJsonArray works = QJsonDocument::fromJson(q.value(3).toByteArray()).array();
            r.pts.reserve(pts.size());
            for (int i = 0; i < pts.size(); i++) {
                RecPathPtRec p;
                p.e = pts[i].e; p.n = pts[i].n; p.heading = pts[i].h;
                p.speed = i < speeds.size() ? speeds[i].toDouble() : 0;
                p.work = i < works.size() ? works[i].toBool() : false;
                r.pts.append(p);
            }
            out.append(r);
        }
        return true;
    });
    return out;
}

QStringList FieldStore::namedRecPathNames(int fieldId)
{
    QStringList names;
    withReadDb([&](QSqlDatabase &db) {
        QSqlQuery q(db);
        q.prepare(QStringLiteral("SELECT DISTINCT name FROM recpaths"
                                 " WHERE field_id=? AND job_id IS NULL ORDER BY name"));
        q.addBindValue(fieldId);
        if (!q.exec()) return false;
        while (q.next()) names.append(q.value(0).toString());
        return true;
    });
    return names;
}

bool FieldStore::deleteNamedRecPath(int fieldId, const QString &name)
{
    return submitWriteSync([&](QSqlDatabase &db) {
        QSqlQuery q(db);
        q.prepare(QStringLiteral("DELETE FROM recpaths WHERE field_id=? AND job_id IS NULL AND name=?"));
        q.addBindValue(fieldId);
        q.addBindValue(name);
        if (!q.exec()) { qWarning() << "deleteNamedRecPath:" << q.lastError().text(); return false; }
        touchContents(db, "recpaths");
        return true;
    });
}

// ===========================================================================
// elevation
// ===========================================================================
bool FieldStore::appendElevation(int fieldId, const QList<ElevationRowRec> &recs)
{
    if (recs.isEmpty()) return true;
    return submitWriteSync([&](QSqlDatabase &db) {
        QSqlQuery cnt(db);
        cnt.prepare(QStringLiteral("SELECT COALESCE(MAX(row_index),-1) FROM elevation WHERE field_id=?"));
        cnt.addBindValue(fieldId);
        int idx = 0;
        if (cnt.exec() && cnt.next()) idx = cnt.value(0).toInt() + 1;
        for (const ElevationRowRec &r : recs) {
            QSqlQuery q(db);
            q.prepare(QStringLiteral("INSERT INTO elevation(field_id,row_index,e,n,elev,quality,heading,roll)"
                                     " VALUES(?,?,?,?,?,?,?,?)"));
            q.addBindValue(fieldId);
            q.addBindValue(idx++);
            q.addBindValue(r.e); q.addBindValue(r.n); q.addBindValue(r.elev);
            q.addBindValue(r.quality);
            q.addBindValue(r.heading); q.addBindValue(r.roll);
            if (!q.exec()) return false;
        }
        return true;
    });
}

bool FieldStore::clearElevation(int fieldId)
{
    return submitWriteSync([&](QSqlDatabase &db) {
        QSqlQuery q(db);
        q.prepare(QStringLiteral("DELETE FROM elevation WHERE field_id=?"));
        q.addBindValue(fieldId);
        if (!q.exec()) { qWarning() << "clearElevation:" << q.lastError().text(); return false; }
        touchContents(db, "elevation");
        return true;
    });
}

QList<ElevationRowRec> FieldStore::loadElevation(int fieldId)
{
    QList<ElevationRowRec> out;
    withReadDb([&](QSqlDatabase &db) {
        QSqlQuery q(db);
        q.prepare(QStringLiteral("SELECT e,n,elev,quality,heading,roll FROM elevation"
                                 " WHERE field_id=? ORDER BY row_index"));
        q.addBindValue(fieldId);
        if (!q.exec()) return false;
        while (q.next()) {
            ElevationRowRec r;
            r.e = q.value(0).toDouble(); r.n = q.value(1).toDouble();
            r.elev = q.value(2).toDouble(); r.quality = q.value(3).toInt();
            r.heading = q.value(4).toDouble(); r.roll = q.value(5).toDouble();
            out.append(r);
        }
        return true;
    });
    return out;
}

// triangle-strip outline polygon (one side forward, other side reversed)
static QVector<QPointF> stripOutlineForCoverage(const QVector<QPointF> &strip)
{
    QVector<QPointF> a, b;
    for (int i = 0; i < strip.size(); i++) {
        if (i % 2 == 0) a.append(strip[i]); else b.append(strip[i]);
    }
    QVector<QPointF> outline = a;
    for (int i = b.size() - 1; i >= 0; i--) outline.append(b[i]);
    return outline;
}

bool FieldStore::rebuildCoverage(int jobId)
{
    if (jobId <= 0) return false;
    return submitWriteSync([&](QSqlDatabase &db) {
        using namespace Clipper2Lib;
        constexpr int kPrecision = 2;   // Clipper2 works in cm

        // strips are stored in the field's local plane, so dissolve there
        QSqlQuery q(db);
        q.prepare(QStringLiteral("SELECT strip FROM patches WHERE job_id=? ORDER BY patch_index"));
        q.addBindValue(jobId);
        if (!q.exec()) return false;
        PathsD subjects;
        int patchCount = 0;
        while (q.next()) {
            gpkg::GeomType t; QVector<QVector<QPointF>> rings; int srs = 0;
            if (!gpkg::decode(q.value(0).toByteArray(), t, rings, srs) || rings.isEmpty()) continue;
            const QVector<QPointF> outline = stripOutlineForCoverage(rings[0]);
            if (outline.size() < 3) continue;
            PathD path;
            path.reserve(outline.size());
            for (const QPointF &p : outline) path.emplace_back(p.x(), p.y());
            subjects.push_back(std::move(path));
            patchCount++;
        }

        QSqlQuery del(db);
        del.prepare(QStringLiteral("DELETE FROM coverage WHERE job_id=?"));
        del.addBindValue(jobId);
        if (!del.exec()) return false;
        if (subjects.empty()) return true;   // field-only job: nothing to draw

        const PathsD merged = Union(subjects, FillRule::NonZero, kPrecision);
        const double areaM2 = std::fabs(Area(merged));

        // group Clipper's rings back into polygons: outer rings are
        // positive, holes are negative and belong to the outer that contains them
        QVector<PathD> outers;
        QVector<QVector<QVector<QPointF>>> polygons;
        for (const PathD &ring : merged) {
            QVector<QPointF> out;
            out.reserve(ring.size());
            for (const PointD &p : ring) out.append(QPointF(p.x, p.y));
            if (out.size() < 3) continue;
            if (IsPositive(ring)) {
                outers.append(ring);
                polygons.append({ out });
                continue;
            }
            for (int i = 0; i < outers.size(); i++) {
                if (PointInPolygon(ring.front(), outers[i]) == PointInPolygonResult::IsInside) {
                    polygons[i].append(out);
                    break;
                }
            }
        }

        // dissolve back to WGS84 for the GeoPackage geometry column
        const int fieldId = jobFieldId(db, jobId);
        if (fieldId <= 0) return true;   // orphan job: nothing to draw
        const gpkg::GeoRef ref = fieldGeoRef(db, fieldId);
        QVector<QVector<QVector<QPointF>>> wgsPolys;
        for (const QVector<QVector<QPointF>> &poly : polygons) {
            QVector<QVector<QPointF>> wgsRings;
            for (const QVector<QPointF> &ring : poly) wgsRings.append(localToWgsPts(ring, ref));
            wgsPolys.append(wgsRings);
        }

        QSqlQuery ins(db);
        ins.prepare(QStringLiteral("INSERT INTO coverage(job_id,field_id,patch_count,area_m2,updated_at,geom)"
                                   " VALUES(?,?,?,?,?,?)"));
        ins.addBindValue(jobId);
        ins.addBindValue(fieldId);
        ins.addBindValue(patchCount);
        ins.addBindValue(areaM2);
        ins.addBindValue(nowIso());
        ins.addBindValue(gpkg::encodeMultiPolygon(wgsPolys, 4326));
        if (!ins.exec()) { qWarning() << "rebuildCoverage:" << ins.lastError().text(); return false; }
        touchContents(db, "coverage");
        return true;
    });
}

int FieldStore::rebuildMissingCoverage()
{
    QList<int> jobs;
    withReadDb([&](QSqlDatabase &db) {
        QSqlQuery q(db);
        // a job whose field is gone cannot be drawn (legacy data may hold
        // such orphans: the field was deleted before FK cascade was enforced)
        if (!q.exec(QStringLiteral("SELECT j.id FROM jobs j"
                                   " WHERE j.field_id IN (SELECT id FROM fields)"
                                   " AND NOT EXISTS (SELECT 1 FROM coverage c WHERE c.job_id=j.id)"
                                   " AND EXISTS (SELECT 1 FROM patches p WHERE p.job_id=j.id)")))
            return false;
        while (q.next()) jobs.append(q.value(0).toInt());
        return true;
    });
    int done = 0;
    for (int jid : jobs)
        if (rebuildCoverage(jid)) done++;
    return done;
}

FieldStore::CoverageInfo FieldStore::coverageInfo(int jobId)
{
    CoverageInfo info;
    withReadDb([&](QSqlDatabase &db) {
        QSqlQuery q(db);
        q.prepare(QStringLiteral("SELECT patch_count,area_m2 FROM coverage WHERE job_id=?"));
        q.addBindValue(jobId);
        if (q.exec() && q.next()) {
            info.present = true;
            info.patchCount = q.value(0).toInt();
            info.areaM2 = q.value(1).toDouble();
        }
        return true;
    });
    return info;
}

bool FieldStore::clearCoverage(int jobId)
{
    return submitWriteSync([&](QSqlDatabase &db) {
        // per-job session data only; elevation is field-level (shared)
        for (const char *table : { "patches", "contours", "recpaths" }) {
            QSqlQuery q(db);
            q.prepare(QStringLiteral("DELETE FROM %1 WHERE job_id=?").arg(QLatin1String(table)));
            q.addBindValue(jobId);
            if (!q.exec()) { qWarning() << "clearCoverage:" << q.lastError().text(); return false; }
        }
        // the dissolved multipolygon of that job is stale now
        QSqlQuery q(db);
        q.prepare(QStringLiteral("DELETE FROM coverage WHERE job_id=?"));
        q.addBindValue(jobId);
        if (!q.exec()) return false;
        touchContents(db, "coverage");
        return true;
    });
}

// ===========================================================================
// Phase 2: satellite tiles. XYZ (Google) y is flipped to TMS tile_row.
// ===========================================================================
static inline int tmsRow(int z, int y) { return (1 << z) - 1 - y; }

QByteArray FieldStore::tileData(int z, int x, int y)
{
    QByteArray data;
    withReadDb([&](QSqlDatabase &db) {
        QSqlQuery q(db);
        q.prepare(QStringLiteral("SELECT tile_data FROM tiles WHERE zoom_level=? AND tile_column=? AND tile_row=?"));
        q.addBindValue(z);
        q.addBindValue(x);
        q.addBindValue(tmsRow(z, y));
        if (q.exec() && q.next()) data = q.value(0).toByteArray();
        return true;
    });
    return data;
}

void FieldStore::insertTile(int z, int x, int y, const QByteArray &data)
{
    if (data.isEmpty()) return;
    submitWrite([=](QSqlDatabase &db) {
        QSqlQuery q(db);
        q.prepare(QStringLiteral("INSERT INTO tiles(zoom_level,tile_column,tile_row,tile_data) VALUES(?,?,?,?)"
                                 " ON CONFLICT(zoom_level,tile_column,tile_row) DO UPDATE SET tile_data=excluded.tile_data"));
        q.addBindValue(z);
        q.addBindValue(x);
        q.addBindValue(tmsRow(z, y));
        q.addBindValue(data);
        if (!q.exec()) { qWarning() << "insertTile:" << q.lastError().text(); return false; }
        return true;
    });
}

qint64 FieldStore::tilesSize()
{
    qint64 size = 0;
    withReadDb([&](QSqlDatabase &db) {
        QSqlQuery q(db);
        if (q.exec(QStringLiteral("SELECT COALESCE(SUM(LENGTH(tile_data)),0) FROM tiles")) && q.next())
            size = q.value(0).toLongLong();
        return true;
    });
    return size;
}

void FieldStore::trimTiles(qint64 maxBytes)
{
    submitWrite([=](QSqlDatabase &db) {
        QSqlQuery q(db);
        if (!q.exec(QStringLiteral("SELECT COALESCE(SUM(LENGTH(tile_data)),0) FROM tiles")) || !q.next())
            return false;
        qint64 size = q.value(0).toLongLong();
        if (size <= maxBytes) return true;
        // FIFO eviction: delete oldest rows (lowest id) until under budget
        QSqlQuery del(db);
        del.prepare(QStringLiteral("DELETE FROM tiles WHERE id IN (SELECT id FROM tiles ORDER BY id LIMIT ?)"));
        while (size > maxBytes) {
            QSqlQuery cnt(db);
            cnt.exec(QStringLiteral("SELECT COUNT(*) FROM tiles"));
            if (!cnt.next() || cnt.value(0).toInt() == 0) break;
            del.addBindValue(64);
            if (!del.exec()) break;
            QSqlQuery sz(db);
            sz.exec(QStringLiteral("SELECT COALESCE(SUM(LENGTH(tile_data)),0) FROM tiles"));
            if (sz.next()) size = sz.value(0).toLongLong();
        }
        return true;
    });
}

int FieldStore::importFlatTileCache(const QString &cacheRoot)
{
    if (meta(QStringLiteral("tiles_imported")) == QLatin1String("1"))
        return 0;
    int imported = 0;
    QDirIterator it(cacheRoot, QStringList() << QStringLiteral("osm_*.png") << QStringLiteral("osm-*.png"),
                    QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString path = it.next();
        const QString base = QFileInfo(path).completeBaseName(); // osm_100-l-8-z-x-y
        const QStringList parts = base.split(QLatin1Char('-'));
        if (parts.size() < 6) continue;
        bool okZ = false, okX = false, okY = false;
        int z = parts[parts.size() - 3].toInt(&okZ);
        int x = parts[parts.size() - 2].toInt(&okX);
        int y = parts[parts.size() - 1].toInt(&okY);
        if (!okZ || !okX || !okY || z < 0 || z > 22) continue;
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly)) continue;
        const QByteArray bytes = f.readAll();
        if (bytes.isEmpty()) continue;
        insertTile(z, x, y, bytes);
        imported++;
    }
    setMeta(QStringLiteral("tiles_imported"), QStringLiteral("1"));
    return imported;
}
