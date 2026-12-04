// SPDX-License-Identifier: GPL-3.0-or-later
#include "connectionanalysis.h"

#include "channelplan.h"

#include <KLocalizedString>

#include <QSet>

#include <algorithm>
#include <cmath>

using namespace Qt::StringLiterals;

namespace ConnectionAnalysis
{
namespace
{
QString dbm(double value)
{
    return i18nc("@item signal", "%1 dBm", boundedRound(value));
}

int clampScore(double value)
{
    return std::clamp(boundedRound(value), 0, 100);
}

// Percentage of the link maximum, or -1.
int ratePercent(const LinkRate &rate)
{
    double max = 0;
    if (rate.mode == LinkRate::Legacy) {
        max = 54;
    } else if (rate.mode != LinkRate::Unknown) {
        max = maxRate(rate.mode, rate.widthMhz, rate.nss);
    }
    if (max <= 0 || rate.mbps <= 0) {
        return -1;
    }
    return std::clamp(boundedRound(100.0 * rate.mbps / max), 0, 100);
}

// A link at 80 % of its maximum (MCS 9 of 11 in Wi-Fi 6) already earns the full score.
int directionScore(const LinkRate &rate)
{
    const int percent = ratePercent(rate);
    return percent < 0 ? -1 : clampScore(percent / 0.8);
}

LinkRate::Mode modeOfPhy(const QString &phy)
{
    if (phy == u"be"_s) {
        return LinkRate::EHT;
    }
    if (phy == u"ax"_s) {
        return LinkRate::HE;
    }
    if (phy == u"ac"_s) {
        return LinkRate::VHT;
    }
    if (phy == u"n"_s) {
        return LinkRate::HT;
    }
    return phy.isEmpty() ? LinkRate::Unknown : LinkRate::Legacy;
}

QString radioKey(const BssInfo &bss)
{
    return QString::number(bss.freqMhz) + bss.bssid.mid(3).toLower();
}

bool overlaps(const ChannelPlan::Span &a, const ChannelPlan::Span &b)
{
    return a.lowMhz() < b.highMhz() && b.lowMhz() < a.highMhz();
}

struct SecurityKind {
    bool open = false;
    bool wep = false;
    bool wpa1Only = false;
    bool psk = false;
    bool sae = false;
    bool eap = false;
    bool eapStrong = false; // SHA-256 or SHA-384 based 802.1X
    bool suiteB = false;
    bool owe = false;
};

SecurityKind securityKind(const BssInfo &bss)
{
    SecurityKind k;
    if (!bss.rsn && !bss.wpa1) {
        k.open = !bss.privacy;
        k.wep = bss.privacy;
        return k;
    }
    k.wpa1Only = bss.wpa1 && !bss.rsn;
    for (const auto &akm : bss.akms) {
        if (akm == u"PSK"_s || akm == u"FT-PSK"_s || akm == u"PSK-SHA256"_s) {
            k.psk = true;
        } else if (akm.contains(u"SAE"_s)) {
            k.sae = true;
        } else if (akm.contains(u"SuiteB"_s)) {
            k.eap = k.suiteB = true;
        } else if (akm.contains(u"802.1X"_s)) {
            k.eap = true;
            k.eapStrong = k.eapStrong || akm.contains(u"SHA"_s);
        } else if (akm == u"OWE"_s) {
            k.owe = true;
        }
    }
    return k;
}
} // namespace

double maxRate(LinkRate::Mode mode, int widthMhz, int nss)
{
    if (nss <= 0) {
        return 0;
    }
    // Data subcarriers per width, bits per subcarrier at the highest MCS
    // (modulation times coding rate) and the symbol duration with the
    // shortest guard interval.
    int subcarriers = 0;
    double bits = 0;
    double symbolUs = 0;
    switch (mode) {
    case LinkRate::HT:
        subcarriers = widthMhz == 20 ? 52 : widthMhz == 40 ? 108 : 0;
        bits = 6 * 5.0 / 6; // 64-QAM 5/6
        symbolUs = 3.6;
        break;
    case LinkRate::VHT:
        subcarriers = widthMhz == 20 ? 52 : widthMhz == 40 ? 108 : widthMhz == 80 ? 234 : widthMhz == 160 ? 468 : 0;
        bits = 8 * 5.0 / 6; // 256-QAM 5/6
        symbolUs = 3.6;
        break;
    case LinkRate::HE:
        subcarriers = widthMhz == 20 ? 234 : widthMhz == 40 ? 468 : widthMhz == 80 ? 980 : widthMhz == 160 ? 1960 : 0;
        bits = 10 * 5.0 / 6; // 1024-QAM 5/6
        symbolUs = 13.6;
        break;
    case LinkRate::EHT:
        subcarriers = widthMhz == 20 ? 234 : widthMhz == 40 ? 468 : widthMhz == 80 ? 980 : widthMhz == 160 ? 1960 : widthMhz == 320 ? 3920 : 0;
        bits = 12 * 5.0 / 6; // 4096-QAM 5/6
        symbolUs = 13.6;
        break;
    case LinkRate::Legacy:
        return 54;
    case LinkRate::Unknown:
        return 0;
    }
    return subcarriers * bits * nss / symbolUs;
}

QString generationName(LinkRate::Mode mode, Band band)
{
    switch (mode) {
    case LinkRate::EHT:
        return u"Wi-Fi 7"_s;
    case LinkRate::HE:
        return band == Band::Band6 ? u"Wi-Fi 6E"_s : u"Wi-Fi 6"_s;
    case LinkRate::VHT:
        return u"Wi-Fi 5"_s;
    case LinkRate::HT:
        return u"Wi-Fi 4"_s;
    case LinkRate::Legacy:
    case LinkRate::Unknown:
        break;
    }
    return {};
}

QString generationName(const QString &phy, Band band)
{
    return generationName(modeOfPhy(phy), band);
}

int signalScore(double dbmValue)
{
    if (std::isnan(dbmValue)) {
        return -1;
    }
    // Voice quality needs -67 dBm; below -85 dBm little works.
    static constexpr struct {
        double dbm;
        double score;
    } Points[] = {{-90, 0}, {-85, 10}, {-75, 45}, {-67, 70}, {-60, 85}, {-50, 100}};
    if (dbmValue <= Points[0].dbm) {
        return 0;
    }
    for (size_t i = 1; i < std::size(Points); ++i) {
        if (dbmValue <= Points[i].dbm) {
            const auto &a = Points[i - 1];
            const auto &b = Points[i];
            return clampScore(a.score + (dbmValue - a.dbm) * (b.score - a.score) / (b.dbm - a.dbm));
        }
    }
    return 100;
}

int speedScore(const StationInfo &station)
{
    const bool rxBasic = station.rxRate.mode == LinkRate::Legacy && station.txRate.mode >= LinkRate::HT;
    const bool txBasic = station.txRate.mode == LinkRate::Legacy && station.rxRate.mode >= LinkRate::HT;
    const int rx = rxBasic ? -1 : directionScore(station.rxRate);
    const int tx = txBasic ? -1 : directionScore(station.txRate);
    if (rx >= 0 && tx >= 0) {
        return clampScore(0.6 * rx + 0.4 * tx);
    }
    return std::max(rx, tx);
}

bool sameRadio(const BssInfo &a, const BssInfo &b)
{
    return a.freqMhz == b.freqMhz && a.bssid.size() == 17 && a.bssid.mid(3).compare(b.bssid.mid(3), Qt::CaseInsensitive) == 0;
}

int channelScore(const BssInfo &current, const QList<BssInfo> &scan, int *overlapping, int *strong)
{
    int count = 0;
    int strongCount = 0;
    if (current.freqMhz <= 0) {
        if (overlapping) {
            *overlapping = 0;
        }
        if (strong) {
            *strong = 0;
        }
        return -1;
    }
    const auto span = ChannelPlan::spanOf(current);
    // One entry per radio: a radio with several SSIDs competes only once.
    QHash<QString, double> radios;
    for (const auto &b : scan) {
        if (b.bssid == current.bssid || sameRadio(b, current) || std::isnan(b.signalDbm) || !overlaps(span, ChannelPlan::spanOf(b))) {
            continue;
        }
        auto it = radios.find(radioKey(b));
        if (it == radios.end()) {
            radios.insert(radioKey(b), b.signalDbm);
        } else {
            *it = std::max(*it, b.signalDbm);
        }
    }
    double others = 0;
    for (const double s : std::as_const(radios)) {
        if (s >= -65) {
            others += 10;
            ++strongCount;
            ++count;
        } else if (s >= -75) {
            others += 6;
            ++count;
        } else if (s >= -85) {
            others += 3;
            ++count;
        }
    }
    double score = 100 - std::min(others, 50.0);
    if (current.channelUtilization >= 0) {
        score -= 0.8 * std::min(current.channelUtilization, 100);
    }
    if (current.band() == Band::Band24) {
        score -= 10;
    }
    if (overlapping) {
        *overlapping = count;
    }
    if (strong) {
        *strong = strongCount;
    }
    return clampScore(score);
}

int securityScore(const BssInfo &bss)
{
    const SecurityKind k = securityKind(bss);
    if (k.open) {
        return 0;
    }
    if (k.wep) {
        return 5;
    }
    if (k.wpa1Only) {
        return 20;
    }
    // The weakest method offered decides: a client can always be talked into it.
    int score = 100;
    bool known = false;
    if (k.psk) {
        score = std::min(score, k.sae ? 80 : 65);
        known = true;
    } else if (k.sae) {
        score = std::min(score, 95);
        known = true;
    }
    if (k.eap) {
        score = std::min(score, k.suiteB ? 100 : k.eapStrong ? 95 : 85);
        known = true;
    }
    if (k.owe) {
        score = std::min(score, 60);
        known = true;
    }
    return known ? score : 70;
}

namespace
{
void signalRemark(Result &r, double value)
{
    if (std::isnan(value)) {
        return;
    }
    const QString v = dbm(value);
    if (value >= -55) {
        r.remarks << Remark{Remark::Good, i18n("Signal <b>%1</b>: excellent, enough for anything, including video calls.", v)};
    } else if (value >= -67) {
        r.remarks << Remark{Remark::Good, i18n("Signal <b>%1</b>: good, enough for video calls and voice over Wi-Fi.", v)};
    } else if (value >= -75) {
        r.remarks << Remark{Remark::Neutral,
                            i18n("Signal <b>%1</b>: fair. Browsing works, but calls can stutter. Move closer to the access point or add one.", v)};
    } else {
        r.remarks << Remark{Remark::Attention, i18n("Signal <b>%1</b>: weak. Expect a slow and unstable connection; an access point closer by is needed.", v)};
    }
}

Remark::Level levelOfPercent(int percent)
{
    return percent >= 60 ? Remark::Good : percent >= 30 ? Remark::Neutral : Remark::Attention;
}

void rateRemark(Result &r, const LinkRate &rate, const LinkRate &other, Band band, bool receive, bool idle)
{
    if (rate.mbps <= 0) {
        return;
    }
    const QString mbps = QString::number(rate.mbps, 'f', rate.mbps < 100 ? 1 : 0);
    if (rate.mode == LinkRate::Legacy && other.mode >= LinkRate::HT) {
        r.remarks << Remark{Remark::Neutral,
                            receive ? i18n("Receiving: only frames at a basic rate (%1 Mbit/s) in the last seconds, as access points use for "
                                           "broadcasts. The receive speed shows as soon as data comes in.",
                                           mbps)
                                    : i18n("Sending: only frames at a basic rate (%1 Mbit/s) in the last seconds. The send speed shows as soon as "
                                           "your laptop sends data.",
                                           mbps)};
        return;
    }
    const int percent = ratePercent(rate);
    const QString generation = generationName(rate.mode, band);
    if (percent < 0 || generation.isEmpty()) {
        r.remarks << Remark{Remark::Neutral, receive ? i18n("Receiving at up to <b>%1 Mbit/s</b>.", mbps) : i18n("Sending at up to <b>%1 Mbit/s</b>.", mbps)};
        return;
    }
    const QString text = receive ? i18np(
                                       "Receiving at up to <b>%2 Mbit/s</b> with %3, MCS %4, %1 spatial stream and %5 MHz: <b>%6%</b> of the maximum "
                                       "of this connection.",
                                       "Receiving at up to <b>%2 Mbit/s</b> with %3, MCS %4, %1 spatial streams and %5 MHz: <b>%6%</b> of the maximum "
                                       "of this connection.",
                                       rate.nss,
                                       mbps,
                                       generation,
                                       rate.mcs,
                                       rate.widthMhz,
                                       percent)
                                 : i18np(
                                       "Sending at up to <b>%2 Mbit/s</b> with %3, MCS %4, %1 spatial stream and %5 MHz: <b>%6%</b> of the maximum "
                                       "of this connection.",
                                       "Sending at up to <b>%2 Mbit/s</b> with %3, MCS %4, %1 spatial streams and %5 MHz: <b>%6%</b> of the maximum "
                                       "of this connection.",
                                       rate.nss,
                                       mbps,
                                       generation,
                                       rate.mcs,
                                       rate.widthMhz,
                                       percent);
    r.remarks << Remark{idle ? Remark::Neutral : levelOfPercent(percent), text};
}

void speedRemarks(Result &r, const StationInfo &station, const BssInfo &bss, bool idle)
{
    if (idle) {
        r.remarks << Remark{Remark::Neutral,
                            i18n("The connection is almost idle, so the speeds below say little: rate control only steps up when there is data to "
                                 "send. Start a download or a video for a representative measurement.")};
    }
    rateRemark(r, station.rxRate, station.txRate, bss.band(), true, idle);
    rateRemark(r, station.txRate, station.rxRate, bss.band(), false, idle);

    const int rx = station.rxRate.mode >= LinkRate::HT ? ratePercent(station.rxRate) : -1;
    const int tx = station.txRate.mode >= LinkRate::HT ? ratePercent(station.txRate) : -1;
    if (!idle && rx >= 60 && tx >= 0 && tx < 35) {
        r.remarks << Remark{Remark::Neutral,
                            i18n("Sending is much slower than receiving: the access point hears your laptop less well than the other way round. "
                                 "A laptop transmits with less power than an access point, so this is common some distance away from it.")};
    }
    if (bss.bssid.isEmpty()) {
        return;
    }
    // Legacy (basic) rates are always 20 MHz frames and say nothing about the
    // width of the data connection.
    const int linkWidth = std::max(station.rxRate.mode >= LinkRate::HT ? station.rxRate.widthMhz : 0,
                                   station.txRate.mode >= LinkRate::HT ? station.txRate.widthMhz : 0);
    if (linkWidth > 0 && bss.widthMhz > linkWidth) {
        r.remarks << Remark{Remark::Neutral,
                            i18n("The access point uses <b>%1 MHz</b>, this connection <b>%2 MHz</b>. Your Wi-Fi adapter or its driver does not use "
                                 "the wider channel at the moment.",
                                 bss.widthMhz,
                                 linkWidth)};
    }
    const LinkRate::Mode linkMode = std::max(station.rxRate.mode, station.txRate.mode);
    const LinkRate::Mode apMode = modeOfPhy(bss.phy);
    if (linkMode >= LinkRate::HT && apMode > linkMode) {
        r.remarks << Remark{Remark::Neutral,
                            i18n("The access point supports <b>%1</b>, your laptop connects with <b>%2</b>. A newer Wi-Fi adapter would be faster.",
                                 generationName(apMode, bss.band()),
                                 generationName(linkMode, bss.band()))};
    }
}

void channelRemarks(Result &r, const BssInfo &bss, const QString &ssid, const QList<BssInfo> &scan, int overlapping, int strong)
{
    if (bss.channelUtilization >= 0) {
        const int u = bss.channelUtilization;
        r.remarks << Remark{u < 30       ? Remark::Good
                                : u < 60 ? Remark::Neutral
                                         : Remark::Attention,
                            i18n("The access point reports channel <b>%1</b> as busy <b>%2%</b> of the time.", bss.channel, u)};
    }
    if (overlapping == 0) {
        r.remarks << Remark{Remark::Good, i18n("No other access points nearby use these frequencies.")};
    } else {
        QString text =
            i18np("<b>%1</b> other access point nearby uses these frequencies.", "<b>%1</b> other access points nearby use these frequencies.", overlapping);
        if (strong > 0) {
            text +=
                u' ' + i18np("%1 of them is received strongly and competes for airtime.", "%1 of them are received strongly and compete for airtime.", strong);
        }
        r.remarks << Remark{strong >= 2 ? Remark::Attention : Remark::Neutral, text};
    }

    switch (bss.band()) {
    case Band::Band24: {
        const BssInfo *faster = nullptr;
        for (const auto &b : scan) {
            // Without an SSID every hidden network would count as this one.
            if (!ssid.isEmpty() && b.ssid == ssid && b.band() != Band::Band24 && !std::isnan(b.signalDbm) && b.signalDbm >= -70 && (!faster || b.signalDbm > faster->signalDbm)) {
                faster = &b;
            }
        }
        if (faster) {
            r.remarks << Remark{Remark::Attention,
                                i18n("This network is also available on <b>%1</b>, received at <b>%2</b>. 2.4 GHz is slower and busier; a connection "
                                     "on %1 would be faster.",
                                     faster->bandName(),
                                     dbm(faster->signalDbm))};
        } else {
            r.remarks << Remark{Remark::Neutral,
                                i18n("2.4 GHz reaches far but is the busiest and slowest band. 5 or 6 GHz gives a faster connection, where the "
                                     "access point offers it.")};
        }
        break;
    }
    case Band::Band5:
        r.remarks << Remark{Remark::Good, i18n("5 GHz has much more room than 2.4 GHz and less interference.")};
        if (ChannelPlan::isDfs(ChannelPlan::spanOf(bss))) {
            r.remarks << Remark{Remark::Neutral,
                                i18n("Channel <b>%1</b> is a DFS channel: the access point must leave it when it detects radar, which briefly "
                                     "interrupts the connection.",
                                     bss.channel)};
        }
        break;
    case Band::Band6:
        r.remarks << Remark{Remark::Good, i18n("6 GHz is the quietest band, used only by Wi-Fi 6E and Wi-Fi 7 devices.")};
        break;
    case Band::Unknown:
        break;
    }
}

void securityRemark(Result &r, const BssInfo &bss)
{
    const SecurityKind k = securityKind(bss);
    const QString label = bss.securityLabel();
    if (k.open) {
        r.remarks << Remark{Remark::Attention,
                            i18n("The network is <b>open</b>: anyone nearby can read traffic that the application itself does not encrypt.")};
    } else if (k.wep) {
        r.remarks << Remark{Remark::Attention, i18n("Security <b>WEP</b> can be broken within minutes and offers no real protection.")};
    } else if (k.wpa1Only) {
        r.remarks << Remark{Remark::Attention, i18n("Security <b>%1</b> (WPA version 1) is outdated and no longer considered secure.", label)};
    } else if (k.psk && !k.sae) {
        r.remarks << Remark{Remark::Neutral,
                            i18n("Security <b>%1</b>: secure with a long, random password. WPA3 (SAE) would also protect against guessing the "
                                 "password offline.",
                                 label)};
    } else if (k.psk && k.sae) {
        r.remarks << Remark{Remark::Neutral,
                            i18n("Security <b>%1</b> (transition mode): WPA3 devices use SAE, older devices still use WPA2 with its weaknesses.", label)};
    } else if (k.sae) {
        r.remarks << Remark{Remark::Good, i18n("Security <b>%1</b>: current and strong.", label)};
    } else if (k.eap) {
        r.remarks << Remark{Remark::Good,
                            i18n("Security <b>%1</b>: every user or device signs in with its own credentials, the strongest option for an "
                                 "organisation.",
                                 label)};
    } else if (k.owe) {
        r.remarks << Remark{Remark::Neutral, i18n("Security <b>%1</b> (Enhanced Open): traffic is encrypted, but anyone can connect.", label)};
    } else {
        r.remarks << Remark{Remark::Neutral, i18n("Security <b>%1</b>.", label)};
    }
}

void roamingRemarks(Result &r, const StationInfo &station, const BssInfo &bss, const QString &ssid, const QList<BssInfo> &scan, double signal)
{
    if (ssid.isEmpty()) {
        return; // without an SSID every hidden network would count as this one
    }
    QSet<QString> others;
    const BssInfo *better = nullptr;
    for (const auto &b : scan) {
        if (b.ssid != ssid || b.bssid == station.bssid) {
            continue;
        }
        others.insert(b.bssid);
        if (!std::isnan(signal) && !std::isnan(b.signalDbm) && b.signalDbm >= -70 && b.signalDbm >= signal + 8
            && (!better || b.signalDbm > better->signalDbm)) {
            better = &b;
        }
    }
    if (better) {
        r.remarks << Remark{Remark::Attention,
                            i18n("Access point <b>%1</b> of the same network is received <b>%2 dB</b> stronger (%3, channel %4). Your laptop "
                                 "has not switched to it.",
                                 better->bssid,
                                 boundedRound(better->signalDbm - signal),
                                 dbm(better->signalDbm),
                                 better->channel)};
    }
    if (others.isEmpty() || bss.bssid.isEmpty()) {
        return;
    }
    QStringList supported;
    QStringList missing;
    (bss.rrmNeighborReport ? supported : missing) << u"802.11k"_s;
    (bss.btm ? supported : missing) << u"802.11v"_s;
    (bss.ft() ? supported : missing) << u"802.11r"_s;
    if (missing.isEmpty()) {
        r.remarks << Remark{Remark::Good,
                            i18np("This network has %1 other BSSID nearby. For roaming, this access point supports 802.11k, 802.11v and 802.11r.",
                                  "This network has %1 other BSSIDs nearby. For roaming, this access point supports 802.11k, 802.11v and 802.11r.",
                                  int(others.size()))};
    } else if (supported.isEmpty()) {
        r.remarks << Remark{Remark::Neutral,
                            i18np("This network has %1 other BSSID nearby, but this access point supports none of 802.11k, 802.11v and 802.11r: "
                                  "roaming relies on your laptop alone.",
                                  "This network has %1 other BSSIDs nearby, but this access point supports none of 802.11k, 802.11v and 802.11r: "
                                  "roaming relies on your laptop alone.",
                                  int(others.size()))};
    } else {
        r.remarks << Remark{Remark::Neutral,
                            i18np("This network has %1 other BSSID nearby. For roaming, this access point supports %2, but not %3.",
                                  "This network has %1 other BSSIDs nearby. For roaming, this access point supports %2, but not %3.",
                                  int(others.size()),
                                  supported.join(u", "_s),
                                  missing.join(u", "_s))};
    }
}

void retryRemark(Result &r, const StationInfo &station)
{
    // Too few frames say nothing; counters run from the moment of connecting.
    if (station.txPackets < 200) {
        return;
    }
    const int percent = std::min(boundedRound(100.0 * station.txRetries / station.txPackets), 999);
    if (percent >= 30) {
        r.remarks << Remark{Remark::Attention,
                            i18n("<b>%1%</b> of the frames your laptop sent had to be sent again: interference, or the access point hears your "
                                 "laptop badly.",
                                 percent)};
    } else if (percent >= 10) {
        r.remarks << Remark{Remark::Neutral, i18n("<b>%1%</b> of the frames your laptop sent had to be sent again, normal on a busy channel.", percent)};
    } else {
        r.remarks << Remark{Remark::Good, i18n("Only <b>%1%</b> of the frames your laptop sent had to be sent again.", percent)};
    }
}
} // namespace

StationInfo RateHistory::add(const StationInfo &station, qint64 nowMs)
{
    if (!station.valid || station.bssid != m_bssid) {
        // A new access point starts a new history.
        m_samples.clear();
        m_bssid = station.valid ? station.bssid : QString();
    }
    if (!station.valid) {
        return station;
    }
    m_samples.append({nowMs, station.txRate, station.rxRate, quint64(station.txPackets) + station.rxPackets});
    while (!m_samples.isEmpty() && m_samples.first().ms < nowMs - WindowMs) {
        m_samples.removeFirst();
    }
    const auto better = [](const LinkRate &a, const LinkRate &b) {
        // Any HT or newer rate beats a basic rate, then the higher rate wins.
        const bool aModern = a.mode >= LinkRate::HT;
        const bool bModern = b.mode >= LinkRate::HT;
        if (aModern != bModern) {
            return aModern;
        }
        return a.mbps > b.mbps;
    };
    StationInfo result = station;
    for (const auto &s : std::as_const(m_samples)) {
        if (better(s.tx, result.txRate)) {
            result.txRate = s.tx;
        }
        if (better(s.rx, result.rxRate)) {
            result.rxRate = s.rx;
        }
    }
    return result;
}

bool RateHistory::idle() const
{
    if (m_samples.size() < 2) {
        return false;
    }
    const auto &first = m_samples.first();
    const auto &last = m_samples.last();
    // A counter that went down was reset (reconnect); nothing to judge then.
    if (last.ms - first.ms < IdleSpanMs || last.packets < first.packets) {
        return false;
    }
    return last.packets - first.packets < quint64(IdlePackets);
}

void RateHistory::clear()
{
    m_samples.clear();
    m_bssid.clear();
}

Result analyse(const StationInfo &station, const QString &ssid, const QList<BssInfo> &scan, bool idle)
{
    Result r;
    r.connected = station.valid;
    if (!station.valid) {
        return r;
    }
    BssInfo bss;
    for (const auto &b : scan) {
        if (b.bssid.compare(station.bssid, Qt::CaseInsensitive) == 0) {
            bss = b;
        }
    }
    const double signal = std::isnan(station.signalAvgDbm) ? station.signalDbm : station.signalAvgDbm;

    r.signal = signalScore(signal);
    r.speed = idle ? -1 : speedScore(station);
    int overlapping = 0;
    int strong = 0;
    if (!bss.bssid.isEmpty()) {
        r.channel = channelScore(bss, scan, &overlapping, &strong);
        r.security = securityScore(bss);
    }

    int weights = 0;
    double sum = 0;
    for (const auto &[score, weight] :
         {std::pair{r.signal, SignalWeight}, std::pair{r.speed, SpeedWeight}, std::pair{r.channel, ChannelWeight}, std::pair{r.security, SecurityWeight}}) {
        if (score >= 0) {
            sum += double(score) * weight;
            weights += weight;
        }
    }
    r.overall = weights > 0 ? clampScore(sum / weights) : -1;

    const QString name = ssid.isEmpty() ? i18nc("@item network without a name", "a hidden network") : ssid.toHtmlEscaped();
    if (bss.bssid.isEmpty()) {
        r.remarks << Remark{Remark::Neutral,
                            i18n("Connected to <b>%1</b> through access point <b>%2</b>. It is not in the last scan yet, so channel and security are "
                                 "not known; scan to complete the analysis.",
                                 name,
                                 station.bssid)};
    } else {
        r.remarks << Remark{Remark::Neutral,
                            i18n("Connected to <b>%1</b> through access point <b>%2</b> on channel <b>%3</b> in the <b>%4</b> band, %5 MHz wide.",
                                 name,
                                 station.bssid,
                                 bss.channel,
                                 bss.bandName(),
                                 bss.widthMhz)};
    }
    signalRemark(r, signal);
    speedRemarks(r, station, bss, idle);
    retryRemark(r, station);
    if (!bss.bssid.isEmpty()) {
        channelRemarks(r, bss, ssid, scan, overlapping, strong);
        securityRemark(r, bss);
    }
    roamingRemarks(r, station, bss, ssid, scan, signal);
    return r;
}
}
