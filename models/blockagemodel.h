// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
#ifndef BLOCKAGEMODEL_H
#define BLOCKAGEMODEL_H

#include <QAbstractListModel>
#include <QVector>

class BlockageModel : public QAbstractListModel
{
    Q_OBJECT

public:
    enum Roles {
        IndexRole = Qt::UserRole + 1,
        CountRole,
        DeviationRole,      // отклонение от среднего, %
        StateRole,          // 0 норма, 1 мало (< seed_blockCountMin), 2 много (>= seed_blockCountMax)
        SessionAvgRole,     // среднее за сессию
        BlockedSecondsRole, // суммарное время в состоянии "мало" за сессию, с
        BlockEventsRole     // число событий блокировки за сессию
    };
    Q_ENUM(Roles)

    struct Row {
        int index = 0;
        int count = 0;
        double deviation = 0;
        int state = 0;
        double sessionAvg = 0;
        double blockedSeconds = 0;
        int blockEvents = 0;
    };

    explicit BlockageModel(QObject *parent = nullptr);

    // QAbstractListModel interface
    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    // Data management
    void setRows(const QVector<Row> &new_rows);
    void updateRows(const QVector<Row> &new_rows);
    void removeRowAt(int at_index);
    void clear();

    void setCount(int at_index, int count);

    // Utility
    int count() const { return rows.count(); }
    Row rowAt(int at_index) const;

    QVector<Row> rows;

private:
};

#endif // BLOCKAGEMODEL_H
