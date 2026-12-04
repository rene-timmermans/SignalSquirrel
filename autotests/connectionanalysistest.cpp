// SPDX-License-Identifier: GPL-3.0-or-later
#include "connectionanalysis.h"

#include <QTest>

using namespace ConnectionAnalysis;

namespace
{
BssInfo bss(const QString &bssid, const QString &ssid, int freq, double signal, int width = 20)
{
    BssInfo b;
    b.bssid = bssid;
    b.ssid = ssid;
    b.freqMhz = freq;
    b.channel = channelFromFrequency(freq);
    b.signalDbm = signal;
    b.widthMhz = width;
    b.rsn = true;
    b.privacy = true;
    b.akms = {QStringLiteral("PSK")};
    b.phy = QStringLiteral("ax");
    return b;
}

LinkRate rate(LinkRate::Mode mode, double mbps, int mcs, int nss, int width)
{
    LinkRate r;
    r.mode = mode;
    r.mbps = mbps;
    r.mcs = mcs;
    r.nss = nss;
    r.widthMhz = width;
    return r;
}

bool hasRemark(const Result &r, Remark::Level level, const QString &part)
{
    for (const auto &remark : r.remarks) {
        if (remark.level == level && remark.text.contains(part)) {
            return true;
        }
    }
    return false;
}
} // namespace

class ConnectionAnalysisTest : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void maxRates()
    {
        // The well known top rates of each generation.
        QCOMPARE(qRound(maxRate(LinkRate::HT, 20, 1) * 10), 722);
        QCOMPARE(qRound(maxRate(LinkRate::HT, 40, 2)), 300);
        QCOMPARE(qRound(maxRate(LinkRate::VHT, 80, 1) * 10), 4333);
        QCOMPARE(qRound(maxRate(LinkRate::VHT, 160, 2) * 10), 17333);
        QCOMPARE(qRound(maxRate(LinkRate::HE, 40, 2) * 10), 5735);
        QCOMPARE(qRound(maxRate(LinkRate::HE, 80, 2)), 1201);
        QCOMPARE(qRound(maxRate(LinkRate::EHT, 320, 2)), 5765);
        QCOMPARE(maxRate(LinkRate::HT, 80, 1), 0.0); // does not exist
        QCOMPARE(maxRate(LinkRate::HE, 80, 0), 0.0);
    }

    void signalScores()
    {
        QCOMPARE(signalScore(-40), 100);
        QCOMPARE(signalScore(-50), 100);
        QCOMPARE(signalScore(-67), 70);
        QCOMPARE(signalScore(-90), 0);
        QCOMPARE(signalScore(-100), 0);
        QCOMPARE(signalScore(NAN), -1);
        QVERIFY(signalScore(-60) > signalScore(-70));
    }

    void speedScores()
    {
        StationInfo st;
        QCOMPARE(speedScore(st), -1);
        // HE, 40 MHz, 2 streams: MCS 9 receive is 80 % of the maximum (full
        // score), MCS 3 send about 20 %.
        st.rxRate = rate(LinkRate::HE, 458.8, 9, 2, 40);
        st.txRate = rate(LinkRate::HE, 117.0, 3, 2, 40);
        QCOMPARE(speedScore(st), 70);
        st.txRate = {};
        QCOMPARE(speedScore(st), 100);
        st.rxRate = rate(LinkRate::Legacy, 54, -1, 0, 20);
        QCOMPARE(speedScore(st), 100);
        // A broadcast at a basic rate next to a data rate does not count.
        st.rxRate = rate(LinkRate::Legacy, 6, -1, 0, 20);
        st.txRate = rate(LinkRate::HE, 458.8, 9, 2, 40);
        QCOMPARE(speedScore(st), 100);
    }

    void radios()
    {
        // Virtual access points of one radio differ in the first octet only.
        const auto a = bss(QStringLiteral("00:00:5e:00:53:9a"), QStringLiteral("A"), 5200, -50);
        const auto b = bss(QStringLiteral("02:00:5e:00:53:9a"), QStringLiteral("B"), 5200, -50);
        const auto c = bss(QStringLiteral("02:00:5e:00:53:99"), QStringLiteral("B"), 2437, -50);
        QVERIFY(sameRadio(a, b));
        QVERIFY(!sameRadio(a, c));
    }

    void channelScores()
    {
        auto current = bss(QStringLiteral("02:00:00:00:00:01"), QStringLiteral("Home"), 5180, -50, 80);
        current.channelUtilization = 10;
        int overlapping = -1;
        int strong = -1;
        // Alone: only the utilisation counts.
        QCOMPARE(channelScore(current, {current}, &overlapping, &strong), 92);
        QCOMPARE(overlapping, 0);

        // A sibling SSID on the same radio is not a competitor; a strong
        // neighbour inside the 80 MHz block is, one far away is not.
        const auto sibling = bss(QStringLiteral("06:00:00:00:00:01"), QStringLiteral("Guest"), 5180, -50, 80);
        const auto neighbour = bss(QStringLiteral("02:00:00:00:00:99"), QStringLiteral("Other"), 5220, -60, 20);
        const auto far = bss(QStringLiteral("02:00:00:00:00:98"), QStringLiteral("Far"), 5500, -40, 20);
        QCOMPARE(channelScore(current, {current, sibling, neighbour, far}, &overlapping, &strong), 82);
        QCOMPARE(overlapping, 1);
        QCOMPARE(strong, 1);

        // 2.4 GHz costs ten points.
        auto low = bss(QStringLiteral("02:00:00:00:00:02"), QStringLiteral("Home"), 2437, -50);
        QCOMPARE(channelScore(low, {low}), 90);
        QCOMPARE(channelScore(BssInfo{}, {}), -1);
    }

    void securityScores()
    {
        auto b = bss(QStringLiteral("02:00:00:00:00:01"), QStringLiteral("Home"), 5180, -50);
        QCOMPARE(securityScore(b), 65);
        b.akms = {QStringLiteral("PSK"), QStringLiteral("SAE")};
        QCOMPARE(securityScore(b), 80);
        b.akms = {QStringLiteral("SAE")};
        QCOMPARE(securityScore(b), 95);
        b.akms = {QStringLiteral("802.1X"), QStringLiteral("FT-802.1X")};
        QCOMPARE(securityScore(b), 85);
        b.akms = {QStringLiteral("802.1X-SuiteB-192")};
        QCOMPARE(securityScore(b), 100);
        b.rsn = false;
        b.akms.clear();
        QCOMPARE(securityScore(b), 5); // WEP
        b.privacy = false;
        QCOMPARE(securityScore(b), 0); // open
    }

    void rateHistory()
    {
        RateHistory history;
        StationInfo st;
        st.valid = true;
        st.bssid = QStringLiteral("02:00:00:00:00:01");
        st.rxRate = rate(LinkRate::HE, 458.8, 9, 2, 40);
        st.txRate = rate(LinkRate::HE, 117.0, 3, 2, 40);
        history.add(st, 1000);

        // A broadcast at a basic rate and a quiet uplink: the window keeps the
        // best rates of the last ten seconds.
        st.rxRate = rate(LinkRate::Legacy, 6, -1, 0, 20);
        st.txRate = rate(LinkRate::HE, 34.4, 1, 2, 40);
        StationInfo best = history.add(st, 5000);
        QCOMPARE(best.rxRate.mbps, 458.8);
        QCOMPARE(best.txRate.mbps, 117.0);

        // After the window the old rates are gone.
        best = history.add(st, 12000);
        QCOMPARE(best.rxRate.mbps, 6.0);
        QCOMPARE(best.txRate.mbps, 34.4);

        // Another access point starts again.
        st.bssid = QStringLiteral("02:00:00:00:00:02");
        st.rxRate = rate(LinkRate::VHT, 200, 7, 1, 80);
        best = history.add(st, 12500);
        QCOMPARE(best.rxRate.mbps, 200.0);
        QCOMPARE(best.txRate.mbps, 34.4);
    }

    void idleLink()
    {
        RateHistory history;
        StationInfo st;
        st.valid = true;
        st.bssid = QStringLiteral("02:00:00:00:00:01");
        st.signalAvgDbm = -50;
        st.txRate = rate(LinkRate::HE, 34.4, 1, 2, 40);
        st.txPackets = 1000;
        st.rxPackets = 5000;
        history.add(st, 0);
        QVERIFY(!history.idle()); // too short to judge
        st.txPackets += 10;
        st.rxPackets += 20;
        history.add(st, 4000);
        QVERIFY(history.idle());

        const Result r = analyse(st, QStringLiteral("Home"), {}, true);
        QCOMPARE(r.speed, -1);
        QCOMPARE(r.overall, 100); // signal only
        QVERIFY(hasRemark(r, Remark::Neutral, QStringLiteral("almost idle")));
        QVERIFY(!hasRemark(r, Remark::Attention, QStringLiteral("Sending")));

        // Traffic: no longer idle.
        st.rxPackets += 5000;
        history.add(st, 6000);
        QVERIFY(!history.idle());
    }

    void notConnected()
    {
        const Result r = analyse(StationInfo{}, QString(), {});
        QVERIFY(!r.connected);
        QCOMPARE(r.overall, -1);
        QVERIFY(r.remarks.isEmpty());
    }

    void unknownAccessPoint()
    {
        // Not in the scan: only signal and speed are scored, and the overall
        // score is their weighted average.
        StationInfo st;
        st.valid = true;
        st.bssid = QStringLiteral("02:00:00:00:00:01");
        st.signalAvgDbm = -50;
        st.rxRate = rate(LinkRate::HE, 458.8, 9, 2, 40);
        const Result r = analyse(st, QStringLiteral("Home"), {});
        QVERIFY(r.connected);
        QCOMPARE(r.signal, 100);
        QCOMPARE(r.speed, 100);
        QCOMPARE(r.channel, -1);
        QCOMPARE(r.security, -1);
        QCOMPARE(r.overall, 100);
        QVERIFY(hasRemark(r, Remark::Neutral, QStringLiteral("not in the last scan")));
    }

    void hiddenNetworksAreNotTheSameNetwork()
    {
        // Connected while the driver reports no SSID: other hidden networks
        // (empty SSID as well) must not be taken for this network.
        auto current = bss(QStringLiteral("02:00:00:00:00:01"), QString(), 2437, -72);
        auto hidden5 = bss(QStringLiteral("02:00:00:00:00:02"), QString(), 5180, -50, 80);
        auto hiddenAp = bss(QStringLiteral("02:00:00:00:01:01"), QString(), 2462, -50);
        StationInfo st;
        st.valid = true;
        st.bssid = current.bssid;
        st.signalAvgDbm = -72;
        const Result r = analyse(st, QString(), {current, hidden5, hiddenAp});
        QVERIFY(!hasRemark(r, Remark::Attention, QStringLiteral("also available on")));
        QVERIFY(!hasRemark(r, Remark::Attention, QStringLiteral("of the same network")));
    }

    void legacyRatesSayNothingAboutWidth()
    {
        auto current = bss(QStringLiteral("02:00:00:00:00:01"), QStringLiteral("Office"), 5180, -50, 80);
        StationInfo st;
        st.valid = true;
        st.bssid = current.bssid;
        st.signalAvgDbm = -50;
        st.rxRate = rate(LinkRate::Legacy, 6, -1, 1, 20);
        st.txRate = rate(LinkRate::Legacy, 6, -1, 1, 20);
        Result r = analyse(st, QStringLiteral("Office"), {current}, true);
        QVERIFY(!hasRemark(r, Remark::Neutral, QStringLiteral("this connection <b>20 MHz</b>")));
        // A real 20 MHz HE link on an 80 MHz access point is still reported.
        st.rxRate = rate(LinkRate::HE, 143.4, 11, 1, 20);
        r = analyse(st, QStringLiteral("Office"), {current});
        QVERIFY(hasRemark(r, Remark::Neutral, QStringLiteral("this connection <b>20 MHz</b>")));
    }

    void fullAnalysis()
    {
        auto current = bss(QStringLiteral("02:00:00:00:00:01"), QStringLiteral("Office"), 2437, -72);
        current.channelUtilization = 50;
        current.rrm = current.rrmNeighborReport = true;
        auto other5 = bss(QStringLiteral("02:00:00:00:00:02"), QStringLiteral("Office"), 5180, -60, 80);
        auto otherAp = bss(QStringLiteral("02:00:00:00:01:01"), QStringLiteral("Office"), 2462, -58);
        StationInfo st;
        st.valid = true;
        st.bssid = current.bssid;
        st.signalAvgDbm = -72;
        st.rxRate = rate(LinkRate::HE, 143.4, 11, 1, 20);
        st.txRate = rate(LinkRate::HE, 17.2, 1, 1, 20);
        st.txPackets = 1000;
        st.txRetries = 400;

        const Result r = analyse(st, QStringLiteral("Office"), {current, other5, otherAp});
        QVERIFY(r.connected);
        QVERIFY(r.overall > 0 && r.overall < 100);
        QCOMPARE(r.security, 65);
        // A stronger access point of the same network, the 5 GHz alternative,
        // many retries, the slow uplink and the partial 802.11k/v/r support.
        QVERIFY(hasRemark(r, Remark::Attention, QStringLiteral("02:00:00:00:01:01")));
        QVERIFY(hasRemark(r, Remark::Attention, QStringLiteral("5 GHz")));
        QVERIFY(hasRemark(r, Remark::Attention, QStringLiteral("40%")));
        QVERIFY(hasRemark(r, Remark::Neutral, QStringLiteral("Sending is much slower")));
        QVERIFY(hasRemark(r, Remark::Neutral, QStringLiteral("supports 802.11k, but not 802.11v, 802.11r")));
        QVERIFY(hasRemark(r, Remark::Neutral, QStringLiteral("Signal <b>-72 dBm</b>: fair")));
    }
};

QTEST_GUILESS_MAIN(ConnectionAnalysisTest)
#include "connectionanalysistest.moc"
