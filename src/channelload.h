// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "wifitypes.h"

#include <QHash>
#include <QList>
#include <QMap>

// How busy a 20 MHz channel is, and how much of that is not Wi-Fi the adapter
// could decode. Percentages are of the time the adapter listened; -1 is unknown.
struct ChannelLoad {
    enum Hint {
        NoHint = 0,
        HighNoise = 1, // the noise floor is far above what a quiet channel has
        Unexplained = 2, // much of the load is not Wi-Fi the adapter decoded
        NoNetworks = 4, // busy, while no network was found on or next to it
    };
    int freqMhz = 0;
    int channel = 0;
    double busy = -1; // measured by the adapter
    double wifi = -1; // part of busy: frames received and sent
    double other = -1; // the rest of busy
    double noiseDbm = NAN;
    int reported = -1; // load according to the strongest access point (BSS load)
    int networks = 0; // networks whose channel overlaps this one
    bool inUse = false;

    bool measured() const
    {
        return busy >= 0;
    }
    // What to show as the load: the measurement, or else what an access point says.
    double load() const
    {
        return measured() ? busy : reported;
    }
    // Combination of Hint values. Indications, not proof: only a spectrum
    // analyser can tell what the signal is.
    int hints() const;
};

// Turns the counters of the adapter into the load between two readings and
// keeps the recent past.
class ChannelLoadHistory
{
public:
    static constexpr int MaxRows = 240;
    // A shorter visit to a channel says too little.
    static constexpr quint64 MinimumMs = 5;

    struct Row {
        qint64 timeMs = 0; // steady clock
        QMap<int, double> load; // frequency -> percent
    };

    void clear();
    // The reading that belongs to a scan and the networks it found.
    void add(const QList<ChannelSurvey> &surveys, const QList<BssInfo> &networks, qint64 timeMs);

    // The latest state per channel of a band, in order of frequency.
    QList<ChannelLoad> channels(Band band) const;
    // Oldest first.
    const QList<Row> &rows() const;
    // The adapter reported the load, or the noise floor, of at least one channel.
    bool hasMeasurements() const;

private:
    QHash<int, ChannelSurvey> m_previous;
    QMap<int, ChannelLoad> m_channels;
    QList<Row> m_rows;
};
