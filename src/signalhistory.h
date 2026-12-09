// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "wifitypes.h"

#include <QHash>
#include <QList>
#include <QString>

// Signal of every access point over time, built from scan results. Each BSS is
// a series; a scan that did not see a BSS leaves a gap in its series.
class SignalHistory
{
public:
    struct Point {
        qint64 timestampMs = 0;
        double signalDbm = 0;
    };
    struct Series {
        QString bssid;
        QString ssid;
        int channel = 0;
        Band band = Band::Band24;
        bool associated = false;
        QList<Point> points;
    };

    // How long samples are kept.
    static constexpr qint64 MaxAgeMs = qint64(60) * 60 * 1000;
    // Two points further apart than this are not joined by a line.
    static constexpr qint64 MaxGapMs = qint64(45) * 1000;
    // A cached result this close to the last point is the same beacon; the
    // kernel's age comes in jiffies, so the computed time jitters a little.
    static constexpr qint64 SameBeaconMs = 1000;
    // Most series kept per band. A beacon flood brings thousands of new
    // BSSIDs per scan; the ones not seen for the longest time go first.
    static constexpr int MaxSeriesPerBand = 256;

    // Milliseconds on a clock that does not jump when the wall clock is set
    // and keeps counting during suspend (CLOCK_BOOTTIME). Use it for nowMs.
    static qint64 monotonicNowMs();

    // Adds one scan. A BSS is placed at the time it was last seen; results the
    // kernel kept from an earlier scan (not newer than the last point) are ignored.
    // The associated access point is never evicted by the per-band cap.
    void addScan(const QList<BssInfo> &results, qint64 nowMs);
    void clear();

    // Every series with its point times relative to nowMs (0 or less), for
    // saving with a survey; points older than MaxAgeMs are left out.
    QList<Series> relativeTo(qint64 nowMs) const;
    // Replaces the history with saved series whose point times are relative,
    // as if they ended at nowMs. The usual age and count limits apply.
    void restore(const QList<Series> &relative, qint64 nowMs);

    const QHash<QString, Series> &series() const;
    // Series of one band with at least one point at or after fromMs, strongest
    // latest signal first.
    QList<Series> seriesInBand(Band band, qint64 fromMs) const;
    int countInBand(Band band, qint64 fromMs) const;

private:
    // Forgets old samples and keeps the series count per band bounded.
    void trim(qint64 nowMs);
    QHash<QString, Series> m_series;
};
