// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
#include "blockagemodel.h"

BlockageModel::BlockageModel(QObject *parent)
    : QAbstractListModel(parent)
{
}

int BlockageModel::rowCount(const QModelIndex &parent) const
{
    if (parent.isValid())
        return 0;
    return rows.count();
}

QVariant BlockageModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= rows.count())
        return QVariant();

    const Row &row = rows[index.row()];

    switch (role) {
    case IndexRole:
        return row.index;
    case CountRole:
        return row.count;
    case DeviationRole:
        return row.deviation;
    case StateRole:
        return row.state;
    case SessionAvgRole:
        return row.sessionAvg;
    case BlockedSecondsRole:
        return row.blockedSeconds;
    case BlockEventsRole:
        return row.blockEvents;
    default:
        return QVariant();
    }
}

QHash<int, QByteArray> BlockageModel::roleNames() const
{
    QHash<int, QByteArray> roles;
    roles[IndexRole] = "secNumber";
    roles[CountRole] = "count";
    roles[DeviationRole] = "deviation";
    roles[StateRole] = "state";
    roles[SessionAvgRole] = "sessionAvg";
    roles[BlockedSecondsRole] = "blockedSeconds";
    roles[BlockEventsRole] = "blockEvents";
    return roles;
}

void BlockageModel::setRows(const QVector<Row> &new_rows)
{
    if (rows.count() != new_rows.count()) {
        beginResetModel();
        rows = new_rows;
        for (int i = 0 ; i < rows.count(); i++) {
            rows[i].index = i;
        }
        endResetModel();
        return;
    }

    QVector<int> changedIndices;
    changedIndices.reserve(new_rows.count());

    for (int i = 0; i < new_rows.count(); i++) {
        if (rows.at(i).count != new_rows.at(i).count) {
            changedIndices.append(i);
        }
    }

    if (changedIndices.isEmpty()) {
        return;
    }

    for (int i = 0; i < new_rows.count(); i++) {
        rows[i] = new_rows[i];
        rows[i].index = i;
    }

    for (int idx : changedIndices) {
        QModelIndex modelIdx = index(idx);
        emit dataChanged(modelIdx, modelIdx);
    }
}

void BlockageModel::updateRows(const QVector<Row> &new_rows)
{
    if (rows.count() != new_rows.count()) {
        setRows(new_rows);
        return;
    }

    int first = -1;
    int last = -1;

    for (int i = 0; i < new_rows.count(); i++) {
        const Row &a = rows.at(i);
        const Row &b = new_rows.at(i);
        if (a.count != b.count || a.deviation != b.deviation || a.state != b.state ||
            a.sessionAvg != b.sessionAvg || a.blockedSeconds != b.blockedSeconds ||
            a.blockEvents != b.blockEvents) {
            if (first < 0) first = i;
            last = i;
        }
    }

    if (first < 0) {
        return;
    }

    for (int i = 0; i < new_rows.count(); i++) {
        rows[i] = new_rows[i];
        rows[i].index = i;
    }

    emit dataChanged(index(first), index(last));
}

void BlockageModel::removeRowAt(int at_index)
{
    beginRemoveRows(QModelIndex(), at_index, at_index);
    rows.removeAt(at_index);
    endRemoveRows();

    //adjust secNumbers to match real index number
    for (int i = 0; i < rows.count(); i++) {
        if (rows[i].index != i) {
            rows[i].index = i;
            QModelIndex idx = index(at_index);
            emit dataChanged(idx, idx, {CountRole});
        }
    }
}

void BlockageModel::clear()
{
    beginResetModel();
    rows.clear();
    endResetModel();
}

void BlockageModel::setCount(int at_index, int count)
{
    rows[at_index].index = at_index;
    rows[at_index].count = count;
    QModelIndex idx = index(at_index);
    emit dataChanged(idx, idx, {CountRole});
}

BlockageModel::Row BlockageModel::rowAt(int at_index) const
{
    if (rows.count() > at_index)
        return rows[at_index];
    return Row();
}
