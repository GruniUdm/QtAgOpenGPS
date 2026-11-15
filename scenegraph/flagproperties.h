#ifndef FLAGPROPERTIES_H
#define FLAGPROPERTIES_H

#include <QObject>
#include <QBindable>
#include <QProperty>
#include <QVector>
#include <QString>

#include "simpleproperty.h"

// One marker flag placed in the field (single point)
struct FlagPoint
{
    double easting = 0;
    double northing = 0;
    int color = 0;    // 0=red, 1=green, 2=yellow (matches FlagsInterface::Color)
    int id = 0;       // 1-based flag index
    QString notes;

    bool operator==(const FlagPoint &other) const
    {
        return easting == other.easting &&
               northing == other.northing &&
               color == other.color &&
               id == other.id &&
               notes == other.notes;
    }
};

using FlagPointList = QVector<FlagPoint>;

class FlagProperties : public QObject
{
    Q_OBJECT
public:
    explicit FlagProperties(QObject *parent = nullptr);

    SIMPLE_BINDABLE_PROPERTY(FlagPointList, flags)
    SIMPLE_BINDABLE_PROPERTY(bool, visible)
    SIMPLE_BINDABLE_PROPERTY(int, currentFlag)

signals:
    void flagPropertiesChanged();

public:
    // Ask FieldViewItem to rebuild/clear the flag scene-graph nodes
    // (set_flags()/set_visible()/set_currentFlag() only emit their own
    // per-property signals; the renderer listens to this aggregate signal)
    void notifyFlagsChanged() { emit flagPropertiesChanged(); }

private:
    Q_OBJECT_BINDABLE_PROPERTY(FlagProperties, FlagPointList, m_flags, &FlagProperties::flagsChanged)
    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(FlagProperties, bool, m_visible, false, &FlagProperties::visibleChanged)
    Q_OBJECT_BINDABLE_PROPERTY_WITH_ARGS(FlagProperties, int, m_currentFlag, -1, &FlagProperties::currentFlagChanged)
};

#endif // FLAGPROPERTIES_H