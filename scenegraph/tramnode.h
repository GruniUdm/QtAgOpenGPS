#ifndef TRAMNODE_H
#define TRAMNODE_H

#include <QVector>
#include <QSGNode>
#include <QString>
#include <QSGGeometryNode>

#include "tramproperties.h"

// Tram lines + tram boundary rings rendered as thick, screen-space-width lines
class TramNode : public QSGNode
{
public:
    TramNode();
    ~TramNode() override;

    void update(const QMatrix4x4 &mv,
                const QMatrix4x4 &p,
                const QMatrix4x4 &ndc,
                const QSize &viewportSize,
                int lineWidth,
                TramProperties *properties);

    // Frees all child geometry nodes; next update() rebuilds from scratch.
    void clearChildren();

private:
    QSGGeometryNode *m_bndOuterNode = nullptr;
    QSGGeometryNode *m_bndInnerNode = nullptr;
    QVector<QSGGeometryNode *> m_lineNodes;

    int m_lastLineCount = 0;
    quint32 m_lastFingerprint = 0;
    // Thick black pass, drawn underneath the coloured cores
    QVector<QSGGeometryNode *> m_casingNodes;

    void updateThickLineNode(QSGGeometryNode *node,
                             const QMatrix4x4 &mvp,
                             const QSize &viewportSize,
                             int lineWidth,
                             const QColor &color);
};

#endif // TRAMNODE_H