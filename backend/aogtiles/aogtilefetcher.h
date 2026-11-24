// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
//
// Phase 2: tile fetcher. The GeoPackage cache is checked first by the engine;
// this fetcher only hits the network on a cache miss. Downloaded tiles are
// written back to the GeoPackage by AogTileCache::insert.
#ifndef AOGTILEFETCHER_H
#define AOGTILEFETCHER_H

#include <QtLocation/private/qgeotilefetcher_p.h>
#include <QtLocation/private/qgeotiledmapreply_p.h>
#include <QtNetwork/QNetworkReply>

QT_BEGIN_NAMESPACE

class QNetworkAccessManager;

class AogMapReply : public QGeoTiledMapReply
{
    Q_OBJECT
public:
    AogMapReply(QNetworkReply *reply, const QGeoTileSpec &spec, const QString &format,
                QObject *parent = nullptr);
private Q_SLOTS:
    void networkReplyFinished();
    void networkReplyError(QNetworkReply::NetworkError error);
};

class AogTileFetcher : public QGeoTileFetcher
{
    Q_OBJECT
public:
    AogTileFetcher(const QString &urlTemplate, QNetworkAccessManager *nm,
                   QGeoMappingManagerEngine *parent);
    void setUserAgent(const QByteArray &ua) { m_userAgent = ua; }

protected:
    bool initialized() const override { return true; }

private:
    QGeoTiledMapReply *getTileImage(const QGeoTileSpec &spec) override;

    QString m_urlTemplate;
    QNetworkAccessManager *m_nm;
    QByteArray m_userAgent;
};

QT_END_NAMESPACE

#endif // AOGTILEFETCHER_H