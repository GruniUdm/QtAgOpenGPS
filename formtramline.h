#ifndef FORMTRAMLINE_H
#define FORMTRAMLINE_H

#include <QObject>
#include <QVector>
#include <QMatrix4x4>
#include <QTimer>
#include "vec3.h"
#include "vec2.h"
#include "ctrack.h"

class CBoundary;
class CTrack;
class CTram;

class FormTramLine : public QObject
{
    Q_OBJECT
protected:
    int fixX, fixY;
    bool isA = true;
    bool draw = false;
    int bndSelect = 0;
    int mode = 0;

    QVector<Vec2> gTemp;

    bool zoomToggle = false;

    // Interactive cut tool state (3-click)
    int cutStep = 0;
    Vec2 cutPtA;
    Vec2 cutPtB;

    // Regenerating the tram geometry is expensive and runs on the GUI thread.
    // setMode()/setPasses() therefore only mark it dirty and arm this
    // single-shot timer, so that holding the passes spinner (Qt auto-repeat)
    // or toggling the mode button collapses into ONE rebuild instead of dozens.
    // save()/close() call flushPendingBuild() so nothing stale is written out.
    QTimer m_pendingBuild;
    bool m_buildPending = false;
    void scheduleTramBuild();
    void flushPendingBuild();

    // FormTram.cs FormTram_FormClosing() only discards the generated trams when
    // the form is closed WITHOUT saving.  Without this flag save() would be
    // immediately undone by the close that follows it, and the 3D view would
    // stay empty until the field was reloaded.
    bool isSaving = false;

    // ---- Advanced designer (port of FormTramLine.cs) ----
    // Private copy of the visible AB/Curve tracks.  isVisible is reused as the
    // "build on the other side" flag, exactly like the original, so the real
    // tracks are never modified by the designer.
    QVector<CTrk> dTemp;
    int dIndx = -1;
    int dPasses = 2;
    int dStartPass = 0;

    // preview trams (white), only moved into tram->tramList by addLines()
    QVector<QVector<Vec2>> dTramList;

    // tram state when the designer was opened, restored on cancel
    QVector<QVector<Vec2>> dSavedTramList;
    QVector<Vec2> dSavedBndOuter;
    QVector<Vec2> dSavedBndInner;
    int dSavedDisplayMode = 0;

    QTimer m_pendingPreview;
    void schedulePreviewBuild();

    void designerBuild();
    void designerBuildAB();
    void designerBuildCurve();
    void designerResetStartNum();
    void designerPublish();
    void populateGuidanceModel();
    void populatePreviewModel();

    QVector3D mouseClickToField(int mouseX, int mouseY);

    void setup_matrices(QMatrix4x4 &modelview, QMatrix4x4 &projection);

    void populateBoundaryModel();
    void populateTramModel();

    // Push the live CTram geometry/display state into the scene-graph
    // TramProperties so the 3D field view (QSG) redraws immediately,
    // without waiting for the next GPS fix.
    void pushToSceneGraph();

public:
    CBoundary *bnd = nullptr;
    CTrack *track = nullptr;
    CTram *tram = nullptr;

    explicit FormTramLine(QObject *parent = nullptr);

public slots:
    void load_tramline();
    void update_lines();
    void update_tramlines();
    void update_vehicle_position();
    void close();
    void save();

    void buildTram();
    void buildTramBnd();

    void setMode(int mode);
    void setPasses(int passes);
    void setAlpha(double alpha);

    void swapAB();
    void deleteAllTrams();

    void mouseClicked(int mouseX, int mouseY);
    void mouseDragged(int fromX, int fromY, int mouseX, int mouseY);

    void cycleForward();
    void cycleBackward();
    void addLines();
    void cancelTouch();

    void designerLoad();
    void designerClose();
    void designerSave();
    void designerSwapSide();
    void designerSetPasses(int passes);
    void designerSetStartPass(int startPass);
    void designerSetMode(int mode);

signals:
    void timedMessageBox(int, QString, QString);
    void saveTram();
};

#endif // FORMTRAMLINE_H