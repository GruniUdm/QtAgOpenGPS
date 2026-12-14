// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
#include "legacyfieldimport.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QDate>
#include <QTextStream>
#include <QStringView>
#include <QDebug>
#include <cmath>

namespace {

// case-insensitive sibling lookup, same hack as formgps_saveopen.cpp
QString caseFile(const QString &dir, const QString &name)
{
    QDir d(dir);
    d.setNameFilters(QStringList() << name);
    if (d.count() > 0) return dir + "/" + d[0];
    return dir + "/" + name;
}

void initReader(QTextStream &r)
{
    r.setLocale(QLocale::C);
}

// split a numeric CSV line into doubles (tolerant of trailing commas)
QVector<double> nums(const QString &line, int max = -1)
{
    QVector<double> out;
    int start = 0;
    while (start < line.size()) {
        int comma = line.indexOf(',', start);
        if (comma == -1) comma = line.size();
        QStringView tok = QStringView(line).mid(start, comma - start).trimmed();
        if (!tok.isEmpty()) out.append(tok.toDouble());
        start = comma + 1;
        if (max > 0 && out.size() >= max) break;
    }
    return out;
}

StorePt pt3(const QString &line)
{
    QVector<double> v = nums(line, 3);
    StorePt p;
    if (v.size() > 0) p.e = v[0];
    if (v.size() > 1) p.n = v[1];
    if (v.size() > 2) p.h = v[2];
    return p;
}

QPointF pt2(const QString &line)
{
    QVector<double> v = nums(line, 2);
    return QPointF(v.value(0), v.value(1));
}

FieldRecord parseFieldTxt(const QString &path, const QString &dirName)
{
    FieldRecord rec;
    rec.legacyDir = dirName;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return rec;
    QTextStream r(&f);
    initReader(r);
    r.readLine();                       // date
    r.readLine();                       // $FieldDir
    rec.name = r.readLine().trimmed();
    if (rec.name.isEmpty() || rec.name != dirName) rec.name = dirName;
    r.readLine();                       // $Offsets
    QVector<double> offs = nums(r.readLine(), 2);
    rec.offsetE = offs.value(0); rec.offsetN = offs.value(1);
    if (!r.atEnd()) {
        QString l = r.readLine();       // Convergence
        if (l.startsWith("Convergence") && !r.atEnd()) rec.convergence = r.readLine().toDouble();
    }
    if (!r.atEnd()) {
        QString l = r.readLine();       // StartFix
        if ((l.startsWith("StartFix") || l.startsWith("$StartFix")) && !r.atEnd()) {
            QVector<double> fix = nums(r.readLine(), 2);
            rec.startFixLat = fix.value(0); rec.startFixLon = fix.value(1);
        }
    }
    while (!r.atEnd()) {
        QString l = r.readLine();
        if (l.startsWith("$ActiveTrackIndex") && !r.atEnd())
            rec.activeTrackIndex = r.readLine().toInt();
    }
    rec.originLat = rec.startFixLat;
    rec.originLon = rec.startFixLon;
    return rec;
}

QList<BoundaryRec> parseBoundaryTxt(const QString &path)
{
    QList<BoundaryRec> out;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return out;
    QTextStream r(&f);
    initReader(r);
    r.readLine(); // $Boundary
    while (!r.atEnd()) {
        BoundaryRec b;
        QString line = r.readLine();
        if (line == "True") { b.driveThru = true; line = r.readLine(); }
        else if (line == "False") { b.driveThru = false; line = r.readLine(); }
        if (line == "True" || line == "False") line = r.readLine();
        int n = line.toInt();
        if (n <= 0) continue;
        b.pts.reserve(n);
        for (int i = 0; i < n && !r.atEnd(); i++) b.pts.append(pt3(r.readLine()));
        out.append(b);
    }
    return out;
}

QList<HeadlandRec> parseHeadlandTxt(const QString &path)
{
    QList<HeadlandRec> out;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return out;
    QTextStream r(&f);
    initReader(r);
    r.readLine(); // $Headland
    int idx = 0;
    while (!r.atEnd()) {
        int n = r.readLine().toInt();
        if (n <= 0) { idx++; continue; }
        HeadlandRec h;
        h.boundaryIndex = idx++;
        h.pts.reserve(n);
        for (int i = 0; i < n && !r.atEnd(); i++) h.pts.append(pt3(r.readLine()));
        out.append(h);
    }
    return out;
}

QList<HeadlineRec> parseHeadLinesTxt(const QString &path)
{
    QList<HeadlineRec> out;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return out;
    QTextStream r(&f);
    initReader(r);
    r.readLine(); // $HeadLines
    while (!r.atEnd()) {
        HeadlineRec h;
        h.name = r.readLine();
        if (r.atEnd()) break;
        h.moveDistance = r.readLine().toDouble();
        h.mode = r.readLine().toInt();
        h.aPoint = r.readLine().toInt();
        int n = r.readLine().toInt();
        h.pts.reserve(n);
        for (int i = 0; i < n && !r.atEnd(); i++) h.pts.append(pt3(r.readLine()));
        out.append(h);
    }
    return out;
}

QList<TrackRec> parseTrackLinesTxt(const QString &path)
{
    QList<TrackRec> out;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return out;
    QTextStream r(&f);
    initReader(r);
    r.readLine(); // $TrackLines
    while (!r.atEnd()) {
        TrackRec t;
        t.name = r.readLine();
        if (r.atEnd()) break;
        t.heading = r.readLine().toDouble();
        QVector<double> a = nums(r.readLine(), 2);
        t.ptA.e = a.value(0); t.ptA.n = a.value(1);
        QVector<double> b = nums(r.readLine(), 2);
        t.ptB.e = b.value(0); t.ptB.n = b.value(1);
        t.nudge = r.readLine().toDouble();
        t.mode = r.readLine().toInt();
        t.visible = (r.readLine().trimmed() == "True");
        int n = r.readLine().toInt();
        t.curvePts.reserve(n);
        for (int i = 0; i < n && !r.atEnd(); i++) t.curvePts.append(pt3(r.readLine()));
        out.append(t);
    }
    return out;
}

QList<FlagRec> parseFlagsTxt(const QString &path)
{
    QList<FlagRec> out;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return out;
    QTextStream r(&f);
    initReader(r);
    r.readLine(); // $Flags
    int n = r.readLine().toInt();
    for (int i = 0; i < n && !r.atEnd(); i++) {
        QString line = r.readLine();
        QStringList parts = line.split(',');
        if (parts.size() < 6) continue;
        FlagRec fl;
        fl.lat = parts[0].toDouble();
        fl.lon = parts[1].toDouble();
        fl.e = parts[2].toDouble();
        fl.n = parts[3].toDouble();
        fl.heading = parts[4].toDouble();
        fl.color = parts[5].toInt();
        if (parts.size() > 6) fl.flagId = parts[6].toInt();
        if (parts.size() > 7) fl.notes = parts.mid(7).join(',');
        out.append(fl);
    }
    return out;
}

TramRec parseTramTxt(const QString &path)
{
    TramRec t;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return t;
    QTextStream r(&f);
    initReader(r);
    r.readLine(); // $Tram
    auto readPts = [&r](int n) {
        QVector<QPointF> pts;
        pts.reserve(n);
        for (int i = 0; i < n && !r.atEnd(); i++) pts.append(pt2(r.readLine()));
        return pts;
    };
    int outerN = r.readLine().toInt();
    t.outer = readPts(outerN);
    int innerN = r.readLine().toInt();
    t.inner = readPts(innerN);
    if (!r.atEnd()) {
        int lineCount = r.readLine().toInt();
        for (int i = 0; i < lineCount && !r.atEnd(); i++) {
            int n = r.readLine().toInt();
            t.lines.append(readPts(n));
        }
    }
    return t;
}

QList<RecPathRec> parseRecPathTxt(const QString &path, const QString &name)
{
    QList<RecPathRec> out;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return out;
    QTextStream r(&f);
    initReader(r);
    QString header = r.readLine();
    if (!header.startsWith("$RecPath")) return out;
    int n = r.readLine().toInt();
    RecPathRec rec;
    rec.name = name;
    rec.pts.reserve(n);
    for (int i = 0; i < n && !r.atEnd(); i++) {
        QString line = r.readLine();
        QStringList parts = line.split(',');
        if (parts.size() < 5) continue;
        RecPathPtRec p;
        p.e = parts[0].toDouble();
        p.n = parts[1].toDouble();
        p.heading = parts[2].toDouble();
        p.speed = parts[3].toDouble();
        p.work = (parts[4].trimmed() == "True");
        rec.pts.append(p);
    }
    out.append(rec);
    return out;
}

quint32 colorVecToRgb(double r, double g, double b)
{
    auto toByte = [](double c) -> int {
        if (c > 1.0) return qBound(0, (int)std::lround(c), 255); // already bytes
        return qBound(0, (int)std::lround(c * 255.0), 255);      // float 0..1
    };
    return 0xFF000000u | (toByte(r) << 16) | (toByte(g) << 8) | toByte(b);
}

QList<PatchRec> parseSectionsTxt(const QString &path)
{
    QList<PatchRec> out;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return out;
    QTextStream r(&f);
    initReader(r);
    while (!r.atEnd()) {
        QString line = r.readLine();
        if (line.contains("ect")) break; // old v3 marker
        int n = line.toInt();
        if (n <= 0) continue;
        PatchRec p;
        p.strip.reserve(n - 1);
        for (int i = 0; i < n && !r.atEnd(); i++) {
            QVector<double> v = nums(r.readLine(), 3);
            if (i == 0) {
                p.color = colorVecToRgb(v.value(0), v.value(1), v.value(2));
            } else {
                p.strip.append(QPointF(v.value(0), v.value(1)));
            }
        }
        if (!p.strip.isEmpty()) out.append(p);
    }
    return out;
}

QList<ContourRec> parseContourTxt(const QString &path)
{
    QList<ContourRec> out;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return out;
    QTextStream r(&f);
    initReader(r);
    r.readLine(); // $Contour
    while (!r.atEnd()) {
        int n = r.readLine().toInt();
        if (n <= 0) continue;
        ContourRec c;
        c.pts.reserve(n);
        for (int i = 0; i < n && !r.atEnd(); i++) c.pts.append(pt3(r.readLine()));
        out.append(c);
    }
    return out;
}

QList<PatchRec> parseYieldTxt(const QString &path)
{
    struct Cmd {
        int type, index, start, end;
        double lx, ly, rx, ry;
        quint32 color;
    };
    struct Rec {
        int pulse = 0;
        double period = 0, speed = 0, yieldCen = 0, area = 0, mass = 0;
        qint64 capture = 0;
        QVector<Cmd> cmds;
    };

    QList<Rec> recs;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    QTextStream r(&f);
    initReader(r);
    QString header = r.readLine();
    if (!header.startsWith("$YieldData")) return {};
    int n = r.readLine().toInt();
    for (int i = 0; i < n && !r.atEnd(); i++) {
        QVector<double> v = nums(r.readLine(), 8);
        if (v.size() < 8) continue;
        Rec rec;
        rec.pulse = (int)v[0];
        rec.period = v[1];
        rec.speed = v[3];
        rec.capture = (qint64)v[4];
        rec.yieldCen = v[5];
        rec.area = v[6];
        // the text format never stored mass; derive it the same way the live
        // path does: yieldCenHa = massKg / areaM2 * 100
        rec.mass = v[6] > 0.0 ? v[5] * v[6] / 100.0 : 0.0;
        int cmdCount = (int)v[7];
        for (int c = 0; c < cmdCount && !r.atEnd(); c++) {
            QVector<double> cv = nums(r.readLine(), 11);
            if (cv.size() < 11) continue;
            Cmd cmd;
            cmd.type = (int)cv[0]; cmd.index = (int)cv[1];
            cmd.start = (int)cv[2]; cmd.end = (int)cv[3];
            cmd.lx = cv[4]; cmd.ly = cv[5];
            cmd.rx = cv[7]; cmd.ry = cv[8];
            cmd.color = (quint32)cv[10];
            rec.cmds.append(cmd);
        }
        recs.append(rec);
    }

    struct Prev { double lx = 0, ly = 0, rx = 0, ry = 0; bool has = false; };
    struct Quad {
        int type, index, start, end;
        double lx0, ly0, rx0, ry0, lx1, ly1, rx1, ry1;
        quint32 color;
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
        for (const Cmd &cmd : rec.cmds) {
            const QString key = QStringLiteral("%1:%2").arg(cmd.type).arg(cmd.index);
            Prev &prev = chains[key];
            if (prev.has) {
                Quad q;
                q.type = cmd.type; q.index = cmd.index;
                q.start = cmd.start; q.end = cmd.end;
                q.lx0 = prev.lx; q.ly0 = prev.ly; q.rx0 = prev.rx; q.ry0 = prev.ry;
                q.lx1 = cmd.lx; q.ly1 = cmd.ly; q.rx1 = cmd.rx; q.ry1 = cmd.ry;
                q.color = cmd.color;
                q.area = quadArea(q.lx0, q.ly0, q.rx0, q.ry0,
                                  q.lx1, q.ly1, q.rx1, q.ry1);
                totalArea += q.area;
                quads.append(q);
            }
            prev.lx = cmd.lx; prev.ly = cmd.ly;
            prev.rx = cmd.rx; prev.ry = cmd.ry;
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
            p.color = q.color;
            out.append(p);
        }
    }
    return out;
}

QList<ElevationRowRec> parseElevationTxt(const QString &path)
{
    QList<ElevationRowRec> out;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return out;
    QTextStream r(&f);
    initReader(r);
    // skip header lines until the CSV column header
    while (!r.atEnd()) {
        QString line = r.readLine();
        if (line.startsWith("Easting,") || line.startsWith("Latitude,")) break;
    }
    while (!r.atEnd()) {
        QVector<double> v = nums(r.readLine(), 6);
        if (v.size() < 6) continue;
        ElevationRowRec row;
        row.e = v[0]; row.n = v[1]; row.elev = v[2];
        row.quality = (int)v[3]; row.heading = v[4]; row.roll = v[5];
        out.append(row);
    }
    return out;
}

double boundaryArea(const QVector<StorePt> &pts)
{
    if (pts.size() < 4) return -10;
    double area = 0;
    int j = pts.size() - 1;
    for (int i = 0; i < pts.size(); j = i++)
        area += (pts[j].e + pts[i].e) * (pts[j].n - pts[i].n);
    return std::fabs(area) / 2.0;
}

} // namespace

namespace legacyimport {

ImportResult importField(FieldStore &store, const QString &fieldDir)
{
    ImportResult res;
    QDir dir(fieldDir);
    QString dirName = dir.dirName();
    QString fieldTxt = caseFile(fieldDir, "Field.txt");
    if (!QFile::exists(fieldTxt)) {
        res.error = QStringLiteral("missing Field.txt");
        return res;
    }

    FieldRecord rec = parseFieldTxt(fieldTxt, dirName);
    if (rec.name.isEmpty()) rec.name = dirName;

    int existing = store.fieldIdByName(rec.name);
    if (existing > 0) { res.fieldId = existing; res.alreadyExisted = true; return res; }

    QList<BoundaryRec> boundaries = parseBoundaryTxt(caseFile(fieldDir, "Boundary.txt"));
    if (!boundaries.isEmpty()) rec.area = boundaryArea(boundaries[0].pts);

    // settings json lives next to the field folder: Fields/<name>_settings.json
    QString settingsPath = QFileInfo(fieldDir).absolutePath() + "/" + dirName + "_settings.json";
    QFile sf(settingsPath);
    if (sf.open(QIODevice::ReadOnly)) rec.settingsJson = QString::fromUtf8(sf.readAll());

    int id = store.createField(rec);
    if (id <= 0) { res.error = QStringLiteral("createField failed"); return res; }

    store.saveBoundaries(id, boundaries);
    store.saveHeadlands(id, parseHeadlandTxt(caseFile(fieldDir, "Headland.txt")));
    store.saveHeadlines(id, parseHeadLinesTxt(caseFile(fieldDir, "HeadLines.txt")));
    store.saveTracks(id, parseTrackLinesTxt(caseFile(fieldDir, "TrackLines.txt")));
    store.saveFlags(id, parseFlagsTxt(caseFile(fieldDir, "Flags.txt")));
    store.saveTram(id, parseTramTxt(caseFile(fieldDir, "Tram.txt")));
    store.appendElevation(id, parseElevationTxt(caseFile(fieldDir, "Elevation.txt")));

    // Phase 3: per-job session data goes into a synthetic "imported" job.
    QList<PatchRec> patches = parseSectionsTxt(caseFile(fieldDir, "Sections.txt"));
    QList<ContourRec> contours = parseContourTxt(caseFile(fieldDir, "Contour.txt"));
    const QList<PatchRec> yieldPatches = parseYieldTxt(caseFile(fieldDir, "YieldData.txt"));
    // The unified map lives in patches: prefer the yield-attributed geometry and
    // fall back to plain sections when the field has no yield log.
    if (!yieldPatches.isEmpty()) patches = yieldPatches;
    QList<RecPathRec> recs = parseRecPathTxt(caseFile(fieldDir, "RecPath.txt"), QStringLiteral("RecPath"));
    // *.rec files were the field's named paths in the legacy layout, so they
    // become field-level store paths (job_id NULL), not session data of the
    // synthetic imported job.
    const QStringList recFiles = dir.entryList(QStringList() << "*.rec", QDir::Files);
    for (const QString &rf : recFiles) {
        const QList<RecPathRec> named = parseRecPathTxt(fieldDir + "/" + rf, QFileInfo(rf).baseName());
        for (const RecPathRec &r : named) {
            if (!r.pts.isEmpty())
                store.saveNamedRecPath(id, r);
        }
    }

    if (!patches.isEmpty() || !contours.isEmpty() || !recs.isEmpty()) {
        JobRec job;
        job.fieldId = id;
        job.taskName = QStringLiteral("imported-%1").arg(QDate::currentDate().toString(Qt::ISODate));
        job.workType = QStringLiteral("Unknown");
        job.notes = QStringLiteral("Imported from legacy field");
        job.status = QStringLiteral("done");
        int jobId = store.createJob(id, job);
        if (jobId > 0) {
            store.appendPatches(jobId, patches);
            store.appendContours(jobId, contours);
            store.saveRecPaths(jobId, recs);
        }
    }

    res.fieldId = id;
    return res;
}

int importAll(FieldStore &store, const QString &fieldsRoot,
              const std::function<void(int, int, const QString &)> &progress)
{
    QStringList dirs;
    QDirIterator it(fieldsRoot, QStringList() << "Field.txt", QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) dirs.append(QFileInfo(it.next()).absolutePath());

    int imported = 0;
    for (int i = 0; i < dirs.size(); i++) {
        ImportResult r = importField(store, dirs[i]);
        if (r.ok() && !r.alreadyExisted) imported++;
        else if (!r.error.isEmpty()) qWarning() << "legacyimport:" << dirs[i] << r.error;
        if (progress) progress(i + 1, dirs.size(), QFileInfo(dirs[i]).fileName());
    }
    return imported;
}

} // namespace legacyimport