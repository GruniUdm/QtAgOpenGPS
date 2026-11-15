#include "tramproperties.h"

TramProperties::TramProperties(QObject *parent) : QObject(parent)
{
    connect(this, &TramProperties::tramLinesChanged, this, &TramProperties::tramPropertiesChanged);
    connect(this, &TramProperties::tramBndOuterChanged, this, &TramProperties::tramPropertiesChanged);
    connect(this, &TramProperties::tramBndInnerChanged, this, &TramProperties::tramPropertiesChanged);
    connect(this, &TramProperties::visibleChanged, this, &TramProperties::tramPropertiesChanged);
    connect(this, &TramProperties::tramColorChanged, this, &TramProperties::tramPropertiesChanged);
    connect(this, &TramProperties::alphaChanged, this, &TramProperties::tramPropertiesChanged);
}