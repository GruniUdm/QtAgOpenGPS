// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
//
// Coverage layer data types for scene graph rendering
// Used by LayersNode and LayerService

#ifndef LAYERTYPES_H
#define LAYERTYPES_H

#include <QVector3D>
#include <QColor>
#include <QRectF>
#include <QString>
#include <QVector>
#include <QHash>

// ============================================================================
// SectionPending - Pending vertices for triangle strip building per section
// ============================================================================

struct SectionPending {
    QVector3D prevLeft;      // Previous left vertex
    QVector3D prevRight;     // Previous right vertex
    QColor color;            // Section color
    bool hasPrevious = false; // Do we have previous vertices to form triangles with?

    // Reset to initial state
    void reset() {
        hasPrevious = false;
    }
};

// ============================================================================
// CoverageTriangle - Single triangle with vertices and color
// ============================================================================

struct CoverageTriangle {
    QVector3D v0, v1, v2;   // Three vertices of the triangle
    QColor color;            // Per-triangle color (flat shading) - what is rendered
    // Yield lives in the coverage triangles: baseColor is the section colour
    // used when yield display is off, yieldColor is the value's colour and is
    // invalid for triangles without yield data. t is the creation time (ms
    // since epoch) so a delayed measurement window can recolour exactly the
    // triangles it covers, without a second "Yield" layer.
    QColor baseColor;
    QColor yieldColor;
    qint64 t = 0;

    // Default constructor
    CoverageTriangle() = default;

    // Convenience constructor
    CoverageTriangle(const QVector3D &vertex0, const QVector3D &vertex1,
                     const QVector3D &vertex2, const QColor &c, qint64 timeMs = 0)
        : v0(vertex0), v1(vertex1), v2(vertex2), color(c),
          baseColor(c), t(timeMs) {}

    // Pick the colour to render from the layer-wide yield switch
    void applyColors(bool yieldOn) {
        color = (yieldOn && yieldColor.isValid()) ? yieldColor : baseColor;
    }

    // Calculate bounding box for spatial queries
    QRectF boundingBox() const {
        float minX = qMin(qMin(v0.x(), v1.x()), v2.x());
        float maxX = qMax(qMax(v0.x(), v1.x()), v2.x());
        float minY = qMin(qMin(v0.y(), v1.y()), v2.y());
        float maxY = qMax(qMax(v0.y(), v1.y()), v2.y());
        return QRectF(minX, minY, maxX - minX, maxY - minY);
    }
};

// ============================================================================
// ZonePending - Pending vertices for triangle strip building per zone
// ============================================================================

struct ZonePending {
    int startSection = -1;               // Start section of this zone
    int endSection = -1;                 // End section of this zone
    QVector3D prevLeft;                 // Previous left vertex
    QVector3D prevRight;                // Previous right vertex
    QColor color;                        // Zone color
    bool hasPrevious = false;            // Do we have previous vertices?

    void reset() {
        startSection = -1;
        endSection = -1;
        hasPrevious = false;
    }
};

// ============================================================================
// CoverageLayer - A collection of triangles with visibility and alpha
// ============================================================================

struct CoverageLayer {
    int id = -1;                        // Unique layer identifier
    QString name;                       // Human-readable layer name
    QVector<CoverageTriangle> triangles; // Committed triangle data
    QVector<SectionPending> pendingSections; // Per-section pending vertices
    QVector<ZonePending> pendingZones;  // Per-zone pending vertices
    // Display-only quads from the last committed edge to the tool's current
    // edge, so coverage follows the tool smoothly between mapping points
    // (AOG: "the follow up to sections patches"). Rebuilt every fix, never
    // committed, saved or counted in the worked area.
    QVector<CoverageTriangle> liveTriangles;
    float alpha = 1.0f;               // Layer-level alpha (AOG default)
    bool visible = true;                // Layer visibility
    int zOrder = 0;                     // Layer stacking order (higher drawn on top)
    QRectF boundingBox;                 // Cached bounding box for spatial queries

    // Yield display switch for this layer: when on, triangles that have yield
    // data render with yieldColor, everything else with baseColor. Toggling it
    // recolours the existing triangles - no reload, no second layer.
    bool yieldColorsOn = false;
    // Triangle range whose colours changed and whose patch nodes must be
    // rebuilt by the render thread. mutable: cleared by LayersNode::update().
    mutable int colorDirtyFrom = -1;
    mutable int colorDirtyTo = -1;

    void markColorsDirty(int from, int to) const {
        if (from > to) return;
        if (colorDirtyFrom < 0 || from < colorDirtyFrom) colorDirtyFrom = from;
        if (to > colorDirtyTo) colorDirtyTo = to;
    }

    void clearColorDirty() const {
        colorDirtyFrom = -1;
        colorDirtyTo = -1;
    }

    // Live path: give every triangle created in [fromMs, toMs] its yield
    // colour. The newest triangles are at the end and the window is always
    // yield_delayTime behind them, so the scan is short. Entries without a
    // timestamp (rows saved before capture_ms existed) are skipped.
    int applyYieldColorRange(qint64 fromMs, qint64 toMs, const QColor &yieldColor) {
        if (fromMs > toMs) qSwap(fromMs, toMs);
        int changed = 0;
        int firstChanged = -1, lastChanged = -1;
        for (int i = triangles.size() - 1; i >= 0; --i) {
            CoverageTriangle &tri = triangles[i];
            if (tri.t <= 0) continue;         // unknown time: never part of a window
            if (tri.t > toMs) continue;       // newer than the window
            if (tri.t < fromMs) break;        // older: done
            tri.yieldColor = yieldColor;
            tri.applyColors(yieldColorsOn);
            if (firstChanged < 0) firstChanged = i;
            lastChanged = i;
            ++changed;
        }
        if (firstChanged >= 0) markColorsDirty(firstChanged, lastChanged);
        return changed;
    }

    // Loaded path: triangles carry capture_ms as their timestamp, so one pass
    // with a capture_ms -> colour map recolours the whole inherited map
    // without any ordering assumption (patches without data have t = 0).
    int applyYieldColorsByTimestamp(const QHash<qint64, QColor> &colorsByTs) {
        if (colorsByTs.isEmpty()) return 0;
        int changed = 0;
        int firstChanged = -1, lastChanged = -1;
        for (int i = 0; i < triangles.size(); ++i) {
            CoverageTriangle &tri = triangles[i];
            if (tri.t <= 0) continue;
            const auto it = colorsByTs.constFind(tri.t);
            if (it == colorsByTs.constEnd()) continue;
            tri.yieldColor = it.value();
            tri.applyColors(yieldColorsOn);
            if (firstChanged < 0) firstChanged = i;
            lastChanged = i;
            ++changed;
        }
        if (firstChanged >= 0) markColorsDirty(firstChanged, lastChanged);
        return changed;
    }

    // Recolour every triangle after the yield toggle; marks the whole layer
    // dirty so the render thread rebuilds its patch nodes once.
    void setYieldColorsOn(bool on) {
        if (yieldColorsOn == on) return;
        yieldColorsOn = on;
        for (CoverageTriangle &tri : triangles) tri.applyColors(on);
        for (CoverageTriangle &tri : liveTriangles) tri.applyColors(on);
        if (!triangles.isEmpty()) markColorsDirty(0, triangles.size() - 1);
    }

    // Default constructor
    CoverageLayer() = default;

    // Constructor with id and name
    CoverageLayer(int layerId, const QString &layerName)
        : id(layerId), name(layerName) {}

    // Configure for a given number of sections
    // Also configures zones (max possible is sectionCount/2 + 1 for alternating pattern)
    void configureSections(int count) {
        flushPendingSections();
        pendingSections.resize(count);
        for (SectionPending &section : pendingSections) {
            section.reset();
        }
        // Resize zones array for worst case (alternating pattern)
        int maxZones = (count > 0) ? (count + 1 / 3) : 1;
        pendingZones.resize(maxZones);
        for (ZonePending &zone : pendingZones) {
            zone.reset();
        }
    }

    // Flush all pending sections (reset hasPrevious flags)
    void flushPendingSections() {
        liveTriangles.clear();
        for (SectionPending &section : pendingSections) {
            section.reset();
        }
        for (ZonePending &zone : pendingZones) {
            zone.reset();
        }
    }

    // Flush a single pending section (when one section turns off)
    void flushPendingSection(int sectionIndex) {
        liveTriangles.clear(); // rebuilt on the next fix from the remaining pending edges
        if (sectionIndex >= 0 && sectionIndex < pendingSections.size()) {
            pendingSections[sectionIndex].reset();
        }
        for (ZonePending &zone : pendingZones) {
            if (zone.startSection == sectionIndex || zone.endSection == sectionIndex) {
                zone.reset();
            }
        }
    }

    int addZoneVertices(int zoneIndex, int startSection, int endSection,
                        const QVector3D &left, const QVector3D &right,
                        const QColor &color, qint64 timeMs = 0) {
        if (zoneIndex < 0 || zoneIndex >= pendingZones.size()) {
            // Resize if needed
            if (zoneIndex >= 0) {
                pendingZones.resize(zoneIndex + 1); // нужно внимание!!!
            } else {
                return 0;
            }
        }

        ZonePending &zone = pendingZones[zoneIndex];

        if (!zone.hasPrevious) {
            // First pair of vertices - just store them
            zone.prevLeft = left;
            zone.prevRight = right;
            zone.startSection = startSection;
            zone.endSection = endSection;
            zone.color = color;
            zone.hasPrevious = true;
            return 0;
        }

        // Create triangles forming a quad (same pattern as section vertices)
        CoverageTriangle tri1(zone.prevLeft, zone.prevRight, left, color, timeMs);
        CoverageTriangle tri2(left, zone.prevRight, right, color, timeMs);

        triangles.append(tri1);
        triangles.append(tri2);

        // Update previous vertices
        zone.prevLeft = left;
        zone.prevRight = right;
        zone.startSection = startSection;
        zone.endSection = endSection;
        zone.color = color;

        return 2;
    }

    // Add two vertices for a section (like triangle strip)
    // Returns number of triangles added (0 or 2)
    int addSectionVertices(int sectionIndex, const QVector3D &left,
                           const QVector3D &right, const QColor &color,
                           qint64 timeMs = 0) {
        if (sectionIndex < 0 || sectionIndex >= pendingSections.size()) {
            return 0;
        }

        SectionPending &section = pendingSections[sectionIndex];

        if (!section.hasPrevious) {
            // First pair of vertices - just store them
            section.prevLeft = left;
            section.prevRight = right;
            section.color = color;
            section.hasPrevious = true;
            return 0;
        }

        // We have previous vertices - create 2 triangles forming a quad
        // Quad: prevLeft -- left
        //       |       \   |
        //       |        \  |
        //       prevRight - right
        //
        // Triangle 1: prevLeft, prevRight, left
        // Triangle 2: left, prevRight, right

        CoverageTriangle tri1(section.prevLeft, section.prevRight, left, color, timeMs);
        CoverageTriangle tri2(left, section.prevRight, right, color, timeMs);

        triangles.append(tri1);
        triangles.append(tri2);

        // Update previous vertices for next strip segment
        section.prevLeft = left;
        section.prevRight = right;
        section.color = color;

        return 2;
    }

    // Live quad from a zone's last committed edge to the tool's current edge
    void addLiveZoneVertices(int zoneIndex, const QVector3D &left,
                             const QVector3D &right, const QColor &color) {
        if (zoneIndex < 0 || zoneIndex >= pendingZones.size() || !pendingZones[zoneIndex].hasPrevious)
            return;
        const ZonePending &zone = pendingZones[zoneIndex];
        liveTriangles.append(CoverageTriangle(zone.prevLeft, zone.prevRight, left, color));
        liveTriangles.append(CoverageTriangle(left, zone.prevRight, right, color));
    }

    // Live quad from a section's last committed edge to the tool's current edge
    void addLiveSectionVertices(int sectionIndex, const QVector3D &left,
                                const QVector3D &right, const QColor &color) {
        if (sectionIndex < 0 || sectionIndex >= pendingSections.size() || !pendingSections[sectionIndex].hasPrevious)
            return;
        const SectionPending &section = pendingSections[sectionIndex];
        liveTriangles.append(CoverageTriangle(section.prevLeft, section.prevRight, left, color));
        liveTriangles.append(CoverageTriangle(left, section.prevRight, right, color));
    }

    // Update bounding box from all triangles
    void updateBoundingBox() {
        if (triangles.isEmpty()) {
            boundingBox = QRectF();
            return;
        }

        float minX = std::numeric_limits<float>::max();
        float maxX = std::numeric_limits<float>::lowest();
        float minY = std::numeric_limits<float>::max();
        float maxY = std::numeric_limits<float>::lowest();

        for (const CoverageTriangle &tri : triangles) {
            minX = qMin(minX, qMin(qMin(tri.v0.x(), tri.v1.x()), tri.v2.x()));
            maxX = qMax(maxX, qMax(qMax(tri.v0.x(), tri.v1.x()), tri.v2.x()));
            minY = qMin(minY, qMin(qMin(tri.v0.y(), tri.v1.y()), tri.v2.y()));
            maxY = qMax(maxY, qMax(qMax(tri.v0.y(), tri.v1.y()), tri.v2.y()));
        }

        boundingBox = QRectF(minX, minY, maxX - minX, maxY - minY);
    }

    // Check if layer bounds intersect with given area
    bool intersects(const QRectF &area) const {
        return boundingBox.intersects(area);
    }

    // Get triangles within a given area (simple linear scan)
    QVector<CoverageTriangle> getTrianglesInArea(const QRectF &area) const {
        QVector<CoverageTriangle> result;
        for (const CoverageTriangle &tri : triangles) {
            if (tri.boundingBox().intersects(area)) {
                result.append(tri);
            }
        }
        return result;
    }
};

#endif // LAYERTYPES_H
