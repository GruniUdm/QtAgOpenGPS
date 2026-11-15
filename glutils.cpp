// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
//
#include "glutils.h"
#include <QThread>
#include <QOpenGLTexture>
#include <QOpenGLShaderProgram>
#include "camera.h"
#include <assert.h>
#include <math.h>
#include "classes/settingsmanager.h"
#include "glm.h"
#include <QPainter>

//module-level symbols
QOpenGLShaderProgram *simpleColorShaderBack = 0;

#ifdef LOCAL_QML
#define PREFIX "local:"
#else
#define PREFIX ":/AOG"
#endif


void initializeBackShader() {
    //needs a valid GL context bound before calling.
    if (!simpleColorShaderBack) {
        simpleColorShaderBack = new QOpenGLShaderProgram(); //memory managed by Qt
        if (!simpleColorShaderBack->addShaderFromSourceFile(QOpenGLShader::Vertex, PREFIX "/shaders/color_vshader.vsh")) {
            qDebug() << "Vertex shader compile error:" << simpleColorShaderBack->log();
        }
        if (!simpleColorShaderBack->addShaderFromSourceFile(QOpenGLShader::Fragment, PREFIX "/shaders/color_fshader.fsh")) {
            qDebug() << "Fragment shader compile error:" << simpleColorShaderBack->log();
        }
        if (!simpleColorShaderBack->link()){
            qDebug() << "Shader link error::" << simpleColorShaderBack->log();
        }
    }
}

void glDrawArraysColorBack(QOpenGLFunctions *gl,
                           QMatrix4x4 mvp,
                           GLenum operation,
                           QColor color,
                           QOpenGLBuffer &vertexBuffer,
                           GLenum GL_type,
                           int count,
                           float pointSize)
{
    //bind shader
    //assert(simpleColorShaderBack->bind());
     if (!simpleColorShaderBack->bind()) {
        qDebug() << "bind failed" << simpleColorShaderBack->log();
    }
    //set color
    simpleColorShaderBack->setUniformValue("color", color);
    //set mvp matrix
    simpleColorShaderBack->setUniformValue("mvpMatrix", mvp);

    simpleColorShaderBack->setUniformValue("pointSize", pointSize);


    vertexBuffer.bind();

    //TODO: these require a VBA to be bound; we need to create them I suppose.
    //enable the vertex attribute array in shader
    simpleColorShaderBack->enableAttributeArray("vertex");
    //use attribute array from buffer, using non-normalized vertices
    gl->glVertexAttribPointer(simpleColorShaderBack->attributeLocation("vertex"),
                              3, //3D vertices
                              GL_type, //type of data GL_FLAOT or GL_DOUBLE
                              GL_FALSE, //not normalized vertices!
                              0, //no spaceing between vertices in data
                              0 //start at offset 0 in buffer
                             );

    //draw primitive
    gl->glDrawArrays(operation,0,count);
    //release buffer
    vertexBuffer.release();
    //release shader
    simpleColorShaderBack->release();
}

void DrawPolygonBack(QOpenGLFunctions *gl, QMatrix4x4 mvp, const QVector<Vec2> &polygon, float size, QColor color)
{
    GLHelperOneColorBack gldraw;
    if (polygon.count() > 2)
    {
        for (int i = 0; i < polygon.count() ; i++)
        {
            gldraw.append(QVector3D(polygon[i].easting, polygon[i].northing, 0));
        }
        gldraw.draw(gl, mvp, color, GL_LINE_LOOP, size);
    }
}

void DrawPolygonBack(QOpenGLFunctions *gl, QMatrix4x4 mvp, const QVector<Vec3> &polygon, float size, QColor color)
{
    GLHelperOneColorBack gldraw;
    if (polygon.count() > 2)
    {
        for (int i = 0; i < polygon.count() ; i++)
        {
            gldraw.append(QVector3D(polygon[i].easting, polygon[i].northing, 0));
        }
        gldraw.draw(gl, mvp, color, GL_LINE_LOOP, size);
    }
}

void DrawPolygonBack(QPainter &painter, const QVector<Vec2> &polygon, float size, QColor color)
{
    if (polygon.count() > 2)
    {
        QPolygonF p;
        for (int i = 0; i < polygon.count() ; i++)
        {
            p.append(QPointF(polygon[i].easting, polygon[i].northing));
        }
        QPen pen(color);
        pen.setWidth(size);
        pen.setCosmetic(true);
        painter.setPen(pen);
        painter.setBrush(Qt::NoBrush);
        painter.drawPolygon(p);
    }
}

void DrawPolygonBack(QPainter &painter, const QVector<Vec3> &polygon, float size, QColor color)
{
    if (polygon.count() > 2)
    {
        QPolygonF p;

        for (int i = 0; i < polygon.count() ; i++)
        {
            p.append(QPointF(polygon[i].easting, polygon[i].northing));
        }
        QPen pen(color);
        pen.setWidth(size);
        pen.setCosmetic(true);
        painter.setPen(pen);
        painter.setBrush(Qt::NoBrush);
        painter.drawPolygon(p);
    }
}

GLHelperOneColorBack::GLHelperOneColorBack() {
}

void GLHelperOneColorBack::draw(QOpenGLFunctions *gl, QMatrix4x4 mvp, QColor color, GLenum operation, float point_size) {
    QOpenGLBuffer vertexBuffer;

    vertexBuffer.create();
    vertexBuffer.bind();
    vertexBuffer.allocate(data(), size()*sizeof(QVector3D));
    vertexBuffer.release();


    glDrawArraysColorBack(gl, mvp,operation,
                      color, vertexBuffer, GL_FLOAT,
                      size(),point_size);

}

