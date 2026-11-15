// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
//
// Coverage Path Designer: plans a full field route (headland laps, swaths,
// turns) with CoveragePlanner and hands it over as the recorded path.
#ifndef FORMCOVERAGEPATH_H
#define FORMCOVERAGEPATH_H

#include <QObject>
#include <QMatrix4x4>
#include <QTimer>
#include "coverageplanner.h"

class CBoundary;
class CTrack;
class CTrk;

class FormCoveragePath : public QObject
{
    Q_OBJECT
protected:
    CoveragePlanner::Result m_result;
    bool m_isOpen = false;

    // Every build bumps the generation; a worker result is only used if it
    // still belongs to the latest build, so stale plans never overwrite newer
    // ones and nothing lands after the designer was closed.
    int m_generation = 0;
    QTimer m_pendingBuild;

    // Where on the field edge the route should start.  Until the user taps
    // one, the edge closest to the vehicle.
    bool m_hasStartHint = false;
    CoveragePlanner::Pt m_startHint;
    CoveragePlanner::Pt startHint() const;
    QVector3D mouseClickToField(int mouseX, int mouseY);

    void setup_matrices(QMatrix4x4 &modelview, QMatrix4x4 &projection);
    void startBuild();
    void finishBuild(int generation, const CoveragePlanner::Result &result);
    void clearResult();
    void publishStats();
    const CTrk *activeABLine() const;

public:
    CBoundary *bnd = nullptr;
    CTrack *track = nullptr;

    explicit FormCoveragePath(QObject *parent = nullptr);

public slots:
    void load();
    void close();
    void updateLines();
    void scheduleBuild();
    void save();
    void useTrackAngle();
    void mouseClicked(int mouseX, int mouseY);

signals:
    void saveRecPath();
};

#endif // FORMCOVERAGEPATH_H
