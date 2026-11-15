#ifndef FLAGNODE_H
#define FLAGNODE_H

#include <QSGNode>
#include <QSGGeometryNode>
#include <QMatrix4x4>
#include <QSize>
#include <QVector>

#include "flagproperties.h"

class DotsNode;
class TextNode;
class TextureFactory;

// Flag markers rendered as round points + text labels
class FlagNode : public QSGNode
{
public:
    FlagNode();
    ~FlagNode() override;

    void update(const QMatrix4x4 &mv,
                const QMatrix4x4 &p,
                const QMatrix4x4 &ndc,
                const QSize &viewportSize,
                TextureFactory *texture,
                float textSize,
                float pointScale,
                float boxOffset,
                float vehicleX,
                float vehicleY,
                FlagProperties *properties);

    // Frees all child nodes; the next update() rebuilds from scratch.
    void clearChildren();

private:
    DotsNode *m_dotsNode = nullptr;
    DotsNode *m_selDotsNode = nullptr;
    QVector<TextNode *> m_textNodes;

    // Selected-flag decorations: dashed line to the vehicle pivot
    // and a diamond box around the selected flag
    QSGGeometryNode *m_pivotLineNode = nullptr;
    QSGGeometryNode *m_diamondNode = nullptr;
    int m_lastBoxFlagId = -1;

    int m_lastCount = -1;
    int m_lastCurrent = -2;
};

#endif // FLAGNODE_H