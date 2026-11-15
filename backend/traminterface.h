#ifndef TRAMINTERFACE_H
#define TRAMINTERFACE_H

#include <QObject>
#include <QQmlEngine>
#include <QMutex>
#include <QPointF>
#include <QColor>
#include <QPoint>
#include "simpleproperty.h"
#include "fencelinemodel.h"

class TramProperties;
class CTram;

Q_MOC_INCLUDE("tramproperties.h")

class TramInterface : public QObject
{
    Q_OBJECT
    QML_SINGLETON
    QML_ELEMENT
private:
    explicit TramInterface(QObject *parent = nullptr);
    ~TramInterface() override=default;

    TramInterface(const TramInterface &) = delete;
    TramInterface &operator=(const TramInterface &) = delete;

    static TramInterface *s_instance;
    static QMutex s_mutex;
    static bool s_cpp_created;

public:
    static TramInterface *instance();
    static TramInterface *create(QQmlEngine *qmlEngine, QJSEngine *jsEngine);

    // Simple editor properties
    SIMPLE_BINDABLE_PROPERTY(int, passes)
    SIMPLE_BINDABLE_PROPERTY(double, tramWidth)
    SIMPLE_BINDABLE_PROPERTY(double, alpha)
    SIMPLE_BINDABLE_PROPERTY(int, generateMode)
    SIMPLE_BINDABLE_PROPERTY(int, displayMode)
    SIMPLE_BINDABLE_PROPERTY(bool, isOuter)
    SIMPLE_BINDABLE_PROPERTY(double, halfWheelTrack)
    SIMPLE_BINDABLE_PROPERTY(double, toolWidth)

    // 2D viewport properties
    SIMPLE_BINDABLE_PROPERTY(double, zoom)
    SIMPLE_BINDABLE_PROPERTY(double, sX)
    SIMPLE_BINDABLE_PROPERTY(double, sY)
    SIMPLE_BINDABLE_PROPERTY(int, viewportWidth)
    SIMPLE_BINDABLE_PROPERTY(int, viewportHeight)

    // Vehicle position
    SIMPLE_BINDABLE_PROPERTY(QPoint, vehiclePoint)

    // Advanced editor properties
    SIMPLE_BINDABLE_PROPERTY(int, currentLineIndex)
    SIMPLE_BINDABLE_PROPERTY(int, lineCount)
    SIMPLE_BINDABLE_PROPERTY(QString, currentLineName)

    // Advanced designer (FormTramLine.cs) - local, not written to settings
    SIMPLE_BINDABLE_PROPERTY(int, designerPasses)
    SIMPLE_BINDABLE_PROPERTY(int, designerStartPass)

    // Cut tool (advanced designer)
    SIMPLE_BINDABLE_PROPERTY(int, cutStep)
    SIMPLE_BINDABLE_PROPERTY(QPoint, cutPtA)
    SIMPLE_BINDABLE_PROPERTY(QPoint, cutPtB)

    // Models for QML rendering
    Q_PROPERTY(FenceLineModel* boundaryLineModel READ boundaryLineModel CONSTANT)
    FenceLineModel* boundaryLineModel() const { return m_boundaryLineModel; }

    Q_PROPERTY(FenceLineModel* tramLineModel READ tramLineModel CONSTANT)
    FenceLineModel* tramLineModel() const { return m_tramLineModel; }

    Q_PROPERTY(FenceLineModel* guidanceLineModel READ guidanceLineModel CONSTANT)
    FenceLineModel* guidanceLineModel() const { return m_guidanceLineModel; }

    // Designer preview trams, not yet added to the field
    Q_PROPERTY(FenceLineModel* previewLineModel READ previewLineModel CONSTANT)
    FenceLineModel* previewLineModel() const { return m_previewLineModel; }

    // 3D field-view scene data (consumed by FieldViewItem.trams)
    Q_PROPERTY(TramProperties* properties READ properties CONSTANT)
    TramProperties* properties() const { return m_properties; }

    // Copies the live CTram geometry + display state into properties()
    void updateTramProperties(const CTram &tram);

private:
    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(TramInterface, int, m_passes, 1, &TramInterface::passesChanged)
    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(TramInterface, double, m_tramWidth, 24.0, &TramInterface::tramWidthChanged)
    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(TramInterface, double, m_alpha, 0.8, &TramInterface::alphaChanged)
    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(TramInterface, int, m_generateMode, 0, &TramInterface::generateModeChanged)
    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(TramInterface, int, m_displayMode, 0, &TramInterface::displayModeChanged)
    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(TramInterface, bool, m_isOuter, false, &TramInterface::isOuterChanged)
    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(TramInterface, double, m_halfWheelTrack, 0, &TramInterface::halfWheelTrackChanged)
    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(TramInterface, double, m_toolWidth, 0, &TramInterface::toolWidthChanged)

    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(TramInterface, double, m_zoom, 1, &TramInterface::zoomChanged)
    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(TramInterface, double, m_sX, 0, &TramInterface::sXChanged)
    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(TramInterface, double, m_sY, 0, &TramInterface::sYChanged)
    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(TramInterface, int, m_viewportWidth, 0, &TramInterface::viewportWidthChanged)
    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(TramInterface, int, m_viewportHeight, 0, &TramInterface::viewportHeightChanged)

    Q_OBJECT_BINDABLE_PROPERTY(TramInterface, QPoint, m_vehiclePoint, &TramInterface::vehiclePointChanged)

    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(TramInterface, int, m_currentLineIndex, 0, &TramInterface::currentLineIndexChanged)
    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(TramInterface, int, m_lineCount, 0, &TramInterface::lineCountChanged)
    Q_OBJECT_BINDABLE_PROPERTY(TramInterface, QString, m_currentLineName, &TramInterface::currentLineNameChanged)

    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(TramInterface, int, m_designerPasses, 2, &TramInterface::designerPassesChanged)
    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(TramInterface, int, m_designerStartPass, 0, &TramInterface::designerStartPassChanged)

    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(TramInterface, int, m_cutStep, 0, &TramInterface::cutStepChanged)
    Q_OBJECT_BINDABLE_PROPERTY(TramInterface, QPoint, m_cutPtA, &TramInterface::cutPtAChanged)
    Q_OBJECT_BINDABLE_PROPERTY(TramInterface, QPoint, m_cutPtB, &TramInterface::cutPtBChanged)

    FenceLineModel *m_boundaryLineModel;
    FenceLineModel *m_tramLineModel;
    FenceLineModel *m_guidanceLineModel;
    FenceLineModel *m_previewLineModel;
    TramProperties *m_properties = nullptr;

signals:
    // Commands from QML to C++
    void load();
    void close();
    void saveExit();
    void updateLines();

    void buildTram();
    void buildTramBnd();

    void setMode(int mode);
    void setPasses(int passes);
    void setAlpha(double alpha);

    void swapAB();
    void deleteAllTrams();

    void mouseClicked(int x, int y);
    void mouseDragged(int fromX, int fromY, int mouseX, int mouseY);

    // Advanced designer (TramLineDesigner.qml).  cycle*, addLines,
    // cancelTouch, deleteAllTrams and mouseClicked are designer-only too.
    void designerLoad();
    void designerClose();
    void designerSave();
    void designerSwapSide();
    void designerSetPasses(int passes);
    void designerSetStartPass(int startPass);
    // generateMode for the designer: 0 all, 1 lines, 2 boundary tram only
    void designerSetMode(int mode);

    void cycleForward();
    void cycleBackward();
    void addLines();
    void cancelTouch();
};

#endif // TRAMINTERFACE_H
