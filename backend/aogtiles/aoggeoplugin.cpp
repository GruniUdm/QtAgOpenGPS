// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
#include "aoggeoplugin.h"
#include "aogtileengine.h"

QGeoMappingManagerEngine *AogGeoPlugin::createMappingManagerEngine(const QVariantMap &parameters,
                                                                   QGeoServiceProvider::Error *error,
                                                                   QString *errorString) const
{
    return new AogTileEngine(parameters, error, errorString);
}