// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later

#include "worldgrid.h"
#include "glutils.h"
#include "glm.h"
#include <QOpenGLContext>
#include <QOpenGLFunctions>
#include <QOpenGLShaderProgram>
#include <QOpenGLBuffer>
#include <QCoreApplication>
#include <QLoggingCategory>
#include "backend.h"
#include "settingsmanager.h"

Q_LOGGING_CATEGORY(worldgrid_log, "worldgrid.qtagopengps")

WorldGrid *WorldGrid::s_instance = nullptr;
QMutex WorldGrid::s_mutex;
bool WorldGrid::s_cpp_created = false;

struct SurfaceVertex {
    QVector3D vertex;
    QVector2D textureCoord;
};

WorldGrid::WorldGrid(QObject *parent)
    : QObject(parent)
{
    m_northingMaxGeo = 300;
    m_northingMinGeo = -300;
    m_eastingMaxGeo = 300;
    m_eastingMinGeo = -300;
    //react to changes in fix properties, usually bound by CNMEA
    m_fixEasting.subscribe([&]() {
        checkZoomWorldGrid(m_fixEasting, m_fixNorthing);
    });

    m_fixNorthing.subscribe([&]() {
        checkZoomWorldGrid(m_fixEasting, m_fixNorthing);
    });
}

WorldGrid::~WorldGrid()
{
    // RAII should destroy our buffers for us
    // Not too worried about leaking since this is a singleton that
    // lives for the full lifetime of QtAOG
}

WorldGrid *WorldGrid::instance()
{
    QMutexLocker locker(&s_mutex);
    if (!s_instance) {
        s_instance = new WorldGrid();
        qDebug(worldgrid_log) << "WorldGrid singleton created by C++ code.";
        s_cpp_created = true;

        // Ensure cleanup on app exit
        QObject::connect(QCoreApplication::instance(), &QCoreApplication::aboutToQuit,
                         s_instance, []() {
                             delete s_instance;
                             s_instance = nullptr;
                         });
    }
    return s_instance;
}

WorldGrid *WorldGrid::create(QQmlEngine *qmlEngine, QJSEngine *jsEngine)
{
    Q_UNUSED(jsEngine)

    QMutexLocker locker(&s_mutex);

    if (!s_instance) {
        s_instance = new WorldGrid();
        qDebug(worldgrid_log) << "WorldGrid singleton created by QML engine.";
    } else if (s_cpp_created) {
        qmlEngine->setObjectOwnership(s_instance, QQmlEngine::CppOwnership);
    }

    return s_instance;
}

void WorldGrid::invalidateBuffers()
{
    if ((m_lastEastingMax != m_eastingMax) ||
        (m_lastEastingMin != m_eastingMin) ||
        (m_lastNorthingMax != m_northingMax) ||
        (m_lastNorthingMin != m_northingMin) ||
        (m_lastCount != m_count)) {
        m_lastGridZoom = -1;
        m_fieldBufferCurrent = false;
        m_rateMapBufferCurrent = false;
        m_lastCount = -1;
    }
}

void WorldGrid::checkZoomWorldGrid(double northing, double easting)
{
    double n = glm::roundMidAwayFromZero(northing / (m_gridSize / m_count * 2)) * (m_gridSize / m_count * 2);
    double e = glm::roundMidAwayFromZero(easting / (m_gridSize / m_count * 2)) * (m_gridSize / m_count * 2);

    m_northingMax = n + m_gridSize;
    m_northingMin = n - m_gridSize;
    m_eastingMax = e + m_gridSize;
    m_eastingMin = e - m_gridSize;

    // Check to see if we need to regenerate all the buffers for OpenGL
    invalidateBuffers();
}

