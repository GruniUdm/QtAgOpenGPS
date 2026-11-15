#ifndef NTRIPWORKER_H
#define NTRIPWORKER_H

#include <QObject>
#include <QTcpSocket>
#include <QTimer>
#include <QByteArray>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QLoggingCategory>

Q_DECLARE_LOGGING_CATEGORY(ntripworker)

class NTRIPWorker : public QObject
{
    Q_OBJECT

    enum ConnectionState {
        Disconnected = 0,
        Connecting = 1,
        Authenticating = 2,
        WaitingForData = 3,
        ReceivingData = 4,
        Error = 5
    };

public:
    explicit NTRIPWorker(QObject *parent = nullptr);
    ~NTRIPWorker();

public slots:
    void startNTRIP(const QString& url, const QString& user,
                   const QString& password, const QString& mount, int port);
    void stopNTRIP();
    void onTcpConnected();
    void onTcpDisconnected();
    void onTcpDataReceived();
    void onTcpError(QAbstractSocket::SocketError error);
    void enableSerialRouting(bool enable);
    void enableUDPBroadcast(bool enable);

    void configureGGA(const QString& ggaString, bool enabled, int intervalMs = 10000);
    void updateGGA(const QString& ggaString);

private slots:
    void checkConnectionStatus();
    void attemptReconnect();
    void scheduleReconnect(const QString& reason);
    void sendNtripRequest();
    void processNtripResponse();
    void sendGGA();
    void onGgaTimerTimeout();

signals:
    void ntripStatusChanged(int status, const QString& statusText);
    void ntripDataReceived(const QByteArray& rtcmData);
    void errorOccurred(const QString& error);

    void routeRTCMToSerial(const QByteArray& rtcmData);
    void broadcastRTCMToUDP(const QByteArray& rtcmData);
    void rtcmPacketProcessed(int size, const QString& destination);

private:
    QTcpSocket* m_tcpSocket;
    QTimer* m_statusTimer;
    QTimer* m_reconnectTimer;
    QByteArray m_receiveBuffer;

    QString m_ntripUrl;
    QString m_ntripUser;
    QString m_ntripPassword;
    QString m_ntripMount;
    int m_ntripPort;

    ConnectionState m_connectionState;
    bool m_isRunning;
    int m_reconnectAttempts;
    qint64 m_lastDataTime;
    int m_dataTimeoutMs;
    bool m_headerReceived;

    qint64 m_bytesReceived;
    int m_packetsReceived;
    double m_dataRate;

    int m_rtcmPacketSize;
    bool m_sendToSerialEnabled;
    bool m_sendToUDPEnabled;
    QStringList m_serialRoutingTargets;
    QString m_udpBroadcastAddress;
    int m_udpBroadcastPort;

    QByteArray m_rtcmBuffer;
    int m_totalBytesRouted;
    int m_serialPacketsSent;
    int m_udpPacketsSent;

    QTimer* m_ggaTimer;
    QString m_ggaString;
    bool m_sendGGAEnabled;
    int m_ggaInterval;

    void setState(ConnectionState newState);
    QString stateToString(ConnectionState state) const;
    void resetStatistics();
    void updateDataRate();

    QString buildNtripRequest() const;
    bool parseNtripResponse(const QByteArray& response);
    void processRtcmData(const QByteArray& data);

    void cleanupConnection();
    bool validateSettings() const;

    void processRTCMPackets(const QByteArray& data);
    void routeRTCMPacket(const QByteArray& packet);
    void sendRTCMToSerial(const QByteArray& packet);
    void sendRTCMToUDP(const QByteArray& packet);
    bool isValidRTCMPacket(const QByteArray& packet) const;
    void updateRoutingStatistics(const QString& destination, int bytes);
};

#endif // NTRIPWORKER_H
