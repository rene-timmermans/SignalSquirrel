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
        h.addScan({bss(u"02:00:00:00:00:01"_s, u"A"_s, 2412, -70),
                   bss(u"02:00:00:00:00:02"_s, u"B"_s, 2412, -40),
                   bss(u"02:00:00:00:00:03"_s, u"C"_s, 5180, -30)},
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
};

QTEST_GUILESS_MAIN(SignalHistoryTest)
#include "signalhistorytest.moc"
