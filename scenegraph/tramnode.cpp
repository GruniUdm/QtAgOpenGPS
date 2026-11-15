// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
//
// Tram node - renders tram lines and tram boundary rings in the field view

#include "tramnode.h"
#include <QVector4D>
#include <cmath>
#include "aoggeometry.h"
#include "thicklinematerial.h"

// ---------------------------------------------------------------------------
// Near-plane clip helper
//
// Same rationale as in tracksnode.cpp: the thick-line shader derives line
// direction and offset from clip-space values, so a vertex behind the camera
// (negative clip.w) produces an enormous, inverted offset.  Clip every
// polyline against the view-space z = clipZ plane (just in front of the
// camera) before building geometry.
// ---------------------------------------------------------------------------
static QVector<QVector3D> subdividePolyline(const QVector<QVector3D> &points,
                                            float maxLen = 50.0f)
{
    if (points.count() < 2)
        return points;

    QVector<QVector3D> result;
    result.reserve(points.count() * 2);
    result.append(points[0]);

    for (int i = 1; i < points.count(); ++i) {
        const QVector3D &a = points[i - 1];
        const QVector3D &b = points[i];
        float len = (b - a).length();
        if (len > maxLen) {
            int divisions = static_cast<int>(std::ceil(len / maxLen));
            for (int j = 1; j < divisions; ++j) {
                float t = static_cast<float>(j) / static_cast<float>(divisions);
                result.append(a + t * (b - a));
            }
        }
        result.append(b);
    }

    return result;
}

static QVector<QVector3D> clipLineToFront(const QVector<QVector3D> &worldPoints,
                                          const QMatrix4x4 &mv,
                                          float clipZ = -0.5f)
{
    if (worldPoints.count() < 2)
        return worldPoints;

    auto viewZ = [&](const QVector3D &wp) -> float {
        return (mv * QVector4D(wp, 1.0f)).z();
    };

    QVector<QVector3D> result;
    result.reserve(worldPoints.count());

    float z0 = viewZ(worldPoints[0]);
    bool front0 = z0 < clipZ;
    if (front0)
        result.append(worldPoints[0]);

    for (int i = 1; i < worldPoints.count(); ++i) {
        float z1 = viewZ(worldPoints[i]);
        bool front1 = z1 < clipZ;

        if (front0 && front1) {
            result.append(worldPoints[i]);
        } else if (front0 && !front1) {
            float t = (z0 - clipZ) / (z0 - z1);
            result.append(worldPoints[i - 1] + t * (worldPoints[i] - worldPoints[i - 1]));
        } else if (!front0 && front1) {
            float t = (z0 - clipZ) / (z0 - z1);
            result.append(worldPoints[i - 1] + t * (worldPoints[i] - worldPoints[i - 1]));
            result.append(worldPoints[i]);
        }

        z0 = z1;
        front0 = front1;
    }

    return result;
}

TramNode::TramNode() {}

TramNode::~TramNode() {}

void TramNode::clearChildren()
{
    while (childCount() > 0) {
        QSGNode *child = firstChild();
        removeChildNode(child);
        delete child;
    }

    m_bndOuterNode = nullptr;
    m_bndInnerNode = nullptr;
    m_lineNodes.clear();
    m_casingNodes.clear();
    m_lastLineCount = 0;
    m_lastFingerprint = 0;
}

void TramNode::update(const QMatrix4x4 &mv,
                      const QMatrix4x4 &p,
                      const QMatrix4x4 &ndc,
                      const QSize &viewportSize,
                      int lineWidth,
                      TramProperties *properties)
{
    const QMatrix4x4 mvp = ndc * p * mv;

    // A tram/alpha of 0 in the settings makes every tram render fully
    // transparent, which looks exactly like "the trams are broken".  Treat
    // non-positive alpha as "not set" instead of silently drawing nothing.
    // The setting is a 0..1 fraction (CTram.cs uses it directly as the 4th
    // GL.Color4 argument), so clamp it - QML sliders that think in percent
    // would otherwise hand us 50 and flood the log with setAlphaF warnings.
    float alpha = static_cast<float>(properties->alpha());
    if (alpha <= 0.0f || alpha > 1.0f) {
        alpha = (alpha <= 0.0f) ? 0.9f : 1.0f;
    }

    // CTram::DrawTram() draws everything twice: a thick black pass at
    // GL.LineWidth(10)/6 and a thinner coloured pass at GL.LineWidth(4)/2 on
    // top, i.e. a black casing under a pink core.  Same ratio here.
    const int coreWidth = qMax(1, lineWidth);
    const int casingWidth = qMax(1, static_cast<int>(qRound(lineWidth * 2.5)));

    // Fingerprint of the geometry we are about to build.  A plain point count is
    // not enough: moving or redrawing the AB line can produce exactly the same
    // number of points with completely different coordinates, and the node would
    // then keep the stale geometry until the field is reloaded.  Hash the actual
    // coordinates instead - far cheaper than rebuilding the geometry every frame.
    auto hashPoints = [](quint32 seed, const QVector<QVector3D> &pts) {
        for (const QVector3D &p : pts) {
            seed = (seed * 16777619u) ^ quint32(qRound(p.x() * 1000.0));
            seed = (seed * 16777619u) ^ quint32(qRound(p.y() * 1000.0));
            seed = (seed * 16777619u) ^ quint32(qRound(p.z() * 1000.0));
        }
        return seed;
    };

    quint32 fingerprint = 2166136261u;
    fingerprint = hashPoints(fingerprint, properties->tramBndOuter());
    fingerprint = hashPoints(fingerprint, properties->tramBndInner());
    for (const auto &line : properties->tramLines())
        fingerprint = hashPoints(fingerprint, line);

    if (properties->visible() && (childCount() < 1 || fingerprint != m_lastFingerprint)) {
        if (childCount() > 0)
            clearChildren();

        auto newNode = [](QSGGeometry *geo) -> QSGGeometryNode * {
            if (!geo)
                return nullptr;
            auto *node = new QSGGeometryNode();
            node->setGeometry(geo);
            node->setFlag(QSGNode::OwnsGeometry);
            node->setMaterial(new ThickLineMaterial());
            node->setFlag(QSGNode::OwnsMaterial);
            return node;
        };

        // Casings are appended before the cores so the black pass always sits
        // underneath, exactly like the two GL passes in the original.
        QVector<QSGGeometryNode *> casings;
        QVector<QSGGeometryNode *> cores;

        // Tram boundary rings (closed loops)
        const QVector<QVector3D> bndOuter =
            clipLineToFront(subdividePolyline(properties->tramBndOuter(), 50.0f), mv);
        const QVector<QVector3D> bndInner =
            clipLineToFront(subdividePolyline(properties->tramBndInner(), 50.0f), mv);

        if (bndOuter.count() >= 2) {
            if (auto *n = newNode(AOGGeometry::createThickLineLoopGeometry(bndOuter)))
                casings.append(n);
            m_bndOuterNode = newNode(AOGGeometry::createThickLineLoopGeometry(bndOuter));
            if (m_bndOuterNode)
                cores.append(m_bndOuterNode);
        }

        if (bndInner.count() >= 2) {
            if (auto *n = newNode(AOGGeometry::createThickLineLoopGeometry(bndInner)))
                casings.append(n);
            m_bndInnerNode = newNode(AOGGeometry::createThickLineLoopGeometry(bndInner));
            if (m_bndInnerNode)
                cores.append(m_bndInnerNode);
        }

        // Tram lines (open polylines)
        const auto &lines = properties->tramLines();
        for (const auto &line : lines) {
            if (line.count() < 2)
                continue;
            const QVector<QVector3D> clipped =
                clipLineToFront(subdividePolyline(line, 50.0f), mv);
            if (clipped.count() < 2)
                continue;

            if (auto *n = newNode(AOGGeometry::createThickLineGeometry(clipped)))
                casings.append(n);
            if (auto *n = newNode(AOGGeometry::createThickLineGeometry(clipped))) {
                m_lineNodes.append(n);
                cores.append(n);
            }
        }

        for (QSGGeometryNode *n : casings)
            appendChildNode(n);
        for (QSGGeometryNode *n : cores)
            appendChildNode(n);
        m_casingNodes = casings;

        m_lastLineCount = m_lineNodes.count();
        m_lastFingerprint = fingerprint;

    }

    // Always update MVP / material uniforms every frame.

    // Black casing pass, drawn underneath everything.
    const QColor casingColor(0, 0, 0, static_cast<int>(alpha * 255));
    for (QSGGeometryNode *node : m_casingNodes)
        updateThickLineNode(node, mvp, viewportSize, casingWidth, casingColor);

    // Coloured core pass on top: tram lines and boundary rings share the same
    // pink, as in the original (there is no separate ring colour there).
    const QColor tramColor = properties->tramColor();
    QColor lineColor = tramColor;
    lineColor.setAlphaF(lineColor.alphaF() * alpha);

    if (m_bndOuterNode)
        updateThickLineNode(m_bndOuterNode, mvp, viewportSize, coreWidth, lineColor);

    if (m_bndInnerNode)
        updateThickLineNode(m_bndInnerNode, mvp, viewportSize, coreWidth, lineColor);

    for (QSGGeometryNode *node : m_lineNodes)
        updateThickLineNode(node, mvp, viewportSize, coreWidth, lineColor);
}

void TramNode::updateThickLineNode(QSGGeometryNode *node,
                                   const QMatrix4x4 &mvp,
                                   const QSize &viewportSize,
                                   int lineWidth,
                                   const QColor &color)
{
    auto *material = static_cast<ThickLineMaterial *>(node->material());
    if (material) {
        material->setMvpMatrix(mvp);
        material->setViewportSize(viewportSize);
        material->setLineWidth(lineWidth);
        material->setColor(color);
    }
}