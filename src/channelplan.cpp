// SPDX-License-Identifier: GPL-3.0-or-later
#include "channelplan.h"

#include <QSet>

#include <algorithm>
#include <cmath>
#include <utility>

namespace ChannelPlan
{
int frequencyOf(Band band, int channel)
{
    switch (band) {
    case Band::Band24:
        return channel == 14 ? 2484 : 2407 + 5 * channel;
    case Band::Band5:
        return 5000 + 5 * channel;
    case Band::Band6:
        return channel == 2 ? 5935 : 5950 + 5 * channel;
    case Band::Unknown:
        break;
    }
    return 0;
}

int alignedCenter(Band band, int channel, int widthMhz)
{
    const int freq = frequencyOf(band, channel);
    if (widthMhz <= 20) {
        return freq;
    }
    if (band == Band::Band24) {
        return freq + (channel <= 7 ? 10 : -10);
    }
    const int block = widthMhz / 5; // in channel numbers
    // UNII-3 (149+) is aligned on 149, the rest of 5 GHz on 36, 6 GHz on 1.
    const int base = band == Band::Band6 ? 1 : (channel >= 149 ? 149 : 36);
    if (channel < base) {
        return freq;
    }
    const int start = base + ((channel - base) / block) * block;
    return frequencyOf(band, start + block / 2 - 2);
}

Span spanOf(const BssInfo &bss)
{
    Span s;
    if (bss.band() == Band::Unknown) {
        s.widthMhz = 0; // nothing to place, and nothing to overlap with
        return s;
    }
    s.widthMhz = std::max(20, bss.widthMhz);
    if (bss.centerFreqMhz > 0) {
        s.centerMhz = bss.centerFreqMhz;
    } else if (bss.channel > 0) {
        s.centerMhz = alignedCenter(bss.band(), bss.channel, s.widthMhz);
    } else {
        s.centerMhz = bss.freqMhz; // between channel numbers: the frequency itself is the best guess
    }
    if (bss.band() == Band::Band24 && s.widthMhz == 20) {
        s.widthMhz = 22; // DSSS/OFDM mask in 2.4 GHz is drawn as 22 MHz, as analyzers do
    }
    return s;
}

QList<int> channels(Band band)
{
    QList<int> out;
    switch (band) {
    case Band::Band24:
        for (int c = 1; c <= 13; ++c) {
            out << c;
        }
        break;
    case Band::Band5:
        for (int c = 36; c <= 64; c += 4) {
            out << c;
        }
        for (int c = 100; c <= 144; c += 4) {
            out << c;
        }
        for (int c = 149; c <= 165; c += 4) {
            out << c;
        }
        break;
    case Band::Band6:
        for (int c = 1; c <= 233; c += 4) {
            out << c;
        }
        break;
    case Band::Unknown:
        break;
    }
    return out;
}

QList<int> axisChannels(Band band)
{
    if (band == Band::Band24) {
        return {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14};
    }
    if (band == Band::Band6) {
        QList<int> out;
        for (int c = 1; c <= 233; c += 16) {
            out << c;
        }
        return out;
    }
    return channels(band);
}

Span axisRange(Band band)
{
    switch (band) {
    case Band::Band24:
        return {2442, 100}; // 2392 .. 2492
    case Band::Band5:
        return {5525, 770}; // 5140 .. 5910
    case Band::Band6:
        return {6530, 1240}; // 5910 .. 7150
    case Band::Unknown:
        break;
    }
    return {};
}

int networksOn(const QList<BssInfo> &networks, int freqMhz)
{
    return int(std::count_if(networks.cbegin(), networks.cend(), [freqMhz](const BssInfo &b) {
        const Span span = spanOf(b);
        return b.freqMhz > 0 && span.lowMhz() < freqMhz + 10 && span.highMhz() > freqMhz - 10;
    }));
}

bool isDfs(const Span &span)
{
    // UNII-2A and UNII-2C (channels 52-144) require radar detection.
    return span.highMhz() > 5250 && span.lowMhz() < 5730;
}

QList<Candidate> rank(const QList<BssInfo> &networks, Band band, int widthMhz)
{
    QList<Candidate> candidates;
    if (band == Band::Band24) {
        for (int c : {1, 6, 11}) {
            Candidate cand;
            cand.channel = c;
            cand.span = {frequencyOf(band, c), 22};
            candidates << cand;
        }
    } else {
        const QList<int> list = channels(band);
        const QSet<int> available(list.cbegin(), list.cend());
        const int block = std::max(1, widthMhz / 20);
        QSet<int> seenCenters;
        for (int c : list) {
            if (band == Band::Band6 && widthMhz == 20 && (c - 5) % 16 != 0) {
                continue; // Preferred Scanning Channels only
            }
            const int center = alignedCenter(band, c, widthMhz);
            if (seenCenters.contains(center)) {
                continue;
            }
            // Every 20 MHz channel in the block must exist in the band.
            bool complete = true;
            const int first = c - ((frequencyOf(band, c) - (center - widthMhz / 2) - 10) / 5);
            for (int i = 0; i < block; ++i) {
                if (!available.contains(first + 4 * i)) {
                    complete = false;
                }
            }
            if (!complete) {
                continue;
            }
            seenCenters.insert(center);
            Candidate cand;
            cand.channel = first;
            cand.span = {center, widthMhz};
            cand.dfs = band == Band::Band5 && isDfs(cand.span);
            candidates << cand;
        }
    }

    for (auto &cand : candidates) {
        double power = 0; // milliwatt
        for (const auto &bss : networks) {
            if (bss.band() != band || std::isnan(bss.signalDbm)) {
                continue;
            }
            const Span s = spanOf(bss);
            const int overlap = std::min(s.highMhz(), cand.span.highMhz()) - std::max(s.lowMhz(), cand.span.lowMhz());
            if (overlap <= 0) {
                continue;
            }
            ++cand.overlapping;
            power += std::pow(10.0, bss.signalDbm / 10.0) * double(overlap) / double(cand.span.widthMhz);
        }
        cand.interferenceDbm = power > 0 ? std::max(-100.0, 10.0 * std::log10(power)) : -100.0;
    }
    std::stable_sort(candidates.begin(), candidates.end(), [](const Candidate &a, const Candidate &b) {
        // Differences below half a dB do not count; a rounded key keeps the
        // ordering transitive, which a tolerance comparison is not.
        const auto key = [](const Candidate &c) {
            return std::pair(qRound(c.interferenceDbm * 2), c.overlapping);
        };
        return key(a) < key(b);
    });
    return candidates;
}

double stars(const Candidate &candidate)
{
    if (candidate.overlapping == 0) {
        return 10;
    }
    const double score = std::clamp((-30.0 - candidate.interferenceDbm) / 7.0, 0.0, 10.0);
    return std::round(score * 2) / 2;
}

bool isRecommended(const QList<Candidate> &ranked, qsizetype index)
{
    if (index < 0 || index >= std::min<qsizetype>(3, ranked.size())) {
        return false;
    }
    return index == 0 || ranked.at(index).interferenceDbm <= ranked.first().interferenceDbm + 6;
}
}
