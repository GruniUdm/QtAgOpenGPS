// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
#include "aogtilecache.h"
#include "backend/fieldstore.h"

#include <QtLocation/private/qgeotilespec_p.h>
#include <QImage>
#include <QFileInfo>

QT_BEGIN_NAMESPACE

AogTileCache::AogTileCache(FieldStore *store, const QString &directory, QObject *parent)
    : QGeoFileTileCache(directory, parent), m_store(store)
{
}

void AogTileCache::init()
{
    // Do NOT call the base init(): it scans/deletes flat-file cache dirs.
    // The GeoPackage is the disk store; just set sane default costs.
    if (!isDiskCostSet_)
        setMaxDiskUsage(512 * 1024 * 1024);
    if (!isMemoryCostSet_)
        setMaxMemoryUsage(32 * 1024 * 1024);
    if (!isTextureCostSet_)
        setExtraTextureUsage(64 * 1024 * 1024);
}

QSharedPointer<QGeoTileTexture> AogTileCache::get(const QGeoTileSpec &spec)
{
    // memory / texture first (base helpers)
    QSharedPointer<QGeoTileTexture> tt = getFromMemory(spec);
    if (tt)
        return tt;

    if (!m_store)
        return QSharedPointer<QGeoTileTexture>();

    const QByteArray bytes = m_store->tileData(spec.zoom(), spec.x(), spec.y());
    if (bytes.isEmpty())
        return QSharedPointer<QGeoTileTexture>();

    if (isTileBogus(bytes)) {
        QSharedPointer<QGeoTileTexture> bogus(new QGeoTileTexture);
        bogus->spec = spec;
        return bogus;
    }

    QImage image;
    if (!image.loadFromData(bytes)) {
        handleError(spec, QStringLiteral("Problem with tile image"));
        return QSharedPointer<QGeoTileTexture>();
    }
    if (image.format() != QImage::Format_RGB32 && image.format() != QImage::Format_ARGB32_Premultiplied)
        image = image.convertToFormat(QImage::Format_ARGB32_Premultiplied);

    addToMemoryCache(spec, bytes, QStringLiteral("png"));
    return addToTextureCache(spec, image);
}

void AogTileCache::insert(const QGeoTileSpec &spec, const QByteArray &bytes, const QString &format,
                          QAbstractGeoTileCache::CacheAreas areas)
{
    if (bytes.isEmpty())
        return;

    if ((areas & QAbstractGeoTileCache::DiskCache) && m_store)
        m_store->insertTile(spec.zoom(), spec.x(), spec.y(), bytes);

    if (areas & QAbstractGeoTileCache::MemoryCache)
        addToMemoryCache(spec, bytes, format);
}

QT_END_NAMESPACE