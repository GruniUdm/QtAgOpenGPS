#ifndef CANBRIDGE_H
#define CANBRIDGE_H

#include <QObject>
#include <QByteArray>
#include <QString>

class QSocketNotifier;
class QTimer;

// Bridge between the implement CAN bus and AgOpenGPS PGN packets.
//
// CAN ids and payload layout are identical to the Android CAN/UDP
// service, so the same modules work on both platforms:
//
//   CAN -> AOG                         AOG -> CAN
//   0x01123244  PGN 244 Blockage       PGN 239 Machine      0x01127239
//   0x01144126  PGN 240 RateControl    PGN 241 Rate settings 0x01127241
//   0x01144F31  PGN 223 Yield          PGN 242 Rate PID     0x01127242
//   0x01123243  PGN 243 Wheel speed    PGN 224 Yield cal    0x01127224
//
// All ids are 29-bit extended frames. Outgoing frames carry bytes 5..12 of the
// PGN packet (DLC 8). The bus bitrate is configured by the system
// (ip link set canX type can bitrate ...), the bridge only opens the socket.
//
// SocketCAN is used directly (Linux only). On other platforms open() fails;
// on Android the Java service already bridges CAN to UDP.
class CanBridge : public QObject
{
    Q_OBJECT

public:
    explicit CanBridge(QObject *parent = nullptr);
    ~CanBridge() override;

    // Opens the interface and keeps retrying every few seconds if it is
    // missing or down. Returns true if the socket is open right now.
    bool open(const QString &interfaceName);
    void close();
    bool isOpen() const { return m_fd >= 0; }
    QString interfaceName() const { return m_interfaceName; }

    // Sends a PGN packet as a CAN frame. Returns false if the PGN has no CAN
    // id or the frame could not be written.
    bool sendPgn(const QByteArray &pgnData);

    quint64 rxFrames() const { return m_rxFrames; }
    quint64 txFrames() const { return m_txFrames; }
    quint64 txErrors() const { return m_txErrors; }

    // Pure conversions, no socket involved
    static bool hasTxMapping(quint8 pgn);
    static bool pgnToFrame(const QByteArray &pgnData, quint32 &canId, QByteArray &payload);
    static QByteArray frameToPgn(quint32 canId, const QByteArray &data);

signals:
    void pgnReceived(const QByteArray &pgnPacket);
    void openChanged(bool open);

private slots:
    void onReadable();
    void tryOpen();

private:
    void closeSocket();

    QString m_interfaceName;
    int m_fd = -1;
    QSocketNotifier *m_notifier = nullptr;
    QTimer *m_retryTimer = nullptr;
    QString m_lastError;
    quint64 m_rxFrames = 0;
    quint64 m_txFrames = 0;
    quint64 m_txErrors = 0;
};

#endif // CANBRIDGE_H
