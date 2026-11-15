#include "ntripworker.h"
#include <QDebug>
#include <QThread>
#include <QDateTime>
#include <QHostAddress>
#include "agioservice.h"

Q_LOGGING_CATEGORY(ntripworker, "ntripworker")

NTRIPWorker::NTRIPWorker(QObject *parent)
    : QObject(parent)
    , m_tcpSocket(nullptr)
    , m_statusTimer(nullptr)
    , m_reconnectTimer(nullptr)
    , m_ntripPort(2101)
    , m_connectionState(Disconnected)
    , m_isRunning(false)
    , m_reconnectAttempts(0)
    , m_lastDataTime(0)
    , m_dataTimeoutMs(30000)
    , m_headerReceived(false)
    , m_bytesReceived(0)
    , m_packetsReceived(0)
    , m_dataRate(0.0)
    , m_rtcmPacketSize(256)
    , m_sendToSerialEnabled(false)
    , m_sendToUDPEnabled(true)
    , m_udpBroadcastAddress("255.255.255.255")
    , m_udpBroadcastPort(10110)
    , m_totalBytesRouted(0)
    , m_serialPacketsSent(0)
    , m_udpPacketsSent(0)
    , m_ggaTimer(nullptr)
    , m_sendGGAEnabled(false)
    , m_ggaInterval(10000)
{
    qCDebug(ntripworker) << "🔧 NTRIPWorker constructor - Thread:" << QThread::currentThread();

    qCDebug(ntripworker) << "✅ PHASE 5.3 - Advanced RTCM routing initialized:"
             << "PacketSize:" << m_rtcmPacketSize
             << "Serial:" << m_sendToSerialEnabled
             << "UDP:" << m_sendToUDPEnabled;

    m_tcpSocket = new QTcpSocket(this);
    connect(m_tcpSocket, &QTcpSocket::connected, this, &NTRIPWorker::onTcpConnected);
    connect(m_tcpSocket, &QTcpSocket::disconnected, this, &NTRIPWorker::onTcpDisconnected);
    connect(m_tcpSocket, &QTcpSocket::readyRead, this, &NTRIPWorker::onTcpDataReceived);
    connect(m_tcpSocket, QOverload<QAbstractSocket::SocketError>::of(&QTcpSocket::errorOccurred),
            this, &NTRIPWorker::onTcpError);

    m_statusTimer = new QTimer(this);
    m_statusTimer->setInterval(5000);
    connect(m_statusTimer, &QTimer::timeout, this, &NTRIPWorker::checkConnectionStatus);

    m_reconnectTimer = new QTimer(this);
    m_reconnectTimer->setInterval(10000);
    m_reconnectTimer->setSingleShot(true);
    connect(m_reconnectTimer, &QTimer::timeout, this, &NTRIPWorker::attemptReconnect);

    m_ggaTimer = new QTimer(this);
    m_ggaTimer->setSingleShot(false);
    connect(m_ggaTimer, &QTimer::timeout, this, &NTRIPWorker::onGgaTimerTimeout);

    qCDebug(ntripworker) << "✅ NTRIPWorker created";
}

NTRIPWorker::~NTRIPWorker()
{
    qCDebug(ntripworker) << "🔧 NTRIPWorker destructor";
    stopNTRIP();
}

void NTRIPWorker::startNTRIP(const QString& url, const QString& user,
                            const QString& password, const QString& mount, int port)
{
    qCDebug(ntripworker) << "🚀 Starting NTRIP worker - URL:" << url << "Mount:" << mount
             << "Port:" << port << "Thread:" << QThread::currentThread();

    if (m_isRunning) {
        qCDebug(ntripworker) << "⚠️ NTRIP worker already running";
        return;
    }

    m_ntripUrl = url;
    m_ntripUser = user;
    m_ntripPassword = password;
    m_ntripMount = mount;
    m_ntripPort = port;

    qCDebug(ntripworker) << "📝 NTRIP settings:" << "user:" << user
             << "pass:" << (password.isEmpty() ? "none" : "****")
             << "mount:" << mount;

    if (!validateSettings()) {
        emit errorOccurred("Invalid NTRIP settings");
        return;
    }

    m_isRunning = true;
    m_reconnectAttempts = 0;
    resetStatistics();
    m_lastDataTime = QDateTime::currentMSecsSinceEpoch();

    setState(Connecting);

    qCDebug(ntripworker) << "🔌 Connecting to NTRIP caster:" << url << ":" << port;
    m_tcpSocket->connectToHost(m_ntripUrl, m_ntripPort);

    m_statusTimer->start();
    qCDebug(ntripworker) << "⏱️ Status monitoring started (interval: 5s)";
}

void NTRIPWorker::stopNTRIP()
{
    if (!m_isRunning) {
        return;
    }

    qDebug(agioservice) << "🛑 NTRIP worker stopping";

    m_isRunning = false;

    m_statusTimer->stop();
    m_reconnectTimer->stop();
    m_ggaTimer->stop();

    m_headerReceived = false;
    m_receiveBuffer.clear();
    m_reconnectAttempts = 0;

    cleanupConnection();

    setState(Disconnected);

    qDebug(agioservice) << "✅ NTRIP worker stopped";
}

void NTRIPWorker::onTcpConnected()
{
    qCDebug(ntripworker) << "✅ NTRIP TCP connected to" << m_ntripUrl << ":" << m_ntripPort;

    // Connection established - reset the attempt counter so transient hiccups
    // can never exhaust the retry budget.
    m_reconnectAttempts = 0;

    // TCP keep-alive so NATs/firewalls/proxies don't silently drop the connection.
    m_tcpSocket->setSocketOption(QAbstractSocket::KeepAliveOption, 1);

    m_lastDataTime = QDateTime::currentMSecsSinceEpoch();
    setState(Authenticating);

    qCDebug(ntripworker) << "📤 Sending NTRIP HTTP request...";
    sendNtripRequest();
}

void NTRIPWorker::onTcpDisconnected()
{
    qCDebug(ntripworker) << "❌ NTRIP TCP disconnected (state was:" << stateToString(m_connectionState) << ")";

    // Skip if a reconnect attempt is already in flight (state == Connecting).
    // Without this, the disconnect caused by attemptReconnect()'s cleanup would
    // re-arm the reconnect timer and tear down the freshly established connection
    // every ~10 seconds.
    if (m_connectionState != Disconnected && m_connectionState != Connecting) {
        setState(Disconnected);

        if (m_isRunning) {
            scheduleReconnect("socket disconnected");
        }
    }
}

void NTRIPWorker::onTcpDataReceived()
{
    if (!m_tcpSocket || m_tcpSocket->state() != QAbstractSocket::ConnectedState) {
        qCDebug(ntripworker) << "⚠️ NTRIP data received but socket not connected, state:" 
                 << (m_tcpSocket ? QString::number(m_tcpSocket->state()) : "null");
        return;
    }

    QByteArray data = m_tcpSocket->readAll();
    if (data.isEmpty()) {
        return;
    }

    m_receiveBuffer.append(data);

    m_bytesReceived += data.size();
    m_lastDataTime = QDateTime::currentMSecsSinceEpoch();
    updateDataRate();

    if (m_connectionState == Authenticating && !m_headerReceived) {
        qCDebug(ntripworker) << "📥 NTRIP received" << data.size() << "bytes while authenticating, buffer total:" << m_receiveBuffer.size();
        qCDebug(ntripworker) << "📥 Raw hex (first 40 bytes):" << data.left(40).toHex();
        qCDebug(ntripworker) << "📥 Raw ASCII (first 80):" << QString::fromUtf8(data.left(80));

        processNtripResponse();
    } else if (m_connectionState == WaitingForData || m_connectionState == ReceivingData) {
        qCDebug(ntripworker) << "📡 NTRIP data received:" << data.size() << "bytes in state" << stateToString(m_connectionState);
        processRtcmData(m_receiveBuffer);
        m_receiveBuffer.clear();
        m_packetsReceived++;

        static int dataCounter = 0;
        if (++dataCounter % 20 == 0) {
            qCDebug(ntripworker) << "📡 NTRIP data rate:" << QString::number(m_dataRate, 'f', 1) << "B/s"
                     << "total:" << m_bytesReceived << "bytes";
        }
    } else {
        qCDebug(ntripworker) << "⚠️ NTRIP received" << data.size() << "bytes in unexpected state:" 
                 << stateToString(m_connectionState);
    }
}

void NTRIPWorker::onTcpError(QAbstractSocket::SocketError error)
{
    QString errorString = m_tcpSocket ? m_tcpSocket->errorString() : "unknown";
    qCDebug(ntripworker) << "❌ NTRIP TCP error:" << error << errorString;

    setState(Error);
    emit errorOccurred("NTRIP connection error: " + errorString);

    scheduleReconnect("TCP error");
}

void NTRIPWorker::checkConnectionStatus()
{
    if (!m_isRunning) {
        return;
    }

    qint64 currentTime = QDateTime::currentMSecsSinceEpoch();
    qint64 timeSinceData = currentTime - m_lastDataTime;
    qint64 timeout = m_dataTimeoutMs;

    if (m_connectionState == Authenticating) {
        timeout = 15000;
    } else if (m_connectionState == WaitingForData) {
        timeout = 30000;
    } else if (m_connectionState == Connecting) {
        timeout = 20000;
    }

    if (timeSinceData > timeout) {
        qCDebug(ntripworker) << "⚠️ NTRIP timeout in state" << stateToString(m_connectionState)
                 << "- no activity for" << timeSinceData << "ms (limit:" << timeout << "ms)";

        // A hung connect() usually won't emit a socket error - abort it explicitly
        // so the reconnect can proceed instead of waiting forever.
        if (m_connectionState == Connecting) {
            m_tcpSocket->abort();
        }

        setState(Error);
        scheduleReconnect("timeout");
    } else {
        qCDebug(ntripworker) << "⏱️ NTRIP status check:" << stateToString(m_connectionState)
                 << "| idle:" << timeSinceData << "ms"
                 << "| timeout:" << timeout << "ms"
                 << "| rx:" << m_bytesReceived << "bytes";
    }
}

void NTRIPWorker::attemptReconnect()
{
    if (!m_isRunning) {
        return;
    }

    qCDebug(ntripworker) << "🔄 NTRIP reconnection attempt" << m_reconnectAttempts;

    m_ggaTimer->stop();

    m_headerReceived = false;
    m_receiveBuffer.clear();
    m_lastDataTime = QDateTime::currentMSecsSinceEpoch();

    // Set Connecting BEFORE cleaning up: the async 'disconnected' signal from
    // cleanupConnection() must be ignored by onTcpDisconnected() so it won't
    // re-arm the reconnect timer.
    setState(Connecting);

    cleanupConnection();

    qCDebug(ntripworker) << "🔌 Reconnecting to NTRIP caster:" << m_ntripUrl << ":" << m_ntripPort;
    m_tcpSocket->connectToHost(m_ntripUrl, m_ntripPort);
}

void NTRIPWorker::scheduleReconnect(const QString& reason)
{
    if (!m_isRunning) {
        return;
    }

    // Don't double-arm / double-count if a retry is already pending.
    if (m_reconnectTimer->isActive()) {
        qCDebug(ntripworker) << "🔄 NTRIP reconnect already scheduled, skipping";
        return;
    }

    m_reconnectAttempts++;

    // Backoff: quick retries (10s) for the first 5 attempts, then slower (60s).
    // Never give up permanently - the caster may come back online.
    int delay = (m_reconnectAttempts <= 5) ? 10000 : 60000;
    qCDebug(ntripworker) << "🔄 NTRIP reconnect scheduled after" << reason
             << "(attempt" << m_reconnectAttempts << ", in" << (delay / 1000) << "s)";

    m_reconnectTimer->start(delay);
}

void NTRIPWorker::sendNtripRequest()
{
    if (!m_tcpSocket || m_tcpSocket->state() != QAbstractSocket::ConnectedState) {
        qCDebug(ntripworker) << "❌ Cannot send NTRIP request - socket not connected";
        return;
    }

    QString request = buildNtripRequest();
    QByteArray requestData = request.toUtf8();

    qCDebug(ntripworker) << "📤 NTRIP request (" << requestData.size() << "bytes):";
    for (const QString& line : request.split("\r\n")) {
        if (line.contains("Authorization")) {
            qCDebug(ntripworker) << "  Authorization: Basic <hidden>";
        } else if (!line.isEmpty()) {
            qCDebug(ntripworker) << "  " << line;
        }
    }

    qint64 bytesWritten = m_tcpSocket->write(requestData);
    if (bytesWritten == -1) {
        qCDebug(ntripworker) << "❌ Failed to send NTRIP request";
        setState(Error);
        emit errorOccurred("Failed to send NTRIP request");
    } else {
        qCDebug(ntripworker) << "✅ NTRIP request sent:" << bytesWritten << "bytes";
    }
}

void NTRIPWorker::processNtripResponse()
{
    qCDebug(ntripworker) << "🔍 Parsing NTRIP response, buffer size:" << m_receiveBuffer.size();

    // Check if we received RTCM data directly (some casters skip HTTP headers)
    if (m_receiveBuffer.size() >= 3 && static_cast<quint8>(m_receiveBuffer[0]) == 0xD3) {
        qCDebug(ntripworker) << "✅ NTRIP detected RTCM data directly (no HTTP headers) - auth assumed OK";
        m_headerReceived = true;

        if (m_sendGGAEnabled && !m_ggaString.isEmpty()) {
            setState(WaitingForData);
            sendGGA();
            m_ggaTimer->start(m_ggaInterval);
            qCDebug(ntripworker) << "📡 NTRIP: GGA enabled, sent GGA, waiting for more data";
        } else {
            setState(ReceivingData);
            qCDebug(ntripworker) << "📡 NTRIP: no GGA, processing RTCM data";
        }

        processRtcmData(m_receiveBuffer);
        m_receiveBuffer.clear();
        return;
    }

    int headerEndIndex = -1;
    int separatorLen = 2;

    // Some NTRIP 1.0 casters send "ICY 200 OK\r\n" followed immediately by RTCM data (no blank line)
    int firstLineEnd = m_receiveBuffer.indexOf("\r\n");
    if (firstLineEnd != -1) {
        QByteArray firstLine = m_receiveBuffer.left(firstLineEnd);
        if (firstLine.contains("ICY") || firstLine.contains("200 OK")) {
            qCDebug(ntripworker) << "📥 NTRIP single-line header:" << firstLine;
            headerEndIndex = firstLineEnd;
            separatorLen = 2;
            goto processHeader;
        }
    }

    headerEndIndex = m_receiveBuffer.indexOf("\r\n\r\n");
    if (headerEndIndex == -1) {
        headerEndIndex = m_receiveBuffer.indexOf("\n\n");
        if (headerEndIndex == -1) {
            qCDebug(ntripworker) << "⏳ NTRIP still waiting for complete response header, buffer:" 
                     << m_receiveBuffer.size() << "bytes";
            qCDebug(ntripworker) << "📥 Partial:" << QString::fromUtf8(m_receiveBuffer.left(100));
            return;
        }
        qCDebug(ntripworker) << "📥 NTRIP header found with \\n\\n separator (no \\r)";
        separatorLen = 2;
    } else {
        qCDebug(ntripworker) << "📥 NTRIP header found with \\r\\n\\r\\n separator";
        separatorLen = 4;
    }

processHeader:

    QByteArray header = m_receiveBuffer.left(headerEndIndex);
    QString headerText = QString::fromUtf8(header);

    qCDebug(ntripworker) << "📥 NTRIP response headers:";
    for (const QString& line : headerText.split("\r\n")) {
        qCDebug(ntripworker) << "  " << line;
    }

    if (parseNtripResponse(header)) {
        m_headerReceived = true;

        m_receiveBuffer.remove(0, headerEndIndex + separatorLen);

        qCDebug(ntripworker) << "✅ NTRIP authentication successful, remaining buffer:" << m_receiveBuffer.size() << "bytes";

        if (m_sendGGAEnabled && !m_ggaString.isEmpty()) {
            setState(WaitingForData);
            qCDebug(ntripworker) << "📡 NTRIP GGA enabled - sending GGA to caster...";
            sendGGA();
            m_ggaTimer->start(m_ggaInterval);
            qCDebug(ntripworker) << "⏱️ GGA timer started (interval:" << m_ggaInterval << "ms)";
        } else {
            if (m_sendGGAEnabled && m_ggaString.isEmpty()) {
                qCDebug(ntripworker) << "⚠️ NTRIP GGA enabled but GGA string is empty!";
            }
            setState(ReceivingData);
            qCDebug(ntripworker) << "📡 NTRIP GGA disabled, receiving data directly";
        }

        if (!m_receiveBuffer.isEmpty()) {
            qCDebug(ntripworker) << "📦 Processing" << m_receiveBuffer.size() << "bytes of queued RTCM data";
            processRtcmData(m_receiveBuffer);
            m_receiveBuffer.clear();
        }
    } else {
        qCDebug(ntripworker) << "❌ NTRIP authentication FAILED";
        qCDebug(ntripworker) << "  Response headers:" << headerText;
        setState(Error);
        emit errorOccurred("NTRIP authentication failed");
    }
}

void NTRIPWorker::sendGGA()
{
    if (!m_tcpSocket || m_tcpSocket->state() != QAbstractSocket::ConnectedState) {
        qCDebug(ntripworker) << "❌ Cannot send GGA - socket not connected";
        return;
    }

    if (m_ggaString.isEmpty()) {
        qCDebug(ntripworker) << "⚠️ Cannot send GGA - GGA string is empty";
        return;
    }

    QByteArray ggaData = m_ggaString.toUtf8();
    if (!ggaData.endsWith("\r\n")) {
        ggaData.append("\r\n");
    }

    qCDebug(ntripworker) << "📤 Sending GGA to caster:" << ggaData.left(80).trimmed();
    qCDebug(ntripworker) << "📤 GGA hex:" << ggaData.toHex();

    qint64 bytesWritten = m_tcpSocket->write(ggaData);
    if (bytesWritten == -1) {
        qCDebug(ntripworker) << "❌ Failed to send GGA to caster";
    } else {
        // Actively sending GGA counts as connection activity, otherwise the
        // 30s no-data timeout could kill the link while the caster is idle.
        m_lastDataTime = QDateTime::currentMSecsSinceEpoch();
        bool flushed = m_tcpSocket->flush();
        qCDebug(ntripworker) << "✅ GGA sent:" << bytesWritten << "bytes, flush:" << (flushed ? "ok" : "buffered");
    }
}

void NTRIPWorker::onGgaTimerTimeout()
{
    if (m_connectionState != WaitingForData && m_connectionState != ReceivingData) {
        qCDebug(ntripworker) << "⏱️ GGA timer skipped - wrong state:" << stateToString(m_connectionState);
        return;
    }

    qCDebug(ntripworker) << "⏱️ GGA timer fired - resending GGA (state:" << stateToString(m_connectionState) << ")";
    sendGGA();
}

void NTRIPWorker::configureGGA(const QString& ggaString, bool enabled, int intervalMs)
{
    m_ggaString = ggaString.trimmed();
    m_sendGGAEnabled = enabled;
    m_ggaInterval = qBound(1000, intervalMs, 60000);

    qCDebug(ntripworker) << "⚙️ NTRIP GGA configured: enabled =" << enabled
             << "interval =" << m_ggaInterval << "ms"
             << "string:" << (m_ggaString.isEmpty() ? "(empty)" : m_ggaString.left(60));
}

void NTRIPWorker::updateGGA(const QString& ggaString)
{
    m_ggaString = ggaString.trimmed();
    qCDebug(ntripworker) << "🔄 NTRIP GGA updated:" << (m_ggaString.isEmpty() ? "(empty)" : m_ggaString.left(60));

    if (!m_sendGGAEnabled || m_ggaString.isEmpty())
        return;

    // Ensure timer is running so GGA is sent periodically
    if ((m_connectionState == ReceivingData || m_connectionState == WaitingForData)
        && !m_ggaTimer->isActive()) {
        m_ggaTimer->start(m_ggaInterval);
    }
}

void NTRIPWorker::setState(ConnectionState newState)
{
    if (m_connectionState != newState) {
        ConnectionState oldState = m_connectionState;
        m_connectionState = newState;

        qCDebug(ntripworker) << "🔄 NTRIP state:" << stateToString(oldState)
                << "→" << stateToString(newState);

        emit ntripStatusChanged(static_cast<int>(newState), stateToString(newState));
    }
}

QString NTRIPWorker::stateToString(ConnectionState state) const
{
    switch (state) {
        case Disconnected: return "Disconnected";
        case Connecting: return "Connecting...";
        case Authenticating: return "Authenticating...";
        case WaitingForData: return "Waiting for Data";
        case ReceivingData: return "Receiving Data";
        case Error: return "Connection Error";
        default: return "Unknown State";
    }
}

void NTRIPWorker::resetStatistics()
{
    m_bytesReceived = 0;
    m_packetsReceived = 0;
    m_dataRate = 0.0;
}

void NTRIPWorker::updateDataRate()
{
    static qint64 lastUpdateTime = 0;
    static qint64 lastBytesReceived = 0;

    qint64 currentTime = QDateTime::currentMSecsSinceEpoch();

    if (lastUpdateTime > 0) {
        qint64 timeDelta = currentTime - lastUpdateTime;
        qint64 bytesDelta = m_bytesReceived - lastBytesReceived;

        if (timeDelta > 0) {
            m_dataRate = (bytesDelta * 1000.0) / timeDelta;
        }
    }

    lastUpdateTime = currentTime;
    lastBytesReceived = m_bytesReceived;
}

QString NTRIPWorker::buildNtripRequest() const
{
    QString request;
    request += QString("GET /%1 HTTP/1.1\r\n").arg(m_ntripMount);
    request += QString("Host: %1:%2\r\n").arg(m_ntripUrl).arg(m_ntripPort);

    if (!m_ntripUser.isEmpty() && !m_ntripPassword.isEmpty()) {
        QString credentials = m_ntripUser + ":" + m_ntripPassword;
        QByteArray credentialsBase64 = credentials.toUtf8().toBase64();
        request += QString("Authorization: Basic %1\r\n").arg(QString::fromUtf8(credentialsBase64));
    }

    request += "User-Agent: QtAgOpenGPS NTRIP Client/1.0\r\n";
    request += "Accept: */*\r\n";
    request += "\r\n";

    return request;
}

bool NTRIPWorker::parseNtripResponse(const QByteArray& response)
{
    QString responseText = QString::fromUtf8(response);

    if (responseText.contains("200 OK")) {
        qCDebug(ntripworker) << "✅ NTRIP: found '200 OK' in response";
        return true;
    }

    if (responseText.contains("ICY")) {
        qCDebug(ntripworker) << "✅ NTRIP: found 'ICY' (NTRIP 1.0) in response";
        return true;
    }

    if (responseText.contains("401")) {
        qCDebug(ntripworker) << "❌ NTRIP authentication failed (401 Unauthorized)";
    } else if (responseText.contains("404")) {
        qCDebug(ntripworker) << "❌ NTRIP mount point not found (404)";
    } else if (responseText.contains("403")) {
        qCDebug(ntripworker) << "❌ NTRIP access forbidden (403)";
    } else {
        qCDebug(ntripworker) << "❌ NTRIP unknown response:" << responseText.left(100);
    }

    return false;
}

void NTRIPWorker::processRtcmData(const QByteArray& data)
{
    if (data.isEmpty()) {
        return;
    }

    qCDebug(ntripworker) << "📦 Processing RTCM data:" << data.size() << "bytes";

    processRTCMPackets(data);

    emit ntripDataReceived(data);

    if (m_connectionState != ReceivingData) {
        qCDebug(ntripworker) << "📡 NTRIP transitioning to ReceivingData (RTCM data arrived)";
        setState(ReceivingData);
    }
}

void NTRIPWorker::cleanupConnection()
{
    if (!m_tcpSocket) {
        return;
    }

    QAbstractSocket::SocketState currentState = m_tcpSocket->state();
    qDebug(agioservice) << "🧹 NTRIP cleanup, socket state:" << currentState;

    if (currentState == QAbstractSocket::ConnectedState ||
        currentState == QAbstractSocket::ConnectingState ||
        currentState == QAbstractSocket::HostLookupState) {
        m_tcpSocket->disconnectFromHost();
        qDebug(agioservice) << "  → disconnectFromHost() called";
    }
    else if (currentState != QAbstractSocket::UnconnectedState) {
        m_tcpSocket->abort();
        qDebug(agioservice) << "  → socket aborted";
    }
    else {
        qDebug(agioservice) << "  → already disconnected";
    }
}

bool NTRIPWorker::validateSettings() const
{
    if (m_ntripUrl.isEmpty()) {
        qCDebug(ntripworker) << "❌ NTRIP URL is empty";
        return false;
    }

    if (m_ntripMount.isEmpty()) {
        qCDebug(ntripworker) << "❌ NTRIP mount point is empty";
        return false;
    }

    if (m_ntripPort < 1 || m_ntripPort > 65535) {
        qCDebug(ntripworker) << "❌ NTRIP port is invalid:" << m_ntripPort;
        return false;
    }

    return true;
}

void NTRIPWorker::enableSerialRouting(bool enable)
{
    qCDebug(ntripworker) << "⚙️ RTCM serial routing:" << (enable ? "enabled" : "disabled");

    m_sendToSerialEnabled = enable;

    if (!enable && !m_sendToUDPEnabled) {
        qCWarning(ntripworker) << "⚠️ Both serial and UDP routing disabled - RTCM data will not be forwarded!";
    }

    qCDebug(ntripworker) << "✅ RTCM serial routing configured:" << m_sendToSerialEnabled;
}

void NTRIPWorker::enableUDPBroadcast(bool enable)
{
    qCDebug(ntripworker) << "⚙️ RTCM UDP broadcast:" << (enable ? "enabled" : "disabled");

    m_sendToUDPEnabled = enable;

    if (!enable && !m_sendToSerialEnabled) {
        qCWarning(ntripworker) << "⚠️ Both serial and UDP routing disabled - RTCM data will not be forwarded!";
    }

    qCDebug(ntripworker) << "✅ RTCM UDP broadcast configured:" << m_sendToUDPEnabled;
}

void NTRIPWorker::processRTCMPackets(const QByteArray& data)
{
    m_rtcmBuffer.append(data);

    while (m_rtcmBuffer.size() >= 3) {
        int packetStart = -1;
        for (int i = 0; i < m_rtcmBuffer.size(); ++i) {
            if (static_cast<quint8>(m_rtcmBuffer[i]) == 0xD3) {
                packetStart = i;
                break;
            }
        }

        if (packetStart == -1) {
            m_rtcmBuffer.clear();
            break;
        }

        if (packetStart > 0) {
            m_rtcmBuffer.remove(0, packetStart);
        }

        if (m_rtcmBuffer.size() < 3) break;

        quint16 packetLength = ((static_cast<quint8>(m_rtcmBuffer[1]) & 0x03) << 8) |
                               static_cast<quint8>(m_rtcmBuffer[2]);
        int totalPacketSize = packetLength + 6;

        if (m_rtcmBuffer.size() < totalPacketSize) {
            break;
        }

        QByteArray packet = m_rtcmBuffer.left(totalPacketSize);
        m_rtcmBuffer.remove(0, totalPacketSize);

        if (isValidRTCMPacket(packet)) {
            routeRTCMPacket(packet);
        } else {
            qCDebug(ntripworker) << "⚠️ Invalid RTCM packet discarded, size:" << packet.size();
        }
    }
}

void NTRIPWorker::routeRTCMPacket(const QByteArray& packet)
{
    if (packet.isEmpty()) return;

    if (m_sendToSerialEnabled) {
        sendRTCMToSerial(packet);
    }

    if (m_sendToUDPEnabled) {
        sendRTCMToUDP(packet);
    }

    if (m_sendToSerialEnabled) {
        emit routeRTCMToSerial(packet);
    }
    if (m_sendToUDPEnabled) {
        emit broadcastRTCMToUDP(packet);
    }

    m_totalBytesRouted += packet.size();
    emit rtcmPacketProcessed(packet.size(), m_sendToSerialEnabled ? "Serial" : "UDP");
}

void NTRIPWorker::sendRTCMToSerial(const QByteArray& packet)
{
    qCDebug(ntripworker) << "📶 Routing RTCM to serial ports:" << m_serialRoutingTargets.size() << "targets";

    m_serialPacketsSent++;
    updateRoutingStatistics("Serial", packet.size());
}

void NTRIPWorker::sendRTCMToUDP(const QByteArray& packet)
{
    qCDebug(ntripworker) << "📶 Broadcasting RTCM to UDP:" << m_udpBroadcastAddress << ":" << m_udpBroadcastPort;

    m_udpPacketsSent++;
    updateRoutingStatistics("UDP", packet.size());
}

bool NTRIPWorker::isValidRTCMPacket(const QByteArray& packet) const
{
    if (packet.size() < 6) return false;

    if (static_cast<quint8>(packet[0]) != 0xD3) {
        return false;
    }

    quint16 declaredLength = ((static_cast<quint8>(packet[1]) & 0x03) << 8) |
                            static_cast<quint8>(packet[2]);
    int expectedSize = declaredLength + 6;

    if (packet.size() != expectedSize) {
        return false;
    }

    if (declaredLength > 1023) {
        return false;
    }

    return true;
}

void NTRIPWorker::updateRoutingStatistics(const QString& destination, int bytes)
{
    qCDebug(ntripworker) << "📊 RTCM routing stats:" << destination << bytes << "bytes"
             << "Total routed:" << m_totalBytesRouted
             << "Serial packets:" << m_serialPacketsSent
             << "UDP packets:" << m_udpPacketsSent;
}
