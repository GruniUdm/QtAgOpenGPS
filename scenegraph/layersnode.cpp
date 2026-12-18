// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
//
// Layers node implementation - immutable patch-based geometry

#include "layersnode.h"
#include "layersproperties.h"
#include "materials.h"
#include "aoggeometry.h"

#include <QSGGeometry>
#include <QVector4D>
#include <algorithm>

LayersNode::LayersNode()
{
}

LayersNode::~LayersNode()
{
    // Child nodes are automatically deleted by QSGNode destructor
}

void LayersNode::clearChildren()
{
    // Remove and delete all child nodes (each group owns its patches)
    while (childCount() > 0) {
        QSGNode *child = firstChild();
        removeChildNode(child);
        delete child;
    }

    m_layerPatches.clear();
    m_layerGroups.clear();
}

bool LayersNode::update(const QMatrix4x4 &mv,
                        const QMatrix4x4 &p,
                        const QMatrix4x4 &ndc,
                        const QSize &viewportSize,
                        const LayersProperties *properties)
{
    if (!properties || !properties->visible()) {
        return false;
    }

    const QHash<int, CoverageLayer> &layers = properties->layers();
    bool isPolygons = properties->isPolygons();

    // Remove layers that no longer exist
    removeOrphanedLayers(layers);

    QMatrix4x4 mvp = ndc * p * mv;
    QMatrix4x4 clip = p * mv;

    // Cap the geometry built per frame. Loading a large field adds all its
    // triangles at once; building them in one update() blocked the render
    // thread for a noticeable time on weak devices.
    constexpr int kTrianglesPerFrame = 16384;
    int triangleBudget = kTrianglesPerFrame;
    bool moreWork = false;

    // Process layers in stacking order (zOrder asc, ties broken by layerId)
    QList<int> sortedIds;
    for (auto it = layers.constBegin(); it != layers.constEnd(); ++it) {
        sortedIds.append(it.key());
    }
    std::sort(sortedIds.begin(), sortedIds.end(), [&layers](int a, int b) {
        const CoverageLayer &la = layers.value(a);
        const CoverageLayer &lb = layers.value(b);
        if (la.zOrder != lb.zOrder) {
            return la.zOrder < lb.zOrder;
        }
        return a < b;
    });

    for (int layerId : sortedIds) {
        const CoverageLayer &layer = layers.value(layerId);

        // Skip invisible layers
        if (!layer.visible) {
            continue;
        }

        // Get or create layer patch tracking
        LayerPatches &lp = m_layerPatches[layerId];

        // Check if polygon mode changed - need to rebuild all patches
        if (lp.isPolygonsMode != isPolygons) {
            clearLayerPatches(lp, layerGroup(layerId));
            lp.isPolygonsMode = isPolygons;
        }

        // Process any new triangles. Remember how many were already built:
        // new patches are filled from layer.triangles, which already carries
        // the latest colours, so the colour refresh below must not rewrite
        // them a second time in the same frame.
        const int builtBefore = lp.totalBuiltTriangles;
        bool geometryChanged = processNewTriangles(lp, layer, isPolygons, layerId, triangleBudget);
        if (lp.totalBuiltTriangles < layer.triangles.count())
            moreWork = true;

        // Triangles that were recoloured after the fact (a yield measurement
        // window arrives delayed) must be re-uploaded. Only the patch nodes
        // covering the changed range are rebuilt.
        if (layer.colorDirtyFrom >= 0) {
            refreshPatchColors(lp, layer, isPolygons, builtBefore - 1);
            layer.clearColorDirty();
        }

        // Update MVP matrix on all patches (filled + current)
        updateLayerMvp(lp, mvp, viewportSize);

        // Skip patches that are entirely off screen
        cullLayerPatches(lp, clip);

        // Mark current patch dirty if geometry changed
        if (geometryChanged && lp.currentPatch) {
            lp.currentPatch->markDirty(QSGNode::DirtyGeometry);
        }

        // Follow-up quads from the last committed edge to the tool
        if (!lp.liveNode) {
            lp.liveNode = createPatchNode(layerId, isPolygons);
        }
        if (layer.liveTriangles.isEmpty()) {
            lp.liveNode->geometry()->allocate(0);
        } else {
            fillPatchData(lp.liveNode, layer.liveTriangles, 0, layer.liveTriangles.count(),
                          layer.alpha, isPolygons);
        }
        lp.liveNode->markDirty(QSGNode::DirtyGeometry);
        updateNodeMvp(lp.liveNode, mvp, viewportSize);
    }

    // Enforce layer stacking order of the group nodes
    orderLayerGroups(sortedIds);
    return moreWork;
}

QSGNode* LayersNode::layerGroup(int layerId)
{
    QSGNode *group = m_layerGroups.value(layerId, nullptr);
    if (!group) {
        group = new QSGNode();
        m_layerGroups.insert(layerId, group);
        // Position will be fixed by orderLayerGroups() at the end of update()
        appendChildNode(group);
    }
    return group;
}

CoveragePatchNode* LayersNode::createPatchNode(int layerId, bool isPolygons)
{
    QSGGeometry *geometry = new QSGGeometry(AOGGeometry::colorVertexAttributes(), 0);
    geometry->setDrawingMode(isPolygons ? QSGGeometry::DrawLines : QSGGeometry::DrawTriangles);
    geometry->setVertexDataPattern(QSGGeometry::DynamicPattern);

    CoveragePatchNode *node = new CoveragePatchNode();
    node->setGeometry(geometry);
    node->setFlag(QSGNode::OwnsGeometry);

    auto *material = new AOGVertexColorMaterial();
    node->setMaterial(material);
    node->setFlag(QSGNode::OwnsMaterial);

    layerGroup(layerId)->appendChildNode(node);

    return node;
}

void LayersNode::clearLayerPatches(LayerPatches &lp, QSGNode *group)
{
    for (CoveragePatchNode *patch : std::as_const(lp.filledPatches)) {
        group->removeChildNode(patch);
        delete patch;
    }
    if (lp.currentPatch) {
        group->removeChildNode(lp.currentPatch);
        delete lp.currentPatch;
    }
    if (lp.liveNode) {
        group->removeChildNode(lp.liveNode);
        delete lp.liveNode;
    }
    lp.filledPatches.clear();
    lp.currentPatch = nullptr;
    lp.liveNode = nullptr;
    lp.currentPatchTriangleCount = 0;
    lp.totalBuiltTriangles = 0;
}

bool LayersNode::processNewTriangles(LayerPatches &lp, const CoverageLayer &layer,
                                     bool isPolygons, int layerId, int &triangleBudget)
{
    int totalTriangles = layer.triangles.count();
    int builtTriangles = lp.totalBuiltTriangles;

    if (totalTriangles <= builtTriangles) {
        // No new triangles
        return false;
    }

    // Calculate where the current patch starts in the source triangles
    int filledPatchCount = lp.filledPatches.count();
    int currentPatchStartIdx = filledPatchCount * COVERAGE_PATCH_SIZE;

    bool geometryChanged = false;

    while (lp.totalBuiltTriangles < totalTriangles) {
        if (triangleBudget <= 0)
            break;   // continue on the next frame

        // Ensure we have a current patch
        if (!lp.currentPatch) {
            lp.currentPatch = createPatchNode(layerId, isPolygons);
            lp.currentPatchTriangleCount = 0;
        }

        // Calculate how many triangles should be in current patch
        int trianglesAvailable = totalTriangles - currentPatchStartIdx;
        int trianglesForPatch = qMin(trianglesAvailable, COVERAGE_PATCH_SIZE);

        // Rebuild current patch with all its triangles
        fillPatchData(lp.currentPatch, layer.triangles, currentPatchStartIdx,
                      trianglesForPatch, layer.alpha, isPolygons);

        lp.currentPatchTriangleCount = trianglesForPatch;
        lp.totalBuiltTriangles = currentPatchStartIdx + trianglesForPatch;
        geometryChanged = true;
        triangleBudget -= trianglesForPatch;

        // If current patch is full, finalize it
        if (lp.currentPatchTriangleCount >= COVERAGE_PATCH_SIZE) {
            lp.currentPatch->geometry()->setVertexDataPattern(QSGGeometry::StaticPattern);
            lp.filledPatches.append(lp.currentPatch);
            lp.currentPatch = nullptr;
            lp.currentPatchTriangleCount = 0;
            currentPatchStartIdx += COVERAGE_PATCH_SIZE;
        }
    }

    return geometryChanged;
}

bool LayersNode::refreshPatchColors(LayerPatches &lp, const CoverageLayer &layer,
                                    bool isPolygons, int maxTriangleIndex)
{
    const int from = layer.colorDirtyFrom;
    const int to = qMin(layer.colorDirtyTo, maxTriangleIndex);
    if (from < 0 || to < from)
        return false;

    const int firstPatch = from / COVERAGE_PATCH_SIZE;
    const int lastPatch = to / COVERAGE_PATCH_SIZE;
    bool changed = false;

    for (int p = firstPatch; p <= lastPatch; ++p) {
        const int startIdx = p * COVERAGE_PATCH_SIZE;
        const int count = qMin(COVERAGE_PATCH_SIZE, layer.triangles.size() - startIdx);
        if (count <= 0)
            break;

        CoveragePatchNode *node = nullptr;
        if (p < lp.filledPatches.size())
            node = lp.filledPatches[p];
        else if (p == lp.filledPatches.size() && lp.currentPatch)
            node = lp.currentPatch;
        else
            continue;

        fillPatchData(node, layer.triangles, startIdx, count, layer.alpha, isPolygons);
        node->markDirty(QSGNode::DirtyGeometry);
        changed = true;
    }
    return changed;
}

void LayersNode::orderLayerGroups(const QList<int> &sortedLayerIds)
{
    // Current order of the group children
    QList<QSGNode*> current;
    for (int i = 0; i < childCount(); ++i) {
        current.append(childAtIndex(i));
    }

    // Desired order by layer
    QList<QSGNode*> desired;
    for (int layerId : sortedLayerIds) {
        auto it = m_layerGroups.constFind(layerId);
        if (it != m_layerGroups.constEnd()) {
            desired.append(it.value());
        }
    }

    if (current == desired) {
        return;
    }

    for (QSGNode *node : std::as_const(desired)) {
        removeChildNode(node);
        appendChildNode(node);
    }
}

void LayersNode::fillPatchData(CoveragePatchNode *patch, const QVector<CoverageTriangle> &triangles,
                                int startIdx, int count, float layerAlpha, bool isPolygons)
{
    if (count <= 0) {
        return;
    }

    QSGGeometry *geometry = patch->geometry();

    // In polygon mode, draw 6 vertices per triangle (all 3 edges as lines)
    // In normal mode, draw 3 vertices per triangle (filled triangles)
    int verticesPerTriangle = isPolygons ? 6 : 3;
    geometry->allocate(count * verticesPerTriangle);

    ColorVertex *data = static_cast<ColorVertex*>(geometry->vertexData());

    QVector3D bmin = triangles[startIdx].v0;
    QVector3D bmax = bmin;

    for (int i = 0; i < count; ++i) {
        const CoverageTriangle &tri = triangles[startIdx + i];

        for (const QVector3D &v : { tri.v0, tri.v1, tri.v2 }) {
            bmin.setX(qMin(bmin.x(), v.x())); bmax.setX(qMax(bmax.x(), v.x()));
            bmin.setY(qMin(bmin.y(), v.y())); bmax.setY(qMax(bmax.y(), v.y()));
            bmin.setZ(qMin(bmin.z(), v.z())); bmax.setZ(qMax(bmax.z(), v.z()));
        }

        // Apply layer alpha to the triangle color
        float a = tri.color.alphaF() * layerAlpha;
        // Premultiply RGB by alpha for Qt scene graph blending
        float r = tri.color.redF() * a;
        float g = tri.color.greenF() * a;
        float b = tri.color.blueF() * a;

        if (isPolygons) {
            // Wireframe mode: draw all 3 edges of triangle as lines
            // Edge 0: v0 -> v1
            data->x = tri.v0.x(); data->y = tri.v0.y(); data->z = tri.v0.z();
            data->r = r; data->g = g; data->b = b; data->a = a; data++;

            data->x = tri.v1.x(); data->y = tri.v1.y(); data->z = tri.v1.z();
            data->r = r; data->g = g; data->b = b; data->a = a; data++;

            // Edge 1: v1 -> v2
            data->x = tri.v1.x(); data->y = tri.v1.y(); data->z = tri.v1.z();
            data->r = r; data->g = g; data->b = b; data->a = a; data++;

            data->x = tri.v2.x(); data->y = tri.v2.y(); data->z = tri.v2.z();
            data->r = r; data->g = g; data->b = b; data->a = a; data++;

            // Edge 2: v2 -> v0
            data->x = tri.v2.x(); data->y = tri.v2.y(); data->z = tri.v2.z();
            data->r = r; data->g = g; data->b = b; data->a = a; data++;

            data->x = tri.v0.x(); data->y = tri.v0.y(); data->z = tri.v0.z();
            data->r = r; data->g = g; data->b = b; data->a = a; data++;
        } else {
            // Filled triangle mode
            data->x = tri.v0.x(); data->y = tri.v0.y(); data->z = tri.v0.z();
            data->r = r; data->g = g; data->b = b; data->a = a; data++;

            data->x = tri.v1.x(); data->y = tri.v1.y(); data->z = tri.v1.z();
            data->r = r; data->g = g; data->b = b; data->a = a; data++;

            data->x = tri.v2.x(); data->y = tri.v2.y(); data->z = tri.v2.z();
            data->r = r; data->g = g; data->b = b; data->a = a; data++;
        }
    }

    patch->setBounds(bmin, bmax);
}

// True if the box is entirely on the outer side of one of the six clip
// planes. Testing in homogeneous clip space (-w <= x,y,z <= w) stays correct
// for corners behind the camera, where w is negative.
static bool boxOutsideFrustum(const QMatrix4x4 &clip, const QVector3D &bmin, const QVector3D &bmax)
{
    QVector4D c[8];
    for (int i = 0; i < 8; ++i) {
        c[i] = clip.map(QVector4D((i & 1) ? bmax.x() : bmin.x(),
                                  (i & 2) ? bmax.y() : bmin.y(),
                                  (i & 4) ? bmax.z() : bmin.z(),
                                  1.0f));
    }

    auto allOutside = [&c](auto plane) {
        for (const QVector4D &v : c) {
            if (plane(v) >= 0.0f)
                return false;
        }
        return true;
    };

    return allOutside([](const QVector4D &v) { return v.w() + v.x(); })
        || allOutside([](const QVector4D &v) { return v.w() - v.x(); })
        || allOutside([](const QVector4D &v) { return v.w() + v.y(); })
        || allOutside([](const QVector4D &v) { return v.w() - v.y(); })
        || allOutside([](const QVector4D &v) { return v.w() + v.z(); })
        || allOutside([](const QVector4D &v) { return v.w() - v.z(); });
}

void LayersNode::cullLayerPatches(LayerPatches &lp, const QMatrix4x4 &clip)
{
    for (CoveragePatchNode *patch : std::as_const(lp.filledPatches)) {
        patch->setCulled(boxOutsideFrustum(clip, patch->boundsMin(), patch->boundsMax()));
    }

    // The current patch grows every fix and is almost always on screen
    // next to the vehicle, so it is never culled. Neither is the live node.
}

void LayersNode::updateLayerMvp(LayerPatches &lp, const QMatrix4x4 &mvp, const QSize &viewportSize)
{
    // Update all filled patches
    for (QSGGeometryNode *patch : std::as_const(lp.filledPatches)) {
        updateNodeMvp(patch, mvp, viewportSize);
    }

    // Update current patch if it exists
    if (lp.currentPatch) {
        updateNodeMvp(lp.currentPatch, mvp, viewportSize);
    }
}

void LayersNode::updateNodeMvp(QSGGeometryNode *node, const QMatrix4x4 &mvp, const QSize &viewportSize)
{
    auto *material = static_cast<AOGVertexColorMaterial*>(node->material());
    if (material) {
        material->setMvpMatrix(mvp);
        material->setViewportSize(viewportSize);
    }
    node->markDirty(QSGNode::DirtyMaterial);
}

void LayersNode::removeOrphanedLayers(const QHash<int, CoverageLayer> &activeLayers)
{
    // Find layers that exist in our patch map but not in active layers
    QList<int> toRemove;
    for (auto it = m_layerPatches.constBegin(); it != m_layerPatches.constEnd(); ++it) {
        if (!activeLayers.contains(it.key())) {
            toRemove.append(it.key());
        }
    }

    // Remove orphaned layers
    for (int layerId : toRemove) {
        m_layerPatches.take(layerId);

        auto git = m_layerGroups.find(layerId);
        if (git != m_layerGroups.end()) {
            // The group owns all patch nodes; deleting it removes the whole subtree
            removeChildNode(git.value());
            delete git.value();
            m_layerGroups.erase(git);
        }
    }
}
