// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
#include "aogtilefetcher.h"

#include <QtLocation/private/qgeotilespec_p.h>
#include <QtNetwork/QNetworkAccessManager>
#include <QtNetwork/QNetworkRequest>
#include <QUrl>

QT_BEGIN_NAMESPACE

// ---- AogMapReply (mirrors QGeoMapReplyOsm) ----
AogMapReply::AogMapReply(QNetworkReply *reply, const QGeoTileSpec &spec, const QString &format,
                         QObject *parent)
    : QGeoTiledMapReply(spec, parent)
{
    if (!reply) {
        setError(UnknownError, QStringLiteral("Null reply"));
        return;
    }
    connect(reply, &QNetworkReply::finished, this, &AogMapReply::networkReplyFinished);
    connect(reply, &QNetworkReply::errorOccurred, this, &AogMapReply::networkReplyError);
    connect(this, &QGeoTiledMapReply::aborted, reply, &QNetworkReply::abort);
    connect(this, &QObject::destroyed, reply, &QObject::deleteLater);
    setMapImageFormat(format);
}

void AogMapReply::networkReplyFinished()
{
    QNetworkReply *reply = static_cast<QNetworkReply *>(sender());
    reply->deleteLater();
    if (reply->error() != QNetworkReply::NoError)
        return;
    setMapImageData(reply->readAll());
    setFinished(true);
}

void AogMapReply::networkReplyError(QNetworkReply::NetworkError error)
{
    QNetworkReply *reply = static_cast<QNetworkReply *>(sender());
    reply->deleteLater();
    if (error == QNetworkReply::OperationCanceledError)
        setFinished(true);
    else
        setError(QGeoTiledMapReply::CommunicationError, reply->errorString());
}

// ---- AogTileFetcher ----
AogTileFetcher::AogTileFetcher(const QString &urlTemplate, QNetworkAccessManager *nm,
                               QGeoMappingManagerEngine *parent)
    : QGeoTileFetcher(parent), m_urlTemplate(urlTemplate), m_nm(nm),
      m_userAgent("QtAgOpenGPS/1.0")
{
    m_nm->setParent(this);
}

QGeoTiledMapReply *AogTileFetcher::getTileImage(const QGeoTileSpec &spec)
{
    QString url = m_urlTemplate;
    url.replace(QLatin1String("%x"), QString::number(spec.x()));
    url.replace(QLatin1String("%y"), QString::number(spec.y()));
    url.replace(QLatin1String("%z"), QString::number(spec.zoom()));

    QNetworkRequest request{QUrl(url)};
    request.setHeader(QNetworkRequest::UserAgentHeader, m_userAgent);
    QNetworkReply *reply = m_nm->get(request);
    return new AogMapReply(reply, spec, QStringLiteral("png"));
}

QT_END_NAMESPACE