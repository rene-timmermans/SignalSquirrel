// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "wifitypes.h"

#include <QAbstractTableModel>

class NetworkModel : public QAbstractTableModel
{
    Q_OBJECT
public:
    enum Column {
        Ssid,
        Bssid,
        Band,
        Channel,
        Width,
        Signal,
        Security,
        Dot11k,
        Dot11v,
        Dot11r,
        MobilityDomain,
        Stations,
        Utilization,
        Phy,
        LastSeen,
        ColumnCount
    };
    static constexpr int SortRole = Qt::UserRole + 1;
    static constexpr int BssidRole = Qt::UserRole + 2;

    explicit NetworkModel(QObject *parent = nullptr);

    void setResults(const QList<BssInfo> &results);
    const QList<BssInfo> &results() const;

    int rowCount(const QModelIndex &parent = {}) const override;
    int columnCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role = Qt::DisplayRole) const override;

private:
    QList<BssInfo> m_results;
    bool m_hasDuplicates = false; // m_results lists a BSSID more than once
};
