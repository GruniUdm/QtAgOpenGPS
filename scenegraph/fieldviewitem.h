// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
//
// Scene graph-based field view renderer using native Qt scene graph nodes

#ifndef FIELDVIEWITEM_H
#define FIELDVIEWITEM_H

#include <QQuickItem>
#include <QMatrix4x4>
#include <QSGNode>
#include <QSGGeometryNode>
#include <QSGTransformNode>
#include <QtQml/qqmlregistration.h>
#include <QProperty>
#include <QBindable>
#include <QColor>

// Forward declarations for AOG classes
class CVehicle;
class CBoundary;
class CCamera;
class Backend;
class SettingsManager;

// Forward declarations for node classes
class FieldSurfaceNode;
class GridNode;
class BoundariesNode;
class VehicleNode;
class ToolsNode;
class TracksNode;
class TramNode;
class LayersNode;
class RecordedPathNode;
class ContourNode;
class FlagNode;

class CameraProperties;
class GridProperties;
class FieldSurfaceProperties;
class VehicleProperties;
class ToolsProperties;
class BoundariesProperties;
class TracksProperties;
class TramProperties;
class RecordedPathProperties;
class LayersProperties;
class ContourProperties;
class TextureFactory;
class FlagProperties;

Q_MOC_INCLUDE("cameraproperties.h")
Q_MOC_INCLUDE("gridproperties.h")
Q_MOC_INCLUDE("fieldsurfaceproperties.h")
Q_MOC_INCLUDE("vehicleproperties.h")
Q_MOC_INCLUDE("toolsproperties.h")
Q_MOC_INCLUDE("boundariesproperties.h")
Q_MOC_INCLUDE("tracksproperties.h")
Q_MOC_INCLUDE("tramproperties.h")
Q_MOC_INCLUDE("layersproperties.h")
Q_MOC_INCLUDE("recordedpathproperties.h")

// ============================================================================
// FieldViewNode - Root node for the field view scene graph
// ============================================================================

class FieldViewNode : public QSGTransformNode
{
public:
    FieldViewNode();
    ~FieldViewNode();

    // Child nodes for different render layers (rendered back to front)
    FieldSurfaceNode *fieldSurfaceNode = nullptr;
    GridNode *gridNode = nullptr;
    TracksNode *tracksNode =nullptr;
    TramNode *tramNode = nullptr;
    RecordedPathNode *recordedPathNode = nullptr;
    BoundariesNode *boundaryNode = nullptr;
    LayersNode *layersNode = nullptr;     // Coverage layers (triangles)
    QSGNode *guidanceNode = nullptr;     // Guidance lines (not yet refactored)
    VehicleNode *vehicleNode = nullptr;
    ToolsNode *toolsNode = nullptr;
    QSGNode *uiNode = nullptr;           // UI overlays (markers, flags)
    FlagNode *flagNode = nullptr;        // Flag markers (points + labels)
};

// ============================================================================
// FieldViewItem - Main QQuickItem for field rendering
// ============================================================================

class FieldViewItem : public QQuickItem
{
    Q_OBJECT
    QML_ELEMENT

    // ===== Camera/View Properties - Grouped for QML access (camera.zoom, camera.x, etc.) =====
    Q_PROPERTY(CameraProperties* camera READ camera CONSTANT)
    Q_PROPERTY(GridProperties* grid READ grid CONSTANT)
    Q_PROPERTY(FieldSurfaceProperties* fieldSurface READ fieldSurface CONSTANT)
    Q_PROPERTY(VehicleProperties* vehicle READ vehicle WRITE setVehicle NOTIFY vehicleChanged)
    Q_PROPERTY(ToolsProperties* tools READ tools WRITE setTools NOTIFY toolsChanged)
    Q_PROPERTY(BoundariesProperties* boundaries READ boundaries WRITE setBoundaries NOTIFY boundariesChanged)
    Q_PROPERTY(TracksProperties* tracks READ tracks WRITE setTracks NOTIFY tracksChanged)
    Q_PROPERTY(TramProperties* trams READ trams WRITE setTrams NOTIFY tramsChanged)
    Q_PROPERTY(LayersProperties* layers READ layers WRITE setLayers NOTIFY layersChanged)
    Q_PROPERTY(RecordedPathProperties* recordedPath READ recordedPath WRITE setRecordedPath NOTIFY recordedPathChanged)

    // ===== Rendering State Properties =====
    Q_PROPERTY(bool showCoverage READ showCoverage WRITE setShowCoverage NOTIFY showCoverageChanged BINDABLE bindableShowCoverage)
    Q_PROPERTY(bool showGuidance READ showGuidance WRITE setShowGuidance NOTIFY showGuidanceChanged BINDABLE bindableShowGuidance)

    // ===== Vehicle Screen Position Properties (for click detection)
    Q_PROPERTY(double vehicleScreenX READ vehicleScreenX NOTIFY vehicleScreenPosChanged)
    Q_PROPERTY(double vehicleScreenY READ vehicleScreenY NOTIFY vehicleScreenPosChanged)
    Q_PROPERTY(double vehicleScreenLeft READ vehicleScreenLeft NOTIFY vehicleScreenPosChanged)
    Q_PROPERTY(double vehicleScreenTop READ vehicleScreenTop NOTIFY vehicleScreenPosChanged)
    Q_PROPERTY(double vehicleScreenWidth READ vehicleScreenWidth NOTIFY vehicleScreenPosChanged)
    Q_PROPERTY(double vehicleScreenHeight READ vehicleScreenHeight NOTIFY vehicleScreenPosChanged)

    // ===== Color Properties =====
    Q_PROPERTY(QColor guidanceColor READ guidanceColor WRITE setGuidanceColor NOTIFY guidanceColorChanged BINDABLE bindableGuidanceColor)
    Q_PROPERTY(QColor backgroundColor READ backgroundColor WRITE setBackgroundColor NOTIFY backgroundColorChanged BINDABLE bindableBackgroundColor)

    // True while a pan drag has moved far enough to be considered a drag rather
    // than a click. Lets the QML mouse area suppress click handling (flag marks)
    // after the user has panned the map.
    Q_PROPERTY(bool panDragged READ panDragged NOTIFY panDraggedChanged)

public:
    explicit FieldViewItem(QQuickItem *parent = nullptr);
    ~FieldViewItem() override;

    // ===== Property Groups Accessors =====
    CameraProperties* camera() const;
    GridProperties * grid() const;
    FieldSurfaceProperties* fieldSurface() const;
    VehicleProperties* vehicle() const;
    void setVehicle(VehicleProperties *vehicle);
    ToolsProperties* tools() const;
    void setTools(ToolsProperties *tools);
    BoundariesProperties* boundaries() const;
    void setBoundaries(BoundariesProperties *boundaries);
    TracksProperties* tracks() const;
    void setTracks(TracksProperties *tracks);
    TramProperties* trams() const;
    void setTrams(TramProperties *trams);
    LayersProperties* layers() const;
    void setLayers(LayersProperties *layers);
    RecordedPathProperties* recordedPath() const;
    void setRecordedPath(RecordedPathProperties* recordedPath);


    // ===== Visibility Property Accessors =====
    bool showCoverage() const;
    void setShowCoverage(bool value);
    QBindable<bool> bindableShowCoverage();

    bool showGuidance() const;
    void setShowGuidance(bool value);
    QBindable<bool> bindableShowGuidance();

    // ===== Color Property Accessors =====
    QColor guidanceColor() const;
    void setGuidanceColor(const QColor &color);
    QBindable<QColor> bindableGuidanceColor();

    QColor backgroundColor() const;
    void setBackgroundColor(const QColor &color);
    QBindable<QColor> bindableBackgroundColor();

    // ===== Vehicle Screen Position =====
    double vehicleScreenX() const { return m_vehicleScreenX; }
    double vehicleScreenY() const { return m_vehicleScreenY; }
    double vehicleScreenLeft() const { return m_vehicleScreenLeft; }
    double vehicleScreenTop() const { return m_vehicleScreenTop; }
    double vehicleScreenWidth() const { return m_vehicleScreenWidth; }
    double vehicleScreenHeight() const { return m_vehicleScreenHeight; }

    // ===== Pan Drag State =====
    bool panDragged() const { return m_panDragged; }

    // ===== Public Methods =====
    Q_INVOKABLE void requestUpdate();  // Call this instead of update() to also sync singleton data
    Q_INVOKABLE void updateVehicle();
    Q_INVOKABLE void updateTools();
    Q_INVOKABLE void updateGrid();
    Q_INVOKABLE void updateBoundary();
    Q_INVOKABLE void markLayersDirty();
    Q_INVOKABLE void markRecordedPathDirty();

    // ===== Map Panning (called from the QML mouse area, item-local pixels) =====
    Q_INVOKABLE void panBegin(double px, double py);
    Q_INVOKABLE void panMove(double px, double py);
    Q_INVOKABLE void panEnd();
    Q_INVOKABLE void resetPan();

signals:
    // Property group signals
    void vehicleChanged();
    void toolsChanged();
    void boundariesChanged();
    void tracksChanged();
    void tramsChanged();
    void layersChanged();
    void recordedPathChanged();

    // Vehicle screen position signal
    void vehicleScreenPosChanged();

    // Visibility signals
    void showCoverageChanged();
    void showGuidanceChanged();

    // Color signals
    void boundaryColorChanged();
    void guidanceColorChanged();
    void backgroundColorChanged();

    // Pan drag signal
    void panDraggedChanged();

protected:
    // ===== Core Scene Graph Methods =====
    void updatePolish() override;  // Runs on GUI thread before rendering
    QSGNode *updatePaintNode(QSGNode *oldNode, UpdatePaintNodeData *) override;
    void releaseResources() override;  // Called while GL context still valid

private:
    // ===== Node Update Methods (for nodes not yet refactored) =====
    void updateCoverageNode(FieldViewNode *rootNode);
    void updateGuidanceNode(FieldViewNode *rootNode);

    // ===== Matrix Building =====
    QMatrix4x4 buildNdcMatrix() const;
    QMatrix4x4 buildProjectionMatrix() const;
    QMatrix4x4 buildViewMatrix() const;

    // Unprojects an item-local pixel (y down) onto the field plane (z = 0) using
    // the exact matrices the renderer uses, so panning stays correct under
    // camera yaw (heading follow) and pitch (3D tilt). Returns false when the ray
    // misses the plane (e.g. above the horizon) so callers can fall back.
    bool screenPointToField(double px, double py, QVector3D *out) const;

    // ===== Pan Drag State =====
    bool m_panActive = false;
    bool m_panDragged = false;
    double m_panFromX = 0.0;
    double m_panFromY = 0.0;
    double m_panPressX = 0.0;
    double m_panPressY = 0.0;

    // ===== Dirty Tracking =====
    bool m_fieldSurfaceDirty = true;
    bool m_vehicleDirty = true;
    bool m_vehicleTexturesDirty = false; // brand/type changed: reload textures in sync
    bool m_toolsDirty = true;
    bool m_boundaryDirty = true;
    bool m_coverageDirty = true;
    bool m_guidanceDirty = true;
    bool m_gridDirty = true;
    bool m_tracksDirty = true;
    bool m_tramsDirty = true;
    bool m_recordedPathDirty = true;
    bool m_layersDirty = true;
    bool m_flagsDirty = true;

    // ===== Current MVP Matrix (set each frame for materials) =====
    QMatrix4x4 m_currentMv;
    QMatrix4x4 m_currentP;
    QMatrix4x4 m_currentNcd;

    // ===== Texture Factory =====
    TextureFactory *m_textureFactory = nullptr;

    // ===== Singleton Access (cached for thread safety) =====
    // These are populated in updatePaintNode from the main thread
    struct RenderData {
        // Vehicle position
        double vehicleX = 0;
        double vehicleY = 0;
        double vehicleHeading = 0;
        double steerAngle = 0;
        bool isOutOfBounds = false;
        int lineWidth = 1;

        // Boundary data
        QVector<QVector<QVector3D>> boundaries;

        // Coverage data
        QVector<QVector3D> coverageVertices;
        QVector<QColor> coverageColors;

        // Guidance data
        QVector<QVector3D> guidanceLine;
        bool hasGuidance = false;
    };
    RenderData m_renderData;

    // ===== Vehicle Screen Position (computed in updatePolish) =====
    double m_vehicleScreenX = 0;
    double m_vehicleScreenY = 0;
    double m_vehicleScreenLeft = 0;
    double m_vehicleScreenTop = 0;
    double m_vehicleScreenWidth = 0;
    double m_vehicleScreenHeight = 0;

    // ===== Grouped Property Objects =====
    CameraProperties *m_camera = nullptr;
    GridProperties *m_grid = nullptr;
    FieldSurfaceProperties *m_fieldSurface = nullptr;
    VehicleProperties *m_vehicle = nullptr;
    ToolsProperties *m_tools = nullptr;
    BoundariesProperties *m_boundaries = nullptr;
    TracksProperties *m_tracks = nullptr;
    TramProperties *m_trams = nullptr;
    RecordedPathProperties *m_recordedPath = nullptr;
    LayersProperties *m_layers = nullptr;
    FlagProperties *m_flags = nullptr;

    // ===== Qt 6.8 Q_OBJECT_BINDABLE_PROPERTY Members =====
    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(FieldViewItem, bool, m_showCoverage, true, &FieldViewItem::showCoverageChanged)
    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(FieldViewItem, bool, m_showGuidance, true, &FieldViewItem::showGuidanceChanged)

    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(FieldViewItem, QColor, m_guidanceColor, QColor(0, 255, 0), &FieldViewItem::guidanceColorChanged)
    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(FieldViewItem, QColor, m_backgroundColor, QColor(69, 102, 179), &FieldViewItem::backgroundColorChanged)  // Day sky blue
};

#endif // FIELDVIEWITEM_H
