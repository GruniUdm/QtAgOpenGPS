#include "canbridge.h"

#include <QDebug>
#include <QLoggingCategory>
#include <QSocketNotifier>
#include <QTimer>

#if defined(Q_OS_LINUX) && !defined(Q_OS_ANDROID)
#define CANBRIDGE_SOCKETCAN 1
#include <cerrno>
#include <cstring>
#include <iterator>
#include <fcntl.h>
#include <net/if.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <unistd.h>
#include <linux/can.h>
#include <linux/can/raw.h>
#endif

Q_LOGGING_CATEGORY(canbridge_log, "canbridge.qtagopengps")

namespace {

// Same ids as the Android CAN/UDP service
constexpr quint32 BLOCKAGE_CAN_ID   = 0x01123244;  // -> PGN 244
constexpr quint32 RATE_DATA_CAN_ID  = 0x01144126;  // -> PGN 240
constexpr quint32 YIELD_DATA_CAN_ID = 0x01144F31;  // -> PGN 223
constexpr quint32 WHEEL_SPEED_CAN_ID = 0x01123243; // -> PGN 243

constexpr quint32 RX_IDS[] = { BLOCKAGE_CAN_ID, RATE_DATA_CAN_ID, YIELD_DATA_CAN_ID, WHEEL_SPEED_CAN_ID };

constexpr int RETRY_INTERVAL_MS = 3000;

quint32 txIdForPgn(quint8 pgn)
{
    switch (pgn) {
    case 239: return 0x01127239;  // Machine data (sections, hydraulics)
    case 241: return 0x01127241;  // Rate settings
    case 242: return 0x01127242;  // Rate PID
    case 224: return 0x01127224;  // Yield calibration command
    default:  return 0;
    }
}

QByteArray buildPgn(quint8 source, quint8 pgn, const QByteArray &payload)
{
    QByteArray packet;
    packet.reserve(payload.size() + 6);
    packet.append(char(0x80));
    packet.append(char(0x81));
    packet.append(char(source));
    packet.append(char(pgn));
    packet.append(char(payload.size()));
    packet.append(payload);

    quint8 crc = 0;
    for (int i = 2; i < packet.size(); ++i)
        crc += static_cast<quint8>(packet[i]);
    packet.append(char(crc));
    return packet;
}

} // namespace

CanBridge::CanBridge(QObject *parent)
    : QObject(parent)
    , m_retryTimer(new QTimer(this))
{
    m_retryTimer->setInterval(RETRY_INTERVAL_MS);
    connect(m_retryTimer, &QTimer::timeout, this, &CanBridge::tryOpen);
}

CanBridge::~CanBridge()
{
    closeSocket();
}

bool CanBridge::hasTxMapping(quint8 pgn)
{
    return txIdForPgn(pgn) != 0;
}

bool CanBridge::pgnToFrame(const QByteArray &pgnData, quint32 &canId, QByteArray &payload)
{
    if (pgnData.size() < 6 ||
        static_cast<quint8>(pgnData[0]) != 0x80 || static_cast<quint8>(pgnData[1]) != 0x81)
        return false;

    canId = txIdForPgn(static_cast<quint8>(pgnData[3]));
    if (canId == 0)
        return false;

    // Bytes 5..12 of the packet, zero padded when the PGN is shorter.
    // The trailing CRC is never part of the payload.
    payload = pgnData.mid(5, qMin(8, int(pgnData.size()) - 6));
    payload.append(QByteArray(8 - payload.size(), '\0'));
    return true;
}

QByteArray CanBridge::frameToPgn(quint32 canId, const QByteArray &data)
{
    switch (canId) {
    case BLOCKAGE_CAN_ID:     // module, section, value lo/hi
        if (data.size() < 4) return {};
        return buildPgn(0x7B, 0xF4, data.left(4));
    case RATE_DATA_CAN_ID:    // module, applied lo/hi, acc qty lo/hi, pwm, sensor status
        if (data.size() < 7) return {};
        return buildPgn(0x7B, 0xF0, data.left(7));
    case YIELD_DATA_CAN_ID:   // pulses lo/hi, load, period lo/hi, low time lo/hi, cal status
        if (data.size() < 8) return {};
        return buildPgn(0x7D, 0xDF, data.left(8));
    case WHEEL_SPEED_CAN_ID:  // module, (2 unused), speed lo/hi, counts 0..2
        if (data.size() < 8) return {};
        return buildPgn(0x7B, 0xF3, data.left(1) + data.mid(3, 5));
    default:
        return {};
    }
}

bool CanBridge::open(const QString &interfaceName)
{
    if (isOpen() && interfaceName == m_interfaceName)
        return true;

    close();
    m_interfaceName = interfaceName;
    m_lastError.clear();
    tryOpen();
    if (!isOpen())
        m_retryTimer->start();
    return isOpen();
}

void CanBridge::close()
{
    m_retryTimer->stop();
    closeSocket();
}

void CanBridge::closeSocket()
{
    if (m_notifier) {
        m_notifier->setEnabled(false);
        delete m_notifier;
        m_notifier = nullptr;
    }
#ifdef CANBRIDGE_SOCKETCAN
    if (m_fd >= 0) {
        ::close(m_fd);
        m_fd = -1;
        qCInfo(canbridge_log) << "CAN" << m_interfaceName << "closed";
        emit openChanged(false);
    }
#endif
}

void CanBridge::tryOpen()
{
    if (isOpen() || m_interfaceName.isEmpty())
        return;

#ifdef CANBRIDGE_SOCKETCAN
    auto fail = [this](const QString &error) {
        // Log only when the reason changes, the retry timer runs every few seconds
        if (error != m_lastError)
            qCWarning(canbridge_log) << "CAN" << m_interfaceName << "open failed:" << error;
        m_lastError = error;
    };

    const QByteArray name = m_interfaceName.toLocal8Bit();
    const unsigned int ifIndex = if_nametoindex(name.constData());
    if (ifIndex == 0) {
        fail(QStringLiteral("no such interface"));
        return;
    }

    int fd = ::socket(PF_CAN, SOCK_RAW | SOCK_NONBLOCK | SOCK_CLOEXEC, CAN_RAW);
    if (fd < 0) {
        fail(QString::fromLocal8Bit(strerror(errno)));
        return;
    }

    can_filter filters[std::size(RX_IDS)];
    for (size_t i = 0; i < std::size(RX_IDS); ++i) {
        filters[i].can_id = RX_IDS[i] | CAN_EFF_FLAG;
        filters[i].can_mask = CAN_EFF_MASK | CAN_EFF_FLAG | CAN_RTR_FLAG;
    }
    setsockopt(fd, SOL_CAN_RAW, CAN_RAW_FILTER, filters, sizeof(filters));

    sockaddr_can addr {};
    addr.can_family = AF_CAN;
    addr.can_ifindex = int(ifIndex);
    if (::bind(fd, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) < 0) {
        fail(QString::fromLocal8Bit(strerror(errno)));
        ::close(fd);
        return;
    }

    ifreq ifr {};
    strncpy(ifr.ifr_name, name.constData(), IFNAMSIZ - 1);
    const bool isUp = ioctl(fd, SIOCGIFFLAGS, &ifr) == 0 && (ifr.ifr_flags & IFF_UP);

    m_fd = fd;
    m_lastError.clear();
    m_retryTimer->stop();
    m_notifier = new QSocketNotifier(fd, QSocketNotifier::Read, this);
    connect(m_notifier, &QSocketNotifier::activated, this, &CanBridge::onReadable);

    qCInfo(canbridge_log) << "CAN" << m_interfaceName << "opened"
                          << (isUp ? "" : "(interface is DOWN - set bitrate and bring it up)");
    emit openChanged(true);
#else
    if (m_lastError.isEmpty())
        qCWarning(canbridge_log) << "SocketCAN is not available on this platform";
    m_lastError = QStringLiteral("unsupported");
#endif
}

void CanBridge::onReadable()
{
#ifdef CANBRIDGE_SOCKETCAN
    while (m_fd >= 0) {
        can_frame frame;
        const ssize_t n = ::read(m_fd, &frame, sizeof(frame));
        if (n < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK)
                return;
            // ENETDOWN etc: reopen once the interface is back
            qCWarning(canbridge_log) << "CAN" << m_interfaceName << "read error:" << strerror(errno);
            closeSocket();
            m_retryTimer->start();
            return;
        }
        if (n != sizeof(frame) || !(frame.can_id & CAN_EFF_FLAG) || (frame.can_id & CAN_RTR_FLAG))
            continue;

        ++m_rxFrames;
        const QByteArray data(reinterpret_cast<const char *>(frame.data), qMin<int>(frame.can_dlc, 8));
        const QByteArray packet = frameToPgn(frame.can_id & CAN_EFF_MASK, data);
        if (!packet.isEmpty())
            emit pgnReceived(packet);
    }
#endif
}

bool CanBridge::sendPgn(const QByteArray &pgnData)
{
    quint32 canId = 0;
    QByteArray payload;
    if (!pgnToFrame(pgnData, canId, payload))
        return false;

#ifdef CANBRIDGE_SOCKETCAN
    if (m_fd < 0) {
        ++m_txErrors;
        return false;
    }

    can_frame frame {};
    frame.can_id = canId | CAN_EFF_FLAG;
    frame.can_dlc = 8;
    memcpy(frame.data, payload.constData(), 8);

    if (::write(m_fd, &frame, sizeof(frame)) != sizeof(frame)) {
        // ENOBUFS when nobody acknowledges the frames (no module / wrong bitrate)
        if (m_txErrors++ % 100 == 0)
            qCWarning(canbridge_log) << "CAN" << m_interfaceName << "write error:" << strerror(errno)
                                     << "(" << m_txErrors << "failed frames )";
        return false;
    }
    ++m_txFrames;
    return true;
#else
    ++m_txErrors;
    return false;
#endif
}
