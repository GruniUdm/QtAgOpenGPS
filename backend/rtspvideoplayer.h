// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later

#ifndef RTSPVIDEOPLAYER_H
#define RTSPVIDEOPLAYER_H

#include <QObject>
#include <QString>
#include <QUrl>
#include <QVideoSink>
#include <QtQml/qqmlregistration.h>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <thread>

struct AVFrame;
struct SwsContext;

class RtspVideoPlayer : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QUrl source READ source WRITE setSource NOTIFY sourceChanged)
    Q_PROPERTY(QVideoSink *videoSink READ videoSink WRITE setVideoSink NOTIFY videoSinkChanged)
    Q_PROPERTY(bool playing READ isPlaying NOTIFY playingChanged)
    Q_PROPERTY(QString errorString READ errorString NOTIFY errorStringChanged)

public:
    explicit RtspVideoPlayer(QObject *parent = nullptr);
    ~RtspVideoPlayer() override;

    QUrl source() const;
    void setSource(const QUrl &source);

    QVideoSink *videoSink() const;
    void setVideoSink(QVideoSink *sink);

    bool isPlaying() const;
    QString errorString() const;

    Q_INVOKABLE void play();
    Q_INVOKABLE void stop();

signals:
    void sourceChanged();
    void videoSinkChanged();
    void playingChanged();
    void errorStringChanged();

private:
    void run();
    bool openAndRead();
    void deliverFrame(AVFrame *frame, SwsContext *&sws, double timeBase,
                      int64_t &firstPtsUs, int64_t &firstArrivalUs,
                      int64_t &lastPtsUs, int64_t frameDurationUs);
    void postError(const QString &error);
    static int interruptCallback(void *opaque);

    QUrl m_source;
    mutable std::mutex m_sinkMutex;
    QVideoSink *m_sink = nullptr;
    QMetaObject::Connection m_sinkDestroyedConnection;
    std::atomic<bool> m_abort{false};
    std::atomic<bool> m_playing{false};
    std::atomic<int64_t> m_interruptDeadlineUs{0};
    std::thread m_thread;
    QString m_errorString;
};

#endif
