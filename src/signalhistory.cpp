// SPDX-License-Identifier: GPL-3.0-or-later
#include "signalhistory.h"

#include <algorithm>
#include <cmath>
#include <ctime>
#include <limits>
#include <vector>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

qint64 SignalHistory::monotonicNowMs()
{
#ifdef Q_OS_WIN
    // Like CLOCK_BOOTTIME, it keeps counting during sleep.
    return qint64(GetTickCount64());
#else
    timespec ts{};
    if (clock_gettime(CLOCK_BOOTTIME, &ts) != 0) {
        clock_gettime(CLOCK_MONOTONIC, &ts);
    }
    return qint64(ts.tv_sec) * 1000 + ts.tv_nsec / 1000000;
#endif
}

void SignalHistory::addScan(const QList<BssInfo> &results, qint64 nowMs)
{
    for (const auto &b : results) {
        if (b.bssid.isEmpty() || std::isnan(b.signalDbm)) {
            continue;
        }
        const qint64 seenAt = nowMs - std::max(0, b.seenMsAgo);
        Series &s = m_series[b.bssid];
        if (!s.points.isEmpty() && seenAt <= s.points.constLast().timestampMs + SameBeaconMs) {
            continue; // the same beacon again, from the kernel cache
        }
        s.bssid = b.bssid;
        s.ssid = b.ssid;
        s.channel = b.channel;
        s.band = b.band();
        s.associated = b.associated;
        s.points.append({seenAt, b.signalDbm});
    }

    trim(nowMs);
}

void SignalHistory::trim(qint64 nowMs)
{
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

    // Keep the series count per band bounded.
    for (const Band band : {Band::Band24, Band::Band5, Band::Band6}) {
        qsizetype excess = qsizetype(countInBand(band, std::numeric_limits<qint64>::min())) - MaxSeriesPerBand;
        if (excess <= 0) {
            continue;
        }
        std::vector<std::pair<qint64, QString>> candidates;
        for (const auto &s : std::as_const(m_series)) {
            if (s.band == band && !s.associated) {
                candidates.emplace_back(s.points.constLast().timestampMs, s.bssid);
            }
        }
        excess = std::min(excess, qsizetype(candidates.size()));
        if (excess <= 0) {
            continue; // only connections left, which are never evicted
        }
        std::nth_element(candidates.begin(), candidates.begin() + (excess - 1), candidates.end());
        for (qsizetype i = 0; i < excess; ++i) {
            m_series.remove(candidates[size_t(i)].second);
        }
    }
}

void SignalHistory::clear()
{
    m_series.clear();
}

QList<SignalHistory::Series> SignalHistory::relativeTo(qint64 nowMs) const
{
    QList<Series> list;
    for (const auto &s : m_series) {
        Series r = s;
        r.points.clear();
        for (const auto &p : s.points) {
            if (p.timestampMs >= nowMs - MaxAgeMs && p.timestampMs <= nowMs) {
                r.points.append({p.timestampMs - nowMs, p.signalDbm});
            }
        }
        if (!r.points.isEmpty()) {
            list << r;
        }
    }
    // By BSSID, so a saved survey does not depend on hash order.
    std::sort(list.begin(), list.end(), [](const Series &a, const Series &b) {
        return a.bssid < b.bssid;
    });
    return list;
}

void SignalHistory::restore(const QList<Series> &relative, qint64 nowMs)
{
    m_series.clear();
    for (const auto &r : relative) {
        if (r.bssid.isEmpty() || r.points.isEmpty()) {
            continue;
        }
        Series s = r;
        for (auto &p : s.points) {
            p.timestampMs += nowMs;
        }
        m_series.insert(s.bssid, s);
    }
    trim(nowMs);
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
        return s.band == band && !s.points.isEmpty() && s.points.constLast().timestampMs >= fromMs;
    }));
}
