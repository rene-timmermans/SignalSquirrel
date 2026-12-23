// SPDX-License-Identifier: GPL-3.0-or-later
#include "sweephistory.h"
#include "channelplan.h"

#include <algorithm>

void SweepHistory::clear()
{
    *this = {};
}

void SweepHistory::add(const Sweep &sweep)
{
    if (sweep.dbm.isEmpty() || sweep.resolutionHz <= 0) {
        return;
    }
    if (sweep.startKhz != m_latest.startKhz || sweep.resolutionHz != m_latest.resolutionHz || sweep.dbm.size() != m_latest.dbm.size()) {
        clear();
        m_sum.fill(0, sweep.dbm.size());
        m_active.fill(0, sweep.dbm.size());
        m_maximum = sweep.dbm;
    }
    m_latest = sweep;
    m_sweeps << sweep.dbm;
    const QList<float> oldest = m_sweeps.size() > MaxSweeps ? m_sweeps.takeFirst() : QList<float>{};
    for (qsizetype i = 0; i < sweep.dbm.size(); ++i) {
        const float value = sweep.dbm.at(i);
        m_sum[i] += value;
        m_active[i] += value >= ActiveDbm ? 1 : 0;
        m_maximum[i] = std::max(m_maximum.at(i), value);
        if (!oldest.isEmpty()) {
            m_sum[i] -= oldest.at(i);
            m_active[i] -= oldest.at(i) >= ActiveDbm ? 1 : 0;
        }
    }
}

bool SweepHistory::isEmpty() const
{
    return m_sweeps.isEmpty();
}

const Sweep &SweepHistory::latest() const
{
    return m_latest;
}

const QList<QList<float>> &SweepHistory::sweeps() const
{
    return m_sweeps;
}

QList<float> SweepHistory::average() const
{
    QList<float> result;
    result.reserve(m_sum.size());
    for (double sum : m_sum) {
        result << float(sum / double(m_sweeps.size()));
    }
    return result;
}

const QList<float> &SweepHistory::maximum() const
{
    return m_maximum;
}

double SweepHistory::activePercent(qsizetype step) const
{
    return m_sweeps.isEmpty() ? 0 : 100.0 * m_active.value(step) / double(m_sweeps.size());
}

QList<ChannelActivity> SweepHistory::channels(Band band, const QList<BssInfo> &networks) const
{
    QList<ChannelActivity> result;
    if (isEmpty()) {
        return result;
    }
    const double first = m_latest.mhzAt(0);
    const double last = m_latest.mhzAt(m_latest.dbm.size() - 1);
    const QList<float> averages = average();
    const auto channels = ChannelPlan::axisChannels(band);
    for (int channel : channels) {
        ChannelActivity c;
        c.channel = channel;
        c.freqMhz = ChannelPlan::frequencyOf(band, channel);
        // The part of a 20 MHz channel that carries the signal.
        const double low = c.freqMhz - 8.5;
        const double high = c.freqMhz + 8.5;
        if (low < first || high > last) {
            continue;
        }
        int steps = 0;
        c.maximumDbm = -200;
        for (qsizetype i = 0; i < averages.size(); ++i) {
            const double mhz = m_latest.mhzAt(i);
            if (mhz >= low && mhz <= high) {
                ++steps;
                c.averageDbm += averages.at(i);
                c.activePercent += activePercent(i);
                c.maximumDbm = std::max(c.maximumDbm, double(m_maximum.at(i)));
            }
        }
        if (steps == 0) {
            continue;
        }
        c.averageDbm /= steps;
        c.activePercent /= steps;
        c.networks = ChannelPlan::networksOn(networks, c.freqMhz);
        result << c;
    }
    return result;
}
