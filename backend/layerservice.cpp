// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
//
// Layer service implementation

#include "layerservice.h"
#include "layersproperties.h"
#include "settingsmanager.h"

// Static members
LayerService* LayerService::s_instance = nullptr;
QMutex LayerService::s_mutex;

LayerService::LayerService(QObject *parent)
    : QObject(parent)
{
    // Create owned LayersProperties
    m_layersProperties = new LayersProperties(this);

    // Create default layer
    ensureDefaultLayer();

    // Connect to day/night mode changes to update triangle alphas
    connect(SettingsManager::instance(), &SettingsManager::display_isDayModeChanged,
            this, [this]() {
        float alpha = SettingsManager::instance()->display_isDayMode() ? 0.596f : 0.298f;
        qWarning() << "Daymode change." << alpha;
        for (int layerId : m_layersProperties->layerIds()) {
            m_layersProperties->setTrianglesAlpha(layerId, alpha);
        }
    });

    // Connect display_isPolygons to LayersProperties isPolygons
    connect(SettingsManager::instance(), &SettingsManager::display_isPolygonsChanged,
            this, [this]() {
        m_layersProperties->setIsPolygons(SettingsManager::instance()->display_isPolygons());
    });

    // Initialize isPolygons from current setting
    m_layersProperties->setIsPolygons(SettingsManager::instance()->display_isPolygons());
}

LayerService::~LayerService()
{
}

LayerService* LayerService::instance()
{
    QMutexLocker locker(&s_mutex);
    if (!s_instance) {
        s_instance = new LayerService();
    }
    return s_instance;
}

LayerService* LayerService::create(QQmlEngine *qmlEngine, QJSEngine *jsEngine)
{
    Q_UNUSED(jsEngine)

    // Ensure singleton instance exists
    LayerService *service = instance();

    // QML engine takes ownership
    QJSEngine::setObjectOwnership(service, QJSEngine::CppOwnership);

    return service;
}

void LayerService::ensureDefaultLayer()
{
    if (m_defaultLayerId < 0) {
        m_defaultLayerId = createLayer(QStringLiteral("Default"));
    }
}

int LayerService::createLayer(const QString &name)
{
    int layerId = m_nextLayerId++;
    QString layerName = name.isEmpty() ? QString("Layer %1").arg(layerId) : name;

    m_layersProperties->addLayer(layerId, layerName);

    emit layerCreated(layerId, layerName);
    emit layerCountChanged();

    return layerId;
}

void LayerService::clearLayer(int layerId)
{
    if (!m_layersProperties->hasLayer(layerId)) {
        return;
    }

    m_layersProperties->clearTriangles(layerId);
    emit layerCleared(layerId);
}

void LayerService::clearAllLayers()
{
    for (int layerId : m_layersProperties->layerIds()) {
        m_layersProperties->clearTriangles(layerId);
    }
    emit allLayersCleared();
}

bool LayerService::hasLayer(int layerId) const
{
    return m_layersProperties->hasLayer(layerId);
}

void LayerService::addTriangle(int layerId, const CoverageTriangle &triangle)
{
    if (!m_layersProperties->hasLayer(layerId)) {
        return;
    }

    QVector<CoverageTriangle> triangles;
    triangles.append(triangle);
    m_layersProperties->addTriangles(layerId, triangles);

    emit trianglesAdded(layerId, 1);
}

void LayerService::addTriangles(int layerId, QVector<CoverageTriangle> triangles)
{
    if (triangles.isEmpty()) {
        return;
    }

    if (!m_layersProperties->hasLayer(layerId)) {
        return;
    }

    const int count = triangles.count();
    m_layersProperties->addTriangles(layerId, std::move(triangles));
    emit trianglesAdded(layerId, count);
}

void LayerService::addTriangle(int layerId,
                                const QVector3D &v0,
                                const QVector3D &v1,
                                const QVector3D &v2,
                                const QColor &color)
{
    CoverageTriangle triangle(v0, v1, v2, color);
    addTriangle(layerId, triangle);
}

void LayerService::addTrianglesToDefault(QVector<CoverageTriangle> triangles)
{
    ensureDefaultLayer();
    addTriangles(m_defaultLayerId, std::move(triangles));
}

int LayerService::triangleCount(int layerId) const
{
    return m_layersProperties->triangleCount(layerId);
}

void LayerService::setLayerVisible(int layerId, bool visible)
{
    if (!m_layersProperties->hasLayer(layerId)) {
        return;
    }

    if (m_layersProperties->isLayerVisible(layerId) != visible) {
        m_layersProperties->setLayerVisible(layerId, visible);
        emit layerVisibilityChanged(layerId, visible);
    }
}

bool LayerService::isLayerVisible(int layerId) const
{
    return m_layersProperties->isLayerVisible(layerId);
}

void LayerService::setLayerAlpha(int layerId, float alpha)
{
    if (!m_layersProperties->hasLayer(layerId)) {
        return;
    }

    alpha = qBound(0.0f, alpha, 1.0f);

    if (!qFuzzyCompare(m_layersProperties->layerAlpha(layerId), alpha)) {
        m_layersProperties->setLayerAlpha(layerId, alpha);
        emit layerAlphaChanged(layerId, alpha);
    }
}

float LayerService::layerAlpha(int layerId) const
{
    return m_layersProperties->layerAlpha(layerId);
}

void LayerService::setLayerZOrder(int layerId, int zOrder)
{
    if (!m_layersProperties->hasLayer(layerId)) {
        return;
    }

    if (m_layersProperties->layerZOrder(layerId) != zOrder) {
        m_layersProperties->setLayerZOrder(layerId, zOrder);
        emit layerZOrderChanged(layerId, zOrder);
    }
}

int LayerService::layerZOrder(int layerId) const
{
    return m_layersProperties->layerZOrder(layerId);
}

QString LayerService::layerName(int layerId) const
{
    const CoverageLayer *layer = m_layersProperties->layer(layerId);
    if (layer) {
        return layer->name;
    }
    return QString();
}

bool LayerService::isSectionPending(int sectionIndex, int layerId) const
{
    if (layerId < 0) {
        layerId = m_defaultLayerId;
    }
    return m_layersProperties->isSectionPending(layerId, sectionIndex);
}

bool LayerService::isZonePending(int zoneIndex, int layerId) const
{
    if (layerId < 0) {
        layerId = m_defaultLayerId;
    }
    return m_layersProperties->isZonePending(layerId, zoneIndex);
}

int LayerService::addSectionVertices(int sectionIndex,
                                      const QVector3D &left, const QVector3D &right,
                                      const QColor &color, int layerId, qint64 timeMs)
{
    if (layerId < 0) {
        layerId = m_defaultLayerId;
    }
    return m_layersProperties->addSectionVertices(layerId, sectionIndex, left, right, color, timeMs);
}

int LayerService::addZoneVertices(int zoneIndex, int startSection, int endSection,
                                   const QVector3D &left, const QVector3D &right,
                                   const QColor &color, int layerId, qint64 timeMs)
{
    if (layerId < 0) {
        layerId = m_defaultLayerId;
    }
    return m_layersProperties->addZoneVertices(layerId, zoneIndex, startSection, endSection, left, right, color, timeMs);
}

int LayerService::applyYieldColorRange(qint64 fromMs, qint64 toMs,
                                       const QColor &yieldColor, int layerId)
{
    if (layerId < 0)
        layerId = m_defaultLayerId;
    return m_layersProperties->applyYieldColorRange(layerId, fromMs, toMs, yieldColor);
}

int LayerService::applyYieldColorsByTimestamp(const QHash<qint64, QColor> &colorsByTs,
                                             int layerId)
{
    if (layerId < 0)
        layerId = m_defaultLayerId;
    return m_layersProperties->applyYieldColorsByTimestamp(layerId, colorsByTs);
}

void LayerService::setYieldColorsOn(bool on, int layerId)
{
    if (layerId < 0)
        layerId = m_defaultLayerId;
    m_layersProperties->setYieldColorsOn(layerId, on);
}

void LayerService::clearLiveVertices(int layerId)
{
    if (layerId < 0) {
        layerId = m_defaultLayerId;
    }
    m_layersProperties->clearLiveTriangles(layerId);
}

void LayerService::addLiveZoneVertices(int zoneIndex, const QVector3D &left, const QVector3D &right,
                                       const QColor &color, int layerId)
{
    if (layerId < 0) {
        layerId = m_defaultLayerId;
    }
    m_layersProperties->addLiveZoneVertices(layerId, zoneIndex, left, right, color);
}

void LayerService::addLiveSectionVertices(int sectionIndex, const QVector3D &left, const QVector3D &right,
                                          const QColor &color, int layerId)
{
    if (layerId < 0) {
        layerId = m_defaultLayerId;
    }
    m_layersProperties->addLiveSectionVertices(layerId, sectionIndex, left, right, color);
}

void LayerService::commitLiveVertices(int layerId)
{
    if (layerId < 0) {
        layerId = m_defaultLayerId;
    }
    m_layersProperties->commitLiveTriangles(layerId);
}

void LayerService::flushPendingSection(int sectionIndex, int layerId)
{
    if (layerId < 0) {
        layerId = m_defaultLayerId;
    }
    m_layersProperties->flushPendingSection(layerId, sectionIndex);
}

void LayerService::flushPendingSections(int layerId)
{
    if (layerId < 0) {
        layerId = m_defaultLayerId;
    }
    m_layersProperties->flushPendingSections(layerId);
}
