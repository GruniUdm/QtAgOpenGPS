// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
//
// Phase 2: static QtLocation geo service provider plugin "aog".
#ifndef AOGGEOPLUGIN_H
#define AOGGEOPLUGIN_H

#include <QtCore/QObject>
#include <QtLocation/QGeoServiceProviderFactory>

class AogGeoPlugin : public QObject, public QGeoServiceProviderFactory
{
    Q_OBJECT
    Q_INTERFACES(QGeoServiceProviderFactory)
    Q_PLUGIN_METADATA(IID "org.qt-project.qt.geoservice.serviceproviderfactory/6.0"
                      FILE "aog_plugin.json")
public:
    QGeoMappingManagerEngine *createMappingManagerEngine(const QVariantMap &parameters,
                                                         QGeoServiceProvider::Error *error,
                                                         QString *errorString) const override;
};

#endif // AOGGEOPLUGIN_H