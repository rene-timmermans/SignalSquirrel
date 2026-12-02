// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "wifitypes.h"

#include <QList>
#include <QString>

// Scores and explains the current connection, for the Analysis page.
//
// Every score runs from 0 to 100; -1 means the information is not available
// (for example when the access point is not in the last scan). The overall
// score is a weighted average of the scores that are known.
namespace ConnectionAnalysis
{
struct Remark {
    enum Level {
        Good,
        Neutral,
        Attention
    };
    Level level = Neutral;
    QString text; // rich text, values in <b>
};

struct Result {
    bool connected = false;
    int overall = -1;
    int signal = -1;
    int speed = -1;
    int channel = -1;
    int security = -1;
    QList<Remark> remarks;
};

// Weights of the overall score, in percent.
inline constexpr int SignalWeight = 35;
inline constexpr int SpeedWeight = 25;
inline constexpr int ChannelWeight = 25;
inline constexpr int SecurityWeight = 15;

// Highest PHY rate of a link in this mode, width and number of streams, at the
// highest MCS and the shortest guard interval (Mbit/s); 0 when unknown.
double maxRate(LinkRate::Mode mode, int widthMhz, int nss);

// "Wi-Fi 6", "Wi-Fi 6E" (HE in 6 GHz) and so on; empty for legacy or unknown.
QString generationName(LinkRate::Mode mode, Band band);
// Same from what an access point advertises ("ax", "be", ...).
QString generationName(const QString &phy, Band band);

int signalScore(double dbm);
// How close each direction runs to the maximum of the link itself; receive
// counts for 60 %. A basic rate in one direction is a broadcast or management
// frame and is ignored when the other direction has a data rate. -1 when no
// rate is known.
int speedScore(const StationInfo &station);
// Airtime the access point reports as busy, other radios on the same
// frequencies, and the band. overlapping/strong receive the counts.
int channelScore(const BssInfo &current, const QList<BssInfo> &scan, int *overlapping = nullptr, int *strong = nullptr);
int securityScore(const BssInfo &bss);

// True when both BSSIDs are virtual access points of one radio: same
// frequency and the same last five octets (vendors vary the first octet).
bool sameRadio(const BssInfo &a, const BssInfo &b);

// idle: hardly any traffic, so the link rates say little (see RateHistory).
// The speed is then left out of the overall score.
Result analyse(const StationInfo &station, const QString &ssid, const QList<BssInfo> &scan, bool idle = false);

// The rate a driver reports is that of the last frame. On a quiet link that is
// often a broadcast at a basic rate, and rate control steps down while little
// is sent. RateHistory keeps the best rate per direction of a short window, so
// the analysis shows what the link can do rather than what it did last.
class RateHistory
{
public:
    static constexpr qint64 WindowMs = 10000;

    // Returns the station with txRate/rxRate replaced by the best rate of the
    // window; a basic (legacy) rate only counts when nothing better was seen.
    StationInfo add(const StationInfo &station, qint64 nowMs);
    void clear();

    // Fewer than IdlePackets frames in either direction during the last
    // IdleSpanMs or more: rate control has had nothing to work with.
    static constexpr int IdlePackets = 100;
    static constexpr qint64 IdleSpanMs = 3000;
    bool idle() const;

private:
    struct Sample {
        qint64 ms = 0;
        LinkRate tx;
        LinkRate rx;
        quint64 packets = 0;
    };
    QList<Sample> m_samples;
    QString m_bssid;
};
}
