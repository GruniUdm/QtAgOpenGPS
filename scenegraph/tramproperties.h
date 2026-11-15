#ifndef TRAMPROPERTIES_H
#define TRAMPROPERTIES_H

#include <QObject>
#include <QQmlEngine>
#include <QBindable>
#include <QProperty>
#include <QVector>
#include <QVector3D>
#include <QColor>

#include "simpleproperty.h"

using TramLineList = QVector<QVector<QVector3D>>;

class TramProperties : public QObject
{
    Q_OBJECT
    QML_ELEMENT
public:
    explicit TramProperties(QObject *parent = nullptr);

    // One entry per tram line (open polyline in world coordinates)
    SIMPLE_BINDABLE_PROPERTY(TramLineList, tramLines)
    // Boundary tram rings (tramWidth offset from field boundary)
    SIMPLE_BINDABLE_PROPERTY(QVector<QVector3D>, tramBndOuter)
    SIMPLE_BINDABLE_PROPERTY(QVector<QVector3D>, tramBndInner)
    SIMPLE_BINDABLE_PROPERTY(bool, visible)
    SIMPLE_BINDABLE_PROPERTY(QColor, tramColor)
    SIMPLE_BINDABLE_PROPERTY(double, alpha)

signals:
    void tramPropertiesChanged();

private:
    Q_OBJECT_BINDABLE_PROPERTY(TramProperties, TramLineList, m_tramLines, &TramProperties::tramLinesChanged)
    Q_OBJECT_BINDABLE_PROPERTY(TramProperties, QVector<QVector3D>, m_tramBndOuter, &TramProperties::tramBndOuterChanged)
    Q_OBJECT_BINDABLE_PROPERTY(TramProperties, QVector<QVector3D>, m_tramBndInner, &TramProperties::tramBndInnerChanged)
    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(TramProperties, bool, m_visible, true, &TramProperties::visibleChanged)
    // NOTE: must be fromRgbF(), not QColor(float, float, float) - Qt has no such
    // constructor, so QColor(0.93f, 0.72f, 0.735f) truncates to QColor(0, 0, 0).
    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(TramProperties, QColor, m_tramColor, QColor::fromRgbF(0.93f, 0.72f, 0.735f, 1.0f), &TramProperties::tramColorChanged)
    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(TramProperties, double, m_alpha, 0.9, &TramProperties::alphaChanged)
};

#endif // TRAMPROPERTIES_H