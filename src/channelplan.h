// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "wifitypes.h"

// Channel geometry and channel recommendations.
namespace ChannelPlan
{
struct Span {
    int centerMhz = 0;
    int widthMhz = 20;
    int lowMhz() const
    {
        return centerMhz - widthMhz / 2;
    }
    int highMhz() const
    {
        return centerMhz + widthMhz / 2;
    }
};

struct Candidate {
    int channel = 0; // primary 20 MHz channel to configure
    Span span;
    double interferenceDbm = -100; // summed power of overlapping networks, -100 when none
    int overlapping = 0; // number of BSSes that overlap
    bool dfs = false;
};

int frequencyOf(Band band, int channel);

// Centre of the aligned block of widthMhz that contains the primary channel
// (5 and 6 GHz channelisation; in 2.4 GHz 40 MHz is assumed above the primary on 1-7).
int alignedCenter(Band band, int channel, int widthMhz);

// Frequency range covered by a BSS, using the parsed centre when known.
Span spanOf(const BssInfo &bss);

// 20 MHz channels that exist in a band (Europe/US common set for 5 GHz).
QList<int> channels(Band band);

// Channels used to label the axis.
QList<int> axisChannels(Band band);

// Frequency range shown on the axis.
Span axisRange(Band band);

bool isDfs(const Span &span);

// Number of networks that overlap the 20 MHz channel around freqMhz.
int networksOn(const QList<BssInfo> &networks, int freqMhz);

// Candidate channels for a new network of widthMhz, least interference first.
// 2.4 GHz only considers 1, 6 and 11; 6 GHz 20 MHz only Preferred Scanning Channels.
QList<Candidate> rank(const QList<BssInfo> &networks, Band band, int widthMhz);

// Score of 0 to 10 in half steps for the channel rating: 10 when free,
// 5 at -65 dBm of interference, 0 at -30 dBm or more.
double stars(const Candidate &candidate);

// Whether ranked.at(index) is recommended: one of the three best, and an
// alternative only when within 6 dB of the best one.
bool isRecommended(const QList<Candidate> &ranked, qsizetype index);
}
