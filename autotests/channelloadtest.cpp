// SPDX-License-Identifier: GPL-3.0-or-later
#include "channelload.h"

#include <QTest>

namespace
{
ChannelSurvey reading(int freq, quint64 time, quint64 busy, std::optional<quint64> rx = {}, std::optional<quint64> tx = {})
{
    ChannelSurvey s;
    s.freqMhz = freq;
    s.timeMs = time;
    s.busyMs = busy;
    s.rxMs = rx;
    s.txMs = tx;
    return s;
}

BssInfo network(int freq, double signal, int utilization = -1)
{
    BssInfo b;
    b.bssid = QStringLiteral("02:00:00:00:00:01");
    b.freqMhz = freq;
    b.channel = channelFromFrequency(freq);
    b.signalDbm = signal;
    b.channelUtilization = utilization;
    return b;
}
}

class ChannelLoadTest : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void loadIsWhatHappenedBetweenTwoReadings()
    {
        ChannelLoadHistory h;
        h.add({reading(2412, 1000, 100, 80, 10)}, {}, 1);
        QCOMPARE(h.channels(Band::Band24).first().busy, 10.0);
        h.add({reading(2412, 1100, 150, 100, 20)}, {}, 2);
        const auto c = h.channels(Band::Band24).first();
        QCOMPARE(c.channel, 1);
        QCOMPARE(c.busy, 50.0);
        QCOMPARE(c.wifi, 30.0);
        QCOMPARE(c.other, 20.0);
        QCOMPARE(h.rows().size(), 2);
        QCOMPARE(h.rows().last().load.value(2412), 50.0);
    }

    void countersThatStartAgainForEveryScan()
    {
        ChannelLoadHistory h;
        h.add({reading(2412, 110, 80)}, {}, 1);
        h.add({reading(2412, 100, 25)}, {}, 2);
        QCOMPARE(h.channels(Band::Band24).first().busy, 25.0);
        // The same time on the channel, another load.
        h.add({reading(2412, 100, 60)}, {}, 3);
        QCOMPARE(h.channels(Band::Band24).first().busy, 60.0);
    }

    void aChannelThatWasNotVisitedKeepsItsLoad()
    {
        ChannelLoadHistory h;
        h.add({reading(2412, 100, 40)}, {}, 1);
        h.add({reading(2412, 100, 40)}, {}, 2);
        QCOMPARE(h.channels(Band::Band24).first().busy, 40.0);
        // Nothing new was measured, so there is nothing to draw for that moment.
        QCOMPARE(h.rows().size(), 1);
        // Too short to judge: counted together with the next visit.
        h.add({reading(2412, 102, 42)}, {}, 3);
        QCOMPARE(h.channels(Band::Band24).first().busy, 40.0);
        h.add({reading(2412, 110, 41 + 4)}, {}, 4);
        QCOMPARE(h.channels(Band::Band24).first().busy, 50.0);
    }

    void withoutReceiveTimeNothingIsCalledInterference()
    {
        ChannelLoadHistory h;
        h.add({reading(5180, 100, 90, {}, 10)}, {network(5180, -50)}, 1);
        const auto c = h.channels(Band::Band5).first();
        QCOMPARE(c.busy, 90.0);
        QCOMPARE(c.wifi, -1.0);
        QCOMPARE(c.other, -1.0);
        QCOMPARE(c.hints(), int(ChannelLoad::NoHint));
    }

    void impossibleCountersStayWithinBounds()
    {
        ChannelLoadHistory h;
        h.add({reading(2437, 100, 500, 900, 900), reading(0, 100, 50), reading(99999, 100, 50), reading(2412, 0, 0)}, {}, 1);
        const auto list = h.channels(Band::Band24);
        QCOMPARE(list.size(), 1);
        QCOMPARE(list.first().busy, 100.0);
        QCOMPARE(list.first().wifi, 100.0);
        QCOMPARE(list.first().other, 0.0);
    }

    void accessPointsReportWhenTheAdapterDoesNot()
    {
        // The strongest access point on a channel is the one that is nearby.
        ChannelLoadHistory h;
        h.add({}, {network(2412, -80, 90), network(2412, -40, 35), network(2437, -60)}, 1);
        QVERIFY(!h.hasMeasurements());
        const auto list = h.channels(Band::Band24);
        QCOMPARE(list.size(), 2);
        QCOMPARE(list.at(0).reported, 35);
        QCOMPARE(list.at(0).load(), 35.0);
        QCOMPARE(list.at(0).networks, 2);
        QCOMPARE(list.at(1).load(), -1.0);
        QCOMPARE(h.rows().last().load.size(), 1);

        // Networks that are gone take their channel with them.
        h.add({}, {}, 2);
        QVERIFY(h.channels(Band::Band24).isEmpty());
    }

    void aMeasurementGoesBeforeTheReport()
    {
        ChannelLoadHistory h;
        h.add({reading(2412, 100, 20)}, {network(2412, -40, 70)}, 1);
        const auto c = h.channels(Band::Band24).first();
        QCOMPARE(c.load(), 20.0);
        QCOMPARE(c.reported, 70);
    }

    void hints()
    {
        ChannelLoadHistory h;
        ChannelSurvey noisy;
        noisy.freqMhz = 2462;
        noisy.noiseDbm = -70;
        ChannelSurvey quiet;
        quiet.freqMhz = 2412;
        quiet.noiseDbm = -95;
        h.add({quiet, reading(2437, 100, 60, 10, 0), noisy}, {}, 1);
        QVERIFY(h.hasMeasurements());
        const auto list = h.channels(Band::Band24);
        QCOMPARE(list.size(), 3);
        QCOMPARE(list.at(0).hints(), int(ChannelLoad::NoHint));
        QCOMPARE(list.at(1).hints(), int(ChannelLoad::Unexplained | ChannelLoad::NoNetworks));
        QCOMPARE(list.at(2).hints(), int(ChannelLoad::HighNoise));
        // A wide network on a neighbouring channel explains the load.
        BssInfo wide = network(5180, -50);
        wide.widthMhz = 80;
        wide.centerFreqMhz = 5210;
        h.add({reading(5240, 100, 60)}, {wide}, 2);
        QCOMPARE(h.channels(Band::Band5).last().networks, 1);
        QCOMPARE(h.channels(Band::Band5).last().hints(), int(ChannelLoad::NoHint));
    }

    void historyIsLimited()
    {
        ChannelLoadHistory h;
        for (int i = 1; i <= ChannelLoadHistory::MaxRows + 5; ++i) {
            h.add({reading(2412, quint64(i) * 100, quint64(i) * 10)}, {}, i);
        }
        QCOMPARE(h.rows().size(), ChannelLoadHistory::MaxRows);
        QCOMPARE(h.rows().first().timeMs, 6);
        h.clear();
        QVERIFY(h.rows().isEmpty() && h.channels(Band::Band24).isEmpty());
    }
};

QTEST_GUILESS_MAIN(ChannelLoadTest)

#include "channelloadtest.moc"
