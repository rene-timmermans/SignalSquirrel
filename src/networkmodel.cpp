// SPDX-License-Identifier: GPL-3.0-or-later
#include "networkmodel.h"
#include "heatmap.h"

#include <KLocalizedString>

#include <QFont>
#include <QHash>
#include <QIcon>
#include <QSet>

using namespace Qt::StringLiterals;

namespace
{
QVariant featureIcon(bool supported)
{
    return QIcon::fromTheme(supported ? u"checkmark"_s : u"dialog-cancel"_s);
}

QString yesNo(bool v)
{
    return v ? i18nc("@item feature supported", "Yes") : i18nc("@item feature not supported", "No");
}

QString signalIconName(double dbm)
{
    if (std::isnan(dbm)) {
        return u"network-wireless-signal-none"_s;
    }
    if (dbm >= -55) {
        return u"network-wireless-signal-excellent"_s;
    }
    if (dbm >= -67) {
        return u"network-wireless-signal-good"_s;
    }
    if (dbm >= -75) {
        return u"network-wireless-signal-ok"_s;
    }
    if (dbm >= -85) {
        return u"network-wireless-signal-weak"_s;
    }
    return u"network-wireless-signal-none"_s;
}
} // namespace

NetworkModel::NetworkModel(QObject *parent)
    : QAbstractTableModel(parent)
{
}

void NetworkModel::setResults(const QList<BssInfo> &results)
{
    // Update in place, keyed by BSSID, so that the selection, the current row
    // and the scroll position in the view survive a rescan.
    QHash<QString, qsizetype> incoming;
    incoming.reserve(results.size());
    for (qsizetype i = 0; i < results.size(); ++i) {
        incoming.insert(results[i].bssid, i);
    }
    // The kernel lists an access point that changed channel twice for a while.
    // Rows are then not keyed uniquely, now or in the previous results: fall
    // back to a full reset.
    const bool duplicates = incoming.size() != results.size();
    if (duplicates || m_hasDuplicates) {
        beginResetModel();
        m_results = results;
        m_hasDuplicates = duplicates;
        endResetModel();
        return;
    }

    // Rows that are gone, removed from the bottom up so indexes stay valid.
    for (qsizetype row = m_results.size() - 1; row >= 0; --row) {
        if (!incoming.contains(m_results[row].bssid)) {
            beginRemoveRows({}, int(row), int(row));
            m_results.removeAt(row);
            endRemoveRows();
        }
    }

    // Rows that remain are updated.
    QSet<QString> present;
    present.reserve(m_results.size());
    for (qsizetype row = 0; row < m_results.size(); ++row) {
        m_results[row] = results[incoming.value(m_results[row].bssid)];
        present.insert(m_results[row].bssid);
    }
    if (!m_results.isEmpty()) {
        Q_EMIT dataChanged(index(0, 0), index(int(m_results.size()) - 1, ColumnCount - 1));
    }

    // New rows are appended.
    QList<BssInfo> added;
    for (const auto &b : results) {
        if (!present.contains(b.bssid)) {
            added << b;
        }
    }
    if (!added.isEmpty()) {
        const int first = int(m_results.size());
        beginInsertRows({}, first, first + int(added.size()) - 1);
        m_results << added;
        endInsertRows();
    }
}

const QList<BssInfo> &NetworkModel::results() const
{
    return m_results;
}

int NetworkModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_results.size());
}

int NetworkModel::columnCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : ColumnCount;
}

QVariant NetworkModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_results.size()) {
        return {};
    }
    const BssInfo &b = m_results.at(index.row());
    const int col = index.column();

    if (role == BssidRole) {
        return b.bssid;
    }

    if (role == Qt::DisplayRole) {
        switch (col) {
        case Ssid:
            return b.ssid.isEmpty() ? i18nc("@item hidden network", "(hidden)") : b.ssid;
        case Bssid:
            return b.bssid;
        case Band:
            return b.bandName();
        case Channel:
            return b.channel;
        case Width:
            return i18nc("@item channel width", "%1 MHz", b.widthMhz);
        case Signal:
            return std::isnan(b.signalDbm) ? QVariant() : QVariant(i18nc("@item signal", "%1 dBm", boundedRound(b.signalDbm)));
        case Security:
            return b.securityLabel();
        case Dot11k:
            return b.rrm ? (b.rrmNeighborReport ? i18nc("@item 802.11k", "Neighbor report") : i18nc("@item 802.11k", "Yes")) : yesNo(false);
        case Dot11v:
            return yesNo(b.btm);
        case Dot11r:
            if (b.ft()) {
                return b.ftOverDs ? i18nc("@item 802.11r", "Over DS") : i18nc("@item 802.11r", "Over the air");
            }
            return yesNo(false);
        case MobilityDomain:
            return b.mdiePresent ? mobilityDomainText(b.mobilityDomain) : QString();
        case Stations:
            return b.stationCount >= 0 ? QVariant(b.stationCount) : QVariant();
        case Utilization:
            return b.channelUtilization >= 0 ? QVariant(i18nc("@item percentage", "%1%", b.channelUtilization)) : QVariant();
        case Phy:
            return QString(u"802.11"_s + b.phy);
        case LastSeen:
            return i18nc("@item seconds ago", "%1 s", QString::number(b.seenMsAgo / 1000.0, 'f', 1));
        default:
            break;
        }
    }

    if (role == SortRole) {
        switch (col) {
        case Channel:
            return b.channel;
        case Signal:
            return std::isnan(b.signalDbm) ? -200.0 : b.signalDbm;
        case Width:
            return b.widthMhz;
        case Stations:
            return b.stationCount;
        case Utilization:
            return b.channelUtilization;
        case LastSeen:
            return b.seenMsAgo;
        case Band:
            return b.freqMhz;
        default:
            return data(index, Qt::DisplayRole);
        }
    }

    if (role == Qt::DecorationRole) {
        switch (col) {
        case Ssid:
            return QIcon::fromTheme(signalIconName(b.signalDbm));
        case Dot11k:
            return featureIcon(b.rrm);
        case Dot11v:
            return featureIcon(b.btm);
        case Dot11r:
            return featureIcon(b.ft());
        case Security:
            return QIcon::fromTheme(b.rsn || b.wpa1 || b.privacy ? u"object-locked"_s : u"object-unlocked"_s);
        default:
            return {};
        }
    }

    if (role == Qt::ForegroundRole && col == Signal && !std::isnan(b.signalDbm)) {
        return Heatmap::colorFor(b.signalDbm, Heatmap::Metric::StrongestSignal).darker(115);
    }

    if (role == Qt::FontRole && b.associated) {
        QFont f;
        f.setBold(true);
        return f;
    }

    if (role == Qt::ToolTipRole) {
        if (col == Security) {
            return i18n("AKM suites: %1", b.akms.isEmpty() ? i18n("none") : b.akms.join(u", "_s));
        }
        if (b.associated) {
            return i18n("Currently associated");
        }
    }

    if (role == Qt::TextAlignmentRole) {
        switch (col) {
        case Channel:
        case Signal:
        case Stations:
        case Utilization:
        case LastSeen:
            return QVariant(Qt::AlignRight | Qt::AlignVCenter);
        default:
            break;
        }
    }
    return {};
}

QVariant NetworkModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (orientation != Qt::Horizontal) {
        return {};
    }
    if (role == Qt::DisplayRole) {
        switch (section) {
        case Ssid:
            return i18nc("@title:column", "SSID");
        case Bssid:
            return i18nc("@title:column", "BSSID");
        case Band:
            return i18nc("@title:column", "Band");
        case Channel:
            return i18nc("@title:column", "Channel");
        case Width:
            return i18nc("@title:column", "Width");
        case Signal:
            return i18nc("@title:column", "Signal");
        case Security:
            return i18nc("@title:column", "Security");
        case Dot11k:
            return i18nc("@title:column", "802.11k");
        case Dot11v:
            return i18nc("@title:column", "802.11v");
        case Dot11r:
            return i18nc("@title:column", "802.11r");
        case MobilityDomain:
            return i18nc("@title:column", "Mobility Domain");
        case Stations:
            return i18nc("@title:column", "Clients");
        case Utilization:
            return i18nc("@title:column", "Utilization");
        case Phy:
            return i18nc("@title:column", "Standard");
        case LastSeen:
            return i18nc("@title:column", "Last Seen");
        default:
            break;
        }
    }
    if (role == Qt::ToolTipRole) {
        switch (section) {
        case Dot11k:
            return i18n("Radio Resource Measurement: neighbour and beacon reports");
        case Dot11v:
            return i18n("BSS Transition Management: network assisted roaming");
        case Dot11r:
            return i18n("Fast BSS Transition: roaming without a full authentication");
        case Stations:
        case Utilization:
            return i18n("From the BSS Load element, when the access point sends it");
        default:
            break;
        }
    }
    return {};
}
