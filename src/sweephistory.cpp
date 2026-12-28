// SPDX-License-Identifier: GPL-3.0-or-later
#include "sweephistory.h"
#include "channelplan.h"

#include <algorithm>
#include <cmath>
#include <numeric>

void SweepHistory::clear()
{
    *this = {};
}

void SweepHistory::add(const Sweep &sweep, qint64 timeMs)
{
    if (sweep.dbm.isEmpty() || sweep.resolutionHz <= 0) {
        return;
    }
    if (m_sweeps.isEmpty() || sweep.startKhz != m_latest.startKhz || sweep.resolutionHz != m_latest.resolutionHz || sweep.dbm.size() != m_latest.dbm.size()) {
        clear();
        m_sum.fill(0, sweep.dbm.size());
        m_density.fill(0, sweep.dbm.size() * DensityLevels);
        m_maximum = sweep.dbm;
    }
    m_latest = sweep;
    m_sweeps << sweep.dbm;
    m_times << timeMs;
    for (qsizetype i = 0; i < sweep.dbm.size(); ++i) {
        const float value = sweep.dbm.at(i);
        m_sum[i] += value;
        ++m_density[i * DensityLevels + levelOf(value)];
        m_maximum[i] = std::max(m_maximum.at(i), value);
    }
}

void SweepHistory::dropOldest()
{
    if (m_sweeps.size() <= 1) {
        clear();
        return;
    }
    const QList<float> oldest = m_sweeps.takeFirst();
    m_times.removeFirst();
    for (qsizetype i = 0; i < oldest.size(); ++i) {
        const float value = oldest.at(i);
        m_sum[i] -= value;
        --m_density[i * DensityLevels + levelOf(value)];
        if (value >= m_maximum.at(i)) {
            // It was the highest: look for the next one, or its equal.
            float highest = m_sweeps.first().at(i);
            for (auto it = m_sweeps.cbegin(); it != m_sweeps.cend() && highest < value; ++it) {
                highest = std::max(highest, it->at(i));
            }
            m_maximum[i] = highest;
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

const QList<qint64> &SweepHistory::times() const
{
    return m_times;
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

double SweepHistory::percentFrom(qsizetype step, int dbm) const
{
    if (m_sweeps.isEmpty() || step < 0 || step >= m_latest.dbm.size()) {
        return 0;
    }
    const auto first = m_density.cbegin() + step * DensityLevels;
    const int count = std::accumulate(first + levelOf(float(dbm)), first + DensityLevels, 0);
    return 100.0 * count / double(m_sweeps.size());
}

double SweepHistory::activePercent(qsizetype step) const
{
    return percentFrom(step, ActiveDbm);
}

int SweepHistory::levelOf(float dbm)
{
    return std::clamp(int(std::floor(dbm)) - DensityFloorDbm, 0, DensityLevels - 1);
}

double SweepHistory::densityPercent(qsizetype step, int level) const
{
    return m_sweeps.isEmpty() || level < 0 || level >= DensityLevels ? 0 : 100.0 * m_density.value(step * DensityLevels + level) / double(m_sweeps.size());
}

int SweepHistory::highestLevel(qsizetype step) const
{
    int level = DensityLevels - 1;
    while (level >= 0 && m_density.value(step * DensityLevels + level) == 0) {
        --level;
    }
    return level;
}

QList<ChannelActivity> SweepHistory::channels(Band band, const QList<BssInfo> &networks, int thresholdDbm) const
{
    QList<ChannelActivity> result;
    if (isEmpty()) {
        return result;
    }
    const double first = m_latest.mhzAt(0);
    const double last = m_latest.mhzAt(double(m_latest.dbm.size() - 1));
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
            const double mhz = m_latest.mhzAt(double(i));
            if (mhz >= low && mhz <= high) {
                ++steps;
                c.averageDbm += averages.at(i);
                c.activePercent += activePercent(i);
                c.utilizationPercent += percentFrom(i, thresholdDbm);
                c.maximumDbm = std::max(c.maximumDbm, double(m_maximum.at(i)));
            }
        }
        if (steps == 0) {
            continue;
        }
        c.averageDbm /= steps;
        c.activePercent /= steps;
        c.utilizationPercent /= steps;
        c.networks = ChannelPlan::networksOn(networks, c.freqMhz);
        result << c;
    }
    return result;
}

// ---------------------------------------------------------------------------

void SweepRecording::clear()
{
    *this = {};
}

bool SweepRecording::add(const Sweep &sweep, qint64 timeMs)
{
    constexpr qint64 SetBackMs = 5000;
    bool same = !m_entries.isEmpty() && sweep.startKhz == m_startKhz && sweep.resolutionHz == m_resolutionHz && sweep.dbm.size() == m_entries.last().dbm.size();
    if (same && timeMs < newestMs()) {
        same = newestMs() - timeMs < SetBackMs;
        timeMs = same ? newestMs() : timeMs;
    }
    if (!same) {
        clear();
        m_startKhz = sweep.startKhz;
        m_resolutionHz = sweep.resolutionHz;
    }
    m_entries << Entry{timeMs, sweep.dbm};
    while (m_entries.size() > MaxSweeps || m_entries.first().timeMs < timeMs - MaxMs) {
        m_entries.removeFirst();
    }
    return same;
}

bool SweepRecording::isEmpty() const
{
    return m_entries.isEmpty();
}

qint64 SweepRecording::oldestMs() const
{
    return m_entries.isEmpty() ? 0 : m_entries.first().timeMs;
}

qint64 SweepRecording::newestMs() const
{
    return m_entries.isEmpty() ? 0 : m_entries.last().timeMs;
}

const QList<SweepRecording::Entry> &SweepRecording::entries() const
{
    return m_entries;
}

qsizetype SweepRecording::firstAfter(qint64 timeMs) const
{
    const auto it = std::upper_bound(m_entries.cbegin(), m_entries.cend(), timeMs, [](qint64 t, const Entry &e) {
        return t < e.timeMs;
    });
    return it - m_entries.cbegin();
}

Sweep SweepRecording::sweepAt(qsizetype index) const
{
    return {m_startKhz, m_resolutionHz, m_entries.value(index).dbm};
}
