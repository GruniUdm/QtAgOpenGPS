// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
//
// Phase 2: tile cache backed by the shared GeoPackage `tiles` table.
// Reuses QGeoFileTileCache's memory/texture caching (and its texture
// lifecycle) but replaces the flat-file disk layer with the GeoPackage.
#ifndef AOGTILECACHE_H
#define AOGTILECACHE_H

#include <QtLocation/private/qgeofiletilecache_p.h>

class FieldStore;

QT_BEGIN_NAMESPACE

class AogTileCache : public QGeoFileTileCache
{
    Q_OBJECT
public:
    AogTileCache(FieldStore *store, const QString &directory, QObject *parent = nullptr);

    QSharedPointer<QGeoTileTexture> get(const QGeoTileSpec &spec) override;
    void insert(const QGeoTileSpec &spec, const QByteArray &bytes, const QString &format,
                QAbstractGeoTileCache::CacheAreas areas = QAbstractGeoTileCache::AllCaches) override;

protected:
    void init() override;

private:
    FieldStore *m_store;
};

QT_END_NAMESPACE

#endif // AOGTILECACHE_H