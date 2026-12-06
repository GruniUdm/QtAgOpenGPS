// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later

#include <utility>
#include "classes/ctrack.h"
#include "classes/cboundary.h"
#include "classes/cvehicle.h"
#include "classes/settingsmanager.h"
#include "backend.h"
#include "glm.h"
#include "models/fencelinemodel.h"
#include <QMatrix4x4>
#include <QVector3D>

void CalculateHeadings(QVector<Vec3> &xList);
void MakePointMinimumSpacing(QVector<Vec3> &xList, double minDistance);

static void AddFirstLastPoints(QVector<Vec3> &xList)
{
    if (xList.count() < 2) return;

    int ptCnt = xList.count() - 1;
    Vec3 start(xList[0]);

    for (int i = 1; i < 300; i++)
    {
        Vec3 pt(xList[ptCnt]);
        pt.easting += (sin(pt.heading) * i);
        pt.northing += (cos(pt.heading) * i);
        xList.append(pt);
    }

    start = Vec3(xList[0]);

    for (int i = 1; i < 300; i++)
    {
        Vec3 pt(start);
        pt.easting -= (sin(pt.heading) * i);
        pt.northing -= (cos(pt.heading) * i);
        xList.insert(0, pt);
    }
}

QVector3D CTrack::mouseClickToField(int mouseX, int mouseY) {
    QMatrix4x4 modelview;
    QMatrix4x4 projection;

    int width = viewportWidth();
    int height = viewportHeight();

    projection.setToIdentity();
    projection.perspective(58, 1.0f, 1.0f, 20000);

    modelview.setToIdentity();
    modelview.translate(0, 0, -(double)Backend::instance()->m_currentField.maxDistance * (double)zoom());

    modelview.translate(-(double)Backend::instance()->m_currentField.centerX + (double)sX() * (double)Backend::instance()->m_currentField.maxDistance,
                        -(double)Backend::instance()->m_currentField.centerY + (double)sY() * (double)Backend::instance()->m_currentField.maxDistance,
                        0);

    float x = mouseX;
    float y = height - mouseY;

    QVector3D worldpoint_near = QVector3D({x, y, 0}).unproject(modelview, projection, QRect(0, 0, width, height));
    QVector3D worldpoint_far = QVector3D({x, y, 1}).unproject(modelview, projection, QRect(0, 0, width, height));
    QVector3D direction = worldpoint_far - worldpoint_near;
    double lambda = -(worldpoint_near.z()) / direction.z();

    float mouseEasting = worldpoint_near.x() + lambda * direction.x();
    float mouseNorthing = worldpoint_near.y() + lambda * direction.y();

    return QVector3D({(float)mouseEasting, (float)mouseNorthing, 0});
}

void CTrack::setup_matrices(QMatrix4x4 &modelview, QMatrix4x4 &projection) {
    projection.setToIdentity();
    projection.perspective(58, 1.0f, 1.0f, 20000);

    modelview.setToIdentity();
    modelview.translate(0, 0, -(double)Backend::instance()->m_currentField.maxDistance * (double)zoom());

    modelview.translate(-(double)Backend::instance()->m_currentField.centerX + (double)sX() * (double)Backend::instance()->m_currentField.maxDistance,
                        -(double)Backend::instance()->m_currentField.centerY + (double)sY() * (double)Backend::instance()->m_currentField.maxDistance,
                        0);
}

void CTrack::load() {
    CBoundary *bnd = CBoundary::instance();
    if (!bnd) return;

    set_showa(false);
    set_showb(false);

    start = 99999;
    end = 99999;
    isA = true;

    updateLines();
}

void CTrack::close() {
    CBoundary *bnd = CBoundary::instance();
    if (!bnd) return;

    set_showa(false);
    set_showb(false);

    start = 99999;
    end = 99999;

    // Nothing may redraw the track once the drawer is gone: loading a field
    // while the drawer is closed would otherwise resurrect the old line.
    set_currentTrackLine(QVariantList());
    set_refLine(QVariantList());
    set_isTrackVisible(false);
}

void CTrack::invalidateDrawer() {
    start = 99999;
    end = 99999;
    isA = true;
    bndSelect = 0;

    set_showa(false);
    set_showb(false);
    set_sliceCount(0);
    set_currentTrackLine(QVariantList());
    set_refLine(QVariantList());
    set_isTrackVisible(false);

    // The zoom/pan belong to the previous field's extent; the new field has a
    // different centre and maxDistance, so the old projection is meaningless.
    set_zoom(1);
    set_sX(0);
    set_sY(0);

    if (m_boundaryLineModel)
        m_boundaryLineModel->setFenceLines({});
}

void CTrack::updateLines() {
    CBoundary *bnd = CBoundary::instance();
    if (!bnd) return;

    QVector<FenceLineModel::FenceLine> boundaries;
    QMatrix4x4 modelview;
    QMatrix4x4 projection;

    QVector3D s, p;

    setup_matrices(modelview, projection);

    int width = viewportWidth();
    int height = viewportHeight();

    for (int j = 0; j < bnd->bndList.count(); j++) {
        FenceLineModel::FenceLine line;
        line.index = j;

        if (j == bndSelect)
            line.color = QColor::fromRgbF(0.75f, 0.75f, 0.75f);
        else
            line.color = QColor::fromRgbF(0.0f, 0.25f, 0.10f);

        line.width = 4;

        QVariantList linepoints;
        for (int i = 0; i < bnd->bndList[j].fenceLine.count(); i++) {
            p = QVector3D(bnd->bndList[j].fenceLine[i].easting,
                          bnd->bndList[j].fenceLine[i].northing,
                          0);
            s = p.project(modelview, projection, QRect(0, 0, width, height));
            QPoint linepoint = QPoint(s.x(), height - s.y());
            linepoints.append(linepoint);
        }
        line.points = linepoints;
        boundaries.append(line);
    }

    m_boundaryLineModel->setFenceLines(boundaries);

    if (width > 0) {
        p = QVector3D(CVehicle::instance()->pivotAxlePos.easting,
                      CVehicle::instance()->pivotAxlePos.northing,
                      0);
        s = p.project(modelview, projection, QRect(0, 0, width, height));
        set_vehiclePoint(QPoint(s.x(), height - s.y()));
    }

    set_trackCount(gArr.count());
    set_currentTrackIndex(idx());

    updateABPoints();
    updateCurrentTrackLine(idx());
}

void CTrack::mouseClicked(int mouseX, int mouseY) {
    CBoundary *bnd = CBoundary::instance();
    if (!bnd) return;

    QVector3D fieldCoords = mouseClickToField(mouseX, mouseY);
    double clickEasting = fieldCoords.x();
    double clickNorthing = fieldCoords.y();

    if (isA) {
        double minDist = glm::DOUBLE_MAX;
        start = 99999;
        end = 99999;

        for (int j = 0; j < bnd->bndList.count(); j++) {
            for (int i = 0; i < bnd->bndList[j].fenceLine.count(); i++) {
                double dist = ((clickEasting - bnd->bndList[j].fenceLine[i].easting) * (clickEasting - bnd->bndList[j].fenceLine[i].easting))
                            + ((clickNorthing - bnd->bndList[j].fenceLine[i].northing) * (clickNorthing - bnd->bndList[j].fenceLine[i].northing));
                if (dist < minDist) {
                    minDist = dist;
                    bndSelect = j;
                    start = i;
                }
            }
        }

        isA = false;
        set_showa(true);
        set_sliceCount(1);
    } else {
        double minDist = glm::DOUBLE_MAX;
        int j = bndSelect;

        for (int i = 0; i < bnd->bndList[j].fenceLine.count(); i++) {
            double dist = ((clickEasting - bnd->bndList[j].fenceLine[i].easting) * (clickEasting - bnd->bndList[j].fenceLine[i].easting))
                        + ((clickNorthing - bnd->bndList[j].fenceLine[i].northing) * (clickNorthing - bnd->bndList[j].fenceLine[i].northing));
            if (dist < minDist) {
                minDist = dist;
                end = i;
            }
        }

        if (start == end) {
            start = 99999;
            end = 99999;
            emit Backend::instance()->timedMessage(3000, tr("Line Error"), tr("Start Point = End Point"));
            return;
        }

        set_showb(true);
        set_sliceCount(2);
        isA = true;
    }

    updateABPoints();
}

void CTrack::updateABPoints() {
    CBoundary *bnd = CBoundary::instance();
    if (!bnd) return;

    QMatrix4x4 modelview, projection;
    QVector3D p, s;

    setup_matrices(modelview, projection);

    int width = viewportWidth();
    int height = viewportHeight();

    if (start != 99999) {
        p = QVector3D(bnd->bndList[bndSelect].fenceLine[start].easting, bnd->bndList[bndSelect].fenceLine[start].northing, 0);
        s = p.project(modelview, projection, QRect(0, 0, width, height));
        set_apoint(QPoint(s.x(), height - s.y()));
        set_showa(true);
    }

    if (end != 99999) {
        p = QVector3D(bnd->bndList[bndSelect].fenceLine[end].easting, bnd->bndList[bndSelect].fenceLine[end].northing, 0);
        s = p.project(modelview, projection, QRect(0, 0, width, height));
        set_bpoint(QPoint(s.x(), height - s.y()));
        set_showb(true);
    }
}

void CTrack::updateCurrentTrackLine(int index) {
    if (index < 0 || index >= gArr.count()) {
        // Nothing selected: the previous line must go, or it stays on screen.
        set_currentTrackLine(QVariantList());
        set_refLine(QVariantList());
        set_isTrackVisible(false);
        set_showa(false);
        set_showb(false);
        return;
    }

    QMatrix4x4 modelview, projection;
    QVector3D p, s;

    setup_matrices(modelview, projection);

    int width = viewportWidth();
    int height = viewportHeight();

    // Before the drawer's renderer reports its size, projecting into a 0x0
    // viewport yields garbage points.  The size change triggers updateLines()
    // again, so nothing is lost by waiting.
    if (width <= 0 || height <= 0) return;

    QVariantList trackLine;
    QVariantList refLine;
    CTrk &t = gArr[index];

    // Keep the drawer's eye toggle in step with the track it now shows;
    // invalidateDrawer()/close() leave it off, and without this the line of
    // the freshly opened field would stay hidden until the button was pressed.
    set_isTrackVisible(t.isVisible);

    if (t.curvePts.count() > 0) {
        for (const Vec3 &pt : std::as_const(t.curvePts)) {
            p = QVector3D(pt.easting, pt.northing, 0);
            s = p.project(modelview, projection, QRect(0, 0, width, height));
            trackLine.append(QPoint(s.x(), height - s.y()));
        }
        p = QVector3D(t.ptA.easting, t.ptA.northing, 0);
        s = p.project(modelview, projection, QRect(0, 0, width, height));
        QPoint ptA = QPoint(s.x(), height - s.y());
        set_apoint(ptA);
        set_showa(true);

        p = QVector3D(t.ptB.easting, t.ptB.northing, 0);
        s = p.project(modelview, projection, QRect(0, 0, width, height));
        QPoint ptB = QPoint(s.x(), height - s.y());
        set_bpoint(ptB);
        set_showb(true);

        set_refLine(QVariantList());
    } else {
        p = QVector3D(t.ptA.easting, t.ptA.northing, 0);
        s = p.project(modelview, projection, QRect(0, 0, width, height));
        QPoint ptA = QPoint(s.x(), height - s.y());
        trackLine.append(ptA);

        p = QVector3D(t.ptB.easting, t.ptB.northing, 0);
        s = p.project(modelview, projection, QRect(0, 0, width, height));
        QPoint ptB = QPoint(s.x(), height - s.y());
        trackLine.append(ptB);

        set_apoint(ptA);
        set_bpoint(ptB);
        set_showa(true);
        set_showb(true);

        if (t.mode == TrackMode::AB) {
            double abLength = SettingsManager::instance()->ab_lineLength();

            double easting1 = t.ptA.easting - (sin(t.heading) * abLength);
            double northing1 = t.ptA.northing - (cos(t.heading) * abLength);
            p = QVector3D(easting1, northing1, 0);
            s = p.project(modelview, projection, QRect(0, 0, width, height));
            refLine.append(QPoint(s.x(), height - s.y()));

            double easting2 = t.ptB.easting + (sin(t.heading) * abLength);
            double northing2 = t.ptB.northing + (cos(t.heading) * abLength);
            p = QVector3D(easting2, northing2, 0);
            s = p.project(modelview, projection, QRect(0, 0, width, height));
            refLine.append(QPoint(s.x(), height - s.y()));
        } else {
            set_refLine(QVariantList());
        }
    }

    set_currentTrackLine(trackLine);
    if (!refLine.isEmpty()) {
        set_refLine(refLine);
    }
}

void CTrack::cycleForward() {
    int count = gArr.count();
    int currentIdx = idx();

    if (count > 0) {
        currentIdx++;
        if (currentIdx >= count) {
            currentIdx = 0;
        }
    } else {
        currentIdx = -1;
    }

    setIdx(currentIdx);
    set_currentTrackIndex(currentIdx);

    if (currentIdx >= 0 && currentIdx < count) {
        set_isTrackVisible(gArr[currentIdx].isVisible);
        updateCurrentTrackLine(currentIdx);
    } else {
        set_isTrackVisible(false);
        set_currentTrackLine(QVariantList());
        set_refLine(QVariantList());
        set_showa(false);
        set_showb(false);
    }

    updateLines();
}

void CTrack::cycleBackward() {
    int count = gArr.count();
    int currentIdx = idx();

    if (count > 0) {
        currentIdx--;
        if (currentIdx < 0) {
            currentIdx = count - 1;
        }
    } else {
        currentIdx = -1;
    }

    setIdx(currentIdx);
    set_currentTrackIndex(currentIdx);

    if (currentIdx >= 0 && currentIdx < count) {
        set_isTrackVisible(gArr[currentIdx].isVisible);
        updateCurrentTrackLine(currentIdx);
    } else {
        set_isTrackVisible(false);
        set_currentTrackLine(QVariantList());
        set_refLine(QVariantList());
        set_showa(false);
        set_showb(false);
    }

    updateLines();
}

void CTrack::deleteTrack() {
    int currentIdx = idx();
    int count = gArr.count();

    if (currentIdx < 0 || currentIdx >= count) return;

    gArr.removeAt(currentIdx);

    if (gArr.count() > 0) {
        setIdx(0);
    } else {
        setIdx(-1);
    }

    reloadModel();
    set_currentTrackIndex(idx());
    set_trackCount(gArr.count());

    if (gArr.count() > 0) {
        updateCurrentTrackLine(0);
    } else {
        set_currentTrackLine(QVariantList());
        set_refLine(QVariantList());
        set_isTrackVisible(false);
        set_showa(false);
        set_showb(false);
    }

    emit saveTracks();
}

void CTrack::cancelTouch() {
    start = 99999;
    end = 99999;
    isA = true;

    set_showa(false);
    set_showb(false);
    set_sliceCount(0);
}

void CTrack::createABLine() {
    CBoundary *bnd = CBoundary::instance();
    if (!bnd || start == 99999 || end == 99999) return;

    int s = start;
    int e = end;

    if ((abs(s - e)) > (bnd->bndList[bndSelect].fenceLine.count() * 0.5)) {
        if (s < e) {
            int tmp = s;
            s = e;
            e = tmp;
        }
    } else {
        if (s > e) {
            int tmp = s;
            s = e;
            e = tmp;
        }
    }

    Vec3 ptA(bnd->bndList[bndSelect].fenceLine[s]);
    Vec3 ptB(bnd->bndList[bndSelect].fenceLine[e]);

    double abHead = atan2(
        bnd->bndList[bndSelect].fenceLine[e].easting - bnd->bndList[bndSelect].fenceLine[s].easting,
        bnd->bndList[bndSelect].fenceLine[e].northing - bnd->bndList[bndSelect].fenceLine[s].northing);
    if (abHead < 0) abHead += glm::twoPI;

    CTrk newTrack;
    newTrack.mode = (int)TrackMode::AB;
    newTrack.heading = abHead;
    newTrack.ptA = Vec2(ptA.easting, ptA.northing);
    newTrack.ptB = Vec2(ptB.easting, ptB.northing);
    newTrack.isVisible = true;
    newTrack.nudgeDistance = 0;

    QString name = trackName();
    if (name.isEmpty()) {
        double headingDeg = glm::toDegrees(newTrack.heading);
        name = QString("AB %1\u00B0").arg(headingDeg, 0, 'f', 1);
    }
    newTrack.name = name;

    gArr.append(newTrack);
    setIdx(gArr.count() - 1);

    start = 99999;
    end = 99999;

    set_showa(false);
    set_showb(false);
    set_sliceCount(0);
    set_trackCount(gArr.count());
    set_currentTrackIndex(idx());
    set_trackName("");
    set_isTrackVisible(true);

    reloadModel();
    updateCurrentTrackLine(idx());
    emit saveTracks();
}

void CTrack::createCurve() {
    CBoundary *bnd = CBoundary::instance();
    if (!bnd || start == 99999 || end == 99999) return;

    int s = start;
    int e = end;
    bool isLoop = false;
    int limit = e;

    if ((abs(s - e)) > (bnd->bndList[bndSelect].fenceLine.count() * 0.5)) {
        if (s < e) {
            int tmp = s;
            s = e;
            e = tmp;
        }
        isLoop = true;
        if (s < e) {
            limit = e;
            e = 0;
        } else {
            limit = e;
            e = bnd->bndList[bndSelect].fenceLine.count();
        }
    } else {
        if (s > e) {
            int tmp = s;
            s = e;
            e = tmp;
        }
    }

    CTrk newTrack;
    newTrack.mode = (int)TrackMode::Curve;
    newTrack.isVisible = true;
    newTrack.nudgeDistance = 0;

    double x = 0, y = 0;

    if (s < e) {
        for (int i = s; i <= e; i++) {
            Vec3 pt = bnd->bndList[bndSelect].fenceLine[i];
            newTrack.curvePts.append(pt);

            x += cos(pt.heading);
            y += sin(pt.heading);

            if (isLoop && i == bnd->bndList[bndSelect].fenceLine.count() - 1) {
                i = -1;
                isLoop = false;
                e = limit;
            }
        }
    } else {
        for (int i = s; i >= e; i--) {
            Vec3 pt = bnd->bndList[bndSelect].fenceLine[i];
            newTrack.curvePts.append(pt);

            x += cos(pt.heading);
            y += sin(pt.heading);

            if (isLoop && i == 0) {
                i = bnd->bndList[bndSelect].fenceLine.count() - 1;
                isLoop = false;
                e = limit;
            }
        }
    }

    MakePointMinimumSpacing(newTrack.curvePts, 1.6);
    CalculateHeadings(newTrack.curvePts);

    x /= newTrack.curvePts.count();
    y /= newTrack.curvePts.count();
    newTrack.heading = atan2(y, x);
    if (newTrack.heading < 0) newTrack.heading += glm::twoPI;

    newTrack.ptA = Vec2(newTrack.curvePts[0].easting, newTrack.curvePts[0].northing);
    newTrack.ptB = Vec2(newTrack.curvePts.last().easting, newTrack.curvePts.last().northing);

    int cnt = newTrack.curvePts.count();
    if (cnt > 3) {
        AddFirstLastPoints(newTrack.curvePts);
        CalculateHeadings(newTrack.curvePts);
    }

    QString name = trackName();
    if (name.isEmpty()) {
        name = QString("Cu %1\u00B0").arg(glm::toDegrees(newTrack.heading), 0, 'g', 1);
    }
    newTrack.name = name;

    gArr.append(newTrack);
    setIdx(gArr.count() - 1);

    start = 99999;
    end = 99999;

    set_showa(false);
    set_showb(false);
    set_sliceCount(0);
    set_trackCount(gArr.count());
    set_currentTrackIndex(idx());
    set_trackName("");
    set_isTrackVisible(true);

    reloadModel();
    updateCurrentTrackLine(idx());
    emit saveTracks();
}

void CTrack::cancelTrackCreation() {
    cancelTouch();
}

void CTrack::saveExit() {
    emit saveTracks();

    if (gArr.count() > 0) {
        setIdx(0);
    } else {
        setIdx(-1);
    }
}

void CTrack::alength() {
    int index = idx();
    if (index < 0 || index >= gArr.count()) return;

    CTrk &t = gArr[index];
    if (t.curvePts.count() < 2) return;

    Vec3 startPt = t.curvePts[0];
    for (int i = 1; i < 50; i++) {
        Vec3 pt = startPt;
        pt.easting -= (sin(pt.heading) * i);
        pt.northing -= (cos(pt.heading) * i);
        t.curvePts.insert(0, pt);
    }
    reloadModel();
    updateCurrentTrackLine(index);
    emit saveTracks();
}

void CTrack::blength() {
    int index = idx();
    if (index < 0 || index >= gArr.count()) return;

    CTrk &t = gArr[index];
    if (t.curvePts.count() < 2) return;

    int ptCnt = t.curvePts.count() - 1;
    for (int i = 1; i < 50; i++) {
        Vec3 pt(t.curvePts[ptCnt]);
        pt.easting += (sin(pt.heading) * i);
        pt.northing += (cos(pt.heading) * i);
        t.curvePts.append(pt);
    }
    reloadModel();
    updateCurrentTrackLine(index);
    emit saveTracks();
}

void CTrack::createBoundaryCurve() {
    CBoundary *bnd = CBoundary::instance();
    if (!bnd) return;

    for (int q = 0; q < bnd->bndList.count(); q++) {
        QVector<Vec3> desList;

        for (int i = 0; i < bnd->bndList[bndSelect].fenceLine.count(); i++) {
            Vec3 pt = bnd->bndList[bndSelect].fenceLine[i];
            desList.append(pt);
        }

        CTrk newTrack;
        newTrack.ptA = Vec2(desList[0].easting, desList[0].northing);
        newTrack.ptB = Vec2(desList.last().easting, desList.last().northing);

        Vec3 pt3 = desList[0];
        desList.append(pt3);

        int cnt = desList.count();
        if (cnt > 3) {
            pt3 = desList[0];
            desList.append(pt3);

            MakePointMinimumSpacing(desList, 1.6);
            CalculateHeadings(desList);

            newTrack.name = "Boundary Curve";
            if (q > 0) newTrack.name = QString("Inner Boundary Curve %1").arg(q);

            newTrack.heading = 0;
            newTrack.mode = (int)TrackMode::bndCurve;
            newTrack.isVisible = true;
            newTrack.nudgeDistance = 0;

            for (const Vec3 &item : desList) {
                newTrack.curvePts.append(item);
            }

            gArr.append(newTrack);
        }
    }

    start = 99999;
    end = 99999;

    set_showa(false);
    set_showb(false);
    set_sliceCount(0);
    set_trackCount(gArr.count());
    set_currentTrackIndex(idx());
    set_trackName("");
    set_isTrackVisible(true);

    reloadModel();
    updateCurrentTrackLine(idx());
    emit saveTracks();
}

void CTrack::ashrink() {
    int index = idx();
    if (index < 0 || index >= gArr.count()) return;

    CTrk &t = gArr[index];
    if (t.curvePts.count() > 8) {
        t.curvePts.remove(0, 5);
    }
    reloadModel();
    updateCurrentTrackLine(index);
    emit saveTracks();
}

void CTrack::bshrink() {
    int index = idx();
    if (index < 0 || index >= gArr.count()) return;

    CTrk &t = gArr[index];
    if (t.curvePts.count() > 8) {
        t.curvePts.remove(t.curvePts.count() - 5, 5);
    }
    reloadModel();
    updateCurrentTrackLine(index);
    emit saveTracks();
}

void CTrack::setTrackVisible(bool visible) {
    int index = idx();
    if (index < 0 || index >= gArr.count()) return;

    gArr[index].isVisible = visible;
    set_isTrackVisible(visible);
    reloadModel();
    updateCurrentTrackLine(index);
    updateLines();
    emit saveTracks();
}
