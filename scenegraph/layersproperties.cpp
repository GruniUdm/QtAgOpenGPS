// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
//
// Layers properties implementation

#include "layersproperties.h"

LayersProperties::LayersProperties(QObject *parent)
    : QObject(parent)
{
}

const CoverageLayer* LayersProperties::layer(int layerId) const
{
    auto it = m_layers.constFind(layerId);
    if (it != m_layers.constEnd()) {
        return &it.value();
    }
    return nullptr;
}

void LayersProperties::addLayer(int layerId, const QString &name)
{
    if (m_layers.contains(layerId)) {
        return; // Layer already exists
    }

    CoverageLayer newLayer(layerId, name);
    // Configure with current section count
    if (m_sectionCount > 0) {
        newLayer.configureSections(m_sectionCount);
    }
    m_layers.insert(layerId, newLayer);
    emit layerAdded(layerId);
}

void LayersProperties::clearAllLayers()
{
    QList<int> ids = m_layers.keys();
    m_layers.clear();
    for (int id : ids) {
        emit layerRemoved(id);
    }
}

void LayersProperties::addTriangles(int layerId, QVector<CoverageTriangle> triangles)
{
    auto it = m_layers.find(layerId);
    if (it == m_layers.end() || triangles.isEmpty()) {
        return; // Layer doesn't exist or nothing to add
    }

    // Extend the cached bounding box incrementally instead of rescanning all
    // triangles of the layer on every append.
    float minX, maxX, minY, maxY;
    if (it->triangles.isEmpty()) {
        minX = maxX = triangles[0].v0.x();
        minY = maxY = triangles[0].v0.y();
    } else {
        const QRectF &bb = it->boundingBox;
        minX = bb.left();
        minY = bb.top();
        maxX = bb.right();
        maxY = bb.bottom();
    }
    for (const CoverageTriangle &tri : triangles) {
        minX = qMin(minX, qMin(qMin(tri.v0.x(), tri.v1.x()), tri.v2.x()));
        maxX = qMax(maxX, qMax(qMax(tri.v0.x(), tri.v1.x()), tri.v2.x()));
        minY = qMin(minY, qMin(qMin(tri.v0.y(), tri.v1.y()), tri.v2.y()));
        maxY = qMax(maxY, qMax(qMax(tri.v0.y(), tri.v1.y()), tri.v2.y()));
    }
    it->boundingBox = QRectF(minX, minY, maxX - minX, maxY - minY);

    if (it->triangles.isEmpty()) {
        it->triangles = std::move(triangles);
    } else {
        it->triangles.reserve(it->triangles.size() + triangles.size());
        for (CoverageTriangle &tri : triangles)
            it->triangles.append(tri);
    }
    emit trianglesChanged(layerId);
}

void LayersProperties::addTriangle(int layerId,
                                    const QVector3D &v0,
                                    const QVector3D &v1,
                                    const QVector3D &v2,
                                    const QColor &color)
{
    auto it = m_layers.find(layerId);
    if (it == m_layers.end()) {
        return; // Layer doesn't exist
    }

    CoverageTriangle tri(v0, v1, v2, color);
    if (it->triangles.isEmpty()) {
        it->boundingBox = tri.boundingBox();
    } else {
        it->boundingBox = it->boundingBox.united(tri.boundingBox());
    }
    it->triangles.append(tri);
    emit trianglesChanged(layerId);
}

void LayersProperties::clearTriangles(int layerId)
{
    auto it = m_layers.find(layerId);
    if (it == m_layers.end()) {
        return;
    }

    it->triangles.clear();
    it->liveTriangles.clear();
    it->boundingBox = QRectF();
    emit trianglesInvalidated(layerId);
}

int LayersProperties::triangleCount(int layerId) const
{
    auto it = m_layers.constFind(layerId);
    if (it != m_layers.constEnd()) {
        return it->triangles.count();
    }
    return 0;
}

bool LayersProperties::layerIntersectsArea(int layerId, const QRectF &area) const
{
    auto it = m_layers.constFind(layerId);
    if (it != m_layers.constEnd()) {
        return it->intersects(area);
    }
    return false;
}

bool LayersProperties::layerIntersectsArea(int layerId, qreal x, qreal y, qreal width, qreal height) const
{
    return layerIntersectsArea(layerId, QRectF(x, y, width, height));
}

QVector<CoverageTriangle> LayersProperties::getTrianglesInArea(int layerId, const QRectF &area) const
{
    auto it = m_layers.constFind(layerId);
    if (it != m_layers.constEnd()) {
        return it->getTrianglesInArea(area);
    }
    return QVector<CoverageTriangle>();
}

QVector<CoverageTriangle> LayersProperties::getTrianglesInArea(int layerId, qreal x, qreal y, qreal width, qreal height) const
{
    return getTrianglesInArea(layerId, QRectF(x, y, width, height));
}

void LayersProperties::setLayerVisible(int layerId, bool visible)
{
    auto it = m_layers.find(layerId);
    if (it == m_layers.end()) {
        return;
    }

    if (it->visible != visible) {
        it->visible = visible;
        emit layerVisibilityChanged(layerId, visible);
    }
}

bool LayersProperties::isLayerVisible(int layerId) const
{
    auto it = m_layers.constFind(layerId);
    if (it != m_layers.constEnd()) {
        return it->visible;
    }
    return false;
}

void LayersProperties::setLayerAlpha(int layerId, float alpha)
{
    auto it = m_layers.find(layerId);
    if (it == m_layers.end()) {
        return;
    }

    // Clamp alpha to valid range
    alpha = qBound(0.0f, alpha, 1.0f);

    if (!qFuzzyCompare(it->alpha, alpha)) {
        it->alpha = alpha;
        emit layerAlphaChanged(layerId, alpha);
    }
}

float LayersProperties::layerAlpha(int layerId) const
{
    auto it = m_layers.constFind(layerId);
    if (it != m_layers.constEnd()) {
        return it->alpha;
    }
    return 0.596f; // Default AOG alpha
}

void LayersProperties::setTrianglesAlpha(int layerId, float alpha)
{
    auto it = m_layers.find(layerId);
    if (it == m_layers.end()) {
        return;
    }

    // Clamp alpha to valid range
    alpha = qBound(0.0f, alpha, 1.0f);

    // Update alpha on all triangles in this layer
    for (CoverageTriangle &tri : it->triangles) {
        QColor c = tri.color;
        c.setAlphaF(alpha);
        tri.color = c;
    }

    // Signal that existing triangles were modified so LayersNode will rebuild geometry
    emit trianglesInvalidated(layerId);
}

void LayersProperties::setLayerZOrder(int layerId, int zOrder)
{
    auto it = m_layers.find(layerId);
    if (it == m_layers.end()) {
        return;
    }

    if (it->zOrder != zOrder) {
        it->zOrder = zOrder;
        emit layerZOrderChanged(layerId, zOrder);
    }
}

int LayersProperties::layerZOrder(int layerId) const
{
    auto it = m_layers.constFind(layerId);
    if (it != m_layers.constEnd()) {
        return it->zOrder;
    }
    return 0;
}

void LayersProperties::setSectionCount(int count)
{
    if (m_sectionCount == count) {
        return;
    }

    // Flush all pending sections before reconfiguring
    flushAllPendingSections();

    m_sectionCount = count;

    // Reconfigure all layers for new section count
    for (auto it = m_layers.begin(); it != m_layers.end(); ++it) {
        it->configureSections(count);
    }

    emit sectionCountChanged();
}

int LayersProperties::addSectionVertices(int layerId, int sectionIndex,
                                          const QVector3D &left, const QVector3D &right,
                                          const QColor &color, qint64 timeMs)
{
    auto it = m_layers.find(layerId);
    if (it == m_layers.end()) {
        return 0;
    }

    int added = it->addSectionVertices(sectionIndex, left, right, color, timeMs);

    if (added > 0) {
        emit trianglesChanged(layerId);
    }

    return added;
}

int LayersProperties::applyYieldColorRange(int layerId, qint64 fromMs, qint64 toMs,
                                          const QColor &yieldColor)
{
    auto it = m_layers.find(layerId);
    if (it == m_layers.end())
        return 0;

    const int changed = it->applyYieldColorRange(fromMs, toMs, yieldColor);
    if (changed > 0)
        emit trianglesChanged(layerId);
    return changed;
}

int LayersProperties::applyYieldColorsByTimestamp(int layerId,
                                                 const QHash<qint64, QColor> &colorsByTs)
{
    auto it = m_layers.find(layerId);
    if (it == m_layers.end())
        return 0;

    const int changed = it->applyYieldColorsByTimestamp(colorsByTs);
    if (changed > 0)
        emit trianglesChanged(layerId);
    return changed;
}

void LayersProperties::setYieldColorsOn(int layerId, bool on)
{
    auto it = m_layers.find(layerId);
    if (it == m_layers.end())
        return;

    it->setYieldColorsOn(on);
    emit trianglesChanged(layerId);
}

int LayersProperties::addZoneVertices(int layerId, int zoneIndex, int startSection, int endSection,
                                      const QVector3D &left, const QVector3D &right,
                                      const QColor &color, qint64 timeMs)
{
    auto it = m_layers.find(layerId);
    if (it == m_layers.end()) {
        return 0;
    }

    int added = it->addZoneVertices(zoneIndex, startSection, endSection, left, right, color, timeMs);

    if (added > 0) {
        emit trianglesChanged(layerId);
    }

    return added;
}

void LayersProperties::clearLiveTriangles(int layerId)
{
    auto it = m_layers.find(layerId);
    if (it != m_layers.end())
        it->liveTriangles.clear();
}

void LayersProperties::addLiveZoneVertices(int layerId, int zoneIndex,
                                           const QVector3D &left, const QVector3D &right,
                                           const QColor &color)
{
    auto it = m_layers.find(layerId);
    if (it != m_layers.end())
        it->addLiveZoneVertices(zoneIndex, left, right, color);
}

void LayersProperties::addLiveSectionVertices(int layerId, int sectionIndex,
                                              const QVector3D &left, const QVector3D &right,
                                              const QColor &color)
{
    auto it = m_layers.find(layerId);
    if (it != m_layers.end())
        it->addLiveSectionVertices(sectionIndex, left, right, color);
}

void LayersProperties::commitLiveTriangles(int layerId)
{
    if (m_layers.contains(layerId))
        emit trianglesChanged(layerId);
}

bool LayersProperties::isSectionPending(int layerId, int sectionIndex) const
{
    auto it = m_layers.constFind(layerId);
    if (it != m_layers.constEnd()) {
        if (sectionIndex >= 0 && sectionIndex < it->pendingSections.size()) {
            return it->pendingSections[sectionIndex].hasPrevious;
        }
    }
    return false;
}

bool LayersProperties::isZonePending(int layerId, int zoneIndex) const
{
    auto it = m_layers.constFind(layerId);
    if (it != m_layers.constEnd()) {
        if (zoneIndex >= 0 && zoneIndex < it->pendingZones.size()) {
            return it->pendingZones[zoneIndex].hasPrevious;
        }
    }
    return false;
}

void LayersProperties::flushPendingSections(int layerId)
{
    auto it = m_layers.find(layerId);
    if (it != m_layers.end()) {
        it->flushPendingSections();
    }
}

void LayersProperties::flushPendingSection(int layerId, int sectionIndex)
{
    auto it = m_layers.find(layerId);
    if (it != m_layers.end()) {
        it->flushPendingSection(sectionIndex);
    }
}

void LayersProperties::flushAllPendingSections()
{
    for (auto it = m_layers.begin(); it != m_layers.end(); ++it) {
        it->flushPendingSections();
    }
}
