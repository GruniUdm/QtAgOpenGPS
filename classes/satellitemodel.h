// Copyright (C) 2024 QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
//
// SatelliteModel - QML model for displaying satellite information
// Data comes from NMEA GSV (satellites in view) and GSA (satellites in use) messages

#ifndef SATELLITEMODEL_H
#define SATELLITEMODEL_H

#include <QAbstractListModel>
#include <QVariant>
#include <QMap>
#include <QSet>
#include <QTimer>
#include <QQmlEngine>
#include <QJSEngine>
#include <QtQml/qqmlregistration.h>

#include "pgnparser.h"

class SatelliteModel : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(int size READ rowCount NOTIFY sizeChanged)
    Q_PROPERTY(int inUseCount READ inUseCount NOTIFY sizeChanged)
    Q_PROPERTY(int trackedCount READ trackedCount NOTIFY sizeChanged)
    // [{ systemId, system, inView, inUse }] for every system present, sorted by systemId
    Q_PROPERTY(QVariantList systems READ systems NOTIFY sizeChanged)

public:
    enum SatelliteRoles {
        IdRole = Qt::UserRole + 1,
        RssiRole,
        ElevationRole,
        AzimuthRole,
        SystemIdRole,
        InUseRole,
        SystemNameRole,
        GroupStartRole
    };
    Q_ENUM(SatelliteRoles)

    struct SatelliteItem {
        int id = 0;           // PRN satellite ID
        int rssi = -1;        // Signal strength (dBHz), -1 = not tracked
        int elevation = 0;    // Elevation in degrees
        int azimuth = 0;      // Azimuth in degrees
        int systemId = 0;     // 1=GPS, 2=GLONASS, 3=Galileo, 4=BeiDou, 5=QZSS, 6=NavIC
        bool inUse = false;   // Used in position solution
        bool groupStart = false;  // First satellite of its system in the sorted list
    };

    explicit SatelliteModel(QObject* parent = nullptr);

    static SatelliteModel* create(QQmlEngine* qmlEngine, QJSEngine* jsEngine);
    static SatelliteModel* instance();
    static SatelliteModel* s_instance;

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    // Feed one parsed GSV / GSA sentence
    void processGsv(const PGNParser::ParsedData& gsv);
    void processGsa(const PGNParser::ParsedData& gsa);
    Q_INVOKABLE void clear();

    int inUseCount() const;
    int trackedCount() const;
    QVariantList systems() const;

    Q_INVOKABLE static QString systemName(int systemId);

signals:
    void sizeChanged();

private:
    // One complete GSV cycle (all messages of one talker + signal)
    struct GsvCycle {
        QList<SatelliteItem> satellites;
        qint64 updatedMs = 0;
    };
    struct PendingCycle {
        QList<SatelliteItem> satellites;
        int nextMessage = 0;
    };

    void scheduleRefresh();
    void refresh();
    void pruneStale();

    static QString getUid(int systemId, int prn);

    QList<SatelliteItem> m_satellites;      // What the view shows

    QMap<int, GsvCycle> m_cycles;           // key = talker system * 100 + signal ID
    QMap<int, PendingCycle> m_pending;

    QSet<QString> m_inUseIds;               // "system-prn" from GSA
    QSet<int> m_inUseAnySystem;             // PRNs from GSA whose system is unknown
    qint64 m_lastGsaMs = 0;

    QTimer m_refreshTimer;                  // Coalesces a burst of GSV/GSA into one view update
    QTimer m_staleTimer;                    // Drops data when the receiver stops sending it
};

#endif // SATELLITEMODEL_H
