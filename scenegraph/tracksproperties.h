#ifndef TRACKSPROPERTIES_H
#define TRACKSPROPERTIES_H

#include <QObject>
#include <QQmlEngine>
#include <QBindable>
#include <QProperty>
#include <QVector>
#include <QVector3D>

#include "simpleproperty.h"

using CurveGuideList = QVector<QVector<QVector3D>>;

class TracksProperties : public QObject
{
    Q_OBJECT
    QML_ELEMENT
public:
    explicit TracksProperties(QObject *parent = nullptr);

    //lines:
    //newTrack, refLine, shadowLines (use to create shadow area), currentLine, sideLines, lookahead point, stanley line

    //cabcurve uses desList. curvePts, smooList, curList,

    SIMPLE_BINDABLE_PROPERTY(QVector<QVector3D>, newTrack)
    SIMPLE_BINDABLE_PROPERTY(QVector<QVector3D>, refLine)
    SIMPLE_BINDABLE_PROPERTY(QVector<QVector3D>, currentLine)
    SIMPLE_BINDABLE_PROPERTY(bool, showRefFlags)
    SIMPLE_BINDABLE_PROPERTY(QVector3D, aRefFlag)
    SIMPLE_BINDABLE_PROPERTY(QVector3D, bRefFlag)
    SIMPLE_BINDABLE_PROPERTY(QVector3D, trackGoalPoint)

    // A/B points of the track being created (CABLine.DrawABLineNew)
    SIMPLE_BINDABLE_PROPERTY(bool, showNewPtA)
    SIMPLE_BINDABLE_PROPERTY(bool, showNewPtB)
    SIMPLE_BINDABLE_PROPERTY(QVector3D, newPtA)
    SIMPLE_BINDABLE_PROPERTY(QVector3D, newPtB)

    SIMPLE_BINDABLE_PROPERTY(QVector<QVector3D>, shadowQuad)
    SIMPLE_BINDABLE_PROPERTY(QVector<QVector3D>, sideGuideLines)
    SIMPLE_BINDABLE_PROPERTY(CurveGuideList, curveGuideLines)

    SIMPLE_BINDABLE_PROPERTY(QVector<QVector3D>, smoothedCurve)
    SIMPLE_BINDABLE_PROPERTY(bool, showCurrentLineDots)
    SIMPLE_BINDABLE_PROPERTY(QVector<QVector3D>, youTurnPoints)

    // Contour properties (merged from ContourProperties)
    SIMPLE_BINDABLE_PROPERTY(QVector<QVector3D>, contourLine)
    SIMPLE_BINDABLE_PROPERTY(QVector<QVector3D>, stripPointsNearby)   // Dense points near vehicle
    SIMPLE_BINDABLE_PROPERTY(QVector<QVector3D>, stripPointsSparse)  // Sparse points for entire strip
    SIMPLE_BINDABLE_PROPERTY(QVector3D, contourCurrentPoint)
    SIMPLE_BINDABLE_PROPERTY(QVector3D, contourGoalPoint)
    SIMPLE_BINDABLE_PROPERTY(bool, isContourOn)

signals:
    void tracksPropertiesChanged();

private:
    Q_OBJECT_BINDABLE_PROPERTY(TracksProperties, QVector<QVector3D>, m_newTrack, &TracksProperties::newTrackChanged)
    Q_OBJECT_BINDABLE_PROPERTY(TracksProperties, QVector<QVector3D>, m_refLine, &TracksProperties::refLineChanged)
    Q_OBJECT_BINDABLE_PROPERTY(TracksProperties, QVector<QVector3D>, m_currentLine, &TracksProperties::currentLineChanged)
    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(TracksProperties, bool, m_showRefFlags, &TracksProperties::showRefFlagsChanged)
    Q_OBJECT_BINDABLE_PROPERTY(TracksProperties, QVector3D, m_aRefFlag, &TracksProperties::aRefFlagChanged)
    Q_OBJECT_BINDABLE_PROPERTY(TracksProperties, QVector3D, m_bRefFlag, &TracksProperties::bRefFlagChanged)
    Q_OBJECT_BINDABLE_PROPERTY(TracksProperties, QVector3D, m_trackGoalPoint, &TracksProperties::trackGoalPointChanged)

    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(TracksProperties, bool, m_showNewPtA, false, &TracksProperties::showNewPtAChanged)
    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(TracksProperties, bool, m_showNewPtB, false, &TracksProperties::showNewPtBChanged)
    Q_OBJECT_BINDABLE_PROPERTY(TracksProperties, QVector3D, m_newPtA, &TracksProperties::newPtAChanged)
    Q_OBJECT_BINDABLE_PROPERTY(TracksProperties, QVector3D, m_newPtB, &TracksProperties::newPtBChanged)

    Q_OBJECT_BINDABLE_PROPERTY(TracksProperties, QVector<QVector3D>, m_shadowQuad, &TracksProperties::shadowQuadChanged)
    Q_OBJECT_BINDABLE_PROPERTY(TracksProperties, QVector<QVector3D>, m_sideGuideLines, &TracksProperties::sideGuideLinesChanged)
    Q_OBJECT_BINDABLE_PROPERTY(TracksProperties, CurveGuideList, m_curveGuideLines, &TracksProperties::curveGuideLinesChanged)

    Q_OBJECT_BINDABLE_PROPERTY(TracksProperties, QVector<QVector3D>, m_smoothedCurve, &TracksProperties::smoothedCurveChanged)
    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(TracksProperties, bool, m_showCurrentLineDots, false, &TracksProperties::showCurrentLineDotsChanged)
    Q_OBJECT_BINDABLE_PROPERTY(TracksProperties, QVector<QVector3D>, m_youTurnPoints, &TracksProperties::youTurnPointsChanged)

    // Contour properties (merged from ContourProperties)
    Q_OBJECT_BINDABLE_PROPERTY(TracksProperties, QVector<QVector3D>, m_contourLine, &TracksProperties::contourLineChanged)
    Q_OBJECT_BINDABLE_PROPERTY(TracksProperties, QVector<QVector3D>, m_stripPointsNearby, &TracksProperties::stripPointsNearbyChanged)
    Q_OBJECT_BINDABLE_PROPERTY(TracksProperties, QVector<QVector3D>, m_stripPointsSparse, &TracksProperties::stripPointsSparseChanged)
    Q_OBJECT_BINDABLE_PROPERTY(TracksProperties, QVector3D, m_contourCurrentPoint, &TracksProperties::contourCurrentPointChanged)
    Q_OBJECT_BINDABLE_PROPERTY(TracksProperties, QVector3D, m_contourGoalPoint, &TracksProperties::contourGoalPointChanged)
    Q_OBJECT_BINDABLE_PROPERTY(TracksProperties, bool, m_isContourOn, &TracksProperties::isContourOnChanged)

};

#endif // TRACKSPROPERTIES_H
