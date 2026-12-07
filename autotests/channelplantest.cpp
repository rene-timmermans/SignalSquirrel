// SPDX-License-Identifier: GPL-3.0-or-later
#include "channelplan.h"
#include "ieparser.h"
#include "testhelpers.h"

#include <QTest>

namespace
{
BssInfo at(Band band, int channel, int width, double signal, const QString &ssid = QStringLiteral("x"))
{
    BssInfo b;
    b.bssid = QStringLiteral("02:00:00:00:%1:%2").arg(channel, 2, 16, QLatin1Char('0')).arg(width / 20, 2, 16, QLatin1Char('0'));
    b.ssid = ssid;
    b.channel = channel;
    b.freqMhz = ChannelPlan::frequencyOf(band, channel);
    b.widthMhz = width;
    b.signalDbm = signal;
    return b;
}
}

class ChannelPlanTest : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void alignedCenters_data()
    {
        QTest::addColumn<int>("band");
        QTest::addColumn<int>("channel");
        QTest::addColumn<int>("width");
        QTest::addColumn<int>("center");
        QTest::newRow("2.4 ch6 20") << int(Band::Band24) << 6 << 20 << 2437;
        QTest::newRow("2.4 ch1 40 above") << int(Band::Band24) << 1 << 40 << 2422;
        QTest::newRow("2.4 ch11 40 below") << int(Band::Band24) << 11 << 40 << 2452;
        QTest::newRow("5 ch40 40") << int(Band::Band5) << 40 << 40 << 5190; // ch 38
        QTest::newRow("5 ch44 80") << int(Band::Band5) << 44 << 80 << 5210; // ch 42
        QTest::newRow("5 ch100 80") << int(Band::Band5) << 100 << 80 << 5530; // ch 106
        QTest::newRow("5 ch149 80") << int(Band::Band5) << 149 << 80 << 5775; // ch 155
        QTest::newRow("5 ch36 160") << int(Band::Band5) << 36 << 160 << 5250; // ch 50
        QTest::newRow("5 ch120 160") << int(Band::Band5) << 120 << 160 << 5570; // ch 114
        QTest::newRow("6 ch5 40") << int(Band::Band6) << 5 << 40 << 5965; // ch 3
        QTest::newRow("6 ch37 80") << int(Band::Band6) << 37 << 80 << 6145; // ch 39
        QTest::newRow("6 ch37 160") << int(Band::Band6) << 37 << 160 << 6185; // ch 47
    }
    void alignedCenters()
    {
        QFETCH(int, band);
        QFETCH(int, channel);
        QFETCH(int, width);
        QFETCH(int, center);
        QCOMPARE(ChannelPlan::alignedCenter(Band(band), channel, width), center);
    }

    void spanPrefersParsedCenter()
    {
        BssInfo b = at(Band::Band5, 36, 80, -50);
        QCOMPARE(ChannelPlan::spanOf(b).centerMhz, 5210);
        b.centerFreqMhz = 5250; // pretend the AP said otherwise
        QCOMPARE(ChannelPlan::spanOf(b).centerMhz, 5250);
        QCOMPARE(ChannelPlan::spanOf(at(Band::Band24, 6, 20, -50)).widthMhz, 22);
    }

    void spanWithoutChannelNumber()
    {
        // Between channel numbers: the frequency itself, not the band start.
        BssInfo between;
        between.freqMhz = 2475;
        between.channel = channelFromFrequency(between.freqMhz);
        QCOMPARE(between.channel, 0);
        QCOMPARE(ChannelPlan::spanOf(between).centerMhz, 2475);
        // An unknown band covers nothing, so such BSSes never overlap.
        BssInfo unknown;
        unknown.freqMhz = 1000;
        QCOMPARE(ChannelPlan::spanOf(unknown).widthMhz, 0);
    }

    void rankingIsTransitive()
    {
        // Interference of -80, -79.6 and -79.2 dBm: pairwise within 0.5 dB, but
        // the first and last are not. The order must still be consistent.
        QList<BssInfo> nets;
        for (const double dbm : {-80.0, -79.6, -79.2, -60.0, -85.0}) {
            nets << at(Band::Band5, 36, 20, dbm);
        }
        const auto ranked = ChannelPlan::rank(nets, Band::Band5, 20);
        for (qsizetype i = 1; i < ranked.size(); ++i) {
            QVERIFY(qRound(ranked.at(i - 1).interferenceDbm * 2) <= qRound(ranked.at(i).interferenceDbm * 2));
        }
    }

    void parserFindsCenters()
    {
        BssInfo ht40below;
        ht40below.freqMhz = 2462; // ch 11, secondary below
        ht40below.channel = 11;
        parseInformationElements(ie(61, {11, 0x07, 0, 0, 0}), ht40below);
        QCOMPARE(ht40below.widthMhz, 40);
        QCOMPARE(ht40below.centerFreqMhz, 2452);

        BssInfo vht80;
        vht80.freqMhz = 5200; // ch 40 in the 36-48 block
        parseInformationElements(ie(61, {40, 0x05, 0, 0, 0}) + ie(192, {1, 42, 0}), vht80);
        QCOMPARE(vht80.widthMhz, 80);
        QCOMPARE(vht80.centerFreqMhz, 5210);

        BssInfo vht160;
        vht160.freqMhz = 5180;
        parseInformationElements(ie(192, {1, 42, 50}), vht160);
        QCOMPARE(vht160.widthMhz, 160);
        QCOMPARE(vht160.centerFreqMhz, 5250);

        BssInfo he6;
        he6.freqMhz = 6135; // ch 37
        parseInformationElements(ie(255, {36, 0x00, 0x00, 0x02, 0x00, 0xfc, 0xff, 37, 0x03, 39, 47, 0}), he6);
        QCOMPARE(he6.centerFreqMhz, 6185);

        // A centre that does not contain the primary channel is discarded.
        BssInfo bogus;
        bogus.freqMhz = 5180;
        parseInformationElements(ie(192, {1, 155, 0}), bogus);
        QCOMPARE(bogus.centerFreqMhz, 0);
    }

    void recommends24()
    {
        const QList<BssInfo> nets{at(Band::Band24, 1, 20, -40), at(Band::Band24, 11, 20, -85), at(Band::Band24, 3, 20, -70)};
        const auto ranked = ChannelPlan::rank(nets, Band::Band24, 20);
        QCOMPARE(ranked.size(), 3);
        // Channel 3 overlaps 1 (and reaches into 6's skirt? no: 3 spans 2411-2433, 6 starts at 2426).
        QCOMPARE(ranked.first().channel, 11);
        QCOMPARE(ranked.last().channel, 1);
    }

    void starsFollowInterference()
    {
        ChannelPlan::Candidate c;
        QCOMPARE(ChannelPlan::stars(c), 10.0); // nothing overlaps
        c.overlapping = 1;
        c.interferenceDbm = -100;
        QCOMPARE(ChannelPlan::stars(c), 10.0);
        c.interferenceDbm = -65;
        QCOMPARE(ChannelPlan::stars(c), 5.0);
        c.interferenceDbm = -30;
        QCOMPARE(ChannelPlan::stars(c), 0.0);
        c.interferenceDbm = -20;
        QCOMPARE(ChannelPlan::stars(c), 0.0);
        c.interferenceDbm = -61; // 4.43 rounds to half a star
        QCOMPARE(ChannelPlan::stars(c), 4.5);
    }

    void starsOrderMatchesRanking()
    {
        const QList<BssInfo> nets{at(Band::Band24, 1, 20, -40), at(Band::Band24, 11, 20, -85), at(Band::Band24, 3, 20, -70)};
        const auto ranked = ChannelPlan::rank(nets, Band::Band24, 20);
        for (qsizetype i = 1; i < ranked.size(); ++i) {
            QVERIFY(ChannelPlan::stars(ranked.at(i - 1)) >= ChannelPlan::stars(ranked.at(i)));
        }
    }

    void recommendedWithinSixDb()
    {
        QList<ChannelPlan::Candidate> ranked(4);
        ranked[0].interferenceDbm = -80;
        ranked[1].interferenceDbm = -74;
        ranked[2].interferenceDbm = -73;
        ranked[3].interferenceDbm = -80; // fourth: never recommended
        QVERIFY(ChannelPlan::isRecommended(ranked, 0));
        QVERIFY(ChannelPlan::isRecommended(ranked, 1));
        QVERIFY(!ChannelPlan::isRecommended(ranked, 2));
        QVERIFY(!ChannelPlan::isRecommended(ranked, 3));
        QVERIFY(!ChannelPlan::isRecommended(ranked, -1));
        QVERIFY(!ChannelPlan::isRecommended({}, 0));
    }

    void recommendsFree80MhzBlock()
    {
        const QList<BssInfo> nets{at(Band::Band5, 36, 80, -45), at(Band::Band5, 52, 20, -60), at(Band::Band5, 100, 80, -80)};
        const auto ranked = ChannelPlan::rank(nets, Band::Band5, 80);
        // Free blocks first: 116-128 (122), 132-144 (138), 149-161 (155).
        QCOMPARE(ranked.first().overlapping, 0);
        QVERIFY(ranked.first().span.centerMhz != 5210);
        const auto busiest = ranked.last();
        QCOMPARE(busiest.span.centerMhz, 5210);
        // Every candidate is a complete, aligned block.
        QCOMPARE(ranked.size(), 6);
        for (const auto &c : ranked) {
            QCOMPARE(c.span.widthMhz, 80);
            QCOMPARE(c.dfs, c.span.centerMhz > 5250 && c.span.centerMhz < 5730);
        }
    }

    void sixGhzUsesPscFor20()
    {
        const auto ranked = ChannelPlan::rank({}, Band::Band6, 20);
        for (const auto &c : ranked) {
            QCOMPARE((c.channel - 5) % 16, 0);
        }
        QCOMPARE(ranked.size(), 15);
    }

    void otherBandsIgnored()
    {
        const auto ranked = ChannelPlan::rank({at(Band::Band5, 36, 20, -30)}, Band::Band24, 20);
        for (const auto &c : ranked) {
            QCOMPARE(c.overlapping, 0);
        }
    }
};

QTEST_GUILESS_MAIN(ChannelPlanTest)
#include "channelplantest.moc"
