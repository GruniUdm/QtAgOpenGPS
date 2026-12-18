// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
//
// Unit test for the GeoPackage field store (phase 1). Plain executable,
// returns non-zero on failure: cmake -DAOG_BUILD_TESTS=ON, then ctest.

#include "fieldstore.h"
#include "legacyfieldimport.h"

#include <QCoreApplication>
#include <QTemporaryDir>
#include <QSqlQuery>
#include <QSqlError>
#include <QDir>
#include <QFile>
#include <QTextStream>
#include <cmath>
#include <cstdio>

namespace {

int failures = 0;

void check(bool ok, const char *name, const char *what)
{
    std::printf("%s %-28s %s\n", ok ? "  ok  " : "FAILED", name, what);
    if (!ok) failures++;
}

bool near(double a, double b, double eps) { return std::fabs(a - b) <= eps; }

void testCodec()
{
    using namespace gpkg;
    GeomType t; QVector<QVector<QPointF>> rings; int srs = 0;

    QByteArray pt = encodePoint(12.5, -7.25, 4326);
    check(decode(pt, t, rings, srs) && t == Point && srs == 4326
          && rings.size() == 1 && rings[0].size() == 1
          && near(rings[0][0].x(), 12.5, 1e-12) && near(rings[0][0].y(), -7.25, 1e-12),
          "codec", "point round-trip");
    check(quint8(pt[3]) == 0x01, "codec", "header flags: little-endian, not empty");

    // older builds wrote flags=0x10 (empty+big-endian) with real LE WKB
    QByteArray legacyPt = pt;
    legacyPt[3] = char(0x10);
    check(decode(legacyPt, t, rings, srs) && t == Point && srs == 4326
          && rings.size() == 1 && near(rings[0][0].x(), 12.5, 1e-12),
          "codec", "reads legacy 0x10 header");

    QVector<QPointF> line = { {0, 0}, {1.5, 2.5}, {-3, 4} };
    QByteArray ls = encodeLineString(line, 4326);
    check(decode(ls, t, rings, srs) && t == LineString && rings.size() == 1
          && rings[0] == line, "codec", "linestring round-trip");

    QVector<QPointF> ring = { {0, 0}, {10, 0}, {10, 10}, {0, 10} }; // not closed
    QVector<QPointF> hole = { {2, 2}, {4, 2}, {4, 4}, {2, 4}, {2, 2} };
    QByteArray pg = encodePolygon({ ring, hole }, 4326);
    bool ok = decode(pg, t, rings, srs) && t == Polygon && rings.size() == 2;
    ok = ok && rings[0].size() == 5 && rings[0].first() == rings[0].last(); // auto-closed
    ok = ok && rings[1] == hole;
    check(ok, "codec", "polygon round-trip + closure");

    check(!decode(QByteArray("garbage"), t, rings, srs), "codec", "rejects invalid blob");
    check(!decode(ls.left(ls.size() - 3), t, rings, srs), "codec", "rejects truncated linestring");
    check(decode(encodeLineString({}, 4326), t, rings, srs)
          && t == LineString && rings.size() == 1 && rings[0].isEmpty(),
          "codec", "empty linestring round-trip");
}

void testGeoRef()
{
    using namespace gpkg;
    // same formulas as CNMEA; verify round-trip at a few latitudes
    const double lats[] = { 0.0, 45.0, 53.5, -33.0, 68.0 };
    bool ok = true;
    for (double lat : lats) {
        GeoRef ref = makeGeoRef(lat, -111.0);
        for (double e = -500; e <= 500; e += 250) {
            for (double n = -500; n <= 500; n += 250) {
                QPointF wgs = toWgs(ref, e, n);
                double e2, n2;
                toLocal(ref, wgs.y(), wgs.x(), e2, n2);
                if (!near(e2, e, 1e-6) || !near(n2, n, 1e-6)) ok = false;
            }
        }
    }
    check(ok, "georef", "local<->WGS84 round-trip < 1e-6 m");

    // independent sanity: 1 deg latitude ~ 111 km
    GeoRef ref = makeGeoRef(53.5, -111.0);
    QPointF w = toWgs(ref, 0, ref.mPerDegreeLat);
    check(near(w.y(), 54.5, 1e-9), "georef", "1 deg northing = 1 deg lat");

    check(isValidOrigin(56.5053805, 52.4812114) && isValidOrigin(53.4, -111.1)
          && isValidOrigin(0.0, 52.5) && isValidOrigin(-33.9, 0.0),
          "georef", "isValidOrigin accepts real positions");
    check(!isValidOrigin(0.0, 0.0) && !isValidOrigin(1e-9, -1e-9)
          && !isValidOrigin(91.0, 10.0) && !isValidOrigin(10.0, 181.0)
          && !isValidOrigin(std::nan(""), 10.0),
          "georef", "isValidOrigin rejects (0,0) and out-of-range");
}

void testStore(FieldStore &fs)
{
    // spec tables present
    bool specOk = fs.withReadDb([](QSqlDatabase &db) {
        const QStringList tables = {
            "gpkg_spatial_ref_sys", "gpkg_contents", "gpkg_geometry_columns",
            "gpkg_tile_matrix_set", "gpkg_tile_matrix", "tiles",
            "fields", "boundaries", "patches", "flags", "tracks" };
        for (const QString &t : tables) {
            QSqlQuery q(db);
            q.prepare("SELECT count(*) FROM sqlite_master WHERE type='table' AND name=?");
            q.addBindValue(t);
            if (!q.exec() || !q.next() || q.value(0).toInt() != 1) return false;
        }
        QSqlQuery srs(db);
        if (!srs.exec("SELECT count(*) FROM gpkg_spatial_ref_sys WHERE srs_id IN (-1,0,4326,3857)")
            || !srs.next() || srs.value(0).toInt() != 4) return false;
        QSqlQuery reg(db);
        if (!reg.exec("SELECT count(*) FROM gpkg_contents WHERE table_name='tiles' AND data_type='tiles'")
            || !reg.next() || reg.value(0).toInt() != 1) return false;
        QSqlQuery tm(db);
        if (!tm.exec("SELECT count(*) FROM gpkg_tile_matrix WHERE table_name='tiles'")
            || !tm.next() || tm.value(0).toInt() != 23) return false;
        return true;
    });
    check(specOk, "schema", "GPKG spec tables + registrations");

    // yield was folded into patches; the old sample/strip tables are gone
    bool yieldSchemaOk = fs.withReadDb([](QSqlDatabase &db) {
        QSqlQuery q(db);
        if (!q.exec("SELECT count(*) FROM sqlite_master WHERE type='table' "
                    "AND name IN ('yield_samples','yield_strips')")
            || !q.next() || q.value(0).toInt() != 0) return false;
        QStringList cols;
        if (!q.exec("PRAGMA table_info(patches)")) return false;
        while (q.next()) cols << q.value(1).toString();
        return cols.contains("capture_ms") && cols.contains("yield_cen_ha")
            && cols.contains("color_index") && cols.contains("mass_kg")
            && cols.contains("yield_source");
    });
    check(yieldSchemaOk, "schema", "yield attributes live on patches; old tables dropped");

    // application_id / user_version
    bool idOk = fs.withReadDb([](QSqlDatabase &db) {
        QSqlQuery q(db);
        q.exec("PRAGMA application_id;");
        if (!q.next() || q.value(0).toInt() != 0x47504B47) return false;
        q.exec("PRAGMA user_version;");
        if (!q.next() || q.value(0).toInt() != 10300) return false;
        return true;
    });
    check(idOk, "schema", "application_id GPKG / version 1.3");

    // fields CRUD
    FieldRecord rec;
    rec.name = "TestField";
    rec.originLat = 53.5; rec.originLon = -111.0;
    rec.startFixLat = 53.501; rec.startFixLon = -111.001;
    rec.convergence = 0.123;
    int id = fs.createField(rec);
    check(id > 0, "fields", "createField returns id");
    check(fs.fieldIdByName("TestField") == id, "fields", "fieldIdByName");
    check(fs.fieldIdByName("NoSuchField") == -1, "fields", "absent field -> -1");

    FieldRecord got;
    bool readOk = fs.fieldById(id, got)
        && got.name == "TestField"
        && near(got.originLat, 53.5, 1e-12)
        && near(got.convergence, 0.123, 1e-12);
    check(readOk, "fields", "fieldById round-trip");

    check(fs.setFieldArea(id, 12345.6), "fields", "setFieldArea");
    QList<FieldSummary> sums = fs.fieldSummaries();
    check(sums.size() == 1 && sums[0].hasBoundary && near(sums[0].area, 12345.6, 1e-9)
          && near(sums[0].latitude, 53.501, 1e-12), "fields", "fieldSummaries");

    check(fs.setFieldSettingsJson(id, "{\"a\":1}"), "fields", "setFieldSettingsJson");
    check(fs.fieldById(id, got) && got.settingsJson == "{\"a\":1}", "fields", "settings persisted");

    check(fs.setMeta("legacy_imported", "1") && fs.meta("legacy_imported") == "1",
          "meta", "set/get");
    check(fs.setMeta("legacy_imported", "2") && fs.meta("legacy_imported") == "2",
          "meta", "upsert");

    // cascade delete: child rows must vanish with the field
    bool childOk = fs.submitWriteSync([&](QSqlDatabase &db) {
        QSqlQuery q(db);
        q.prepare("INSERT INTO flags(field_id,sort_order,color) VALUES(?,?,?)");
        q.addBindValue(id); q.addBindValue(1); q.addBindValue(0);
        return q.exec();
    });
    check(childOk, "cascade", "insert child flag");
    check(fs.deleteField(id), "cascade", "deleteField");
    bool gone = fs.withReadDb([&](QSqlDatabase &db) {
        QSqlQuery q(db);
        q.prepare("SELECT count(*) FROM flags WHERE field_id=?");
        q.addBindValue(id);
        return q.exec() && q.next() && q.value(0).toInt() == 0;
    });
    check(gone, "cascade", "children removed by FK cascade");
    check(fs.fieldSummaries().isEmpty(), "cascade", "field list empty after delete");
}

bool ptsNear(const QVector<StorePt> &a, const QVector<StorePt> &b, double eps)
{
    if (a.size() != b.size()) return false;
    for (int i = 0; i < a.size(); i++)
        if (!near(a[i].e, b[i].e, eps) || !near(a[i].n, b[i].n, eps) || !near(a[i].h, b[i].h, 1e-12))
            return false;
    return true;
}

void testEntities(FieldStore &fs)
{
    FieldRecord fr;
    fr.name = "Entities";
    fr.originLat = 53.5; fr.originLon = -111.0;
    int fid = fs.createField(fr);
    check(fid > 0, "entities", "create field");

    // Phase 3: per-job entities need a job
    JobRec jr;
    jr.fieldId = fid;
    jr.taskName = "job1";
    jr.workType = "spraying";
    int jid = fs.createJob(fid, jr);
    check(jid > 0, "entities", "create job");

    // boundaries: closed and open rings, headings, driveThru
    BoundaryRec b1;
    b1.driveThru = true;
    b1.pts = { {0, 0, 0.1}, {100, 0, 0.2}, {100, 80, 0.3}, {0, 80, 0.4}, {0, 0, 0.1} };
    BoundaryRec b2; // open ring
    b2.pts = { {5, 5, 1.0}, {20, 5, 1.1}, {20, 20, 1.2} };
    check(fs.saveBoundaries(fid, { b1, b2 }), "entities", "saveBoundaries");
    QList<BoundaryRec> bs = fs.loadBoundaries(fid);
    check(bs.size() == 2 && bs[0].driveThru && !bs[1].driveThru
          && ptsNear(bs[0].pts, b1.pts, 1e-6) && ptsNear(bs[1].pts, b2.pts, 1e-6),
          "entities", "boundaries round-trip (closed+open)");

    // tracks
    TrackRec t1;
    t1.name = "AB1"; t1.mode = 0; t1.heading = 1.23;
    t1.ptA = { 10, 20, 0 }; t1.ptB = { 30, 40, 0 };
    t1.nudge = 0.5; t1.visible = true;
    TrackRec t2;
    t2.name = "Curve1"; t2.mode = 2; t2.visible = false;
    t2.curvePts = { {0, 0, 0.5}, {10, 3, 0.6}, {20, 9, 0.7} };
    check(fs.saveTracks(fid, { t1, t2 }), "entities", "saveTracks");
    QList<TrackRec> ts = fs.loadTracks(fid);
    bool tracksOk = ts.size() == 2 && ts[0].name == "AB1" && near(ts[0].nudge, 0.5, 1e-12)
        && near(ts[0].ptA.e, 10, 1e-9) && ts[1].name == "Curve1" && !ts[1].visible
        && ptsNear(ts[1].curvePts, t2.curvePts, 1e-6);
    check(tracksOk, "entities", "tracks round-trip");

    // flags
    FlagRec f1;
    f1.lat = 53.501; f1.lon = -111.002; f1.heading = 0.9;
    f1.color = 2; f1.flagId = 7; f1.notes = "rock";
    gpkg::toLocal(gpkg::makeGeoRef(fr.originLat, fr.originLon), f1.lat, f1.lon, f1.e, f1.n);
    check(fs.saveFlags(fid, { f1 }), "entities", "saveFlags");
    QList<FlagRec> fs1 = fs.loadFlags(fid);
    check(fs1.size() == 1 && near(fs1[0].lat, f1.lat, 1e-12) && near(fs1[0].lon, f1.lon, 1e-12)
          && fs1[0].color == 2 && fs1[0].flagId == 7 && fs1[0].notes == "rock"
          && near(fs1[0].e, f1.e, 1e-6) && near(fs1[0].n, f1.n, 1e-6),
          "entities", "flags round-trip");

    // patches: append twice, lossless local strips
    PatchRec p1; p1.color = 0xFFFF0000u;
    p1.strip = { {0, 0}, {0, 5}, {10, 0}, {10, 5}, {20, 0}, {20, 5} };
    PatchRec p2; p2.color = 0xFF00FF00u;
    p2.strip = { {30, 0}, {30, 5}, {40, 0}, {40, 5} };
    check(fs.appendPatches(jid, { p1, p2 }), "entities", "appendPatches");
    PatchRec p3; p3.color = 0xFF0000FFu;
    p3.strip = { {50, 0}, {50, 5}, {60, 0}, {60, 5} };
    check(fs.appendPatches(jid, { p3 }), "entities", "appendPatches again");
    QList<PatchRec> ps = fs.loadPatches(jid);
    check(ps.size() == 3 && ps[0].strip == p1.strip && ps[1].strip == p2.strip
          && ps[2].strip == p3.strip && ps[0].color == p1.color && ps[2].color == p3.color,
          "entities", "patches lossless + incremental");

    // streaming patch API used by field open
    FieldStore::PatchGeometryStats gs;
    check(fs.patchGeometryStats(jid, gs) && gs.patchCount == 3 && gs.pointCount == 14,
          "entities", "patchGeometryStats counts patches + points");
    QVector<quint32> streamColors;
    QVector<QPointF> movedStrip;
    int streamed = 0;
    check(fs.forEachPatch(jid, [&](PatchRec &r) {
              streamColors.append(r.color);
              if (streamed == 0) movedStrip = std::move(r.strip);
              ++streamed;
              return true;
          }) && streamed == 3 && streamColors[0] == p1.color
          && streamColors[1] == p2.color && streamColors[2] == p3.color
          && movedStrip == p1.strip,
          "entities", "forEachPatch streams patches in order");

    // contours
    ContourRec c1; c1.pts = { {0, 0, 0.1}, {5, 5, 0.2}, {10, 10, 0.3} };
    check(fs.appendContours(jid, { c1 }), "entities", "appendContours");
    QList<ContourRec> cs = fs.loadContours(jid);
    check(cs.size() == 1 && ptsNear(cs[0].pts, c1.pts, 1e-6), "entities", "contours round-trip");

    // headlands + headlines
    HeadlandRec h1; h1.boundaryIndex = 0;
    h1.pts = { {2, 2, 0}, {98, 2, 0}, {98, 78, 0}, {2, 78, 0}, {2, 2, 0} };
    check(fs.saveHeadlands(fid, { h1 }), "entities", "saveHeadlands");
    QList<HeadlandRec> hs = fs.loadHeadlands(fid);
    check(hs.size() == 1 && hs[0].boundaryIndex == 0 && ptsNear(hs[0].pts, h1.pts, 1e-6),
          "entities", "headlands round-trip");

    HeadlineRec hl; hl.name = "HL1"; hl.mode = 1; hl.moveDistance = 3.5; hl.aPoint = 2;
    hl.pts = { {0, 0, 0}, {10, 0, 0} };
    check(fs.saveHeadlines(fid, { hl }), "entities", "saveHeadlines");
    QList<HeadlineRec> hls = fs.loadHeadlines(fid);
    check(hls.size() == 1 && hls[0].name == "HL1" && near(hls[0].moveDistance, 3.5, 1e-12)
          && hls[0].aPoint == 2 && ptsNear(hls[0].pts, hl.pts, 1e-6),
          "entities", "headlines round-trip");

    // tram
    TramRec tr;
    tr.outer = { {0, 0}, {100, 0}, {100, 80}, {0, 80}, {0, 0} };
    tr.inner = { {5, 5}, {95, 5}, {95, 75}, {5, 75}, {5, 5} };
    tr.lines = { { {10, 10}, {10, 70} }, { {20, 10}, {20, 70} } };
    check(fs.saveTram(fid, tr), "entities", "saveTram");
    TramRec tr2 = fs.loadTram(fid);
    bool tramOk = tr2.outer.size() == tr.outer.size() && tr2.inner.size() == tr.inner.size()
        && tr2.lines.size() == 2;
    if (tramOk) {
        for (int i = 0; i < tr.outer.size(); i++)
            if (!near(tr2.outer[i].x(), tr.outer[i].x(), 1e-6) || !near(tr2.outer[i].y(), tr.outer[i].y(), 1e-6))
                tramOk = false;
        for (int i = 0; i < tr.lines[1].size(); i++)
            if (!near(tr2.lines[1][i].x(), tr.lines[1][i].x(), 1e-6)) tramOk = false;
    }
    check(tramOk, "entities", "tram round-trip");

    // recpaths
    RecPathRec rp; rp.name = "mission1";
    rp.pts = { {0, 0, 0.1, 5.5, true}, {10, 0, 0.1, 6.0, false}, {20, 5, 0.3, 4.0, true} };
    check(fs.saveRecPaths(jid, { rp }), "entities", "saveRecPaths");
    QList<RecPathRec> rps = fs.loadRecPaths(jid);
    bool rpOk = rps.size() == 1 && rps[0].name == "mission1" && rps[0].pts.size() == 3;
    if (rpOk) {
        for (int i = 0; i < 3; i++) {
            const RecPathPtRec &a = rps[0].pts[i]; const RecPathPtRec &b = rp.pts[i];
            if (!near(a.e, b.e, 1e-6) || !near(a.n, b.n, 1e-6) || !near(a.heading, b.heading, 1e-12)
                || !near(a.speed, b.speed, 1e-12) || a.work != b.work) rpOk = false;
        }
    }
    check(rpOk, "entities", "recpaths round-trip");

    // named rec paths are field-level (job_id NULL): they survive jobs,
    // replace by name and never mix with the active session's RecPath
    RecPathRec ferry;
    ferry.name = "ferry";
    ferry.pts = { {0, 0, 0.1, 5.0, true}, {12, 3, 0.2, 6.0, false} };
    RecPathRec night;
    night.name = "night";
    night.pts = { {1, 1, 0.3, 4.0, true}, {9, 9, 0.4, 7.0, true}, {15, 2, 0.5, 3.0, false} };
    check(fs.saveNamedRecPath(fid, ferry), "entities", "saveNamedRecPath");
    check(fs.saveNamedRecPath(fid, night), "entities", "saveNamedRecPath second name");

    // saving the same name again replaces the old points instead of appending
    RecPathRec ferry2 = ferry;
    ferry2.pts = { {2, 2, 0.5, 8.0, false}, {4, 4, 0.6, 9.0, true} };
    check(fs.saveNamedRecPath(fid, ferry2), "entities", "saveNamedRecPath replaces by name");

    QStringList names = fs.namedRecPathNames(fid);
    check(names == QStringList({ "ferry", "night" }), "entities", "named paths listed once each");

    QList<RecPathRec> named = fs.loadNamedRecPaths(fid);
    bool namedOk = named.size() == 2;
    if (namedOk) {
        for (const RecPathRec &r : named) {
            const RecPathRec &src = (r.name == "ferry") ? ferry2 : night;
            if (r.pts.size() != src.pts.size()) { namedOk = false; break; }
            for (int i = 0; i < r.pts.size(); i++) {
                const RecPathPtRec &a = r.pts[i]; const RecPathPtRec &b = src.pts[i];
                if (!near(a.e, b.e, 1e-6) || !near(a.n, b.n, 1e-6)
                    || !near(a.heading, b.heading, 1e-12) || !near(a.speed, b.speed, 1e-12)
                    || a.work != b.work) { namedOk = false; break; }
            }
        }
    }
    check(namedOk, "entities", "named paths round-trip");

    // QGIS attributes: point count and length are stored in the table itself
    QString recMeta;
    fs.withReadDb([&](QSqlDatabase &db) {
        QSqlQuery q(db);
        q.prepare(QStringLiteral("SELECT npts, length_m FROM recpaths"
                                 " WHERE field_id=? AND job_id IS NULL AND name='ferry'"));
        q.addBindValue(fid);
        if (q.exec() && q.next())
            recMeta = QStringLiteral("%1|%2").arg(q.value(0).toInt())
                          .arg(q.value(1).toDouble(), 0, 'f', 4);
        return true;
    });
    check(recMeta == "2|2.8284", "entities", "named path stores npts and length_m");

    // opening the field must not adopt named paths into a job
    fs.ensureDefaultJob(fid);
    check(fs.namedRecPathNames(fid).size() == 2,
          "entities", "ensureDefaultJob keeps named paths field-level");

    // a field without any session (no job) still holds its named paths
    FieldRecord noJob;
    noJob.name = "NoJobField"; noJob.originLat = 53.5; noJob.originLon = -111.0;
    const int nfid = fs.createField(noJob);
    check(nfid > 0 && fs.saveNamedRecPath(nfid, ferry), "entities", "named path without a job");
    check(fs.ensureDefaultJob(nfid) <= 0,
          "entities", "named paths alone do not create a synthetic job");
    check(fs.namedRecPathNames(nfid) == QStringList({ "ferry" })
          && fs.namedRecPathNames(fid).size() == 2, "entities", "named paths are per field");
    check(fs.deleteField(nfid), "entities", "deleting the field drops its named paths");

    check(fs.deleteNamedRecPath(fid, "night"), "entities", "deleteNamedRecPath");
    check(fs.namedRecPathNames(fid) == QStringList({ "ferry" }),
          "entities", "only the named path is deleted");
    check(fs.loadRecPaths(jid).size() == 1, "entities", "session RecPath untouched by named paths");

    // yield attributes round-trip on a patch
    PatchRec yp;
    yp.strip = { {70, 0}, {70, 5}, {80, 0}, {80, 5} };
    yp.hasYield = true; yp.pulseCount = 42; yp.captureMs = 123456789;
    yp.periodMs = 100.5; yp.speedKph = 7.7; yp.yieldCenHa = 3.14;
    yp.areaM2 = 12.5; yp.massKg = 0.3925; yp.cropIndex = 1;
    yp.colorIndex = 2; yp.yieldSource = 1; yp.yieldDelayMs = 8000; yp.moisture = 11.5;
    check(fs.appendPatches(jid, { yp }), "entities", "appendPatches yield");
    QList<PatchRec> yps = fs.loadPatches(jid);
    const PatchRec &yr = yps.last();
    check(yps.size() == 4 && yr.hasYield && yr.pulseCount == 42 && yr.captureMs == 123456789
          && near(yr.yieldCenHa, 3.14, 1e-12) && near(yr.massKg, 0.3925, 1e-12)
          && near(yr.areaM2, 12.5, 1e-12) && near(yr.speedKph, 7.7, 1e-12)
          && yr.colorIndex == 2 && yr.cropIndex == 1 && yr.yieldSource == 1
          && yr.yieldDelayMs == 8000 && near(yr.moisture, 11.5, 1e-12)
          && yr.strip == yp.strip,
          "entities", "yield patch round-trip");
    PatchRec noYield;
    noYield.strip = { {90, 0}, {90, 5}, {100, 0}, {100, 5} };
    fs.appendPatches(jid, { noYield });
    yps = fs.loadPatches(jid);
    check(yps.size() == 5 && !yps.last().hasYield && yps.last().yieldCenHa == 0.0,
          "entities", "patch without yield keeps NULL yield_cen_ha");
    // a strip without two cross-sections cannot form a polygon: skip it
    PatchRec blankPatch;
    check(fs.appendPatches(jid, { blankPatch }), "entities", "appendPatches tolerates empty patch");
    check(fs.loadPatches(jid).size() == 5, "entities", "empty patch not stored");

    // elevation
    ElevationRowRec er; er.e = 1; er.n = 2; er.elev = 3.5; er.quality = 4; er.heading = 0.5; er.roll = 0.1;
    check(fs.appendElevation(fid, { er }), "entities", "appendElevation");
    QList<ElevationRowRec> ers = fs.loadElevation(fid);
    check(ers.size() == 1 && near(ers[0].elev, 3.5, 1e-12) && ers[0].quality == 4,
          "entities", "elevation round-trip");

    // v4 cleanup: a patch row with no geometry is dropped when the file reopens
    fs.submitWriteSync([&](QSqlDatabase &db) {
        QSqlQuery q(db);
        q.prepare("INSERT INTO patches(field_id,job_id,patch_index,color,strip) VALUES(?,?,?,?,?)");
        q.addBindValue(fid);
        q.addBindValue(jid);
        q.addBindValue(500);
        q.addBindValue(0);
        q.addBindValue(gpkg::encodeLineString({ {0, 0}, {0, 5}, {10, 0}, {10, 5} }, -1));
        return q.exec();
    });
    const int beforeCleanup = fs.loadPatches(jid).size();
    // migrations are versioned: step back so the v4 cleanup runs on reopen
    fs.submitWriteSync([&](QSqlDatabase &db) {
        QSqlQuery q(db);
        return q.exec("UPDATE aog_meta SET value='3' WHERE key='schema_version'");
    });
    fs.close();
    check(fs.open(fs.filePath()), "entities", "reopen for v4 cleanup");
    check(fs.loadPatches(jid).size() == beforeCleanup - 1,
          "entities", "v4 drops patch without geometry");

    fs.deleteField(fid);
}

void writeFile(const QString &path, const QString &content)
{
    QFile f(path);
    f.open(QIODevice::WriteOnly | QIODevice::Truncate);
    QTextStream s(&f);
    s.setLocale(QLocale::C);
    s << content;
}

void testImport(FieldStore &fs, const QString &root)
{
    QString fd = root + "/LegacyField";
    QDir().mkpath(fd);

    writeFile(fd + "/Field.txt",
        "2024-January-01 10:00:00 AM\n$FieldDir\nLegacyField\n$Offsets\n0,0\n"
        "Convergence\n0.5\nStartFix\n53.5,-111.0\n$ActiveTrackIndex\n1\n");
    writeFile(fd + "/Boundary.txt",
        "$Boundary\nFalse\n5\n0,0,0.1\n100,0,0.2\n100,80,0.3\n0,80,0.4\n0,0,0.1\n");
    writeFile(fd + "/Flags.txt",
        "$Flags\n1\n53.501,-111.002,100,111,0.9,2,7,rock\n");
    writeFile(fd + "/TrackLines.txt",
        "$TrackLines\nAB1\n1.23\n10,20,\n30,40,\n0.5\n0\nTrue\n0\n");
    writeFile(fd + "/Sections.txt",
        "4\n0.5,0.25,0.125\n0,0,0\n0,5,0\n10,0,0\n");
    writeFile(fd + "/Contour.txt", "$Contour\n3\n0,0,0.1\n5,5,0.2\n10,10,0.3\n");
    writeFile(fd + "/Headland.txt", "$Headland\n5\n2,2,0\n98,2,0\n98,78,0\n2,78,0\n2,2,0\n");
    writeFile(fd + "/Tram.txt",
        "$Tram\n5\n0,0\n100,0\n100,80\n0,80\n0,0\n5\n5,5\n95,5\n95,75\n5,75\n5,5\n"
        "1\n2\n10,10\n10,70\n");
    writeFile(fd + "/RecPath.txt",
        "$RecPath\n2\n0,0,0.1,5.5,True\n10,0,0.1,6.0,False\n");
    writeFile(fd + "/mission.rec",
        "$RecPath\n1\n5,5,0.2,4.0,True\n");
    writeFile(fd + "/YieldData.txt",
        "$YieldData\n2\n"
        "42,100.5,20.25,7.7,123456789,3.14,12.5,1\n"
        "1,2,0,3,1,2,3,4,5,6,12345\n"
        "43,100.5,20.25,7.7,123456889,3.14,12.5,1\n"
        "1,2,0,3,1,12,3,4,15,6,12345\n");
    writeFile(fd + "/Elevation.txt",
        "2024\n$FieldDir\nLegacyField\n$Offsets\n0,0\nConvergence\n0\nStartFix\n53.5,-111.0\n"
        "Easting,Northing,Elevation,Quality,Heading,Roll\n1,2,3.5,4,0.5,0.1\n");
    writeFile(root + "/LegacyField_settings.json", "{\"vehicle\":{\"toolWidth\":6}}");

    legacyimport::ImportResult r = legacyimport::importField(fs, fd);
    check(r.ok(), "import", "importField succeeds");
    int id = r.fieldId;

    FieldRecord rec;
    bool gotRec = fs.fieldById(id, rec);
    check(gotRec && rec.name == "LegacyField", "import", "field name");
    check(near(rec.convergence, 0.5, 1e-12), "import", "convergence");
    check(rec.activeTrackIndex == 1, "import", "activeTrackIndex");
    check(rec.settingsJson.contains("toolWidth"), "import", "settings json");
    check(rec.area > 7000 && rec.area < 9000, "import", "boundary area ~8000 m^2");

    check(fs.loadBoundaries(id).size() == 1, "import", "boundary imported");
    check(fs.loadFlags(id).size() == 1, "import", "flag imported");
    QList<TrackRec> tr = fs.loadTracks(id);
    check(tr.size() == 1 && tr[0].name == "AB1" && near(tr[0].nudge, 0.5, 1e-12), "import", "track imported");
    // Phase 3: session data imported into a synthetic job
    int jid = fs.lastJob(id);
    check(jid > 0 && fs.jobsForField(id).size() == 1, "import", "imported job created");
    QList<PatchRec> pa = fs.loadPatches(jid);
    check(pa.size() == 1 && pa[0].strip.size() == 4 && pa[0].hasYield
          && pa[0].yieldSource == 2 && near(pa[0].yieldCenHa, 3.14, 1e-12)
          && near(pa[0].massKg, 0.3925, 1e-12) && near(pa[0].areaM2, 30.0, 1e-9)
          && pa[0].color == 12345u,
          "import", "yield patches preferred over sections");
    check(fs.loadContours(jid).size() == 1, "import", "contour imported");
    check(fs.loadHeadlands(id).size() == 1, "import", "headland imported");
    TramRec tram = fs.loadTram(id);
    check(tram.outer.size() == 5 && tram.inner.size() == 5 && tram.lines.size() == 1, "import", "tram imported");
    QList<RecPathRec> rp = fs.loadRecPaths(jid);
    check(rp.size() == 1 && rp[0].name == "RecPath", "import", "session RecPath imported");
    const QList<RecPathRec> namedImported = fs.loadNamedRecPaths(id);
    check(namedImported.size() == 1 && namedImported[0].name == "mission"
          && namedImported[0].pts.size() == 1,
          "import", "*.rec imported as a named field path");
    check(fs.loadElevation(id).size() == 1, "import", "elevation imported");

    // idempotent: re-import returns same id, no duplicates
    legacyimport::ImportResult r2 = legacyimport::importField(fs, fd);
    check(r2.fieldId == id && fs.fieldSummaries().size() == 1, "import", "idempotent re-import");

    // importAll scans and skips already-imported
    int n = legacyimport::importAll(fs, root);
    check(n == 0, "import", "importAll skips existing");

    fs.deleteField(id);
}

void testJobs(FieldStore &fs)
{
    FieldRecord fr;
    fr.name = "JobsField";
    fr.originLat = 53.5; fr.originLon = -111.0;
    int fid = fs.createField(fr);

    // CRUD
    JobRec j1;
    j1.fieldId = fid; j1.taskName = "2026-01-01_spraying"; j1.workType = "spraying";
    j1.notes = "first pass";
    int id1 = fs.createJob(fid, j1);
    JobRec j2;
    j2.fieldId = fid; j2.taskName = "2026-02-01_seeding"; j2.workType = "seeding";
    int id2 = fs.createJob(fid, j2);
    check(id1 > 0 && id2 > 0 && id1 != id2, "jobs", "create two jobs");
    check(fs.jobsForField(fid).size() == 2, "jobs", "jobsForField lists both");
    check(fs.lastJob(fid) == id2 || fs.lastJob(fid) == id1, "jobs", "lastJob returns one");

    JobRec got;
    check(fs.jobById(id1, got) && got.taskName == "2026-01-01_spraying"
          && got.workType == "spraying" && got.notes == "first pass"
          && got.status == "in_progress", "jobs", "jobById round-trip");
    check(!got.uuid.isEmpty() && got.uuid != got.taskName, "jobs", "createJob assigns a uuid");

    // dissolved coverage MULTIPOLYGON: two overlapping strips -> union of 300 m2
    {
        PatchRec s1; s1.strip = { {0,0},{0,10},{20,0},{20,10} };     // 200 m2
        PatchRec s2; s2.strip = { {10,0},{10,10},{30,0},{30,10} };   // 200 m2, overlaps 100
        fs.appendPatches(id2, { s1, s2 });
        check(fs.rebuildCoverage(id2), "coverage", "rebuildCoverage");
        FieldStore::CoverageInfo ci = fs.coverageInfo(id2);
        check(ci.present && ci.patchCount == 2 && near(ci.areaM2, 300.0, 1.0),
              "coverage", "overlapping strips dissolve (300 m2, not 400)");
        bool oneMulti = false;
        fs.withReadDb([&](QSqlDatabase &db) {
            QSqlQuery q(db);
            q.prepare("SELECT geom FROM coverage WHERE job_id=?");
            q.addBindValue(id2);
            if (!q.exec() || !q.next()) return false;
            gpkg::GeomType t; QVector<QVector<QPointF>> rings; int srs = 0;
            oneMulti = gpkg::decode(q.value(0).toByteArray(), t, rings, srs) && t == gpkg::MultiPolygon;
            return true;
        });
        check(oneMulti, "coverage", "coverage is a MULTIPOLYGON in WGS84");

        // a job with no (or empty) strips gets no coverage row
        FieldRecord er; er.name = "CoverageField";
        er.originLat = 53.5; er.originLon = -111.0;
        int efid = fs.createField(er);
        JobRec ej; ej.fieldId = efid; ej.taskName = "empty";
        int ejid = fs.createJob(efid, ej);
        PatchRec empty; empty.strip.clear();
        fs.appendPatches(ejid, { empty });
        fs.rebuildCoverage(ejid);
        check(!fs.coverageInfo(ejid).present, "coverage", "job without strips has no coverage row");

        // clearCoverage drops the dissolved multipolygon
        fs.rebuildCoverage(ejid);
        fs.appendPatches(ejid, { s1 });
        fs.rebuildCoverage(ejid);
        check(fs.coverageInfo(ejid).present, "coverage", "rebuild creates the row");
        fs.clearCoverage(ejid);
        check(!fs.coverageInfo(ejid).present, "coverage", "clearCoverage drops the multipolygon");
        fs.deleteField(efid);
        fs.clearCoverage(id2);
    }

    JobRec dup;
    dup.fieldId = fid; dup.taskName = "2026-01-01_spraying";
    check(fs.createJob(fid, dup) <= 0, "jobs", "duplicate task name rejected");

    check(fs.uniqueTaskName(fid, "2026-03-01_tillage") == "2026-03-01_tillage",
          "jobs", "uniqueTaskName: free name kept");
    check(fs.uniqueTaskName(fid, "2026-01-01_spraying") == "2026-01-01_spraying_2",
          "jobs", "uniqueTaskName: taken -> _2");
    dup.taskName = "2026-01-01_spraying_2";
    int idDup = fs.createJob(fid, dup);
    check(fs.uniqueTaskName(fid, "2026-01-01_spraying") == "2026-01-01_spraying_3",
          "jobs", "uniqueTaskName: _2 taken -> _3");
    fs.deleteJob(idDup);
    const QStringList wts = fs.distinctWorkTypes();
    check(wts.contains("spraying") && wts.contains("seeding") && !wts.contains(""),
          "jobs", "distinctWorkTypes");

    // isolation: two jobs do not share coverage
    PatchRec pa; pa.color = 0xFFFF0000u; pa.strip = { {0,0},{0,5},{10,0},{10,5} };
    PatchRec pb; pb.color = 0xFF00FF00u; pb.strip = { {20,0},{20,5},{30,0},{30,5} };
    fs.appendPatches(id1, { pa });
    fs.appendPatches(id2, { pb });
    check(fs.loadPatches(id1).size() == 1 && fs.loadPatches(id2).size() == 1, "jobs", "per-job coverage isolated");
    check(fs.loadPatches(id1)[0].strip == pa.strip && fs.loadPatches(id2)[0].strip == pb.strip,
          "jobs", "coverage content isolated");
    ContourRec ca; ca.pts = { {0,0,0},{5,5,0} };
    fs.appendContours(id1, { ca });
    check(fs.loadContours(id1).size() == 1 && fs.loadContours(id2).isEmpty(), "jobs", "contours isolated");

    // update status/stats
    got.status = "done"; got.areaWorked = 123.4; got.distanceM = 567.8;
    got.endedAt = "2026-01-01T12:00:00Z";
    check(fs.updateJob(got), "jobs", "updateJob");
    fs.jobById(id1, got);
    check(got.status == "done" && near(got.areaWorked, 123.4, 1e-9)
          && near(got.distanceM, 567.8, 1e-9), "jobs", "stats persisted");

    // clearCoverage clears only that job
    fs.clearCoverage(id1);
    check(fs.loadPatches(id1).isEmpty() && fs.loadContours(id1).isEmpty()
          && fs.loadPatches(id2).size() == 1, "jobs", "clearCoverage per-job");

    // deleteJob cascades its coverage
    fs.deleteJob(id2);
    check(fs.jobsForField(fid).size() == 1 && fs.loadPatches(id2).isEmpty(), "jobs", "deleteJob cascades");

    // ensureDefaultJob: field with no session data -> no job
    FieldRecord fr3;
    fr3.name = "NoJobField"; fr3.originLat = 53.5; fr3.originLon = -111.0;
    int fid3 = fs.createField(fr3);
    check(fs.ensureDefaultJob(fid3) == -1, "jobs", "ensureDefaultJob: no data -> no job");

    // ensureDefaultJob: orphan coverage (job_id NULL, as after schema migration)
    // gets a synthetic imported job; idempotent on rerun.
    fs.submitWriteSync([&](QSqlDatabase &db) {
        QSqlQuery q(db);
        q.prepare("INSERT INTO patches(field_id,job_id,patch_index,color,strip) VALUES(?,NULL,?,?,?)");
        q.addBindValue(fid3);
        q.addBindValue(0);
        q.addBindValue((int)0xFFFF0000u);
        q.addBindValue(gpkg::encodeLineString(pa.strip, -1));
        return q.exec();
    });
    int defJob = fs.ensureDefaultJob(fid3);
    check(defJob > 0, "jobs", "ensureDefaultJob creates imported job");
    check(fs.loadPatches(defJob).size() == 1, "jobs", "orphan coverage assigned to job");
    JobRec dj;
    fs.jobById(defJob, dj);
    check(dj.status == "done" && dj.workType == "Unknown", "jobs", "imported job metadata");
    check(fs.ensureDefaultJob(fid3) == defJob, "jobs", "ensureDefaultJob idempotent");

    // coverage groups by tractor: live strips are stamped with this machine,
    // an import can put another machine's strips alongside them
    {
        FieldRecord gr;
        gr.name = "GroupField"; gr.originLat = 53.5; gr.originLon = -111.0;
        const int gfid = fs.createField(gr);
        JobRec gj; gj.taskName = "groupjob"; gj.workType = "spraying";
        const int gid = fs.createJob(gfid, gj);

        const QString local = FieldStore::localTractorUuid();
        check(!local.isEmpty(), "groups", "local tractor uuid exists");
        check(local == FieldStore::localTractorUuid(), "groups", "local tractor uuid is stable");

        PatchRec g1; g1.color = 0xFFFF0000u; g1.strip = { {0,0},{0,5},{10,0},{10,5} };
        fs.appendPatches(gid, { g1 });
        PatchRec g2; g2.color = 0xFF00FF00u; g2.strip = { {20,0},{20,5},{30,0},{30,5} };
        fs.appendPatchesFrom(gid, "other-tractor-uuid", { g2 });
        PatchRec g3; g3.color = 0xFF0000FFu; g3.strip = { {40,0},{40,5},{50,0},{50,5} };
        fs.appendPatches(gid, { g3 });

        const QList<PatchGroupRec> groups = fs.loadPatchGroups(gid);
        check(groups.size() == 2, "groups", "one group per tractor");
        check(groups.size() == 2 && groups[0].tractorUuid == local && groups[0].patches.size() == 2,
              "groups", "local tractor group holds its strips");
        check(groups.size() == 2 && groups[1].tractorUuid == "other-tractor-uuid"
              && groups[1].patches.size() == 1, "groups", "imported strips keep their tractor");
        check(groups.size() == 2 && groups[1].patches[0].strip == g2.strip,
              "groups", "grouped strips stay lossless");
        // the flat loader still sees them all, in patch order
        const QList<PatchRec> flat = fs.loadPatches(gid);
        check(flat.size() == 3 && flat[0].strip == g1.strip && flat[1].strip == g2.strip
              && flat[2].strip == g3.strip, "groups", "loadPatches spans all tractors");

        // dedup is per job, not per tractor: the same strip from another
        // machine does not come in twice
        fs.appendPatchesFrom(gid, "third-tractor-uuid", { g1 }, /*dedup=*/true);
        check(fs.loadPatches(gid).size() == 3, "groups", "dedup ignores the tractor");
        fs.clearCoverage(gid);
        check(fs.loadPatches(gid).isEmpty() && fs.loadPatchGroups(gid).isEmpty(),
              "groups", "clearCoverage drops every tractor");

        // survives a reopen: the stamp is a column, not a runtime annotation
        fs.close();
        FieldStore fsRe;
        check(fsRe.open(fs.filePath()), "groups", "reopen with tractor column");
        const QList<PatchGroupRec> empty = fsRe.loadPatchGroups(gid);
        check(empty.isEmpty(), "groups", "reopened store agrees on cleared coverage");
        fsRe.appendPatchesFrom(gid, "other-tractor-uuid", { g2 });
        check(fsRe.loadPatchGroups(gid).size() == 1
              && fsRe.loadPatchGroups(gid)[0].tractorUuid == "other-tractor-uuid",
              "groups", "tractor uuid persisted");
        fsRe.close();
        check(fs.open(fs.filePath()), "groups", "reopen for the remaining checks");

        fs.deleteField(gfid);   // later tests count the fields in this store
    }

    fs.deleteField(fid);
    fs.deleteField(fid3);
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);

    testCodec();
    testGeoRef();

    QTemporaryDir dir;
    if (!dir.isValid()) { std::printf("FAILED temp dir\n"); return 1; }
    const QString path = dir.path() + "/fields.gpkg";

    FieldStore fs;
    if (!fs.open(path)) { std::printf("FAILED open gpkg\n"); return 1; }
    check(fs.isOpen(), "open", "gpkg created and open");
    testStore(fs);
    testEntities(fs);
    testJobs(fs);
    testImport(fs, dir.path() + "/legacy");
    fs.close();

    // reopen: data must persist
    FieldStore fs2;
    check(fs2.open(path), "reopen", "open existing gpkg");
    FieldRecord r;
    r.name = "Persisted";
    r.originLat = 10; r.originLon = 20;
    int id = fs2.createField(r);
    fs2.close();

    FieldStore fs3;
    fs3.open(path);
    check(fs3.fieldIdByName("Persisted") == id, "reopen", "data persists across open/close");
    fs3.close();

    // migration: a job row without uuid (old file) gets one on the next open
    {
        const QString migPath = dir.path() + "/migrate.gpkg";
        int mjid = -1;
        {
            FieldStore fsm;
            fsm.open(migPath);
            FieldRecord mr;
            mr.name = "MigField"; mr.originLat = 53.5; mr.originLon = -111.0;
            int mfid = fsm.createField(mr);
            JobRec mj;
            mj.fieldId = mfid; mj.taskName = "old";
            mjid = fsm.createJob(mfid, mj);
            fsm.submitWriteSync([mjid](QSqlDatabase &db) {
                QSqlQuery q(db);
                q.prepare("UPDATE jobs SET uuid=NULL WHERE id=?");
                q.addBindValue(mjid);
                return q.exec();
            });
            fsm.close();
        }
        FieldStore fsm2;
        fsm2.open(migPath);
        JobRec mig;
        check(fsm2.jobById(mjid, mig) && !mig.uuid.isEmpty(),
              "jobs", "migration backfills job uuid");
        fsm2.close();
    }

    // migration v3: old yield_sample/yield_strip rows become patch attributes
    {
        const QString mPath = dir.path() + "/yieldmig.gpkg";
        int mfid = -1, mjid = -1;
        const qint64 cap1 = 1724160000000LL, cap2 = 1724160002000LL;
        {
            FieldStore fsm;
            fsm.open(mPath);
            FieldRecord mr;
            mr.name = "YieldMig"; mr.originLat = 53.5; mr.originLon = -111.0;
            mfid = fsm.createField(mr);
            JobRec mj;
            mj.fieldId = mfid; mj.taskName = "yieldmig"; mj.workType = "harvest";
            mjid = fsm.createJob(mfid, mj);

            const gpkg::GeoRef ref = gpkg::makeGeoRef(53.5, -111.0);
            auto wgsLine = [&](double lx, double ly, double rx, double ry) {
                return gpkg::encodeLineString(
                    { gpkg::toWgs(ref, lx, ly), gpkg::toWgs(ref, rx, ry) }, 4326);
            };

            bool downgraded = fsm.submitWriteSync([&](QSqlDatabase &db) {
                QSqlQuery q(db);
                bool ok = q.exec(QStringLiteral("DROP INDEX IF EXISTS idx_patches_window"));
                const QStringList cols = {
                    "pulse_count", "capture_ms", "period_ms", "speed_kph",
                    "yield_cen_ha", "mass_kg", "area_m2", "crop_index", "color_index",
                    "yield_source", "yield_delay_ms", "moisture" };
                for (const QString &c : cols) {
                    if (!ok) break;
                    ok = q.exec(QStringLiteral("ALTER TABLE patches DROP COLUMN ") + c);
                }
                if (!ok) return false;
                if (!q.exec(QStringLiteral(
                        "CREATE TABLE yield_samples ("
                        "id INTEGER PRIMARY KEY AUTOINCREMENT, field_id INTEGER NOT NULL,"
                        "job_id INTEGER, sample_index INTEGER, pulse_count INTEGER,"
                        "capture_ms INTEGER, period_ms DOUBLE, low_time_ms DOUBLE,"
                        "speed_kph DOUBLE, yield_cen_ha DOUBLE, mass_kg DOUBLE, area_m2 DOUBLE)")))
                    return false;
                if (!q.exec(QStringLiteral(
                        "CREATE TABLE yield_strips ("
                        "id INTEGER PRIMARY KEY AUTOINCREMENT, field_id INTEGER NOT NULL,"
                        "job_id INTEGER, sample_id INTEGER NOT NULL, sort_order INTEGER,"
                        "strip_type INTEGER, strip_index INTEGER, start_section INTEGER,"
                        "end_section INTEGER, geom BLOB)")))
                    return false;
                if (!q.exec(QStringLiteral(
                        "INSERT INTO gpkg_contents(table_name,data_type,identifier)"
                        " VALUES('yield_samples','attributes','yield_samples')")))
                    return false;
                if (!q.exec(QStringLiteral(
                        "INSERT INTO gpkg_contents(table_name,data_type,identifier,srs_id)"
                        " VALUES('yield_strips','features','yield_strips',4326)")))
                    return false;
                if (!q.exec(QStringLiteral(
                        "INSERT INTO gpkg_geometry_columns"
                        "(table_name,column_name,geometry_type_name,srs_id,z,m)"
                        " VALUES('yield_strips','geom','LINESTRING',4326,0,0)")))
                    return false;
                if (!q.exec(QStringLiteral(
                        "UPDATE aog_meta SET value='2' WHERE key='schema_version'")))
                    return false;

                struct Sample { int pulse; qint64 cap; double ly; };
                const Sample samples[] = { { 10, cap1, 0.0 }, { 11, cap2, 10.0 } };
                for (int i = 0; i < 2; ++i) {
                    QSqlQuery ins(db);
                    ins.prepare(QStringLiteral(
                        "INSERT INTO yield_samples(field_id,job_id,sample_index,pulse_count,"
                        "capture_ms,period_ms,low_time_ms,speed_kph,yield_cen_ha,mass_kg,area_m2)"
                        " VALUES(?,?,?,?,?,?,?,?,?,?,?)"));
                    ins.addBindValue(mfid);
                    ins.addBindValue(mjid);
                    ins.addBindValue(i);
                    ins.addBindValue(samples[i].pulse);
                    ins.addBindValue(samples[i].cap);
                    ins.addBindValue(2000.0);
                    ins.addBindValue(500.0);
                    ins.addBindValue(8.0);
                    ins.addBindValue(30.0);
                    ins.addBindValue(0.4);
                    ins.addBindValue(40.0);
                    if (!ins.exec()) return false;
                    const int sampleId = ins.lastInsertId().toInt();
                    QSqlQuery strip(db);
                    strip.prepare(QStringLiteral(
                        "INSERT INTO yield_strips(field_id,job_id,sample_id,sort_order,"
                        "strip_type,strip_index,start_section,end_section,geom)"
                        " VALUES(?,?,?,?,?,?,?,?,?)"));
                    strip.addBindValue(mfid);
                    strip.addBindValue(mjid);
                    strip.addBindValue(sampleId);
                    strip.addBindValue(0);
                    strip.addBindValue(0);
                    strip.addBindValue(3);
                    strip.addBindValue(3);
                    strip.addBindValue(3);
                    strip.addBindValue(wgsLine(0.0, samples[i].ly, 4.0, samples[i].ly));
                    if (!strip.exec()) return false;
                }
                return true;
            });
            check(downgraded, "migration", "prepared v2 gpkg with yield tables");
            fsm.close();
        }

        FieldStore fsm2;
        check(fsm2.open(mPath), "migration", "v2 gpkg reopens");
        QList<PatchRec> mp = fsm2.loadPatches(mjid);
        check(mp.size() == 1 && mp[0].hasYield && mp[0].pulseCount == 11
              && mp[0].captureMs == cap2 && mp[0].colorIndex == 3
              && mp[0].yieldSource == 1 && near(mp[0].yieldCenHa, 30.0, 1e-9)
              && near(mp[0].massKg, 0.4, 1e-9) && near(mp[0].areaM2, 40.0, 1e-6),
              "migration", "yield samples/strips -> yield patch");
        int oldTables = -1, oldContents = -1;
        QString version;
        fsm2.withReadDb([&](QSqlDatabase &db) {
            QSqlQuery q(db);
            if (q.exec(QStringLiteral("SELECT count(*) FROM sqlite_master WHERE type='table' "
                                      "AND name IN ('yield_samples','yield_strips')"))
                && q.next()) oldTables = q.value(0).toInt();
            QSqlQuery t(db);
            if (t.exec(QStringLiteral("SELECT value FROM aog_meta WHERE key='schema_version'"))
                && t.next()) version = t.value(0).toString();
            QSqlQuery c(db);
            if (c.exec(QStringLiteral("SELECT count(*) FROM gpkg_contents WHERE table_name "
                                      "IN ('yield_samples','yield_strips')"))
                && c.next()) oldContents = c.value(0).toInt();
            return true;
        });
        check(oldTables == 0, "migration", "old yield tables dropped");
        check(version == "5", "migration", "schema_version -> 5");
        check(oldContents == 0, "migration", "old yield registrations dropped");
        fsm2.close();
    }

    // import: two tractors record the same task name -> one job, both coverages
    {
        const QString mrgPath = dir.path() + "/merge.gpkg";
        FieldStore mfs;
        mfs.open(mrgPath);
        FieldRecord mrec;
        mrec.name = "MergeField"; mrec.originLat = 53.5; mrec.originLon = -111.0;
        const int mfid = mfs.createField(mrec);

        JobRec a;
        a.fieldId = mfid; a.taskName = "2026-02-01_spraying"; a.workType = "spraying";
        a.uuid = "aaaa-1111"; a.status = "done";
        a.startedAt = "2026-02-01T08:00:00.000Z"; a.endedAt = "2026-02-01T09:00:00.000Z";
        a.areaWorked = 100; a.distanceM = 10;
        bool createdA = false;
        const int ja = mfs.importJob(mfid, a, &createdA);
        mfs.appendPatches(ja, { PatchRec{ 0xFF00FF00u, { {0,0},{0,10},{20,0},{20,10} } } });

        // second tractor: different uuid, same task name, overlapping window
        JobRec b;
        b.fieldId = mfid; b.taskName = "2026-02-01_spraying"; b.workType = "spraying";
        b.uuid = "bbbb-2222"; b.status = "done";
        b.startedAt = "2026-02-01T08:30:00.000Z"; b.endedAt = "2026-02-01T10:00:00.000Z";
        b.areaWorked = 50; b.distanceM = 5;
        bool createdB = true;
        const int jb = mfs.importJob(mfid, b, &createdB);
        mfs.appendPatches(jb, { PatchRec{ 0xFF00FF00u, { {30,0},{30,10},{50,0},{50,10} } } });

        check(createdA && !createdB && ja == jb, "import", "same task name merges into one job");
        check(mfs.jobsForField(mfid).size() == 1, "import", "merged job is not duplicated");
        check(mfs.loadPatches(ja).size() == 2, "import", "both tractors' coverage kept");

        JobRec merged;
        mfs.jobById(ja, merged);
        check(near(merged.areaWorked, 150.0, 1e-9) && near(merged.distanceM, 15.0, 1e-9),
              "import", "merged work totals summed");
        check(merged.startedAt == "2026-02-01T08:00:00.000Z"
              && merged.endedAt == "2026-02-01T10:00:00.000Z",
              "import", "merged window spans earliest start, latest end");
        check(merged.uuid == "aaaa-1111", "import", "merged job keeps its own uuid");

        // a second import of the same uuid is the same job, not a new one
        bool createdAgain = true;
        mfs.importJob(mfid, a, &createdAgain);
        check(!createdAgain && mfs.jobsForField(mfid).size() == 1,
              "import", "re-import by uuid does not duplicate");

        // import dedup: re-importing the same payload adds no second copy of
        // a strip this job already holds
        const int before = mfs.loadPatches(ja).size();
        const int jaAgain = mfs.importJob(mfid, a);
        mfs.appendPatches(jaAgain, { PatchRec{ 0xFF00FF00u, { {0,0},{0,10},{20,0},{20,10} } } },
                          /*dedup=*/true);
        check(jaAgain == ja && mfs.loadPatches(ja).size() == before,
              "import", "import dedups a strip already present");

        // live recording is not deduped: the same strip twice is real work
        mfs.appendPatches(ja, { PatchRec{ 0xFF0000FFu, { {70,0},{70,10},{90,0},{90,10} } } });
        mfs.appendPatches(ja, { PatchRec{ 0xFF0000FFu, { {70,0},{70,10},{90,0},{90,10} } } });
        check(mfs.loadPatches(ja).size() == before + 2,
              "import", "live append keeps repeated strips");

        // a genuinely different strip from the second tractor still lands
        mfs.appendPatches(ja, { PatchRec{ 0xFF00FF00u, { {110,0},{110,10},{130,0},{130,10} } } },
                          /*dedup=*/true);
        check(mfs.loadPatches(ja).size() == before + 3,
              "import", "dedup keeps new strips");

        // recpaths append instead of replacing
        RecPathRec p1, p2;
        p1.name = "a"; p1.pts = { { 0, 0, 0, 5, true } };
        p2.name = "b"; p2.pts = { { 1, 1, 0, 5, true } };
        mfs.saveRecPaths(ja, { p1 }, false);
        mfs.saveRecPaths(ja, { p2 }, false);
        check(mfs.loadRecPaths(ja).size() == 2, "import", "recPaths append on merge");
        mfs.close();
    }

    // backup + integrity (3.7)
    FieldStore fs4;
    fs4.open(path);
    check(fs4.integrityOk(), "backup", "integrityOk on healthy db");
    const QString backupPath = dir.path() + "/fields.backup.gpkg";
    check(fs4.backupTo(backupPath), "backup", "backupTo succeeds");
    check(fs4.backupTo(backupPath), "backup", "backupTo overwrites existing");

    // Schema v1: EPSG:4326 definition must be valid WKT, schema_version set
    auto readDb = [&](const QString &sql) -> QString {
        QString out;
        fs4.withReadDb([&](QSqlDatabase &db) {
            QSqlQuery q(db);
            if (q.exec(sql) && q.next()) out = q.value(0).toString();
            return true;
        });
        return out;
    };
    const QString wkt = readDb("SELECT definition FROM gpkg_spatial_ref_sys WHERE srs_id=4326");
    check(wkt.contains("AUTHORITY[\"EPSG\",\"4326\"]") && wkt.count('[') == wkt.count(']'),
          "schema", "EPSG:4326 WKT is balanced and authoritative");
    check(readDb("SELECT value FROM aog_meta WHERE key='schema_version'") == "5",
          "schema", "schema_version recorded");
    // extents: a field with a boundary gets a real envelope (the entity
    // tests delete their field, so build a fresh one here)
    FieldRecord xr;
    xr.name = "ExtentField"; xr.originLat = 53.5; xr.originLon = -111.0;
    const int xid = fs4.createField(xr);
    BoundaryRec xb;
    xb.pts = { {0, 0, 0}, {100, 0, 0}, {100, 80, 0}, {0, 80, 0}, {0, 0, 0} };
    fs4.saveBoundaries(xid, { xb });
    check(fs4.refreshGpkgContents(), "schema", "refreshGpkgContents");
    const QString minx = readDb("SELECT min_x FROM gpkg_contents WHERE table_name='boundaries'");
    check(minx != "" && minx != "NULL", "schema", "boundaries extent filled");
    check(readDb("SELECT last_change FROM gpkg_contents WHERE table_name='boundaries'").size() > 10,
          "schema", "last_change updated");
    // QGIS layers: one view per non-empty field layer, one per job coverage
    check(fs4.rebuildGisViews(), "gis", "rebuildGisViews");
    auto layerCount = [&](const QString &like) {
        return readDb(QStringLiteral("SELECT count(*) FROM gpkg_contents WHERE table_name LIKE '%1%'")
                          .arg(like)).toInt();
    };
    check(layerCount("ExtentField · ") >= 1, "gis", "field layers named '<Field> · <n> <thing>'");
    check(readDb("SELECT count(*) FROM aog_gis_views") == QString::number(layerCount("ExtentField · ")),
          "gis", "every view is registered");
    check(layerCount("ExtentField · 1 Boundary") == 1, "gis", "boundary layer exists");
    const QString vminx = readDb("SELECT min_x FROM gpkg_contents WHERE table_name='ExtentField · 1 Boundary'");
    check(vminx != "" && vminx != "NULL", "gis", "view extent filled for QGIS");
    check(layerCount("ExtentField · 9 Flags") == 0, "gis", "empty layers are skipped");
    // recorded paths are a field layer with readable attributes
    RecPathRec gisPath;
    gisPath.name = "gispath";
    gisPath.pts = { {0, 0, 0, 0, false}, {3, 4, 0, 0, true} };
    fs4.saveNamedRecPath(xid, gisPath);
    check(fs4.rebuildGisViews(), "gis", "rebuildGisViews after a named path");
    check(layerCount("ExtentField · 9 Recorded paths") == 1, "gis", "recorded path layer exists");
    const QString recAttrs = readDb(
        "SELECT field || '|' || path || '|' || npts || '|' || length_m || '|' || field_path"
        " FROM \"ExtentField · 9 Recorded paths\"");
    check(recAttrs == "ExtentField|gispath|2|5.0|1", "gis",
          "recorded path attributes (field/path/npts/length/field_path)");
    // jobs with dissolved coverage show up as one layer each
    const int gisJob = fs4.createJob(xid, [] { JobRec r; r.taskName = "gisjob"; r.workType = "spraying"; return r; }());
    fs4.appendPatches(gisJob, { PatchRec{ 0, { {0,0},{0,5},{10,0},{10,5} } } });
    fs4.rebuildCoverage(gisJob);
    check(fs4.rebuildGisViews(), "gis", "rebuildGisViews after coverage");
    check(layerCount("ExtentField · 8 Job gisjob") == 1, "gis", "job coverage layer exists");

    fs4.close();
    FieldStore fs5;
    check(fs5.open(backupPath), "backup", "backup opens as gpkg");
    check(fs5.fieldIdByName("Persisted") == id, "backup", "backup contains data");
    fs5.close();

    std::printf("\n%s (%d failures)\n", failures ? "FAILED" : "PASSED", failures);
    return failures ? 1 : 0;
}