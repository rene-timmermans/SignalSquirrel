// SPDX-License-Identifier: GPL-3.0-or-later
#include "signalhistory.h"

#include <algorithm>
#include <cmath>

void SignalHistory::addScan(const QList<BssInfo> &results, qint64 nowMs)
{
    for (const auto &b : results) {
        if (b.bssid.isEmpty() || std::isnan(b.signalDbm)) {
            continue;
        }
        const qint64 seenAt = nowMs - std::max(0, b.seenMsAgo);
        Series &s = m_series[b.bssid];
        if (!s.points.isEmpty() && seenAt <= s.points.constLast().timestampMs) {
            continue; // the same beacon again, from the kernel cache
        }
        s.bssid = b.bssid;
        s.ssid = b.ssid;
        s.channel = b.channel;
        s.band = b.band();
        s.associated = b.associated;
        s.points.append({seenAt, b.signalDbm});
    }

    // Forget old samples, and access points not seen for that long.
    const qint64 oldest = nowMs - MaxAgeMs;
    for (auto it = m_series.begin(); it != m_series.end();) {
        auto &points = it->points;
        const auto keep = std::find_if(points.begin(), points.end(), [oldest](const Point &p) {
            return p.timestampMs >= oldest;
        });
        points.erase(points.begin(), keep);
        it = points.isEmpty() ? m_series.erase(it) : std::next(it);
    }
}

void SignalHistory::clear()
{
    m_series.clear();
}

const QHash<QString, SignalHistory::Series> &SignalHistory::series() const
{
    return m_series;
}

QList<SignalHistory::Series> SignalHistory::seriesInBand(Band band, qint64 fromMs) const
{
    QList<Series> list;
    for (const auto &s : m_series) {
        if (s.band == band && !s.points.isEmpty() && s.points.constLast().timestampMs >= fromMs) {
            list << s;
        }
    }
    std::sort(list.begin(), list.end(), [](const Series &a, const Series &b) {
        if (a.points.constLast().signalDbm != b.points.constLast().signalDbm) {
            return a.points.constLast().signalDbm > b.points.constLast().signalDbm;
        }
        return a.bssid < b.bssid;
    });
    return list;
}

int SignalHistory::countInBand(Band band, qint64 fromMs) const
{
    return int(std::count_if(m_series.cbegin(), m_series.cend(), [&](const Series &s) {
        return s.band == band && s.points.constLast().timestampMs >= fromMs;
    }));
}
