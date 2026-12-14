// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later

#include <QPointer>
#include <QThreadPool>
#include <QLoggingCategory>
#include <QtMath>
#include <algorithm>
#include <cmath>
#include <limits>
#include "formcoveragepath.h"
#include "cboundary.h"
#include "ctrack.h"
#include "cvehicle.h"
#include "classes/settingsmanager.h"
#include "backend.h"
#include "recordedpath.h"
#include "coveragepathinterface.h"
#include "fencelinemodel.h"

Q_LOGGING_CATEGORY(coveragePathLog, "coverage.path", QtInfoMsg)

using namespace CoveragePlanner;

FormCoveragePath::FormCoveragePath(QObject *parent)
    : QObject{parent}
{
    CoveragePathInterface *pi = CoveragePathInterface::instance();
    connect(pi, &CoveragePathInterface::load, this, &FormCoveragePath::load);
    connect(pi, &CoveragePathInterface::close, this, &FormCoveragePath::close);
    connect(pi, &CoveragePathInterface::updateLines, this, &FormCoveragePath::updateLines);
    connect(pi, &CoveragePathInterface::build, this, &FormCoveragePath::scheduleBuild);
    connect(pi, &CoveragePathInterface::save, this, &FormCoveragePath::save);
    connect(pi, &CoveragePathInterface::useTrackAngle, this, &FormCoveragePath::useTrackAngle);
    connect(pi, &CoveragePathInterface::mouseClicked, this, &FormCoveragePath::mouseClicked);

    // Holding a spinner auto-repeats every ~50 ms; only plan once it settles.
    m_pendingBuild.setSingleShot(true);
    m_pendingBuild.setInterval(250);
    connect(&m_pendingBuild, &QTimer::timeout, this, &FormCoveragePath::startBuild);
}

void FormCoveragePath::setup_matrices(QMatrix4x4 &modelview, QMatrix4x4 &projection) {
    projection.setToIdentity();
    projection.perspective(58, 1.0f, 1.0f, 20000);

    modelview.setToIdentity();
    modelview.translate(0, 0, -(double)Backend::instance()->m_currentField.maxDistance * (double)CoveragePathInterface::instance()->zoom());

    modelview.translate(-(double)Backend::instance()->m_currentField.centerX + (double)CoveragePathInterface::instance()->sX() * (double)Backend::instance()->m_currentField.maxDistance,
                        -(double)Backend::instance()->m_currentField.centerY + (double)CoveragePathInterface::instance()->sY() * (double)Backend::instance()->m_currentField.maxDistance,
                        0);
}

void FormCoveragePath::load() {
    if (!bnd) return; //FormGPS is not yet fully initialized

    CoveragePathInterface *pi = CoveragePathInterface::instance();
    pi->set_zoom(1);
    pi->set_sX(0);
    pi->set_sY(0);
    pi->set_hasTrack(activeABLine() != nullptr);

    m_isOpen = true;
    m_hasStartHint = false;
    clearResult();
    updateLines();
    startBuild();
}

void FormCoveragePath::close() {
    m_isOpen = false;
    m_pendingBuild.stop();
    m_generation++;
    clearResult();
    CoveragePathInterface::instance()->set_busy(false);
    updateLines();
}

void FormCoveragePath::clearResult() {
    m_result = Result();
    CoveragePathInterface *pi = CoveragePathInterface::instance();
    pi->set_isPathEmpty(true);
    pi->set_statusMsg(QString());
    publishStats();
}

void FormCoveragePath::publishStats() {
    CoveragePathInterface *pi = CoveragePathInterface::instance();
    const Result &r = m_result;
    pi->set_swathAngle(r.swathAngleDeg);
    pi->set_swathCount(r.swathCount);
    pi->set_turnCount(r.turnCount);
    pi->set_ownTurns(r.ownTurns);
    pi->set_eatenMeters(r.eatenLength);
    pi->set_turnsOutside(r.turnsOutside);
    pi->set_headlandPassesUsed(r.headlandPasses);
    pi->set_pathLength(r.workLength + r.turnLength);
    pi->set_workLength(r.workLength);
    pi->set_fieldArea(r.fieldArea);
    pi->set_coveragePercent(r.fieldArea > 0 ? qMin(100.0, r.coveredArea / r.fieldArea * 100.0) : 0);
    pi->set_timeMinutes(r.timeMinutes);
    pi->set_pathPointCount(r.points.size());
    pi->set_kTurnReplaced(r.kTurnReplaced);
}

void FormCoveragePath::updateLines() {
    if (!bnd) return;

    CoveragePathInterface *pi = CoveragePathInterface::instance();

    QMatrix4x4 modelview;
    QMatrix4x4 projection;
    setup_matrices(modelview, projection);

    int width = pi->viewportWidth();
    int height = pi->viewportHeight();
    if (width <= 0 || height <= 0) return;

    const QRect viewport(0, 0, width, height);
    auto toScreen = [&](double easting, double northing) {
        QVector3D s = QVector3D(easting, northing, 0).project(modelview, projection, viewport);
        return QPoint(s.x(), height - s.y());
    };

    // Screen polyline without the points that would land on the same pixels;
    // a long route has tens of thousands of points.
    auto screenLine = [&](const QVector<Pt> &pts) {
        QVariantList line;
        QPoint last;
        for (int i = 0; i < pts.size(); i++) {
            QPoint p = toScreen(pts[i].x, pts[i].y);
            if (i > 0 && i < pts.size() - 1 && (p - last).manhattanLength() < 3) continue;
            line.append(p);
            last = p;
        }
        return line;
    };

    QVector<FenceLineModel::FenceLine> lines;
    for (int j = 0; j < bnd->bndList.count(); j++) {
        FenceLineModel::FenceLine line;
        line.index = j;
        line.color = j == 0 ? QColor::fromRgbF(0.98f, 0.2f, 0.2f) : QColor::fromRgbF(0.98f, 0.6f, 0.2f);
        line.width = 4;
        QVector<Pt> pts;
        for (const Vec3 &v : std::as_const(bnd->bndList[j].fenceLine))
            pts.append(Pt{v.easting, v.northing});
        if (!pts.isEmpty()) pts.append(pts.first());
        line.points = screenLine(pts);
        lines.append(line);
    }
    for (int j = 0; j < m_result.mainland.size(); j++) {
        FenceLineModel::FenceLine line;
        line.index = bnd->bndList.count() + j;
        line.color = QColor::fromRgbF(0.85f, 0.85f, 0.85f);
        line.width = 1;
        line.dashed = true;
        QVector<Pt> pts = m_result.mainland[j];
        if (!pts.isEmpty()) pts.append(pts.first());
        line.points = screenLine(pts);
        lines.append(line);
    }
    pi->boundaryLineModel()->setFenceLines(lines);

    QVariantList swaths, laps, turns, transits;
    for (const Piece &piece : std::as_const(m_result.pieces)) {
        QVariantList line = screenLine(piece.pts);
        switch (piece.type) {
        case PieceType::Swath: swaths.append(QVariant(line)); break;
        case PieceType::Lap: laps.append(QVariant(line)); break;
        case PieceType::Turn: turns.append(QVariant(line)); break;
        case PieceType::Transit: transits.append(QVariant(line)); break;
        }
    }
    pi->set_swathLines(swaths);
    pi->set_lapLines(laps);
    pi->set_turnLines(turns);
    pi->set_transitLines(transits);

    if (!m_result.points.isEmpty()) {
        pi->set_startPoint(toScreen(m_result.points.first().easting, m_result.points.first().northing));
        pi->set_endPoint(toScreen(m_result.points.last().easting, m_result.points.last().northing));
    }

    const Vec3 &pivot = CVehicle::instance()->pivotAxlePos;
    pi->set_vehiclePoint(toScreen(pivot.easting, pivot.northing));

    Pt hint = startHint();
    pi->set_startHintPoint(toScreen(hint.x, hint.y));
}

// The fence point closest to the tapped spot, or to the vehicle
Pt FormCoveragePath::startHint() const {
    if (m_hasStartHint || !bnd) return m_startHint;

    const Vec3 &pivot = CVehicle::instance()->pivotAxlePos;
    Pt best{pivot.easting, pivot.northing};
    double bestDist = std::numeric_limits<double>::max();
    for (const CBoundaryList &b : std::as_const(bnd->bndList)) {
        for (const Vec3 &v : b.fenceLine) {
            double d = (v.easting - pivot.easting) * (v.easting - pivot.easting)
                       + (v.northing - pivot.northing) * (v.northing - pivot.northing);
            if (d < bestDist) {
                bestDist = d;
                best = Pt{v.easting, v.northing};
            }
        }
    }
    return best;
}

QVector3D FormCoveragePath::mouseClickToField(int mouseX, int mouseY) {
    QMatrix4x4 modelview;
    QMatrix4x4 projection;
    setup_matrices(modelview, projection);

    int width = CoveragePathInterface::instance()->viewportWidth();
    int height = CoveragePathInterface::instance()->viewportHeight();
    const QRect viewport(0, 0, width, height);

    float x = mouseX;
    float y = height - mouseY;
    QVector3D nearPt = QVector3D(x, y, 0).unproject(modelview, projection, viewport);
    QVector3D farPt = QVector3D(x, y, 1).unproject(modelview, projection, viewport);
    QVector3D direction = farPt - nearPt;
    double lambda = -(nearPt.z()) / direction.z();
    return QVector3D(nearPt.x() + lambda * direction.x(), nearPt.y() + lambda * direction.y(), 0);
}

void FormCoveragePath::mouseClicked(int mouseX, int mouseY) {
    if (!bnd || !m_isOpen) return;

    QVector3D field = mouseClickToField(mouseX, mouseY);
    double bestDist = std::numeric_limits<double>::max();
    for (const CBoundaryList &b : std::as_const(bnd->bndList)) {
        for (const Vec3 &v : b.fenceLine) {
            double d = (v.easting - field.x()) * (v.easting - field.x())
                       + (v.northing - field.y()) * (v.northing - field.y());
            if (d < bestDist) {
                bestDist = d;
                m_startHint = Pt{v.easting, v.northing};
            }
        }
    }
    m_hasStartHint = bestDist < std::numeric_limits<double>::max();
    updateLines();
    scheduleBuild();
}

void FormCoveragePath::scheduleBuild() {
    if (!m_isOpen) return;
    // the shown plan is out of date from now on: keep it from being saved
    CoveragePathInterface::instance()->set_busy(true);
    m_pendingBuild.start();
}

// The active track if it is an AB line; a curve has no single heading.
const CTrk *FormCoveragePath::activeABLine() const {
    if (!track || track->idx() < 0 || track->idx() >= track->gArr.count()) return nullptr;
    const CTrk &trk = track->gArr[track->idx()];
    return trk.mode == TrackMode::AB ? &trk : nullptr;
}

void FormCoveragePath::startBuild() {
    if (!bnd || !m_isOpen) return;

    CoveragePathInterface *pi = CoveragePathInterface::instance();
    if (bnd->bndList.isEmpty() || bnd->bndList[0].fenceLine.count() < 3) {
        pi->set_busy(false);
        pi->set_statusMsg(tr("No boundary"));
        return;
    }

    QVector<Pt> outer;
    for (const Vec3 &v : std::as_const(bnd->bndList[0].fenceLine))
        outer.append(Pt{v.easting, v.northing});
    QVector<QVector<Pt>> holes;
    for (int j = 1; j < bnd->bndList.count(); j++) {
        QVector<Pt> hole;
        for (const Vec3 &v : std::as_const(bnd->bndList[j].fenceLine))
            hole.append(Pt{v.easting, v.northing});
        if (hole.size() >= 3) holes.append(hole);
    }

    SettingsManager *sm = SettingsManager::instance();
    Params p;
    p.workWidth = sm->vehicle_toolWidth() - sm->vehicle_toolOverlap();
    p.headlandPasses = sm->coverage_headlandPasses();
    p.headlandMode = static_cast<HeadlandMode>(qBound(0, sm->coverage_headlandMode(), 2));
    p.angleMode = static_cast<AngleMode>(qBound(0, sm->coverage_angleMode(), 3));
    p.angleDeg = sm->coverage_angle();
    p.order = static_cast<Order>(qBound(0, sm->coverage_order(), 2));
    p.turnRadius = sm->youturn_radius();
    p.workSpeed = sm->coverage_workSpeed();
    p.turnSpeed = sm->coverage_turnSpeed();
    p.smoothLaps = sm->coverage_smoothLaps();
    p.turnStyle = qBound(0, int(sm->youturn_style()), 1);
    p.skipWidth = std::clamp(int(std::lround(sm->youturn_skipWidth())), 1, 10);
    p.extensionLength = std::clamp(sm->youturn_extensionLength(), 0.0, 100.0);
    p.turnMargin = std::clamp(sm->youturn_distanceFromBoundary(), 0.0, 10.0);
    p.toolOffset = sm->vehicle_toolOffset();
    // tool behind the pivot, as FormGPS places it: hitch, then the tank of a
    // tow-between and the trailing hitch of a towed tool (all negative)
    double toolPos = sm->vehicle_hitchLength();
    if (sm->tool_isToolTrailing() || sm->tool_isTBT())
        toolPos += sm->tool_toolTrailingHitchLength();
    if (sm->tool_isTBT())
        toolPos += sm->vehicle_tankTrailingHitchLength();
    p.toolTrail = -toolPos;
    p.hasStart = true;
    p.start = startHint();

    if (p.angleMode == AngleMode::Track) {
        if (const CTrk *ab = activeABLine()) {
            // the passes of CABLine: tool centres half a width plus the nudge
            // to the right of the reference line, then every width
            const double h = ab->heading;
            const double right = ab->nudgeDistance + p.workWidth / 2.0;
            p.angleDeg = qRadiansToDegrees(h);
            p.hasAnchor = true;
            p.anchor = Pt{ab->ptA.easting + std::cos(h) * right,
                          ab->ptA.northing - std::sin(h) * right};
        } else {
            // no AB line now: keep the heading it had when it was picked
            p.angleMode = AngleMode::Manual;
        }
    }

    qCDebug(coveragePathLog) << "plan: width" << p.workWidth << "passes" << p.headlandPasses
                             << "radius" << p.turnRadius << "angleMode" << int(p.angleMode)
                             << "order" << int(p.order) << "style" << p.turnStyle
                             << "skip" << p.skipWidth << "ext" << p.extensionLength
                             << "fence" << outer.size() << "holes" << holes.size();

    int generation = ++m_generation;
    pi->set_busy(true);
    pi->set_statusMsg(tr("Planning..."));

    // The planner runs off the GUI thread on copies of the boundary and
    // settings, so it shares nothing with the rest of the program.
    QPointer<FormCoveragePath> self(this);
    QThreadPool::globalInstance()->start([self, generation, outer, holes, p]() {
        Result result = plan(outer, holes, p);
        QMetaObject::invokeMethod(QCoreApplication::instance(), [self, generation, result]() {
            if (self) self->finishBuild(generation, result);
        }, Qt::QueuedConnection);
    });
}

void FormCoveragePath::finishBuild(int generation, const Result &result) {
    if (generation != m_generation) return; // a newer build is on its way

    CoveragePathInterface *pi = CoveragePathInterface::instance();
    pi->set_busy(false);
    m_result = result;

    if (!result.ok) {
        switch (result.error) {
        case Error::BoundaryTooSmall:
            pi->set_statusMsg(tr("Boundary is too small"));
            break;
        case Error::NoMainland:
            pi->set_statusMsg(tr("Headland leaves no room for passes, use fewer headland passes or a smaller turn radius"));
            break;
        default:
            pi->set_statusMsg(tr("No passes fit in this field"));
            break;
        }
        pi->set_isPathEmpty(true);
    } else {
        pi->set_isPathEmpty(false);
        pi->set_statusMsg(QString());
    }

    qCDebug(coveragePathLog) << "plan done: ok" << result.ok << "swaths" << result.swathCount
                             << "turns" << result.turnCount << "outside" << result.turnsOutside
                             << "points" << result.points.size();
    publishStats();
    updateLines();
}

void FormCoveragePath::useTrackAngle() {
    const CTrk *ab = activeABLine();
    if (!ab) return;

    // the heading is kept as well, for when the AB line is gone later
    double deg = std::fmod(qRadiansToDegrees(ab->heading), 180.0);
    if (deg < 0) deg += 180.0;
    SettingsManager::instance()->setCoverage_angle(deg);
    SettingsManager::instance()->setCoverage_angleMode(static_cast<int>(AngleMode::Track));
    scheduleBuild();
}

void FormCoveragePath::save() {
    CoveragePathInterface *pi = CoveragePathInterface::instance();
    if (!m_result.ok || m_result.points.isEmpty()) return;

    RecordedPath *rp = RecordedPath::instance();
    if (rp->isDrivingRecordedPath() || rp->isRecordOn) {
        pi->set_statusMsg(tr("Stop recording or driving the recorded path first"));
        return;
    }

    rp->recList.clear();
    rp->recList.reserve(m_result.points.size());
    // a new path: "resume" must not pick up the index of the old one
    rp->currentPositonIndex = 0;
    rp->starPathIndx = 0;
    for (const PathPoint &pt : std::as_const(m_result.points))
        rp->recList.append(CRecPathPt(pt.easting, pt.northing, pt.heading, pt.speed, pt.working));
    rp->updateInterface();

    emit saveRecPath();
}
