// SPDX-License-Identifier: GPL-3.0-or-later
#include "signalhistory.h"

#include <QTest>

using namespace Qt::StringLiterals;

namespace
{
BssInfo bss(const QString &bssid, const QString &ssid, int freq, double dbm, int seenMsAgo = 0)
{
    BssInfo b;
    b.bssid = bssid;
    b.ssid = ssid;
    b.freqMhz = freq;
    b.channel = freq == 2412 ? 1 : 36;
    b.signalDbm = dbm;
    b.seenMsAgo = seenMsAgo;
    return b;
}
}

class SignalHistoryTest : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void pointPerScanAtTimeSeen()
    {
        SignalHistory h;
        h.addScan({bss(u"02:00:00:00:00:01"_s, u"Example"_s, 2412, -50, 300)}, 10000);
        h.addScan({bss(u"02:00:00:00:00:01"_s, u"Example"_s, 2412, -55, 0)}, 15000);
        const auto s = h.series().value(u"02:00:00:00:00:01"_s);
        QCOMPARE(s.points.size(), 2);
        QCOMPARE(s.points.at(0).timestampMs, 9700);
        QCOMPARE(s.points.at(1).signalDbm, -55.0);
        QCOMPARE(s.band, Band::Band24);
    }

    // A scan that did not complete returns the kernel cache: the same beacon
    // must not become a second point, or a vanished AP would look flat-lined.
    void cachedBeaconIsNotRepeated()
    {
        SignalHistory h;
        h.addScan({bss(u"02:00:00:00:00:01"_s, u"Example"_s, 2412, -50, 0)}, 10000);
        h.addScan({bss(u"02:00:00:00:00:01"_s, u"Example"_s, 2412, -50, 5000)}, 15000);
        QCOMPARE(h.series().value(u"02:00:00:00:00:01"_s).points.size(), 1);
        // The kernel's age is in jiffies, so the same beacon comes back a few
        // milliseconds later than computed before (R7).
        h.addScan({bss(u"02:00:00:00:00:01"_s, u"Example"_s, 2412, -50, 10000)}, 20003);
        QCOMPARE(h.series().value(u"02:00:00:00:00:01"_s).points.size(), 1);
        // A new beacon is still a new point.
        h.addScan({bss(u"02:00:00:00:00:01"_s, u"Example"_s, 2412, -52, 0)}, 25000);
        QCOMPARE(h.series().value(u"02:00:00:00:00:01"_s).points.size(), 2);
    }

    // A beacon flood must not grow the history without bound (R2).
    void seriesAreCapped()
    {
        SignalHistory h;
        BssInfo mine = bss(u"02:00:00:00:ff:ff"_s, u"Mine"_s, 2412, -80);
        mine.associated = true;
        h.addScan({mine}, 1000);
        for (int scan = 0; scan < 3; ++scan) {
            QList<BssInfo> flood;
            for (int i = 0; i < 4000; ++i) {
                flood << bss(u"02:%1:%2:00:00:00"_s.arg(scan, 2, 16, QLatin1Char('0')).arg(i, 4, 16, QLatin1Char('0')), u"flood%1"_s.arg(i), 2412, -60);
            }
            h.addScan(flood, 2000 + scan * 5000);
        }
        h.addScan({bss(u"02:00:00:00:00:05"_s, u"A"_s, 5180, -50)}, 20000);
        QCOMPARE(h.countInBand(Band::Band24, 0), SignalHistory::MaxSeriesPerBand);
        QCOMPARE(h.countInBand(Band::Band5, 0), 1);
        // The connection survives, the newest series are kept.
        QVERIFY(h.series().contains(mine.bssid));
        QVERIFY(h.series().contains(u"02:02:%1:00:00:00"_s.arg(3999, 4, 16, QLatin1Char('0'))));
        QVERIFY(!h.series().contains(u"02:00:%1:00:00:00"_s.arg(0, 4, 16, QLatin1Char('0'))));
    }

    void monotonicClockCounts()
    {
        const qint64 a = SignalHistory::monotonicNowMs();
        QTest::qWait(20);
        const qint64 b = SignalHistory::monotonicNowMs();
        QVERIFY(a > 0);
        QVERIFY(b - a >= 15);
        QVERIFY(b - a < 5000);
    }

    void unusableResultsAreSkipped()
    {
        SignalHistory h;
        h.addScan({bss(QString(), u"Example"_s, 2412, -50), bss(u"02:00:00:00:00:02"_s, u"Example"_s, 2412, NAN)}, 1000);
        QVERIFY(h.series().isEmpty());
    }

    void oldSamplesAreForgotten()
    {
        SignalHistory h;
        h.addScan({bss(u"02:00:00:00:00:01"_s, u"A"_s, 2412, -50)}, 1000);
        h.addScan({bss(u"02:00:00:00:00:02"_s, u"B"_s, 2412, -60)}, 2000);
        h.addScan({bss(u"02:00:00:00:00:02"_s, u"B"_s, 2412, -61)}, 2000 + SignalHistory::MaxAgeMs + 1);
        QVERIFY(!h.series().contains(u"02:00:00:00:00:01"_s));
        QCOMPARE(h.series().value(u"02:00:00:00:00:02"_s).points.size(), 1);
    }

    void bandSelectionStrongestFirst()
    {
        SignalHistory h;
        h.addScan(
            {bss(u"02:00:00:00:00:01"_s, u"A"_s, 2412, -70), bss(u"02:00:00:00:00:02"_s, u"B"_s, 2412, -40), bss(u"02:00:00:00:00:03"_s, u"C"_s, 5180, -30)},
            10000);
        const auto list = h.seriesInBand(Band::Band24, 0);
        QCOMPARE(list.size(), 2);
        QCOMPARE(list.at(0).ssid, u"B"_s);
        QCOMPARE(h.countInBand(Band::Band5, 0), 1);
        // Not seen since the start of the window: not shown.
        QCOMPARE(h.countInBand(Band::Band24, 10001), 0);
    }

    void clearEmpties()
    {
        SignalHistory h;
        h.addScan({bss(u"02:00:00:00:00:01"_s, u"A"_s, 2412, -70)}, 1000);
        h.clear();
        QVERIFY(h.series().isEmpty());
    }

    void savedRelativeAndRestored()
    {
        // A survey keeps the last hour relative to the moment of saving and
        // brings it back ending at another moment.
        SignalHistory h;
        h.addScan({bss(u"02:00:00:00:00:01"_s, u"A"_s, 2412, -60)}, 100000);
        h.addScan({bss(u"02:00:00:00:00:01"_s, u"A"_s, 2412, -55), bss(u"02:00:00:00:00:02"_s, u"B"_s, 5180, -70)}, 105000);
        const auto relative = h.relativeTo(105000);
        QCOMPARE(relative.size(), 2);
        QCOMPARE(relative.at(0).bssid, u"02:00:00:00:00:01"_s);
        QCOMPARE(relative.at(0).points.size(), 2);
        QCOMPARE(relative.at(0).points.at(0).timestampMs, -5000);
        QCOMPARE(relative.at(0).points.at(1).timestampMs, 0);
        QCOMPARE(relative.at(1).band, Band::Band5);

        SignalHistory restored;
        restored.restore(relative, 9000000);
        QCOMPARE(restored.series().value(u"02:00:00:00:00:01"_s).points.at(0).timestampMs, 9000000 - 5000);
        QCOMPARE(restored.seriesInBand(Band::Band24, 0).size(), 1);
        QCOMPARE(restored.relativeTo(9000000).size(), 2);
    }

    void restoreKeepsTheLimits()
    {
        // Saved series go through the same age and count limits as live ones,
        // also when every series claims to be the connection.
        QList<SignalHistory::Series> saved;
        for (int i = 0; i < SignalHistory::MaxSeriesPerBand + 20; ++i) {
            SignalHistory::Series s;
            s.bssid = u"02:00:00:00:%1:%2"_s.arg(i / 256, 2, 16, QLatin1Char('0')).arg(i % 256, 2, 16, QLatin1Char('0'));
            s.band = Band::Band24;
            s.channel = 1;
            s.associated = true;
            s.points = {{-SignalHistory::MaxAgeMs - 1000, -60}, {-1000, -61}};
            saved << s;
        }
        SignalHistory h;
        h.restore(saved, 5000000);
        QCOMPARE(h.series().size(), SignalHistory::MaxSeriesPerBand + 20); // connections are never evicted
        QCOMPARE(h.series().value(saved.at(0).bssid).points.size(), 1); // the too old point is gone
        for (auto &s : saved) {
            s.associated = false;
        }
        h.restore(saved, 5000000);
        QCOMPARE(h.series().size(), SignalHistory::MaxSeriesPerBand);
    }
};

QTEST_GUILESS_MAIN(SignalHistoryTest)
#include "signalhistorytest.moc"
