#ifndef CPATCHES_H
#define CPATCHES_H

#include <QSharedPointer>
#include <QVector>
#include <QVector3D>
#include <QObject>
#include "vec2.h"

typedef QVector<QVector3D> PatchTriangleList;

// One saved chunk of a section/zone strip with the timestamp of every
// left/right pair, so a coverage patch can later be cut at yield-window
// boundaries.
struct PatchChunk {
    QSharedPointer<PatchTriangleList> triangles;
    QVector<qint64> times;
    int type = 0;          // 0 = section, 1 = zone
    int startSection = 0;
    int endSection = 0;
    int colorIndex = -2;   // -2 unknown (legacy), -1 zone, >=0 section
};

struct PatchBoundingBox {
    float minx;
    float miny;
    float maxx;
    float maxy;
};

class CPatches
{
public:
    //torriem: we use a QVector of QVector3D so that it's
    //more efficient to draw on openGL back buffer.

    //currently building list of patch data individual triangles
    QSharedPointer<PatchTriangleList> triangleList;
    QSharedPointer<PatchBoundingBox> triangleListBoundingBox;

    //list of the list of patch data individual triangles for that entire section activity
    QVector<QSharedPointer<PatchTriangleList>> patchList;
    QVector<QSharedPointer<PatchBoundingBox>> patchBoundingBoxList;
    // Parallel to patchList: timestamp of each left/right pair in the chunk.
    QVector<QSharedPointer<QVector<qint64>>> patchTimeList;

    //mapping
    bool isDrawing = false;

    //points in world space that start and end of section are in
    QVector3D leftPoint, rightPoint;

    int numTriangles = 0;
    int currentStartSectionNum, currentEndSectionNum;
    int newStartSectionNum, newEndSectionNum;

    CPatches();

    void TurnMappingOn(QColor section_color,
                       Vec2 rightPoint, Vec2 leftPoint,
                       qint64 timeMs = 0);
    void TurnMappingOff(QColor section_color,
                        Vec2 leftPoint,
                        Vec2 rightPoint,
                        QVector<PatchChunk> &patchSaveList,
                        qint64 timeMs = 0);
    void AddMappingPoint(QColor section_color,
                         Vec2 rightPoint, Vec2 leftPoint,
                         QVector<PatchChunk> &patchSaveList,
                         qint64 timeMs = 0);





};

#endif // CPATCHES_H
