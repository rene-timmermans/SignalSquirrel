// SPDX-License-Identifier: GPL-3.0-or-later
// Integration test against real cfg80211/mac80211 via mac80211_hwsim.
// Expects the environment prepared by itests/guest.sh (two FT/11k/11v APs and a
// connected station). Not meant to run on a normal workstation.
#include "diagnostics.h"
#include "nl80211.h"
#include "roamingmonitor.h"
#include "scanner.h"

#include <QElapsedTimer>
#include <QProcess>
#include <QSignalSpy>
#include <QTest>

namespace
{
QString env(const char *name)
{
    return qEnvironmentVariable(name);
}

QString wpaCli(const QStringList &args)
{
    QProcess p;
    p.start(QStringLiteral("wpa_cli"), QStringList{QStringLiteral("-i"), env("SSQ_STA_IF")} + args);
    p.waitForFinished(10000);
    return QString::fromLocal8Bit(p.readAllStandardOutput()).trimmed();
}

QString hostapdCli(const QString &iface, const QStringList &args)
{
    QProcess p;
    p.start(QStringLiteral("hostapd_cli"), QStringList{QStringLiteral("-i"), iface} + args);
    p.waitForFinished(10000);
    return QString::fromLocal8Bit(p.readAllStandardOutput()).trimmed();
}
} // namespace

class IntegrationTest : public QObject
{
    Q_OBJECT

    WifiInterface sta;
    QString ap1;
    QString ap2;
    QString ssid;

    QList<BssInfo> freshScan()
    {
        Nl80211Monitor monitor;
        QString error;
        if (!monitor.start(&error)) {
            qWarning() << error;
            return {};
        }
        QSignalSpy ready(&monitor, &Nl80211Monitor::scanResultsReady);
        // wpa_supplicant may be scanning itself: wait for that scan to end.
        bool busy = false;
        for (int attempt = 0; !Nl80211::triggerScan(sta.ifindex, &error, &busy); ++attempt) {
            if (!busy || attempt == 40) {
                qWarning() << "trigger scan:" << error;
                return {};
            }
            QTest::qWait(250);
        }
        ready.clear();
        ready.wait(15000);
        return Nl80211::scanDump(sta.ifindex);
    }

    QString currentBssid()
    {
        return Nl80211::station(sta.ifindex).bssid;
    }

private Q_SLOTS:
    void initTestCase()
    {
        ap1 = env("SSQ_AP1_BSSID");
        ap2 = env("SSQ_AP2_BSSID");
        ssid = env("SSQ_SSID");
        if (ap1.isEmpty() || ap2.isEmpty() || env("SSQ_STA_IF").isEmpty()) {
            QSKIP("Not inside the integration test VM (run itests/run.sh)");
        }
        const auto ifaces = Nl80211::interfaces();
        for (const auto &i : ifaces) {
            if (i.name == env("SSQ_STA_IF")) {
                sta = i;
            }
        }
        QVERIFY2(sta.ifindex > 0, "station interface not found");
    }

    void interfaceReportsAssociation()
    {
        const auto ifaces = Nl80211::interfaces();
        auto it = std::find_if(ifaces.cbegin(), ifaces.cend(), [&](const WifiInterface &i) {
            return i.ifindex == sta.ifindex;
        });
        QVERIFY(it != ifaces.cend());
        // mac80211_hwsim reports no SSID in GET_INTERFACE; the scan fallback fills it (SSQ-006).
        QCOMPARE(it->ssid, ssid);
        QVERIFY(it->freqMhz > 0);
    }

    void stationInfo()
    {
        const StationInfo st = Nl80211::station(sta.ifindex);
        QVERIFY(st.valid);
        QVERIFY(st.bssid == ap1 || st.bssid == ap2);
        QVERIFY(!std::isnan(st.signalDbm));
    }

    void scanStartIsNotified()
    {
        // The scanner relies on this notification to refuse results of a scan
        // that was already running when it asked for one.
        Nl80211Monitor monitor;
        QString error;
        QVERIFY2(monitor.start(&error), qPrintable(error));
        QSignalSpy triggered(&monitor, &Nl80211Monitor::scanTriggered);
        QSignalSpy ready(&monitor, &Nl80211Monitor::scanResultsReady);
        QElapsedTimer clock;
        clock.start();
        QVERIFY2(Nl80211::triggerScan(sta.ifindex, &error), qPrintable(error));
        QVERIFY(ready.wait(15000));
        qInfo() << "scan took" << clock.elapsed() << "ms";
        QVERIFY(!triggered.isEmpty());
        QCOMPARE(triggered.first().first().toInt(), sta.ifindex);
    }

    void scannerWaitsForScanAlreadyRunning()
    {
        // Without NetworkManager the scanner triggers directly. A scan that is
        // already running refuses it with EBUSY; the scanner must not fail and
        // must not take that scan's results, but scan again after it.
        Nl80211Monitor monitor;
        QString error;
        QVERIFY2(monitor.start(&error), qPrintable(error));
        Scanner scanner(&monitor);
        scanner.setInterface(sta);
        scanner.setTimeout(30000); // a scan takes about 12 s in the KASAN guest
        QSignalSpy triggered(&monitor, &Nl80211Monitor::scanTriggered);
        QSignalSpy finished(&scanner, &Scanner::scanFinished);
        QSignalSpy failed(&scanner, &Scanner::scanFailed);
        QVERIFY2(Nl80211::triggerScan(sta.ifindex, &error), qPrintable(error));
        scanner.requestScan();
        const bool done = finished.wait(70000);
        qInfo() << "starts seen" << triggered.size() << "failed" << (failed.isEmpty() ? QString() : failed.first().first().toString());
        QVERIFY(done);
        QVERIFY(failed.isEmpty());
        QVERIFY(finished.first().at(1).toBool()); // fresh, not the time-out
        QVERIFY2(triggered.size() >= 2, "the scanner did not start a scan of its own");
    }

    void scanSeesBothApsWithRoamingFeatures()
    {
        const auto results = freshScan();
        int found = 0;
        for (const auto &b : results) {
            if (b.bssid != ap1 && b.bssid != ap2) {
                continue;
            }
            ++found;
            QCOMPARE(b.ssid, ssid);
            QVERIFY2(b.rrm && b.rrmNeighborReport, qPrintable(b.bssid));
            QVERIFY2(b.btm, qPrintable(b.bssid));
            QVERIFY2(b.ft(), qPrintable(b.bssid));
            // hostapd's mobility_domain=a1b2 is wire order, and so is our value (SSQ-008).
            QCOMPARE(b.mobilityDomain, 0xa1b2);
            QVERIFY(b.akms.contains(QStringLiteral("FT-PSK")));
            QVERIFY(b.seenMsAgo < 15000);
        }
        QCOMPARE(found, 2);

        QHash<QString, BssInfo> cat;
        for (const auto &b : results) {
            if (b.ssid == ssid) {
                cat.insert(b.bssid, b);
            }
        }
        const auto findings = Diagnostics::analyse(cat, {}, {}, {}, -67);
        for (const auto &f : findings) {
            QVERIFY2(f.severity < Finding::Warning, qPrintable(f.title));
        }
    }

    void fastTransitionRoamIsReconstructed()
    {
        // Make sure the supplicant knows both BSSes.
        freshScan();
        RoamingMonitor monitor;
        Nl80211Monitor events;
        QVERIFY(events.start());
        connect(&events, &Nl80211Monitor::mlmeEvent, &monitor, &RoamingMonitor::handleMlmeEvent);
        monitor.setInterface(sta);
        QTest::qWait(600);

        const QString from = currentBssid();
        const QString to = from == ap1 ? ap2 : ap1;
        QSignalSpy recorded(&monitor, &RoamingMonitor::roamRecorded);
        QCOMPARE(wpaCli({QStringLiteral("roam"), to}), QStringLiteral("OK"));
        QVERIFY(recorded.wait(10000));
        QTRY_COMPARE_WITH_TIMEOUT(currentBssid(), to, 5000);

        for (const auto &e : monitor.events()) {
            qInfo().noquote() << "event" << mlmeEventName(e.type) << e.bssid << "status" << e.statusCode << "reason" << e.reasonCode << "alg" << e.authAlgorithm
                              << "byAp" << e.byAp << "t" << (e.timestampMs - monitor.events().first().timestampMs);
        }
        const RoamRecord r = monitor.roams().last();
        QCOMPARE(r.fromBssid, from);
        QCOMPARE(r.toBssid, to);
        QVERIFY(r.success);
        // mac80211 deauthenticates locally before the new authentication; that is part of the roam (SSQ-007).
        QVERIFY(!r.hardRoam);
        QCOMPARE(r.authAlgorithm, 2); // FT over the air
        QVERIFY2(r.durationMs >= 0 && r.durationMs < 1000, qPrintable(QString::number(r.durationMs)));
    }

    void hardRoamAfterDeauthentication()
    {
        RoamingMonitor monitor;
        Nl80211Monitor events;
        QVERIFY(events.start());
        connect(&events, &Nl80211Monitor::mlmeEvent, &monitor, &RoamingMonitor::handleMlmeEvent);
        monitor.setInterface(sta);
        QTest::qWait(600);

        const QString from = currentBssid();
        const QString apIf = from == ap1 ? env("SSQ_AP1_IF") : env("SSQ_AP2_IF");
        QSignalSpy recorded(&monitor, &RoamingMonitor::roamRecorded);
        hostapdCli(apIf, {QStringLiteral("deauthenticate"), sta.mac});
        QVERIFY(recorded.wait(20000));
        const RoamRecord r = monitor.roams().last();
        QVERIFY(r.hardRoam);
        QVERIFY(r.success);
        QTRY_VERIFY_WITH_TIMEOUT(Nl80211::station(sta.ifindex).valid, 10000);
    }
};

QTEST_GUILESS_MAIN(IntegrationTest)
#include "itest.moc"
