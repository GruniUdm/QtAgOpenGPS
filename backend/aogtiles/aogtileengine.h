// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
//
// Phase 2: QtLocation mapping engine backed by the shared GeoPackage.
#ifndef AOGTILEENGINE_H
#define AOGTILEENGINE_H

#include <QtLocation/QGeoServiceProvider>
#include <QtLocation/private/qgeotiledmappingmanagerengine_p.h>

QT_BEGIN_NAMESPACE

class AogTileEngine : public QGeoTiledMappingManagerEngine
{
    Q_OBJECT
public:
    AogTileEngine(const QVariantMap &parameters, QGeoServiceProvider::Error *error,
                  QString *errorString);
    QGeoMap *createMap() override;
};

QT_END_NAMESPACE

#endif // AOGTILEENGINE_H