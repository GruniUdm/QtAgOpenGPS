// Copyright (C) 2024 QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
//
// SatelliteModel - QML model for displaying satellite information
//
// GSV: every talker (GP, GL, GA, GB...) sends its own cycle of 1..N messages,
// NMEA 4.10+ receivers send one cycle per signal (L1, L2, L5...). Each cycle is
// collected separately and replaces only its own previous data when complete.
//
// GSA: one sentence per system per epoch. Sentences arriving close together are
// one epoch; a new epoch replaces the whole in-use set.

#include "satellitemodel.h"
#include <QDateTime>
#include <QLoggingCategory>
#include <algorithm>

Q_LOGGING_CATEGORY(satellite, "satellite")

using namespace Qt::StringLiterals;

namespace {
constexpr int kRefreshDelayMs = 100;    // Wait for the rest of a GSV/GSA burst
constexpr int kGsaEpochGapMs = 50;      // GSA sentences closer than this belong to one epoch
constexpr int kStaleMs = 5000;          // Drop data not refreshed for this long
}

SatelliteModel::SatelliteModel(QObject* parent)
    : QAbstractListModel{parent}
{
    m_refreshTimer.setSingleShot(true);
    m_refreshTimer.setInterval(kRefreshDelayMs);
    connect(&m_refreshTimer, &QTimer::timeout, this, &SatelliteModel::refresh);

    m_staleTimer.setInterval(1000);
    connect(&m_staleTimer, &QTimer::timeout, this, &SatelliteModel::pruneStale);
    m_staleTimer.start();
}

SatelliteModel* SatelliteModel::s_instance = nullptr;

SatelliteModel* SatelliteModel::create(QQmlEngine* qmlEngine, QJSEngine* jsEngine)
{
    Q_UNUSED(qmlEngine)
    Q_UNUSED(jsEngine)
    if (!s_instance) {
        s_instance = new SatelliteModel(nullptr);
    }
    return s_instance;
}

SatelliteModel* SatelliteModel::instance()
{
    return s_instance;
}

int SatelliteModel::rowCount(const QModelIndex& parent) const
{
    Q_UNUSED(parent);
    return static_cast<int>(m_satellites.size());
}

QVariant SatelliteModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() >= rowCount())
        return QVariant();

    const SatelliteItem& sat = m_satellites.at(index.row());
    switch (role) {
    case IdRole:
        return sat.id;
    case RssiRole:
        return sat.rssi;
    case ElevationRole:
        return sat.elevation;
    case AzimuthRole:
        return sat.azimuth;
    case SystemIdRole:
        return sat.systemId;
    case SystemNameRole:
        return systemName(sat.systemId);
    case InUseRole:
        return sat.inUse;
    case GroupStartRole:
        return sat.groupStart;
    }

    return QVariant();
}

QHash<int, QByteArray> SatelliteModel::roleNames() const
{
    return {
        {IdRole, "id"},
        {RssiRole, "rssi"},
        {ElevationRole, "elevation"},
        {AzimuthRole, "azimuth"},
        {SystemIdRole, "systemId"},
        {SystemNameRole, "system"},
        {InUseRole, "inUse"},
        {GroupStartRole, "groupStart"}
    };
}

QString SatelliteModel::systemName(int systemId)
{
    switch (systemId) {
    case 1: return u"GPS"_s;
    case 2: return u"GLONASS"_s;
    case 3: return u"Galileo"_s;
    case 4: return u"BeiDou"_s;
    case 5: return u"QZSS"_s;
    case 6: return u"NavIC"_s;
    default: return u"Unknown"_s;
    }
}

void SatelliteModel::processGsv(const PGNParser::ParsedData& gsv)
{
    const int key = gsv.gnssSystemId * 100 + gsv.gsvSignalId;
    const int total = gsv.gsvTotalMessages;
    const int current = gsv.gsvCurrentMessage;

    if (current == 1) {
        m_pending[key] = PendingCycle{};
    } else {
        auto it = m_pending.find(key);
        if (it == m_pending.end() || it->nextMessage != current) {
            // Lost a message of this cycle - wait for the next one
            m_pending.remove(key);
            return;
        }
    }

    PendingCycle& pending = m_pending[key];
    for (const PGNParser::SatelliteInfo& info : gsv.satellitesData) {
        SatelliteItem sat;
        sat.id = info.prn;
        sat.rssi = info.snr;
        sat.elevation = info.elevation;
        sat.azimuth = info.azimuth;
        sat.systemId = info.systemId;
        pending.satellites.append(sat);
    }
    pending.nextMessage = current + 1;

    if (current >= total) {
        m_cycles[key] = GsvCycle{pending.satellites, QDateTime::currentMSecsSinceEpoch()};
        m_pending.remove(key);
        qCDebug(satellite) << "GSV cycle complete, key" << key << ":" << m_cycles[key].satellites.size() << "sats";
        scheduleRefresh();
    }
}

void SatelliteModel::processGsa(const PGNParser::ParsedData& gsa)
{
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const int systemId = gsa.gnssSystemId;

    // A known system repeating means the next epoch even without a time gap
    bool repeatedSystem = false;
    if (systemId != 0) {
        const QString prefix = QString::number(systemId) + u'-';
        for (const QString& uid : std::as_const(m_inUseIds)) {
            if (uid.startsWith(prefix)) { repeatedSystem = true; break; }
        }
    }

    if (now - m_lastGsaMs > kGsaEpochGapMs || repeatedSystem) {
        m_inUseIds.clear();
        m_inUseAnySystem.clear();
    }
    m_lastGsaMs = now;

    for (int prn : gsa.satellitesInUse) {
        int sys = systemId;
        if (sys == 0) {
            sys = PGNParser::systemIdFromPrn(prn);
        }
        if (sys == 0) {
            m_inUseAnySystem.insert(prn);
        } else {
            m_inUseIds.insert(getUid(sys, prn));
        }
    }

    scheduleRefresh();
}

void SatelliteModel::scheduleRefresh()
{
    if (!m_refreshTimer.isActive()) {
        m_refreshTimer.start();
    }
}

void SatelliteModel::refresh()
{
    // Merge all cycles: the same satellite may appear for several signals - keep the strongest
    QMap<QString, SatelliteItem> merged;
    for (const GsvCycle& cycle : std::as_const(m_cycles)) {
        for (const SatelliteItem& sat : cycle.satellites) {
            const QString uid = getUid(sat.systemId, sat.id);
            auto it = merged.find(uid);
            if (it == merged.end()) {
                merged.insert(uid, sat);
            } else if (sat.rssi > it->rssi) {
                it->rssi = sat.rssi;
            }
        }
    }

    QList<SatelliteItem> list = merged.values();
    std::sort(list.begin(), list.end(), [](const SatelliteItem& a, const SatelliteItem& b) {
        return a.systemId != b.systemId ? a.systemId < b.systemId : a.id < b.id;
    });

    for (int i = 0; i < list.size(); ++i) {
        SatelliteItem& sat = list[i];
        sat.inUse = m_inUseIds.contains(getUid(sat.systemId, sat.id)) || m_inUseAnySystem.contains(sat.id);
        sat.groupStart = (i == 0 || list[i - 1].systemId != sat.systemId);
    }

    bool sameLayout = (list.size() == m_satellites.size());
    for (int i = 0; sameLayout && i < list.size(); ++i) {
        sameLayout = list[i].systemId == m_satellites[i].systemId && list[i].id == m_satellites[i].id;
    }

    if (sameLayout) {
        for (int i = 0; i < list.size(); ++i) {
            const SatelliteItem& a = m_satellites[i];
            const SatelliteItem& b = list[i];
            if (a.rssi != b.rssi || a.elevation != b.elevation || a.azimuth != b.azimuth || a.inUse != b.inUse) {
                m_satellites[i] = b;
                emit dataChanged(index(i), index(i), {RssiRole, ElevationRole, AzimuthRole, InUseRole});
            }
        }
    } else {
        beginResetModel();
        m_satellites = list;
        endResetModel();
    }

    emit sizeChanged();
}

void SatelliteModel::pruneStale()
{
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    bool changed = false;

    for (auto it = m_cycles.begin(); it != m_cycles.end();) {
        if (now - it->updatedMs > kStaleMs) {
            it = m_cycles.erase(it);
            changed = true;
        } else {
            ++it;
        }
    }

    if (now - m_lastGsaMs > kStaleMs && (!m_inUseIds.isEmpty() || !m_inUseAnySystem.isEmpty())) {
        m_inUseIds.clear();
        m_inUseAnySystem.clear();
        changed = true;
    }

    if (changed) {
        refresh();
    }
}

void SatelliteModel::clear()
{
    m_cycles.clear();
    m_pending.clear();
    m_inUseIds.clear();
    m_inUseAnySystem.clear();
    refresh();
}

int SatelliteModel::inUseCount() const
{
    return static_cast<int>(std::count_if(m_satellites.cbegin(), m_satellites.cend(),
                                          [](const SatelliteItem& sat) { return sat.inUse; }));
}

int SatelliteModel::trackedCount() const
{
    return static_cast<int>(std::count_if(m_satellites.cbegin(), m_satellites.cend(),
                                          [](const SatelliteItem& sat) { return sat.rssi > 0; }));
}

QVariantList SatelliteModel::systems() const
{
    QVariantList result;
    QVariantMap current;
    for (const SatelliteItem& sat : m_satellites) {
        if (sat.groupStart) {
            if (!current.isEmpty()) result.append(current);
            current = {{u"systemId"_s, sat.systemId}, {u"system"_s, systemName(sat.systemId)},
                       {u"inView"_s, 0}, {u"inUse"_s, 0}};
        }
        current[u"inView"_s] = current[u"inView"_s].toInt() + 1;
        if (sat.inUse) current[u"inUse"_s] = current[u"inUse"_s].toInt() + 1;
    }
    if (!current.isEmpty()) result.append(current);
    return result;
}

QString SatelliteModel::getUid(int systemId, int prn)
{
    return QString("%1-%2").arg(systemId).arg(prn);
}
