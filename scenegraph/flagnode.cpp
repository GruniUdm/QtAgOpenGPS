// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
//
// Flag node - renders field flag markers as round points + text labels

#include "flagnode.h"
#include "dotsnode.h"
#include "textnode.h"
#include "texturefactory.h"
#include "aoggeometry.h"
#include "thicklinematerial.h"
#include "dashedthicklinematerial.h"
#include "glm.h"

#include <QSGGeometryNode>

static QColor flagColor(int color)
{
    switch (color) {
    case 1: return QColor::fromRgbF(0.0f, 1.0f, 0.0f, 1.0f); // green
    case 2: return QColor::fromRgbF(1.0f, 1.0f, 0.0f, 1.0f); // yellow
    default: return QColor::fromRgbF(1.0f, 0.0f, 0.0f, 1.0f); // red
    }
}

FlagNode::FlagNode() {}

FlagNode::~FlagNode() {}

void FlagNode::clearChildren()
{
    while (childCount() > 0) {
        QSGNode *child = firstChild();
        removeChildNode(child);
        delete child;
    }
    m_dotsNode = nullptr;
    m_selDotsNode = nullptr;
    m_textNodes.clear();
    m_pivotLineNode = nullptr;
    m_diamondNode = nullptr;
    m_lastBoxFlagId = -1;
    m_lastCount = -1;
    m_lastCurrent = -2;
}

void FlagNode::update(const QMatrix4x4 &mv,
                      const QMatrix4x4 &p,
                      const QMatrix4x4 &ndc,
                      const QSize &viewportSize,
                      TextureFactory *texture,
                      float textSize,
                      float pointScale,
                      float boxOffset,
                      float vehicleX,
                      float vehicleY,
                      FlagProperties *properties)
{
    const FlagPointList &flags = properties->flags();
    int cur = properties->currentFlag();

    // Scale the marker dots with zoom: ~1.0 at the default cam distance (75 m),
    // smaller when zoomed out, larger when zoomed in.
    float scale = qBound(0.3f, pointScale, 4.0f);
    const float dotSize = glm::dp(8.0f * scale);
    const float selectedSize = glm::dp(11.0f * scale);
    const float selectedRingSize = glm::dp(14.0f * scale);

    if (m_lastCount != flags.count() || m_lastCurrent != cur) {
        clearChildren();

        m_dotsNode = new DotsNode();
        m_selDotsNode = new DotsNode();

        for (const FlagPoint &fp : flags) {
            QVector3D pt(static_cast<float>(fp.easting),
                         static_cast<float>(fp.northing), 0.0f);

            bool sel = (cur > 0 && fp.id == cur);
            if (sel) {
                // white backing + bigger dot marks the currently selected flag
                m_selDotsNode->addDot(pt, QColor::fromRgbF(1, 1, 1, 1), selectedRingSize);
                m_dotsNode->addDot(pt, flagColor(fp.color), selectedSize);
            } else {
                m_dotsNode->addDot(pt, flagColor(fp.color), dotSize);
            }

            if (texture) {
                QString label = fp.notes.isEmpty() ? QString::number(fp.id) : fp.notes;
                m_textNodes.append(new TextNode(texture, label, textSize));
            } else {
                m_textNodes.append(nullptr);
            }
        }

        m_dotsNode->build();
        appendChildNode(m_dotsNode);
        m_selDotsNode->build();
        appendChildNode(m_selDotsNode);

        for (TextNode *tn : m_textNodes) {
            if (tn)
                appendChildNode(tn);
        }

        m_lastCount = flags.count();
        m_lastCurrent = cur;
    }

    const QMatrix4x4 mvp = ndc * p * mv;

    if (m_dotsNode)
        m_dotsNode->updateUniforms(mvp, viewportSize);
    if (m_selDotsNode)
        m_selDotsNode->updateUniforms(mvp, viewportSize);

    for (int i = 0; i < m_textNodes.count() && i < flags.count(); i++) {
        TextNode *tn = m_textNodes[i];
        if (!tn)
            continue;
        const FlagPoint &fp = flags[i];
        QMatrix4x4 flagMv = mv;
        flagMv.translate(static_cast<float>(fp.easting),
                         static_cast<float>(fp.northing), 0.0f);
        tn->updateUniforms(ndc * p * flagMv, viewportSize, flagColor(fp.color), true);
    }

    // ----- Selected-flag decorations: dashed line to the pivot + diamond box -----
    const FlagPoint *selected = nullptr;
    if (cur > 0) {
        for (const FlagPoint &fp : flags) {
            if (fp.id == cur) { selected = &fp; break; }
        }
    }

    if (!selected) {
        if (m_pivotLineNode) {
            removeChildNode(m_pivotLineNode);
            delete m_pivotLineNode;
            m_pivotLineNode = nullptr;
        }
        if (m_diamondNode) {
            removeChildNode(m_diamondNode);
            delete m_diamondNode;
            m_diamondNode = nullptr;
        }
        m_lastBoxFlagId = -1;
    } else {
        const QVector3D flagPos(static_cast<float>(selected->easting),
                                static_cast<float>(selected->northing), 0.0f);

        // Dashed line from the vehicle pivot to the selected flag.
        // Follows the vehicle every frame, so geometry is updated continuously.
        {
            QVector<QVector3D> toPivot = {
                QVector3D(vehicleX, vehicleY, 0.0f),
                flagPos
            };

            if (!m_pivotLineNode) {
                m_pivotLineNode = new QSGGeometryNode();
                m_pivotLineNode->setGeometry(AOGGeometry::createDashedThickLineGeometry(toPivot));
                m_pivotLineNode->setFlag(QSGNode::OwnsGeometry);
                auto *material = new DashedThickLineMaterial();
                m_pivotLineNode->setMaterial(material);
                m_pivotLineNode->setFlag(QSGNode::OwnsMaterial);
                appendChildNode(m_pivotLineNode);
                m_pivotLineNode->markDirty(QSGNode::DirtyGeometry);
            } else {
                QSGGeometry *geo = m_pivotLineNode->geometry();
                geo->allocate(4); // 2 segments -> (2-1)*4 + (2-2)*2 = 4 verts
                AOGGeometry::updateDashedThickLineGeometry(
                    static_cast<DashedThickLineVertex *>(geo->vertexData()), toPivot);
                m_pivotLineNode->markDirty(QSGNode::DirtyGeometry);
            }

            auto *material = static_cast<DashedThickLineMaterial *>(m_pivotLineNode->material());
            material->setMvpMatrix(mvp);
            material->setViewportSize(viewportSize);
            material->setLineWidth(glm::dp(2.0f));
            material->setColor(QColor::fromRgbF(0.930f, 0.72f, 0.32f));
        }

        // Diamond box around the selected flag (rebuilt only when selection changes)
        if (m_lastBoxFlagId != selected->id) {
            const double off = boxOffset;
            QVector<QVector3D> boxPts = {
                {flagPos.x(), flagPos.y() + static_cast<float>(off), 0.0f},
                {flagPos.x() - static_cast<float>(off), flagPos.y(), 0.0f},
                {flagPos.x(), flagPos.y() - static_cast<float>(off), 0.0f},
                {flagPos.x() + static_cast<float>(off), flagPos.y(), 0.0f},
                {flagPos.x(), flagPos.y() + static_cast<float>(off), 0.0f},
            };

            if (!m_diamondNode) {
                m_diamondNode = new QSGGeometryNode();
                m_diamondNode->setGeometry(AOGGeometry::createThickLineGeometry(boxPts));
                m_diamondNode->setFlag(QSGNode::OwnsGeometry);
                auto *material = new ThickLineMaterial();
                m_diamondNode->setMaterial(material);
                m_diamondNode->setFlag(QSGNode::OwnsMaterial);
                appendChildNode(m_diamondNode);
            } else {
                delete m_diamondNode->geometry();
                m_diamondNode->setGeometry(AOGGeometry::createThickLineGeometry(boxPts));
                m_diamondNode->markDirty(QSGNode::DirtyGeometry);
            }
            m_lastBoxFlagId = selected->id;
        }

        if (m_diamondNode) {
            auto *material = static_cast<ThickLineMaterial *>(m_diamondNode->material());
            material->setMvpMatrix(mvp);
            material->setViewportSize(viewportSize);
            material->setLineWidth(glm::dp(4.0f));
            material->setColor(QColor::fromRgbF(0.980f, 0.0f, 0.980f, 1.0f));
        }
    }
}