// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "wispy.h"

#include <QList>

// What a spectrum analyser measured on one channel.
struct ChannelActivity {
    int channel = 0;
    int freqMhz = 0;
    double averageDbm = 0;
    double maximumDbm = 0;
    double activePercent = 0; // part of the measurements with a signal
    int networks = 0;

    // Signals, while no network was found: an indication, not proof.
    bool isUnexplained() const
    {
        return networks == 0 && activePercent >= 10;
    }
};

// The recent sweeps of one band, with their average and maximum.
class SweepHistory
{
public:
    static constexpr int MaxSweeps = 300;
    // The noise of the analyser itself stays below this.
    static constexpr float ActiveDbm = -90;

    void clear();
    // A sweep of another band starts a new history.
    void add(const Sweep &sweep);

    bool isEmpty() const;
    const Sweep &latest() const;
    // Oldest first.
    const QList<QList<float>> &sweeps() const;
    QList<float> average() const;
    // Since the last clear().
    const QList<float> &maximum() const;
    // Part of the kept sweeps in which this step had a signal.
    double activePercent(qsizetype step) const;

    // Only channels that the sweep covers.
    QList<ChannelActivity> channels(Band band, const QList<BssInfo> &networks) const;

private:
    Sweep m_latest;
    QList<QList<float>> m_sweeps;
    QList<double> m_sum;
    QList<int> m_active;
    QList<float> m_maximum;
};
