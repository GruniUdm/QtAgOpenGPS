// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
//
// QML side of the Coverage Path Designer (FormCoveragePath)
#ifndef COVERAGEPATHINTERFACE_H
#define COVERAGEPATHINTERFACE_H

#include <QObject>
#include <QQmlEngine>
#include <QMutex>
#include <QPoint>
#include <QVariantList>
#include "simpleproperty.h"
#include "fencelinemodel.h"

class CoveragePathInterface : public QObject
{
    Q_OBJECT
    QML_SINGLETON
    QML_ELEMENT
private:
    explicit CoveragePathInterface(QObject *parent = nullptr);
    ~CoveragePathInterface() override = default;

    CoveragePathInterface(const CoveragePathInterface &) = delete;
    CoveragePathInterface &operator=(const CoveragePathInterface &) = delete;

    static CoveragePathInterface *s_instance;
    static QMutex s_mutex;
    static bool s_cpp_created;

public:
    static CoveragePathInterface *instance();
    static CoveragePathInterface *create(QQmlEngine *qmlEngine, QJSEngine *jsEngine);

    // 2D viewport properties
    SIMPLE_BINDABLE_PROPERTY(double, zoom)
    SIMPLE_BINDABLE_PROPERTY(double, sX)
    SIMPLE_BINDABLE_PROPERTY(double, sY)
    SIMPLE_BINDABLE_PROPERTY(int, viewportWidth)
    SIMPLE_BINDABLE_PROPERTY(int, viewportHeight)

    SIMPLE_BINDABLE_PROPERTY(QPoint, vehiclePoint)
    SIMPLE_BINDABLE_PROPERTY(QPoint, startPoint)
    SIMPLE_BINDABLE_PROPERTY(QPoint, endPoint)
    SIMPLE_BINDABLE_PROPERTY(QPoint, startHintPoint)

    // Planned route in screen coordinates, one QVariantList of QPoint per
    // polyline, grouped by kind so QML can draw each group with one Shape.
    SIMPLE_BINDABLE_PROPERTY(QVariantList, swathLines)
    SIMPLE_BINDABLE_PROPERTY(QVariantList, lapLines)
    SIMPLE_BINDABLE_PROPERTY(QVariantList, turnLines)
    SIMPLE_BINDABLE_PROPERTY(QVariantList, transitLines)

    // Planner state and statistics
    SIMPLE_BINDABLE_PROPERTY(bool, busy)
    SIMPLE_BINDABLE_PROPERTY(bool, isPathEmpty)
    SIMPLE_BINDABLE_PROPERTY(QString, statusMsg)
    SIMPLE_BINDABLE_PROPERTY(bool, hasTrack)
    SIMPLE_BINDABLE_PROPERTY(double, swathAngle)
    SIMPLE_BINDABLE_PROPERTY(int, swathCount)
    SIMPLE_BINDABLE_PROPERTY(int, turnCount)
    SIMPLE_BINDABLE_PROPERTY(int, ownTurns)
    SIMPLE_BINDABLE_PROPERTY(double, eatenMeters)
    SIMPLE_BINDABLE_PROPERTY(int, turnsOutside)
    SIMPLE_BINDABLE_PROPERTY(int, headlandPassesUsed)
    SIMPLE_BINDABLE_PROPERTY(double, pathLength)
    SIMPLE_BINDABLE_PROPERTY(double, workLength)
    SIMPLE_BINDABLE_PROPERTY(double, fieldArea)
    SIMPLE_BINDABLE_PROPERTY(double, coveragePercent)
    SIMPLE_BINDABLE_PROPERTY(double, timeMinutes)
    SIMPLE_BINDABLE_PROPERTY(int, pathPointCount)
    SIMPLE_BINDABLE_PROPERTY(bool, kTurnReplaced)

    // fence and inner boundaries (solid), inner edge of the headland (dashed)
    Q_PROPERTY(FenceLineModel* boundaryLineModel READ boundaryLineModel CONSTANT)
    FenceLineModel* boundaryLineModel() const { return m_boundaryLineModel; }

private:
    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(CoveragePathInterface, double, m_zoom, 1, &CoveragePathInterface::zoomChanged)
    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(CoveragePathInterface, double, m_sX, 0, &CoveragePathInterface::sXChanged)
    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(CoveragePathInterface, double, m_sY, 0, &CoveragePathInterface::sYChanged)
    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(CoveragePathInterface, int, m_viewportWidth, 0, &CoveragePathInterface::viewportWidthChanged)
    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(CoveragePathInterface, int, m_viewportHeight, 0, &CoveragePathInterface::viewportHeightChanged)

    Q_OBJECT_BINDABLE_PROPERTY(CoveragePathInterface, QPoint, m_vehiclePoint, &CoveragePathInterface::vehiclePointChanged)
    Q_OBJECT_BINDABLE_PROPERTY(CoveragePathInterface, QPoint, m_startPoint, &CoveragePathInterface::startPointChanged)
    Q_OBJECT_BINDABLE_PROPERTY(CoveragePathInterface, QPoint, m_endPoint, &CoveragePathInterface::endPointChanged)
    Q_OBJECT_BINDABLE_PROPERTY(CoveragePathInterface, QPoint, m_startHintPoint, &CoveragePathInterface::startHintPointChanged)

    Q_OBJECT_BINDABLE_PROPERTY(CoveragePathInterface, QVariantList, m_swathLines, &CoveragePathInterface::swathLinesChanged)
    Q_OBJECT_BINDABLE_PROPERTY(CoveragePathInterface, QVariantList, m_lapLines, &CoveragePathInterface::lapLinesChanged)
    Q_OBJECT_BINDABLE_PROPERTY(CoveragePathInterface, QVariantList, m_turnLines, &CoveragePathInterface::turnLinesChanged)
    Q_OBJECT_BINDABLE_PROPERTY(CoveragePathInterface, QVariantList, m_transitLines, &CoveragePathInterface::transitLinesChanged)

    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(CoveragePathInterface, bool, m_busy, false, &CoveragePathInterface::busyChanged)
    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(CoveragePathInterface, bool, m_isPathEmpty, true, &CoveragePathInterface::isPathEmptyChanged)
    Q_OBJECT_BINDABLE_PROPERTY(CoveragePathInterface, QString, m_statusMsg, &CoveragePathInterface::statusMsgChanged)
    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(CoveragePathInterface, bool, m_hasTrack, false, &CoveragePathInterface::hasTrackChanged)
    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(CoveragePathInterface, double, m_swathAngle, 0, &CoveragePathInterface::swathAngleChanged)
    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(CoveragePathInterface, int, m_swathCount, 0, &CoveragePathInterface::swathCountChanged)
    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(CoveragePathInterface, int, m_turnCount, 0, &CoveragePathInterface::turnCountChanged)
    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(CoveragePathInterface, int, m_ownTurns, 0, &CoveragePathInterface::ownTurnsChanged)
    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(CoveragePathInterface, double, m_eatenMeters, 0, &CoveragePathInterface::eatenMetersChanged)
    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(CoveragePathInterface, int, m_turnsOutside, 0, &CoveragePathInterface::turnsOutsideChanged)
    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(CoveragePathInterface, int, m_headlandPassesUsed, 0, &CoveragePathInterface::headlandPassesUsedChanged)
    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(CoveragePathInterface, double, m_pathLength, 0, &CoveragePathInterface::pathLengthChanged)
    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(CoveragePathInterface, double, m_workLength, 0, &CoveragePathInterface::workLengthChanged)
    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(CoveragePathInterface, double, m_fieldArea, 0, &CoveragePathInterface::fieldAreaChanged)
    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(CoveragePathInterface, double, m_coveragePercent, 0, &CoveragePathInterface::coveragePercentChanged)
    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(CoveragePathInterface, double, m_timeMinutes, 0, &CoveragePathInterface::timeMinutesChanged)
    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(CoveragePathInterface, int, m_pathPointCount, 0, &CoveragePathInterface::pathPointCountChanged)
    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(CoveragePathInterface, bool, m_kTurnReplaced, false, &CoveragePathInterface::kTurnReplacedChanged)

    FenceLineModel *m_boundaryLineModel;

signals:
    void load();
    void close();
    void updateLines();
    // re-plan with the current settings (debounced in FormCoveragePath)
    void build();
    // copy the plan into the recorded path and write RecPath.txt
    void save();
    // use the heading of the active AB line / curve as the swath angle
    void useTrackAngle();
    // tap on the map: start the route at the field edge closest to it
    void mouseClicked(int mouseX, int mouseY);
};

#endif // COVERAGEPATHINTERFACE_H
