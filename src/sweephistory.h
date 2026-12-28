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
    double utilizationPercent = 0; // the same at the chosen threshold
    int networks = 0;

    // Signals, while no network was found: an indication, not proof.
    bool isUnexplained() const
    {
        return networks == 0 && activePercent >= 10;
    }
};

// Sweeps of one band, with their average, maximum and density.
class SweepHistory
{
public:
    // The noise of the analyser itself stays below this.
    static constexpr int ActiveDbm = -90;
    // The density counts per step of 1 dB, from this strength upwards.
    static constexpr int DensityFloorDbm = -110;
    static constexpr int DensityLevels = 90;

    void clear();
    // A sweep of another band starts a new history.
    void add(const Sweep &sweep, qint64 timeMs = 0);
    void dropOldest();

    bool isEmpty() const;
    const Sweep &latest() const;
    // Oldest first.
    const QList<QList<float>> &sweeps() const;
    const QList<qint64> &times() const;
    QList<float> average() const;
    const QList<float> &maximum() const;
    // Part of the kept sweeps in which this step was at least so strong.
    double percentFrom(qsizetype step, int dbm) const;
    double activePercent(qsizetype step) const;

    // Part of the kept sweeps in which this step had this strength; level 0 is
    // DensityFloorDbm. Weaker and stronger signals count in the outer levels.
    double densityPercent(qsizetype step, int level) const;
    // The highest level that occurs in the kept sweeps, -1 without any.
    int highestLevel(qsizetype step) const;

    // Only channels that the sweep covers.
    QList<ChannelActivity> channels(Band band, const QList<BssInfo> &networks, int thresholdDbm = ActiveDbm) const;

private:
    static int levelOf(float dbm);

    Sweep m_latest;
    QList<QList<float>> m_sweeps;
    QList<qint64> m_times;
    QList<double> m_sum;
    QList<int> m_density; // DensityLevels per step
    QList<float> m_maximum;
};

// Everything measured lately, to look back at. The measurements themselves are
// shared with the history that shows a part of them.
class SweepRecording
{
public:
    static constexpr qint64 MaxMs = 3600000; // an hour
    static constexpr int MaxSweeps = 10000;

    struct Entry {
        qint64 timeMs = 0;
        QList<float> dbm;
    };

    void clear();
    // False when this sweep started a new recording: another band, or a clock
    // that was set back.
    bool add(const Sweep &sweep, qint64 timeMs);

    bool isEmpty() const;
    qint64 oldestMs() const;
    qint64 newestMs() const;
    // Oldest first.
    const QList<Entry> &entries() const;
    // The first entry after this moment.
    qsizetype firstAfter(qint64 timeMs) const;
    // An entry as a sweep.
    Sweep sweepAt(qsizetype index) const;

private:
    int m_startKhz = 0;
    int m_resolutionHz = 0;
    QList<Entry> m_entries;
};
