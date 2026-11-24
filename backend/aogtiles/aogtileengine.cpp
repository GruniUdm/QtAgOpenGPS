// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
#include "aogtileengine.h"
#include "aogtilecache.h"
#include "aogtilefetcher.h"
#include "backend/fieldstore.h"

#include <QtLocation/private/qgeocameracapabilities_p.h>
#include <QtLocation/private/qgeomaptype_p.h>
#include <QtLocation/private/qgeotiledmap_p.h>
#include <QtNetwork/QNetworkAccessManager>

QT_BEGIN_NAMESPACE

AogTileEngine::AogTileEngine(const QVariantMap &parameters, QGeoServiceProvider::Error *error,
                             QString *errorString)
    : QGeoTiledMappingManagerEngine()
{
    QGeoCameraCapabilities caps;
    caps.setMinimumZoomLevel(0.0);
    caps.setMaximumZoomLevel(22.0);
    caps.setSupportsBearing(true);
    caps.setSupportsTilting(true);
    caps.setMinimumTilt(0);
    caps.setMaximumTilt(80);
    caps.setMinimumFieldOfView(20.0);
    caps.setMaximumFieldOfView(120.0);
    caps.setOverzoomEnabled(true);
    setCameraCapabilities(caps);

    setTileSize(QSize(256, 256));

    const QByteArray pluginName = "aog";
    QList<QGeoMapType> mapTypes;
    mapTypes << QGeoMapType(QGeoMapType::SatelliteMapDay, tr("Satellite Map"),
                            tr("Satellite imagery cached in the GeoPackage"), false, false,
                            1, pluginName, caps);
    setSupportedMapTypes(mapTypes);

    QString cacheDir = parameters.value(QStringLiteral("aog.mapping.cache.directory"),
                                        QAbstractGeoTileCache::baseLocationCacheDirectory()
                                            + QLatin1String("aog")).toString();
    AogTileCache *cache = new AogTileCache(FieldStore::instance(), cacheDir, this);
    if (parameters.contains(QStringLiteral("aog.mapping.cache.disk.size")))
        cache->setMaxDiskUsage(parameters.value(QStringLiteral("aog.mapping.cache.disk.size")).toInt() * 1024 * 1024);
    if (parameters.contains(QStringLiteral("aog.mapping.cache.memory.size")))
        cache->setMaxMemoryUsage(parameters.value(QStringLiteral("aog.mapping.cache.memory.size")).toInt() * 1024 * 1024);
    if (parameters.contains(QStringLiteral("aog.mapping.cache.texture.size")))
        cache->setExtraTextureUsage(parameters.value(QStringLiteral("aog.mapping.cache.texture.size")).toInt() * 1024 * 1024);
    setTileCache(cache);

    const QString urlTemplate = parameters.value(QStringLiteral("aog.mapping.host"),
        QStringLiteral("http://mt1.google.com/vt/lyrs=s&x=%x&y=%y&z=%z")).toString();
    QNetworkAccessManager *nm = new QNetworkAccessManager();
    AogTileFetcher *fetcher = new AogTileFetcher(urlTemplate, nm, this);
    if (parameters.contains(QStringLiteral("aog.useragent")))
        fetcher->setUserAgent(parameters.value(QStringLiteral("aog.useragent")).toString().toLatin1());
    setTileFetcher(fetcher);

    const QString prefetch = parameters.value(QStringLiteral("aog.mapping.prefetching_style")).toString();
    if (prefetch == QLatin1String("NoPrefetching"))
        m_prefetchStyle = QGeoTiledMap::NoPrefetching;
    else if (prefetch == QLatin1String("OneNeighbourLayer"))
        m_prefetchStyle = QGeoTiledMap::PrefetchNeighbourLayer;
    else
        m_prefetchStyle = QGeoTiledMap::PrefetchTwoNeighbourLayers;

    *error = QGeoServiceProvider::NoError;
    errorString->clear();
}

QGeoMap *AogTileEngine::createMap()
{
    QGeoTiledMap *map = new QGeoTiledMap(this, nullptr);
    map->setPrefetchStyle(m_prefetchStyle);
    return map;
}

QT_END_NAMESPACE