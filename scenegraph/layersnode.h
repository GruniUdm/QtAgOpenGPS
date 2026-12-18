// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
//
// Layers node - scene graph node for rendering coverage triangles
// Uses immutable patch-based geometry for efficient append-only updates

#ifndef LAYERSNODE_H
#define LAYERSNODE_H

#include <QSGNode>
#include <QSGGeometryNode>
#include <QMatrix4x4>
#include <QHash>
#include <QVector>
#include <QList>
#include <QSize>
#include <QVector3D>

#include "layertypes.h"

class LayersProperties;

// Number of triangles per patch - adjust if needed for performance tuning
// Larger = fewer draw calls, more memory waste for partial patches
// Smaller = more draw calls, less memory waste
#define COVERAGE_PATCH_SIZE 4096

// ============================================================================
// CoveragePatchNode - geometry node that knows its bounds and can be culled
// ============================================================================
//
// A culled patch blocks its subtree, so the renderer skips it entirely
// (no vertex processing). On a large field most patches are off screen.

class CoveragePatchNode : public QSGGeometryNode
{
public:
    bool isSubtreeBlocked() const override { return m_culled; }

    void setBounds(const QVector3D &min, const QVector3D &max) { m_min = min; m_max = max; }
    const QVector3D &boundsMin() const { return m_min; }
    const QVector3D &boundsMax() const { return m_max; }

    void setCulled(bool culled)
    {
        if (culled == m_culled)
            return;
        m_culled = culled;
        markDirty(QSGNode::DirtySubtreeBlocked);
    }

private:
    QVector3D m_min;
    QVector3D m_max;
    bool m_culled = false;
};

// ============================================================================
// LayersNode - Renders coverage triangles using immutable patch nodes
// ============================================================================
//
// Optimized for the coverage use case where triangles are only added, never
// modified or removed. Each layer maintains:
// - A list of "filled" patch nodes (immutable, never updated after creation)
// - One "current" patch node that receives new triangles
// - When current patch fills up, it becomes immutable and a new one is created
//
// This gives O(1) amortized cost for adding triangles - only the current
// patch ever gets geometry updates.
//
// Uses AOGVertexColorMaterial for per-vertex colors (flat shading achieved
// by giving all 3 vertices of each triangle the same color).

class LayersNode : public QSGNode
{
public:
    LayersNode();
    ~LayersNode() override;

    // Update the node with current layer data.
    // Geometry upload is time-sliced: returns true when more triangles are
    // still waiting to be built, so the owner can schedule another update.
    bool update(const QMatrix4x4 &mv,
                const QMatrix4x4 &p,
                const QMatrix4x4 &ndc,
                const QSize &viewportSize,
                const LayersProperties *properties);

    // Clear all child nodes and reset state
    // Call this when layer data is invalidated (e.g., field closed)
    void clearChildren();

private:
    // Per-layer patch tracking
    struct LayerPatches {
        QVector<CoveragePatchNode*> filledPatches;  // Immutable patches
        CoveragePatchNode* currentPatch = nullptr;   // Active patch receiving triangles
        int currentPatchTriangleCount = 0;           // Triangles in current patch
        int totalBuiltTriangles = 0;                 // Total triangles across all patches
        bool isPolygonsMode = false;                 // Current rendering mode for this layer
        CoveragePatchNode* liveNode = nullptr;       // Display-only follow-up quads, rebuilt every update
    };

    QHash<int, LayerPatches> m_layerPatches;

    // Per-layer group nodes. Patches live inside their layer's group; the
    // order of the groups (not the patches) determines the layer stacking,
    // so incremental patch appends can never interleave layers.
    QHash<int, QSGNode*> m_layerGroups;

    // Create a new patch geometry node (appended to the layer's group)
    CoveragePatchNode* createPatchNode(int layerId, bool isPolygons);

    // Get or create the group node for a layer
    QSGNode* layerGroup(int layerId);

    // Remove and delete all patches of a layer (children of its group)
    void clearLayerPatches(LayerPatches &lp, QSGNode *group);

    // Reorder the group children so they follow the given layer order
    // (by zOrder, then layerId)
    void orderLayerGroups(const QList<int> &sortedLayerIds);

    // Process new triangles for a layer, creating patches as needed
    // Returns true if any geometry was modified
    bool processNewTriangles(LayerPatches &lp, const CoverageLayer &layer,
                             bool isPolygons, int layerId, int &triangleBudget);

    // Fill vertex data for triangles into a patch (also sets the patch bounds)
    void fillPatchData(CoveragePatchNode *patch, const QVector<CoverageTriangle> &triangles,
                       int startIdx, int count, float layerAlpha, bool isPolygons);

    // Rebuild the patch nodes whose triangles changed colour (yield recolour).
    // maxTriangleIndex limits the refresh to triangles that were already built
    // before this update; newly built patches already carry the current colour.
    bool refreshPatchColors(LayerPatches &lp, const CoverageLayer &layer,
                            bool isPolygons, int maxTriangleIndex);

    // Update MVP matrix on all patches for a layer
    void updateLayerMvp(LayerPatches &lp, const QMatrix4x4 &mvp, const QSize &viewportSize);

    // Block patches whose bounds are entirely outside the view frustum.
    // clip = projection * modelview (OpenGL clip space, before the NDC->item matrix)
    void cullLayerPatches(LayerPatches &lp, const QMatrix4x4 &clip);

    // Update MVP matrix on a single geometry node
    void updateNodeMvp(QSGGeometryNode *node, const QMatrix4x4 &mvp, const QSize &viewportSize);

    // Remove layers that no longer exist in properties
    void removeOrphanedLayers(const QHash<int, CoverageLayer> &activeLayers);
};

#endif // LAYERSNODE_H
