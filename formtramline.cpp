// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later

#include <QApplication>
#include <QWidget>
#include <utility>
#include "formtramline.h"
#include "qmlutil.h"
#include "cboundary.h"
#include "ctrack.h"
#include "ctram.h"
#include "cabline.h"
#include "cabcurve.h"
#include "glm.h"
#include <QMatrix4x4>
#include <QOpenGLFunctions>
#include "classes/settingsmanager.h"
#include "mainwindowstate.h"
#include "backend.h"
#include "traminterface.h"
#include "models/fencelinemodel.h"
#include "cvehicle.h"

FormTramLine::FormTramLine(QObject *parent)
    : QObject{parent}
{
    connect(TramInterface::instance(),&TramInterface::load,this,&FormTramLine::load_tramline);
    connect(TramInterface::instance(),&TramInterface::close,this,&FormTramLine::close);
    connect(TramInterface::instance(),&TramInterface::updateLines,this,&FormTramLine::update_lines);
    connect(TramInterface::instance(),&TramInterface::saveExit,this,&FormTramLine::save);

    connect(TramInterface::instance(),&TramInterface::buildTram,this,&FormTramLine::buildTram);
    connect(TramInterface::instance(),&TramInterface::buildTramBnd,this,&FormTramLine::buildTramBnd);
    connect(TramInterface::instance(),&TramInterface::setMode,this,&FormTramLine::setMode);
    connect(TramInterface::instance(),&TramInterface::setPasses,this,&FormTramLine::setPasses);
    connect(TramInterface::instance(),&TramInterface::setAlpha,this,&FormTramLine::setAlpha);
    connect(TramInterface::instance(),&TramInterface::swapAB,this,&FormTramLine::swapAB);
    connect(TramInterface::instance(),&TramInterface::deleteAllTrams,this,&FormTramLine::deleteAllTrams);

    connect(TramInterface::instance(),&TramInterface::mouseClicked,this,&FormTramLine::mouseClicked);
    connect(TramInterface::instance(),&TramInterface::mouseDragged,this,&FormTramLine::mouseDragged);

    connect(TramInterface::instance(),&TramInterface::cycleForward,this,&FormTramLine::cycleForward);
    connect(TramInterface::instance(),&TramInterface::cycleBackward,this,&FormTramLine::cycleBackward);
    connect(TramInterface::instance(),&TramInterface::addLines,this,&FormTramLine::addLines);
    connect(TramInterface::instance(),&TramInterface::cancelTouch,this,&FormTramLine::cancelTouch);

    connect(TramInterface::instance(),&TramInterface::designerLoad,this,&FormTramLine::designerLoad);
    connect(TramInterface::instance(),&TramInterface::designerClose,this,&FormTramLine::designerClose);
    connect(TramInterface::instance(),&TramInterface::designerSave,this,&FormTramLine::designerSave);
    connect(TramInterface::instance(),&TramInterface::designerSwapSide,this,&FormTramLine::designerSwapSide);
    connect(TramInterface::instance(),&TramInterface::designerSetPasses,this,&FormTramLine::designerSetPasses);
    connect(TramInterface::instance(),&TramInterface::designerSetStartPass,this,&FormTramLine::designerSetStartPass);
    connect(TramInterface::instance(),&TramInterface::designerSetMode,this,&FormTramLine::designerSetMode);

    // Trailing debounce for the expensive tram rebuild.  120 ms is long enough
    // that a spinner auto-repeat (which fires every ~50 ms) only produces one
    // rebuild after the user stops, and short enough to feel immediate.
    m_pendingBuild.setSingleShot(true);
    m_pendingBuild.setInterval(120);
    connect(&m_pendingBuild, &QTimer::timeout, this, [this] {
        m_buildPending = false;
        buildTram();
    });

    // same debounce for the designer preview (curve build is O(n^2) per pass)
    m_pendingPreview.setSingleShot(true);
    m_pendingPreview.setInterval(120);
    connect(&m_pendingPreview, &QTimer::timeout, this, [this] {
        designerBuild();
        designerPublish();
    });
}

void FormTramLine::schedulePreviewBuild()
{
    m_pendingPreview.start();
}

// Port of CTrackMethods.cs ReducePointsByAngle(List<vec2>)
static void ReducePointsByAngle(QVector<Vec2> &points, double angleDelta, double spread)
{
    if (points.count() < 6) return;

    const QVector<Vec2> smList = points;
    const int cont = smList.count();
    points.clear();

    double delta = 0;
    double dist = 0;
    Vec2 lastPt = smList[0];
    spread *= spread;
    spread *= 0.95;

    for (int i = 0; i < cont; i++)
    {
        if (i < 2 || i > cont - 3)
        {
            points.append(smList[i]);
            continue;
        }

        double heading = atan2(smList[i - 2].easting - smList[i - 1].easting, smList[i - 2].northing - smList[i - 1].northing);
        double heading2 = atan2(smList[i - 1].easting - smList[i].easting, smList[i - 1].northing - smList[i].northing);

        double check = heading - heading2;
        if (check > (glm::twoPI * 0.5) || check < -(glm::twoPI * 0.5))
        {
            if (check > 0) check -= glm::twoPI;
            else check += glm::twoPI;
        }

        delta += check;
        dist += (lastPt.easting - smList[i].easting) * (lastPt.easting - smList[i].easting)
              + (lastPt.northing - smList[i].northing) * (lastPt.northing - smList[i].northing);
        lastPt = smList[i];

        if (fabs(delta) > angleDelta || dist >= spread)
        {
            points.append(smList[i]);
            delta = 0;
            dist = 0;
        }
    }
}

void FormTramLine::scheduleTramBuild()
{
    m_buildPending = true;
    m_pendingBuild.start();   // restart: collapses a burst into one rebuild
}

void FormTramLine::flushPendingBuild()
{
    if (!m_buildPending)
        return;
    m_pendingBuild.stop();
    m_buildPending = false;
    buildTram();
}

QVector3D FormTramLine::mouseClickToField(int mouseX, int mouseY) {
    QMatrix4x4 modelview;
    QMatrix4x4 projection;

    int width = TramInterface::instance()->viewportWidth();
    int height = TramInterface::instance()->viewportHeight();

    projection.setToIdentity();
    projection.perspective(58, 1.0f, 1.0f, 20000);

    modelview.setToIdentity();
    modelview.translate(0, 0, -(double)Backend::instance()->m_currentField.maxDistance * (double)TramInterface::instance()->zoom());

    modelview.translate(-(double)Backend::instance()->m_currentField.centerX + (double)TramInterface::instance()->sX() * (double)Backend::instance()->m_currentField.maxDistance,
                        -(double)Backend::instance()->m_currentField.centerY + (double)TramInterface::instance()->sY() * (double)Backend::instance()->m_currentField.maxDistance,
                        0);

    float x, y;
    x = mouseX;
    y = height - mouseY;

    QVector3D worldpoint_near = QVector3D( { x, y, 0} ).unproject(modelview, projection, QRect(0,0,width, height));
    QVector3D worldpoint_far = QVector3D( { x, y, 1} ).unproject(modelview, projection, QRect(0,0,width, height));
    QVector3D direction = worldpoint_far - worldpoint_near;
    double lambda = -(worldpoint_near.z()) / direction.z();

    float mouseEasting = worldpoint_near.x() + lambda * direction.x();
    float mouseNorthing = worldpoint_near.y() + lambda * direction.y();

    return QVector3D( { (float)mouseEasting, (float)mouseNorthing, 0 } );
}

void FormTramLine::setup_matrices(QMatrix4x4 &modelview, QMatrix4x4 &projection) {
    projection.setToIdentity();
    projection.perspective(58, 1.0f, 1.0f, 20000);

    modelview.setToIdentity();
    modelview.translate(0, 0, -(double)Backend::instance()->m_currentField.maxDistance * (double)TramInterface::instance()->zoom());

    modelview.translate(-(double)Backend::instance()->m_currentField.centerX + (double)TramInterface::instance()->sX() * (double)Backend::instance()->m_currentField.maxDistance,
                        -(double)Backend::instance()->m_currentField.centerY + (double)TramInterface::instance()->sY() * (double)Backend::instance()->m_currentField.maxDistance,
                        0);
}

void FormTramLine::pushToSceneGraph()
{
    if (!tram) return;
    TramInterface::instance()->updateTramProperties(*tram);
}

void FormTramLine::load_tramline() {
    if (!bnd || !track || !tram) return;

    qDebug() << "load_tramline";

    isSaving = false;
    cutStep = 0;

    tram->loadSettings();
    tram->IsTramOuterOrInner();

    TramInterface::instance()->set_passes(SettingsManager::instance()->tram_passes());
    TramInterface::instance()->set_tramWidth(SettingsManager::instance()->tram_width());
    TramInterface::instance()->set_alpha(SettingsManager::instance()->tram_alpha());
    TramInterface::instance()->set_isOuter(tram->isOuter);
    TramInterface::instance()->set_halfWheelTrack(SettingsManager::instance()->vehicle_trackWidth() * 0.5);
    TramInterface::instance()->set_toolWidth(SettingsManager::instance()->vehicle_toolWidth());
    TramInterface::instance()->set_lineCount(track->gArr.count());
    TramInterface::instance()->set_currentLineIndex(track->idx() >= 0 ? track->idx() : 0);

    // Pick the generation mode from what is already on the field, following
    // FormTram.cs FormTram_Load().
    //
    // Two things make this more than a plain transcription:
    //  1) CABLine::BuildTram() starts the pass loop at cntr = 1 whenever a
    //     boundary exists and the mode is not "lines only", so with the
    //     default single pass the loop body never runs and tramList stays
    //     empty - you get the tram boundary rings and nothing in the middle.
    //  2) generateMode == 2 returns from BuildTram() before any line is
    //     generated.  Inferring 2 from "boundary rings but no lines" is
    //     self-reinforcing: the lines can never appear, so the next open
    //     infers 2 again.  Never infer 2 automatically - it stays reachable
    //     through the mode button.
    const int passes = SettingsManager::instance()->tram_passes();
    const bool haveLines = tram->tramList.count() > 0;
    const bool haveBnd  = tram->tramBndOuterArr.count() > 0;

    if (bnd->bndList.count() == 0)
    {
        // No boundary: only the AB/curve derived lines exist.
        tram->generateMode = 1;
    }
    else if (haveLines && haveBnd)
    {
        tram->generateMode = 0;
    }
    else if (passes < 2)
    {
        // A single pass cannot produce both the boundary tram and an interior
        // line, so prefer the lines themselves.
        tram->generateMode = 1;
    }
    else
    {
        tram->generateMode = 0;
    }

    TramInterface::instance()->set_generateMode(tram->generateMode);
    TramInterface::instance()->set_displayMode(tram->displayMode);

    update_lines();
    update_vehicle_position();

    // FormTram.cs: trams only exist if we already built them, otherwise build
    // straight away so the field view has something to draw.
    if (tram->tramList.count() > 0 || tram->tramBndOuterArr.count() > 0)
    {
        pushToSceneGraph();
    }
    else
    {
        buildTram();
    }
}

void FormTramLine::update_lines() {
    if (!bnd) return;

    QVector<FenceLineModel::FenceLine> boundaries;
    QMatrix4x4 modelview;
    QMatrix4x4 projection;

    setup_matrices(modelview, projection);

    int width = TramInterface::instance()->viewportWidth();
    int height = TramInterface::instance()->viewportHeight();

    for (int j = 0; j < bnd->bndList.count(); j++)
    {
        FenceLineModel::FenceLine line;
        line.index = j;

        if (j == bndSelect)
            line.color = QColor::fromRgbF(0.75f, 0.75f, 0.750f);
        else
            line.color = QColor::fromRgbF(0.0f, 0.25f, 0.10f);

        line.width = 4;

        QVariantList linepoints;
        for (int i = 0; i < bnd->bndList[j].fenceLine.count(); i++)
        {
            QVector3D p(bnd->bndList[j].fenceLine[i].easting,
                        bnd->bndList[j].fenceLine[i].northing,
                        0);
            QVector3D s = p.project(modelview, projection, QRect(0,0,width,height));
            linepoints.append(QPoint(s.x(), height - s.y()));
        }
        line.points = linepoints;

        boundaries.append(line);
    }

    TramInterface::instance()->boundaryLineModel()->setFenceLines(boundaries);

    update_tramlines();
}

void FormTramLine::update_tramlines() {
    if (!tram) return;

    QMatrix4x4 modelview;
    QMatrix4x4 projection;

    setup_matrices(modelview, projection);

    int width = TramInterface::instance()->viewportWidth();
    int height = TramInterface::instance()->viewportHeight();

    QVector<FenceLineModel::FenceLine> tramLines;
    const double alpha = SettingsManager::instance()->tram_alpha();

    // boundary tram loops (gold)
    int lineIndex = 0;

    if (tram->tramBndOuterArr.count() > 0)
    {
        FenceLineModel::FenceLine outer;
        outer.index = lineIndex++;
        outer.color = QColor::fromRgbF(0.937f, 0.710f, 0.180f, alpha);
        outer.width = 6;
        QVariantList pts;
        for (const Vec2 &pt : std::as_const(tram->tramBndOuterArr))
        {
            QVector3D p(pt.easting, pt.northing, 0);
            QVector3D s = p.project(modelview, projection, QRect(0,0,width,height));
            pts.append(QPoint(s.x(), height - s.y()));
        }
        outer.points = pts;
        tramLines.append(outer);
    }

    if (tram->tramBndInnerArr.count() > 0)
    {
        FenceLineModel::FenceLine inner;
        inner.index = lineIndex++;
        inner.color = QColor::fromRgbF(0.937f, 0.710f, 0.180f, alpha);
        inner.width = 6;
        QVariantList pts;
        for (const Vec2 &pt : std::as_const(tram->tramBndInnerArr))
        {
            QVector3D p(pt.easting, pt.northing, 0);
            QVector3D s = p.project(modelview, projection, QRect(0,0,width,height));
            pts.append(QPoint(s.x(), height - s.y()));
        }
        inner.points = pts;
        tramLines.append(inner);
    }

    // tram lines (pink)
    for (const auto &line : std::as_const(tram->tramList))
    {
        if (!line || line->count() < 2) continue;

        FenceLineModel::FenceLine tl;
        tl.index = lineIndex++;
        tl.color = QColor::fromRgbF(0.930f, 0.720f, 0.735f, alpha);
        tl.width = 4;
        QVariantList pts;
        for (const Vec2 &pt : *line)
        {
            QVector3D p(pt.easting, pt.northing, 0);
            QVector3D s = p.project(modelview, projection, QRect(0,0,width,height));
            pts.append(QPoint(s.x(), height - s.y()));
        }
        tl.points = pts;
        tramLines.append(tl);
    }

    TramInterface::instance()->tramLineModel()->setFenceLines(tramLines);

    populateGuidanceModel();
    populatePreviewModel();
}

void FormTramLine::update_vehicle_position() {
    QMatrix4x4 modelview;
    QMatrix4x4 projection;

    setup_matrices(modelview, projection);

    int width = TramInterface::instance()->viewportWidth();
    int height = TramInterface::instance()->viewportHeight();

    if (width == 0) return;

    QVector3D p(CVehicle::instance()->pivotAxlePos.easting,
                CVehicle::instance()->pivotAxlePos.northing,
                0);
    QVector3D s = p.project(modelview, projection, QRect(0,0,width,height));

    TramInterface::instance()->set_vehiclePoint(QPoint(s.x(), height - s.y()));
}

void FormTramLine::close() {
    if (!tram) return;
    cutStep = 0;

    // Drop any pending rebuild: it must not run after the geometry below was
    // cleared, otherwise the discarded trams would silently come back.
    m_pendingBuild.stop();
    m_buildPending = false;

    // FormTram.cs FormTram_FormClosing(): closing without saving discards
    // whatever was generated in this session and switches the 3D tram display
    // off again.  When the user saved, the data must survive the close.
    if (!isSaving) {
        tram->tramList.clear();
        tram->tramBndOuterArr.clear();
        tram->tramBndInnerArr.clear();
        tram->tramArr->clear();
        tram->displayMode = 0;

        TramInterface::instance()->set_displayMode(0);
    }

    update_tramlines();
    pushToSceneGraph();
}

void FormTramLine::save() {
    isSaving = true;

    // A rebuild may still be pending (user hit Save right after changing
    // passes/mode).  Run it now so the saved geometry and the 3D view match the
    // settings that are actually stored.
    flushPendingBuild();

    // FormTram.cs: the tram display button is re-evaluated after saving, so
    // the field view keeps showing the trams that were just written out.
    // FormTram.cs closes with FixTramModeButton(): All / Lines / Outer
    if (tram)
        tram->FixDisplayMode();

    TramInterface::instance()->set_displayMode(tram ? tram->displayMode : 0);
    pushToSceneGraph();

    emit saveTram();
}

void FormTramLine::buildTram() {
    if (!track || !bnd || !tram) {
        qWarning() << "buildTram: null pointer bnd/track/tram"
                 << static_cast<void *>(bnd) << static_cast<void *>(track) << static_cast<void *>(tram);
        return;
    }

    if (track->idx() < 0 || track->idx() >= track->gArr.count())
    {
        qWarning() << "buildTram: no current track, idx" << track->idx()
                 << "gArr" << track->gArr.count();
        return;
    }

    const CTrk &current = track->gArr[track->idx()];

    if (current.mode == TrackMode::AB)
    {
        track->ABLine.BuildTram(current, *bnd, *tram);
    }
    else if (current.mode == TrackMode::Curve)
    {
        track->curve.BuildTram(*bnd, *tram, current);
    }
    else
    {
        qWarning() << "FormTramLine::buildTram: unknown track mode" << (int)current.mode;
    }

    tram->displayMode = 1;
    TramInterface::instance()->set_displayMode(1);
    update_tramlines();
    pushToSceneGraph();
}

void FormTramLine::buildTramBnd() {
    if (!bnd || !tram) return;

    tram->BuildTramBnd(*bnd);
    tram->displayMode = 1;
    TramInterface::instance()->set_displayMode(1);
    update_tramlines();
    pushToSceneGraph();
}

void FormTramLine::setMode(int mode) {
    if (!tram) return;

    tram->generateMode = mode;
    TramInterface::instance()->set_generateMode(mode);

    // Deferred: a burst of mode toggles now costs one rebuild, not one per
    // toggle.  buildTram() always reads the current generateMode, so the
    // single rebuild that does run reflects the last mode set.
    scheduleTramBuild();
}

void FormTramLine::setPasses(int passes) {
    if (passes < 1) passes = 1;

    bool changed = (passes != SettingsManager::instance()->tram_passes());

    SettingsManager::instance()->setTram_passes(passes);
    if (tram) tram->loadSettings();
    TramInterface::instance()->set_passes(passes);

    // Deferred so that holding the spinner (Qt auto-repeat fires every ~50 ms)
    // collapses into one rebuild instead of hundreds of full regenerations.
    if (changed) scheduleTramBuild();
}

void FormTramLine::setAlpha(double alpha) {
    if (alpha < 0.1) alpha = 0.1;
    if (alpha > 1.0) alpha = 1.0;
    SettingsManager::instance()->setTram_alpha(alpha);
    TramInterface::instance()->set_alpha(alpha);
    update_tramlines();
    pushToSceneGraph();
}

void FormTramLine::swapAB() {
    if (!track || !tram) return;

    if (track->idx() < 0 || track->idx() >= track->gArr.count())
    {
        return;
    }

    track->swapAB(track->idx());
    buildTram();
}

// ===========================================================================
// Advanced designer - port of FormTramLine.cs
//
// The simple editor (TramLinesEditor.qml) uses load_tramline/close/save/
// setMode/setPasses/swapAB above.  Everything below is only reached from
// TramLineDesigner.qml.
// ===========================================================================

void FormTramLine::designerLoad() {
    if (!bnd || !track || !tram) return;

    isSaving = false;
    cutStep = 0;
    cutPtA = cutPtB = Vec2(9999999.0, 9999999.0);
    TramInterface::instance()->set_cutStep(0);

    tram->loadSettings();

    TramInterface::instance()->set_tramWidth(tram->tramWidth);
    TramInterface::instance()->set_halfWheelTrack(tram->halfWheelTrack);
    TramInterface::instance()->set_toolWidth(SettingsManager::instance()->vehicle_toolWidth());
    TramInterface::instance()->set_alpha(SettingsManager::instance()->tram_alpha());

    // snapshot so that cancel can put the field back as it was
    dSavedTramList.clear();
    for (const auto &line : std::as_const(tram->tramList))
        if (line) dSavedTramList.append(*line);
    dSavedBndOuter = tram->tramBndOuterArr;
    dSavedBndInner = tram->tramBndInnerArr;
    dSavedDisplayMode = tram->displayMode;

    // LoadAndFixLines(): only visible AB lines and curves
    dTemp.clear();
    dTramList.clear();
    for (const CTrk &item : std::as_const(track->gArr))
    {
        if ((item.mode == TrackMode::AB || item.mode == TrackMode::Curve) && item.isVisible)
        {
            //default side assuming built in AB Draw - isVisible is used for side to draw
            CTrk copy(item);
            copy.isVisible = (item.mode != TrackMode::AB);
            dTemp.append(copy);
        }
    }

    // existing boundary tram -> All, otherwise start with Lines like the
    // unchecked cboxIsOuter of FormTramLine.cs
    tram->generateMode = (bnd->bndList.count() > 0 && tram->tramBndOuterArr.count() > 0) ? 0 : 1;
    TramInterface::instance()->set_generateMode(tram->generateMode);
    designerResetStartNum();

    if (dTemp.isEmpty())
    {
        dIndx = -1;
        emit Backend::instance()->timedMessage(3000, tr("Tram Lines"), tr("No Guidance Lines"));
        designerPublish();
        return;
    }

    // pick the side of each line that actually has room for trams
    for (dIndx = 0; dIndx < dTemp.count(); dIndx++)
    {
        designerBuild();
        if (dTramList.isEmpty() || dTramList[0].isEmpty())
            dTemp[dIndx].isVisible = !dTemp[dIndx].isVisible;
        dTramList.clear();
    }

    dIndx = 0;
    designerBuild();
    designerPublish();
}

void FormTramLine::designerClose() {
    if (!tram) return;

    m_pendingPreview.stop();
    cutStep = 0;
    TramInterface::instance()->set_cutStep(0);

    if (!isSaving)
    {
        // cancel: drop everything done in this session
        tram->tramList.clear();
        for (const auto &line : std::as_const(dSavedTramList))
            tram->tramList.append(QSharedPointer<QVector<Vec2>>::create(line));
        tram->tramBndOuterArr = dSavedBndOuter;
        tram->tramBndInnerArr = dSavedBndInner;
        tram->displayMode = dSavedDisplayMode;
        TramInterface::instance()->set_displayMode(tram->displayMode);
    }

    dTemp.clear();
    dTramList.clear();
    dSavedTramList.clear();
    dIndx = -1;

    update_tramlines();
    pushToSceneGraph();
}

void FormTramLine::designerSave() {
    if (!tram) return;

    isSaving = true;

    for (auto &line : tram->tramList)
        if (line) ReducePointsByAngle(*line, 0.01, 200);

    tram->FixDisplayMode();
    TramInterface::instance()->set_displayMode(tram->displayMode);
    pushToSceneGraph();

    emit saveTram();
}

void FormTramLine::designerResetStartNum() {
    // the first pass is taken by the boundary tram in All mode
    dStartPass = (tram && tram->generateMode != 1) ? 1 : 0;
    if (tram && tram->tramBndOuterArr.count() > 0) dStartPass = 1;
    dPasses = 2;
}

void FormTramLine::designerBuild() {
    dTramList.clear();
    if (dIndx < 0 || dIndx >= dTemp.count()) return;
    if (tram->generateMode == 2) return;   // boundary tram only

    if (dTemp[dIndx].mode == TrackMode::Curve)
        designerBuildCurve();
    else if (dTemp[dIndx].mode == TrackMode::AB)
        designerBuildAB();
}

void FormTramLine::designerBuildCurve() {
    const CTrk &trk = dTemp[dIndx];
    const int refCount = trk.curvePts.count();
    if (refCount < 2) return;

    const bool isBndExist = bnd->bndList.count() > 0;
    const glm::PolygonBounds fenceBounds =
        isBndExist ? glm::PolygonBoundsOf(bnd->bndList[0].fenceLineEar) : glm::PolygonBounds();

    //draw on correct side
    const double sideHeading = trk.isVisible ? (glm::twoPI * 0.5) : 0;

    // inner wheel of every pass first, then the outer wheel (same order as original)
    for (int wheel = 0; wheel < 2; wheel++)
    {
        for (int i = dStartPass; i < dPasses + dStartPass; i++)
        {
            QVector<Vec2> arr;
            arr.reserve(128);

            double widd = (tram->tramWidth * 0.5) + (wheel == 0 ? -tram->halfWheelTrack : tram->halfWheelTrack);
            widd += tram->tramWidth * i;
            const double distSqAway = widd * widd * 0.999999;

            for (int j = 0; j < refCount; j++)
            {
                Vec2 point(sin(glm::PIBy2 + trk.curvePts[j].heading + sideHeading) * widd + trk.curvePts[j].easting,
                           cos(glm::PIBy2 + trk.curvePts[j].heading + sideHeading) * widd + trk.curvePts[j].northing);

                //distance check to be not too close to ref line
                bool add = true;
                for (int t = 0; t < refCount; t++)
                {
                    double dist = (point.easting - trk.curvePts[t].easting) * (point.easting - trk.curvePts[t].easting)
                                + (point.northing - trk.curvePts[t].northing) * (point.northing - trk.curvePts[t].northing);
                    if (dist < distSqAway)
                    {
                        add = false;
                        break;
                    }
                }
                if (!add) continue;

                //a new point only every 1.2 meters
                double dist = arr.count() > 0
                    ? (point.easting - arr.last().easting) * (point.easting - arr.last().easting)
                      + (point.northing - arr.last().northing) * (point.northing - arr.last().northing)
                    : 3.0;
                if (dist > 1.2)
                {
                    //if inside the boundary, add
                    if (!isBndExist || glm::IsPointInPolygon(bnd->bndList[0].fenceLineEar, fenceBounds, point))
                        arr.append(point);
                }
            }
            dTramList.append(arr);
        }
    }
}

void FormTramLine::designerBuildAB() {
    CTrk &trk = dTemp[dIndx];
    const double maxFieldDistance = Backend::instance()->m_currentField.maxDistance;

    double abHeading = trk.heading;
    double hsin = sin(abHeading);
    double hcos = cos(abHeading);

    trk.endPtA.easting = trk.ptA.easting - (hsin * maxFieldDistance);
    trk.endPtA.northing = trk.ptA.northing - (hcos * maxFieldDistance);
    trk.endPtB.easting = trk.ptB.easting + (hsin * maxFieldDistance);
    trk.endPtB.northing = trk.ptB.northing + (hcos * maxFieldDistance);

    //divide up the AB line into segments
    QVector<Vec2> tramRef;
    double len = glm::Distance(trk.endPtA, trk.endPtB);
    for (int i = 0; i < (int)len; i += 2)
        tramRef.append(Vec2(hsin * i + trk.endPtA.easting, hcos * i + trk.endPtA.northing));

    double headingCalc = abHeading + glm::PIBy2;
    if (headingCalc < 0) headingCalc += glm::twoPI;
    if (headingCalc > glm::twoPI) headingCalc -= glm::twoPI;
    if (trk.isVisible) headingCalc += (glm::twoPI * 0.5);
    if (headingCalc > glm::twoPI) headingCalc -= glm::twoPI;

    hsin = sin(headingCalc);
    hcos = cos(headingCalc);

    const bool isBndExist = bnd->bndList.count() > 0;
    const glm::PolygonBounds fenceBounds =
        isBndExist ? glm::PolygonBoundsOf(bnd->bndList[0].fenceLineEar) : glm::PolygonBounds();

    for (int wheel = 0; wheel < 2; wheel++)
    {
        for (int i = dStartPass; i < dPasses + dStartPass; i++)
        {
            QVector<Vec2> arr;
            arr.reserve(128);

            double widd = (tram->tramWidth * 0.5) + (wheel == 0 ? -tram->halfWheelTrack : tram->halfWheelTrack);
            widd += tram->tramWidth * i;

            for (const Vec2 &ref : std::as_const(tramRef))
            {
                Vec2 P1(hsin * widd + ref.easting, hcos * widd + ref.northing);
                if (!isBndExist || glm::IsPointInPolygon(bnd->bndList[0].fenceLineEar, fenceBounds, P1))
                    arr.append(P1);
            }
            dTramList.append(arr);
        }
    }
}

void FormTramLine::designerPublish() {
    TramInterface *ti = TramInterface::instance();
    ti->set_lineCount(dTemp.count());
    ti->set_currentLineIndex(dIndx < 0 ? 0 : dIndx);
    ti->set_currentLineName(dIndx >= 0 && dIndx < dTemp.count() ? dTemp[dIndx].name : QString());
    ti->set_designerPasses(dPasses);
    ti->set_designerStartPass(dStartPass);

    update_tramlines();
}

void FormTramLine::populateGuidanceModel() {
    QVector<FenceLineModel::FenceLine> lines;

    if (!dTemp.isEmpty())
    {
        QMatrix4x4 modelview, projection;
        setup_matrices(modelview, projection);
        const int width = TramInterface::instance()->viewportWidth();
        const int height = TramInterface::instance()->viewportHeight();
        const double abLength = Backend::instance()->m_currentField.maxDistance;

        auto toScreen = [&](double e, double n) {
            QVector3D s = QVector3D(e, n, 0).project(modelview, projection, QRect(0, 0, width, height));
            return QPoint(s.x(), height - s.y());
        };

        for (int i = 0; i < dTemp.count(); i++)
        {
            const CTrk &trk = dTemp[i];
            FenceLineModel::FenceLine line;
            line.index = i;
            line.dashed = (i != dIndx);
            QVariantList pts;

            if (trk.mode == TrackMode::AB)
            {
                line.color = QColor::fromRgbF(1.0f, 0.20f, 0.20f);
                line.width = (i == dIndx) ? 6 : 3;
                pts.append(toScreen(trk.ptA.easting - sin(trk.heading) * abLength,
                                    trk.ptA.northing - cos(trk.heading) * abLength));
                pts.append(toScreen(trk.ptB.easting + sin(trk.heading) * abLength,
                                    trk.ptB.northing + cos(trk.heading) * abLength));
            }
            else
            {
                line.color = QColor::fromRgbF(0.30f, 0.97f, 0.30f);
                line.width = (i == dIndx) ? 6 : 3;
                for (const Vec3 &pt : trk.curvePts)
                    pts.append(toScreen(pt.easting, pt.northing));
            }

            if (pts.count() < 2) continue;
            line.points = pts;
            lines.append(line);
        }
    }

    TramInterface::instance()->guidanceLineModel()->setFenceLines(lines);
}

void FormTramLine::populatePreviewModel() {
    QVector<FenceLineModel::FenceLine> lines;

    if (!dTramList.isEmpty())
    {
        QMatrix4x4 modelview, projection;
        setup_matrices(modelview, projection);
        const int width = TramInterface::instance()->viewportWidth();
        const int height = TramInterface::instance()->viewportHeight();

        int index = 0;
        for (const QVector<Vec2> &arr : std::as_const(dTramList))
        {
            if (arr.count() < 2) continue;
            FenceLineModel::FenceLine line;
            line.index = index++;
            line.color = QColor::fromRgbF(0.97530f, 0.972f, 0.973530f);
            line.width = 2;
            QVariantList pts;
            for (const Vec2 &pt : arr)
            {
                QVector3D s = QVector3D(pt.easting, pt.northing, 0).project(modelview, projection, QRect(0, 0, width, height));
                pts.append(QPoint(s.x(), height - s.y()));
            }
            line.points = pts;
            lines.append(line);
        }
    }

    TramInterface::instance()->previewLineModel()->setFenceLines(lines);
}

void FormTramLine::deleteAllTrams() {
    if (!tram) return;

    dTramList.clear();
    tram->tramList.clear();
    tram->tramArr->clear();
    tram->tramBndOuterArr.clear();
    tram->tramBndInnerArr.clear();

    tram->generateMode = 1;
    TramInterface::instance()->set_generateMode(1);
    designerResetStartNum();
    designerBuild();
    designerPublish();
    pushToSceneGraph();
}

void FormTramLine::mouseClicked(int mouseX, int mouseY) {
    if (!tram) return;

    QVector3D field = mouseClickToField(mouseX, mouseY);
    Vec2 pt(field.x(), field.y());

    cutStep++;

    switch (cutStep)
    {
    case 1:
        cutPtA = pt;
        TramInterface::instance()->set_cutStep(cutStep);
        TramInterface::instance()->set_cutPtA(QPoint(mouseX, mouseY));
        break;

    case 2:
        cutPtB = pt;
        TramInterface::instance()->set_cutStep(cutStep);
        TramInterface::instance()->set_cutPtB(QPoint(mouseX, mouseY));
        break;

    default:
    {
        // third click picks the side to remove, from the preview trams
        Vec2 ptCut = pt;

        bool isLeft = (cutPtB.easting - cutPtA.easting) * (ptCut.northing - cutPtA.northing)
                    > (cutPtB.northing - cutPtA.northing) * (ptCut.easting - cutPtA.easting);

        for (QVector<Vec2> &tLine : dTramList)
        {
            bool isIntersect = false;
            for (int j = 0; j < tLine.count() - 1; j++)
            {
                double iEast, iNorth;
                if (glm::GetLineIntersection(
                        tLine[j].easting, tLine[j].northing,
                        tLine[j + 1].easting, tLine[j + 1].northing,
                        cutPtA.easting, cutPtA.northing,
                        cutPtB.easting, cutPtB.northing, iEast, iNorth))
                {
                    isIntersect = true;
                    break;
                }
            }

            if (!isIntersect) continue;

            for (int h = 0; h < tLine.count(); h++)
            {
                double side = (cutPtB.easting - cutPtA.easting) * (tLine[h].northing - cutPtA.northing)
                            - (cutPtB.northing - cutPtA.northing) * (tLine[h].easting - cutPtA.easting);
                if (isLeft ? side > 0 : side < 0)
                {
                    tLine.removeAt(h);
                    h--;
                }
            }
        }

        cutStep = 0;
        cutPtA = cutPtB = Vec2(9999999.0, 9999999.0);
        TramInterface::instance()->set_cutStep(0);
        TramInterface::instance()->set_cutPtA(QPoint(9999999, 9999999));
        TramInterface::instance()->set_cutPtB(QPoint(9999999, 9999999));
        break;
    }
    }

    populatePreviewModel();
}

void FormTramLine::mouseDragged(int fromX, int fromY, int mouseX, int mouseY) {
    Q_UNUSED(fromX)
    Q_UNUSED(fromY)
    Q_UNUSED(mouseX)
    Q_UNUSED(mouseY)
}

void FormTramLine::cycleForward() {
    if (dTemp.isEmpty()) return;

    dIndx++;
    if (dIndx >= dTemp.count()) dIndx = 0;

    designerResetStartNum();
    designerBuild();
    designerPublish();
}

void FormTramLine::cycleBackward() {
    if (dTemp.isEmpty()) return;

    dIndx--;
    if (dIndx < 0) dIndx = dTemp.count() - 1;

    designerResetStartNum();
    designerBuild();
    designerPublish();
}

void FormTramLine::addLines() {
    if (!tram) return;

    // move the preview trams into the field trams
    for (const QVector<Vec2> &arr : std::as_const(dTramList))
    {
        if (arr.count() < 2) continue;
        tram->tramList.append(QSharedPointer<QVector<Vec2>>::create(arr));
    }
    dTramList.clear();

    if (tram->tramList.count() > 0)
    {
        tram->displayMode = 1;
        TramInterface::instance()->set_displayMode(1);
    }

    update_tramlines();
    pushToSceneGraph();
}

void FormTramLine::cancelTouch() {
    cutStep = 0;
    cutPtA = cutPtB = Vec2(9999999.0, 9999999.0);

    TramInterface::instance()->set_cutStep(0);
    TramInterface::instance()->set_cutPtA(QPoint(9999999, 9999999));
    TramInterface::instance()->set_cutPtB(QPoint(9999999, 9999999));
}

void FormTramLine::designerSwapSide() {
    if (dIndx < 0 || dIndx >= dTemp.count()) return;

    dTemp[dIndx].isVisible = !dTemp[dIndx].isVisible;
    designerResetStartNum();
    designerBuild();
    designerPublish();
}

void FormTramLine::designerSetPasses(int passes) {
    if (passes < 1) passes = 1;
    if (passes == dPasses) return;

    dPasses = passes;
    TramInterface::instance()->set_designerPasses(dPasses);
    schedulePreviewBuild();
}

void FormTramLine::designerSetStartPass(int startPass) {
    if (startPass < 0) startPass = 0;
    if (startPass == dStartPass) return;

    dStartPass = startPass;
    TramInterface::instance()->set_designerStartPass(dStartPass);
    schedulePreviewBuild();
}

void FormTramLine::designerSetMode(int mode) {
    if (!bnd || !tram) return;

    // FormTram.cs btnMode: 0 all, 1 lines, 2 outer (boundary tram only)
    if (bnd->bndList.count() == 0) mode = 1;
    tram->generateMode = mode;
    TramInterface::instance()->set_generateMode(mode);

    tram->tramBndOuterArr.clear();
    tram->tramBndInnerArr.clear();

    if (mode != 1)
        tram->BuildTramBnd(*bnd);

    if (mode == 2)
        tram->tramList.clear();

    tram->displayMode = 1;
    TramInterface::instance()->set_displayMode(1);

    designerResetStartNum();
    designerBuild();
    designerPublish();
    pushToSceneGraph();
}
