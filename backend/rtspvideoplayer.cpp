// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later

#include "rtspvideoplayer.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/avutil.h>
#include <libavutil/error.h>
#include <libavutil/imgutils.h>
#include <libswscale/swscale.h>
}

#include <QDebug>
#include <QScopeGuard>
#include <QSize>
#include <QVideoFrame>
#include <QVideoFrameFormat>

#include <cerrno>
#include <chrono>
#include <system_error>

static int64_t nowUs()
{
    return std::chrono::duration_cast<std::chrono::microseconds>(
                   std::chrono::steady_clock::now().time_since_epoch())
            .count();
}

static QString ffmpegError(int error)
{
    char buffer[AV_ERROR_MAX_STRING_SIZE] = {};
    av_strerror(error, buffer, sizeof(buffer));
    return QString::fromLocal8Bit(buffer);
}

int RtspVideoPlayer::interruptCallback(void *opaque)
{
    auto *player = static_cast<RtspVideoPlayer *>(opaque);
    if (player->m_abort.load(std::memory_order_relaxed))
        return 1;
    const int64_t deadline = player->m_interruptDeadlineUs.load(std::memory_order_relaxed);
    return deadline > 0 && nowUs() > deadline;
}

RtspVideoPlayer::RtspVideoPlayer(QObject *parent)
    : QObject(parent)
{
}

RtspVideoPlayer::~RtspVideoPlayer()
{
    m_abort.store(true);
    if (m_thread.joinable())
        m_thread.join();
    if (m_sinkDestroyedConnection)
        QObject::disconnect(m_sinkDestroyedConnection);
}

QUrl RtspVideoPlayer::source() const
{
    return m_source;
}

void RtspVideoPlayer::setSource(const QUrl &source)
{
    if (m_source == source)
        return;
    if (m_playing.load())
        stop();
    m_source = source;
    emit sourceChanged();
}

QVideoSink *RtspVideoPlayer::videoSink() const
{
    std::lock_guard<std::mutex> lock(m_sinkMutex);
    return m_sink;
}

void RtspVideoPlayer::setVideoSink(QVideoSink *sink)
{
    {
        std::lock_guard<std::mutex> lock(m_sinkMutex);
        if (m_sink == sink)
            return;
    }

    if (m_sinkDestroyedConnection) {
        QObject::disconnect(m_sinkDestroyedConnection);
        m_sinkDestroyedConnection = {};
    }

    {
        std::lock_guard<std::mutex> lock(m_sinkMutex);
        m_sink = sink;
    }

    if (sink) {
        m_sinkDestroyedConnection = connect(sink, &QObject::destroyed, this, [this] {
            {
                std::lock_guard<std::mutex> lock(m_sinkMutex);
                m_sink = nullptr;
            }
            emit videoSinkChanged();
        });
    }

    emit videoSinkChanged();
}

bool RtspVideoPlayer::isPlaying() const
{
    return m_playing.load();
}

QString RtspVideoPlayer::errorString() const
{
    return m_errorString;
}

void RtspVideoPlayer::play()
{
    if (m_playing.load())
        return;

    {
        std::lock_guard<std::mutex> lock(m_sinkMutex);
        if (!m_sink) {
            postError(tr("No video output"));
            return;
        }
    }

    if (!m_source.isValid() || m_source.isEmpty()) {
        postError(tr("No RTSP URL"));
        return;
    }

    if (m_thread.joinable())
        m_thread.join();

    m_abort.store(false);
    m_interruptDeadlineUs.store(0);
    m_playing.store(true);

    if (!m_errorString.isEmpty()) {
        m_errorString.clear();
        emit errorStringChanged();
    }

    emit playingChanged();

    try {
        m_thread = std::thread(&RtspVideoPlayer::run, this);
    } catch (const std::system_error &error) {
        m_playing.store(false);
        emit playingChanged();
        postError(tr("Failed to start RTSP thread: %1").arg(QString::fromLocal8Bit(error.what())));
    }
}

void RtspVideoPlayer::stop()
{
    m_abort.store(true);
    m_interruptDeadlineUs.store(0);
    if (m_thread.joinable())
        m_thread.join();
    if (m_playing.exchange(false))
        emit playingChanged();
}

void RtspVideoPlayer::run()
{
    static std::once_flag networkInit;
    std::call_once(networkInit, [] { avformat_network_init(); });

    while (!m_abort.load(std::memory_order_relaxed)) {
        openAndRead();
        if (m_abort.load(std::memory_order_relaxed))
            break;
        std::this_thread::sleep_for(std::chrono::milliseconds(1000));
    }
}

bool RtspVideoPlayer::openAndRead()
{
    AVFormatContext *format = nullptr;
    AVCodecContext *decoder = nullptr;
    AVPacket *packet = nullptr;
    AVFrame *frame = nullptr;
    SwsContext *sws = nullptr;
    int videoIndex = -1;
    AVStream *stream = nullptr;
    int64_t firstPtsUs = AV_NOPTS_VALUE;
    int64_t firstArrivalUs = 0;
    int64_t lastPtsUs = AV_NOPTS_VALUE;
    int64_t frameDurationUs = 33333;

    auto cleanup = qScopeGuard([&] {
        if (sws)
            sws_freeContext(sws);
        av_frame_free(&frame);
        av_packet_free(&packet);
        avcodec_free_context(&decoder);
        avformat_close_input(&format);
    });

    auto openInput = [&](const char *probeSize) {
        if (!format)
            format = avformat_alloc_context();
        if (!format)
            return AVERROR(ENOMEM);

        format->interrupt_callback.callback = &RtspVideoPlayer::interruptCallback;
        format->interrupt_callback.opaque = this;
        format->flags |= AVFMT_FLAG_NOBUFFER;
        format->max_delay = 0;

        AVDictionary *options = nullptr;
        av_dict_set(&options, "rtsp_transport", "tcp", 0);
        av_dict_set(&options, "fflags", "nobuffer", 0);
        av_dict_set(&options, "max_delay", "0", 0);
        av_dict_set(&options, "probesize", probeSize, 0);
        av_dict_set(&options, "analyzeduration", "0", 0);
        av_dict_set(&options, "allowed_media_types", "video", 0);

        const QByteArray url = m_source.toString().toUtf8();
        m_interruptDeadlineUs.store(nowUs() + 5'000'000);
        const int result = avformat_open_input(&format, url.constData(), nullptr, &options);
        m_interruptDeadlineUs.store(0);
        av_dict_free(&options);
        return result;
    };

    int result = openInput("32");
    if (result < 0 && !m_abort.load())
        result = openInput("500000");
    if (result < 0) {
        if (!m_abort.load())
            postError(tr("Failed to open RTSP stream: %1").arg(ffmpegError(result)));
        return false;
    }

    postError(QString());

    m_interruptDeadlineUs.store(nowUs() + 10'000'000);
    result = avformat_find_stream_info(format, nullptr);
    m_interruptDeadlineUs.store(0);
    if (result < 0) {
        postError(tr("Failed to read RTSP stream info: %1").arg(ffmpegError(result)));
        return false;
    }

    videoIndex = av_find_best_stream(format, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
    if (videoIndex < 0) {
        postError(tr("RTSP stream has no video"));
        return false;
    }

    stream = format->streams[videoIndex];
    const AVCodec *codec = avcodec_find_decoder(stream->codecpar->codec_id);
    if (!codec) {
        postError(tr("No decoder for RTSP video codec"));
        return false;
    }

    decoder = avcodec_alloc_context3(codec);
    if (!decoder) {
        postError(tr("Failed to allocate video decoder"));
        return false;
    }

    result = avcodec_parameters_to_context(decoder, stream->codecpar);
    if (result < 0) {
        postError(tr("Failed to configure video decoder: %1").arg(ffmpegError(result)));
        return false;
    }

    decoder->flags |= AV_CODEC_FLAG_LOW_DELAY;
    decoder->thread_type = FF_THREAD_SLICE;
    decoder->thread_count = 4;

    result = avcodec_open2(decoder, codec, nullptr);
    if (result < 0) {
        postError(tr("Failed to open video decoder: %1").arg(ffmpegError(result)));
        return false;
    }

    packet = av_packet_alloc();
    frame = av_frame_alloc();
    if (!packet || !frame) {
        postError(tr("Failed to allocate video buffers"));
        return false;
    }

    const double timeBase = av_q2d(stream->time_base);
    const AVRational frameRate = av_guess_frame_rate(format, stream, nullptr);
    if (frameRate.num > 0 && frameRate.den > 0)
        frameDurationUs = 1'000'000LL * frameRate.den / frameRate.num;

    while (!m_abort.load(std::memory_order_relaxed)) {
        m_interruptDeadlineUs.store(nowUs() + 5'000'000);
        result = av_read_frame(format, packet);
        m_interruptDeadlineUs.store(0);

        if (result < 0) {
            if (result == AVERROR(EAGAIN))
                continue;
            if (m_abort.load())
                break;
            if (result == AVERROR_EXIT)
                postError(tr("RTSP stream timed out"));
            else
                postError(tr("RTSP read failed: %1").arg(ffmpegError(result)));
            break;
        }

        if (packet->stream_index == videoIndex) {
            result = avcodec_send_packet(decoder, packet);
            if (result == AVERROR(EAGAIN)) {
                while ((result = avcodec_receive_frame(decoder, frame)) == 0) {
                    deliverFrame(frame, sws, timeBase, firstPtsUs, firstArrivalUs,
                                 lastPtsUs, frameDurationUs);
                    av_frame_unref(frame);
                }
                result = avcodec_send_packet(decoder, packet);
            }

            if (result < 0 && result != AVERROR(EAGAIN)) {
                postError(tr("Failed to send video packet: %1").arg(ffmpegError(result)));
                av_packet_unref(packet);
                break;
            }

            while ((result = avcodec_receive_frame(decoder, frame)) == 0) {
                deliverFrame(frame, sws, timeBase, firstPtsUs, firstArrivalUs,
                             lastPtsUs, frameDurationUs);
                av_frame_unref(frame);
            }

            if (result != AVERROR(EAGAIN) && result != AVERROR_EOF) {
                postError(tr("Failed to decode video frame: %1").arg(ffmpegError(result)));
                av_packet_unref(packet);
                break;
            }
        }

        av_packet_unref(packet);
    }

    return true;
}

void RtspVideoPlayer::deliverFrame(AVFrame *frame, SwsContext *&sws, double timeBase,
                                   int64_t &firstPtsUs, int64_t &firstArrivalUs,
                                   int64_t &lastPtsUs, int64_t frameDurationUs)
{
    if (!frame || frame->width <= 0 || frame->height <= 0)
        return;

    int64_t pts = frame->best_effort_timestamp;
    if (pts == AV_NOPTS_VALUE)
        pts = frame->pts;

    const bool hasPts = pts != AV_NOPTS_VALUE;
    int64_t ptsUs = lastPtsUs;
    if (hasPts) {
        ptsUs = static_cast<int64_t>(pts * timeBase * 1'000'000.0);
        lastPtsUs = ptsUs;
    }

    const int64_t arrivalUs = nowUs();
    if (firstPtsUs == AV_NOPTS_VALUE && hasPts) {
        firstPtsUs = ptsUs;
        firstArrivalUs = arrivalUs;
    } else if (hasPts) {
        const int64_t lateUs = (arrivalUs - firstArrivalUs) - (ptsUs - firstPtsUs);
        if (lateUs > 500'000)
            return;
    }

    if (ptsUs == AV_NOPTS_VALUE)
        ptsUs = 0;

    QVideoFrameFormat format(QSize(frame->width, frame->height),
                             QVideoFrameFormat::Format_YUV420P);

    switch (frame->colorspace) {
    case AVCOL_SPC_BT709:
        format.setColorSpace(QVideoFrameFormat::ColorSpace_BT709);
        break;
    case AVCOL_SPC_BT470BG:
    case AVCOL_SPC_SMPTE170M:
        format.setColorSpace(QVideoFrameFormat::ColorSpace_BT601);
        break;
    default:
        break;
    }

    if (frame->color_range == AVCOL_RANGE_JPEG)
        format.setColorRange(QVideoFrameFormat::ColorRange_Full);
    else if (frame->color_range == AVCOL_RANGE_MPEG)
        format.setColorRange(QVideoFrameFormat::ColorRange_Video);

    QVideoFrame videoFrame(format);
    if (!videoFrame.map(QVideoFrame::WriteOnly)) {
        postError(tr("Failed to map video frame"));
        return;
    }

    sws = sws_getCachedContext(sws, frame->width, frame->height,
                               static_cast<AVPixelFormat>(frame->format),
                               frame->width, frame->height, AV_PIX_FMT_YUV420P,
                               SWS_POINT, nullptr, nullptr, nullptr);
    if (!sws) {
        videoFrame.unmap();
        postError(tr("Failed to create video converter"));
        return;
    }

    uint8_t *destination[4] = { videoFrame.bits(0), videoFrame.bits(1),
                                videoFrame.bits(2), nullptr };
    int destinationStride[4] = { videoFrame.bytesPerLine(0),
                                 videoFrame.bytesPerLine(1),
                                 videoFrame.bytesPerLine(2), 0 };
    sws_scale(sws, frame->data, frame->linesize, 0, frame->height,
              destination, destinationStride);
    videoFrame.unmap();

    videoFrame.setStartTime(ptsUs);
    videoFrame.setEndTime(ptsUs + frameDurationUs);

    std::lock_guard<std::mutex> lock(m_sinkMutex);
    if (m_sink)
        m_sink->setVideoFrame(videoFrame);
}

void RtspVideoPlayer::postError(const QString &error)
{
    QMetaObject::invokeMethod(this, [this, error] {
        if (m_errorString == error)
            return;
        m_errorString = error;
        if (!error.isEmpty())
            qWarning().noquote() << "RtspVideoPlayer:" << error;
        emit errorStringChanged();
    }, Qt::QueuedConnection);
}
