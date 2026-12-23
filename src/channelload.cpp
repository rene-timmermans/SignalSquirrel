// SPDX-License-Identifier: GPL-3.0-or-later
#include "channelload.h"
#include "channelplan.h"

#include <algorithm>
#include <optional>

namespace
{
// A quiet channel is around -95 dBm.
constexpr double HighNoiseDbm = -80;
constexpr double UnexplainedPercent = 20;
constexpr double BusyPercent = 30;

struct Counters {
    quint64 time = 0;
    quint64 busy = 0;
    std::optional<quint64> wifi;
};

Counters countersOf(const ChannelSurvey &s)
{
    Counters c;
    c.time = s.timeMs.value_or(0);
    c.busy = s.busyMs.value_or(0);
    if (s.rxMs) {
        // Without the receive time nothing can be said about the rest.
        c.wifi = *s.rxMs + s.txMs.value_or(0);
    }
    return c;
}

// What was counted since the previous reading. Most drivers count on, some
// start again for every scan; a counter that went back tells which. Empty when
// the adapter did not visit the channel in the meantime.
std::optional<Counters> since(const ChannelSurvey &now, const ChannelSurvey *before)
{
    const Counters a = countersOf(now);
    if (!before) {
        return a;
    }
    const Counters b = countersOf(*before);
    const bool restarted =
        a.time < b.time || a.busy < b.busy || (a.wifi && b.wifi && *a.wifi < *b.wifi) || (a.time == b.time && (a.busy != b.busy || a.wifi != b.wifi));
    if (restarted) {
        return a;
    }
    if (a.time == b.time) {
        return std::nullopt;
    }
    Counters d;
    d.time = a.time - b.time;
    d.busy = a.busy - b.busy;
    if (a.wifi && b.wifi) {
        d.wifi = *a.wifi - *b.wifi;
    }
    return d;
}

double percent(quint64 part, quint64 whole)
{
    return std::clamp(100.0 * double(part) / double(whole), 0.0, 100.0);
}
}

int ChannelLoad::hints() const
{
    int result = NoHint;
    if (!std::isnan(noiseDbm) && noiseDbm >= HighNoiseDbm) {
        result |= HighNoise;
    }
    if (other >= UnexplainedPercent) {
        result |= Unexplained;
    }
    if (busy >= BusyPercent && networks == 0) {
        result |= NoNetworks;
    }
    return result;
}

void ChannelLoadHistory::clear()
{
    m_previous.clear();
    m_channels.clear();
    m_rows.clear();
}

void ChannelLoadHistory::add(const QList<ChannelSurvey> &surveys, const QList<BssInfo> &networks, qint64 timeMs)
{
    // What depends on the networks is determined again for every scan; a
    // measured load stays until the adapter visits the channel again.
    for (auto &c : m_channels) {
        c.networks = 0;
        c.reported = -1;
        c.inUse = false;
    }
    const auto channelAt = [this](int freqMhz) -> ChannelLoad & {
        ChannelLoad &c = m_channels[freqMhz];
        c.freqMhz = freqMhz;
        c.channel = channelFromFrequency(freqMhz);
        return c;
    };

    Row row;
    row.timeMs = timeMs;
    for (const auto &s : surveys) {
        if (bandFromFrequency(s.freqMhz) == Band::Unknown || channelFromFrequency(s.freqMhz) <= 0) {
            continue;
        }
        const bool counts = s.timeMs && s.busyMs && *s.timeMs > 0;
        if (!counts && !s.noiseDbm) {
            continue; // a channel the driver only lists
        }
        ChannelLoad &c = channelAt(s.freqMhz);
        c.inUse = s.inUse;
        if (s.noiseDbm) {
            c.noiseDbm = *s.noiseDbm;
        }
        if (!counts) {
            continue;
        }
        const auto previous = m_previous.constFind(s.freqMhz);
        const auto delta = since(s, previous != m_previous.cend() ? &*previous : nullptr);
        if (!delta || delta->time < MinimumMs) {
            // Keep counting from the previous reading until there is enough.
            continue;
        }
        m_previous.insert(s.freqMhz, s);
        c.busy = percent(delta->busy, delta->time);
        c.wifi = -1;
        c.other = -1;
        if (delta->wifi) {
            c.wifi = std::min(percent(*delta->wifi, delta->time), c.busy);
            c.other = c.busy - c.wifi;
        }
        row.load.insert(s.freqMhz, c.busy);
    }

    QHash<int, double> strongest;
    for (const auto &b : networks) {
        if (b.band() == Band::Unknown || b.channel <= 0) {
            continue;
        }
        ChannelLoad &c = channelAt(b.freqMhz);
        if (b.channelUtilization >= 0 && !std::isnan(b.signalDbm) && (!strongest.contains(b.freqMhz) || b.signalDbm > strongest.value(b.freqMhz))) {
            strongest.insert(b.freqMhz, b.signalDbm);
            c.reported = std::min(b.channelUtilization, 100);
        }
    }
    for (auto it = m_channels.begin(); it != m_channels.end();) {
        it->networks = ChannelPlan::networksOn(networks, it->freqMhz);
        if (!it->measured() && std::isnan(it->noiseDbm) && it->networks == 0) {
            it = m_channels.erase(it); // only known from a network that is gone
            continue;
        }
        if (!it->measured() && it->reported >= 0) {
            row.load.insert(it.key(), it->reported);
        }
        ++it;
    }

    if (!row.load.isEmpty()) {
        m_rows << row;
        if (m_rows.size() > MaxRows) {
            m_rows.removeFirst();
        }
    }
}

QList<ChannelLoad> ChannelLoadHistory::channels(Band band) const
{
    QList<ChannelLoad> result;
    for (const auto &c : m_channels) {
        if (bandFromFrequency(c.freqMhz) == band) {
            result << c;
        }
    }
    return result;
}

const QList<ChannelLoadHistory::Row> &ChannelLoadHistory::rows() const
{
    return m_rows;
}

bool ChannelLoadHistory::hasMeasurements() const
{
    return std::any_of(m_channels.cbegin(), m_channels.cend(), [](const ChannelLoad &c) {
        return c.measured() || !std::isnan(c.noiseDbm);
    });
}
