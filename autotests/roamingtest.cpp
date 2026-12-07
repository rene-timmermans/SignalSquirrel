// SPDX-License-Identifier: GPL-3.0-or-later
#include "roamingmonitor.h"
#include "testhelpers.h"

#include <QTest>

namespace
{
const QString A = QStringLiteral("02:00:00:00:00:0a");
const QString B = QStringLiteral("02:00:00:00:00:0b");
constexpr qint64 T0 = 1'700'000'000'000;
}

// The kernel side of RoamingMonitor::poll(), for a driver that does not report
// the SSID of the connection (SSQ-006).
class FakeKernelMonitor : public RoamingMonitor
{
public:
    StationInfo station;
    QString ssidAnswer;
    mutable int lookups = 0;
    qint64 now = 1000000;

    void pollOnce()
    {
        poll();
    }

protected:
    StationInfo readStation() const override
    {
        return station;
    }
    QList<WifiInterface> readInterfaces() const override
    {
        WifiInterface iface;
        iface.ifindex = 3;
        iface.name = QStringLiteral("wlan0");
        return {iface}; // no SSID from the driver
    }
    QString lookupSsid(int *freqMhz) const override
    {
        ++lookups;
        *freqMhz = 5180;
        return ssidAnswer;
    }
    qint64 clockMs() const override
    {
        return now;
    }
};

class RoamingTest : public QObject
{
    Q_OBJECT

    std::unique_ptr<RoamingMonitor> monitor;

    void station(const QString &bssid, double signal, qint64 t)
    {
        StationInfo st;
        st.valid = !bssid.isEmpty();
        st.bssid = bssid;
        st.signalDbm = signal;
        monitor->processStation(st, t);
    }

    void leave(MlmeEvent::Type type, qint64 t, int reason, bool byAp)
    {
        MlmeEvent ev;
        ev.type = type;
        ev.ifindex = 3;
        ev.bssid = A;
        ev.timestampMs = t;
        ev.reasonCode = reason;
        ev.byAp = byAp;
        monitor->handleMlmeEvent(ev);
    }

    void sendEvent(MlmeEvent::Type type, const QString &bssid, qint64 t, int status = -1, int alg = -1, int ifindex = 3)
    {
        MlmeEvent ev;
        ev.type = type;
        ev.ifindex = ifindex;
        ev.bssid = bssid;
        ev.timestampMs = t;
        ev.statusCode = status;
        ev.authAlgorithm = alg;
        monitor->handleMlmeEvent(ev);
    }

private Q_SLOTS:
    void init()
    {
        monitor = std::make_unique<RoamingMonitor>();
        monitor->setPollingEnabled(false);
        WifiInterface iface;
        iface.ifindex = 3;
        iface.name = QStringLiteral("wlan0");
        iface.ssid = QStringLiteral("Lab");
        monitor->setInterface(iface);
        station(A, -60, T0);
    }

    void ssidLookupIsRetriedWhileEmpty()
    {
        // Review N2: an empty lookup is tried again after a few seconds;
        // review B16: not on every 500 ms poll, and not again once found.
        FakeKernelMonitor m;
        m.setPollingEnabled(false);
        WifiInterface iface;
        iface.ifindex = 3;
        m.setInterface(iface);
        m.station.valid = true;
        m.station.bssid = A;

        m.pollOnce();
        QCOMPARE(m.lookups, 1);
        QVERIFY(m.currentSsid().isEmpty());
        m.now += 500;
        m.pollOnce();
        QCOMPARE(m.lookups, 1); // not every poll
        m.now += 5000;
        m.ssidAnswer = QStringLiteral("Lab");
        m.pollOnce();
        QCOMPARE(m.lookups, 2);
        QCOMPARE(m.currentSsid(), QStringLiteral("Lab"));
        m.now += 60000;
        m.pollOnce();
        QCOMPARE(m.lookups, 2); // found: no more lookups for this BSS

        m.station.bssid = B; // roamed: look up again
        m.pollOnce();
        QCOMPARE(m.lookups, 3);

        m.station = StationInfo(); // disconnected: SSID gone
        m.pollOnce();
        QVERIFY(m.currentSsid().isEmpty());
    }

    void eventListIsBounded()
    {
        // Review B16: the event list does not grow without limit; the newest stay.
        constexpr int Limit = 20000; // RoamingMonitor's MaxEvents
        for (int i = 0; i < Limit + 150; ++i) {
            sendEvent(MlmeEvent::ChannelSwitch, A, T0 + i);
        }
        QCOMPARE(monitor->events().size(), Limit);
        QCOMPARE(monitor->events().constLast().timestampMs, T0 + Limit + 149);
    }

    void fastTransitionRoam()
    {
        sendEvent(MlmeEvent::Authenticate, B, T0 + 1000, 0, 2);
        sendEvent(MlmeEvent::Associate, B, T0 + 1012, 0);
        sendEvent(MlmeEvent::Connect, B, T0 + 1020, 0);
        QCOMPARE(monitor->roams().size(), 1);
        const RoamRecord r = monitor->roams().first();
        QCOMPARE(r.fromBssid, A);
        QCOMPARE(r.toBssid, B);
        QCOMPARE(r.authAlgorithm, 2);
        QCOMPARE(r.durationMs, 20);
        QCOMPARE(r.fromSignalDbm, -60.0);
        QVERIFY(r.success);
        QVERIFY(!r.hardRoam);
    }

    void portAuthorizedAddsTime()
    {
        sendEvent(MlmeEvent::Authenticate, B, T0 + 1000, 0, 0);
        sendEvent(MlmeEvent::Connect, B, T0 + 1030, 0);
        sendEvent(MlmeEvent::PortAuthorized, B, T0 + 1080);
        QCOMPARE(monitor->roams().first().authorizedMs, 80);
    }

    void hardRoamAfterDisconnect()
    {
        sendEvent(MlmeEvent::Disconnect, QString(), T0 + 1000);
        sendEvent(MlmeEvent::Authenticate, B, T0 + 1500, 0, 0);
        sendEvent(MlmeEvent::Connect, B, T0 + 1800, 0);
        QCOMPARE(monitor->roams().size(), 1);
        QVERIFY(monitor->roams().first().hardRoam);
        QCOMPARE(monitor->roams().first().durationMs, 800);
    }

    // SSQ-007: mac80211 deauthenticates locally before every roam, with reason 1
    // ("disconnect from AP for new auth"); the sequence below is what the integration test records.
    void mac80211LocalLeaveIsANormalRoam()
    {
        leave(MlmeEvent::Deauthenticate, T0 + 1000, 1, false);
        leave(MlmeEvent::Disconnect, T0 + 1001, 1, false);
        sendEvent(MlmeEvent::Authenticate, B, T0 + 1011, 0, 2);
        sendEvent(MlmeEvent::Associate, B, T0 + 1040, 0);
        sendEvent(MlmeEvent::Connect, B, T0 + 1045, 0);
        QCOMPARE(monitor->roams().size(), 1);
        const RoamRecord r = monitor->roams().first();
        QVERIFY(r.success);
        QVERIFY(!r.hardRoam);
        QCOMPARE(r.authAlgorithm, 2);
        QCOMPARE(r.fromBssid, A);
        QCOMPARE(r.durationMs, 45); // measured from the local leave
    }

    void supplicantLeaveReason3IsANormalRoam()
    {
        leave(MlmeEvent::Deauthenticate, T0 + 1000, 3, false);
        sendEvent(MlmeEvent::Authenticate, B, T0 + 1020, 0, 0);
        sendEvent(MlmeEvent::Connect, B, T0 + 1060, 0);
        QVERIFY(!monitor->roams().first().hardRoam);
    }

    void localLeaveWithLongGapIsHard()
    {
        leave(MlmeEvent::Deauthenticate, T0 + 1000, 3, false);
        sendEvent(MlmeEvent::Authenticate, B, T0 + 2500, 0, 0);
        sendEvent(MlmeEvent::Connect, B, T0 + 2600, 0);
        QCOMPARE(monitor->roams().size(), 1);
        QVERIFY(monitor->roams().first().hardRoam);
    }

    void localLeaveWithOtherReasonIsHard()
    {
        // Reason 4 (inactivity) is what mac80211 uses after beacon loss.
        leave(MlmeEvent::Deauthenticate, T0 + 1000, 4, false);
        sendEvent(MlmeEvent::Authenticate, B, T0 + 1010, 0, 0);
        sendEvent(MlmeEvent::Connect, B, T0 + 1050, 0);
        QVERIFY(monitor->roams().first().hardRoam);
    }

    void deauthByApIsHard()
    {
        leave(MlmeEvent::Deauthenticate, T0 + 1000, 3, true);
        sendEvent(MlmeEvent::Authenticate, B, T0 + 1010, 0, 0);
        sendEvent(MlmeEvent::Connect, B, T0 + 1050, 0);
        QVERIFY(monitor->roams().first().hardRoam);
    }

    void apKickDuringRoamIsHard()
    {
        leave(MlmeEvent::Deauthenticate, T0 + 1000, 3, false);
        sendEvent(MlmeEvent::Authenticate, B, T0 + 1010, 0, 2);
        leave(MlmeEvent::Disconnect, T0 + 1020, 2, true);
        sendEvent(MlmeEvent::Authenticate, B, T0 + 1500, 0, 0);
        sendEvent(MlmeEvent::Connect, B, T0 + 1600, 0);
        QVERIFY(monitor->roams().first().hardRoam);
    }

    void localLeaveWithoutFollowUpIsNoRoam()
    {
        // Wi-Fi switched off: a local leave and nothing after it. Not a failed roam.
        leave(MlmeEvent::Deauthenticate, T0 + 1000, 3, false);
        station(QString(), NAN, T0 + 17000);
        QVERIFY(monitor->roams().isEmpty());
        // Connecting later is a new connection, not a roam from A.
        sendEvent(MlmeEvent::Authenticate, B, T0 + 60000, 0, 0);
        sendEvent(MlmeEvent::Connect, B, T0 + 60050, 0);
        QVERIFY(monitor->roams().isEmpty());
    }

    void failedReconnectAttemptIsAFailedRoam()
    {
        leave(MlmeEvent::Deauthenticate, T0 + 1000, 4, false);
        sendEvent(MlmeEvent::Authenticate, B, T0 + 1500, 17, 0);
        station(QString(), NAN, T0 + 17000);
        QCOMPARE(monitor->roams().size(), 1);
        QVERIFY(!monitor->roams().first().success);
        QVERIFY(monitor->roams().first().hardRoam);
        QCOMPARE(monitor->roams().first().statusCode, 17);
    }

    void firstConnectionIsNotARoam()
    {
        // Started while disconnected.
        monitor = std::make_unique<RoamingMonitor>();
        monitor->setPollingEnabled(false);
        WifiInterface iface;
        iface.ifindex = 3;
        monitor->setInterface(iface);
        station(QString(), NAN, T0);
        sendEvent(MlmeEvent::Authenticate, A, T0 + 1000, 0, 0);
        sendEvent(MlmeEvent::Associate, A, T0 + 1010, 0);
        sendEvent(MlmeEvent::Connect, A, T0 + 1020, 0);
        station(A, -60, T0 + 1500);
        QVERIFY(monitor->roams().isEmpty());
        // A real roam afterwards is still recorded.
        sendEvent(MlmeEvent::Authenticate, B, T0 + 5000, 0, 2);
        sendEvent(MlmeEvent::Connect, B, T0 + 5020, 0);
        QCOMPARE(monitor->roams().size(), 1);
        QCOMPARE(monitor->roams().first().fromBssid, A);
    }

    void pollingAndLateEventCountOnce()
    {
        station(B, -55, T0 + 500);
        sendEvent(MlmeEvent::Roam, B, T0 + 600, 0);
        sendEvent(MlmeEvent::Connect, B, T0 + 610, 0);
        QCOMPARE(monitor->roams().size(), 1);
    }

    void lateDeauthFromOldApIsIgnored()
    {
        sendEvent(MlmeEvent::Authenticate, B, T0 + 1000, 0, 2);
        sendEvent(MlmeEvent::Connect, B, T0 + 1020, 0);
        leave(MlmeEvent::Deauthenticate, T0 + 1500, 2, true); // from A, which we left
        station(B, -50, T0 + 17000);
        QCOMPARE(monitor->roams().size(), 1);
        QVERIFY(monitor->roams().first().success);
    }

    void reauthenticationToTheSameAp()
    {
        leave(MlmeEvent::Deauthenticate, T0 + 1000, 2, true);
        sendEvent(MlmeEvent::Authenticate, A, T0 + 1200, 0, 0);
        sendEvent(MlmeEvent::Connect, A, T0 + 1300, 0);
        QCOMPARE(monitor->roams().size(), 1);
        const RoamRecord r = monitor->roams().first();
        QCOMPARE(r.authAlgorithm, 0);
        QVERIFY(r.hardRoam);
        QCOMPARE(r.toBssid, A);
    }

    void noStaleFlagsAfterAFailedAttempt()
    {
        leave(MlmeEvent::Deauthenticate, T0 + 1000, 2, true);
        sendEvent(MlmeEvent::Authenticate, B, T0 + 1100, 0, 0);
        sendEvent(MlmeEvent::Connect, B, T0 + 1200, 17);
        QCOMPARE(monitor->roams().size(), 1);
        // Later an offloaded roam that polling detects: not hard, no old reason.
        station(A, -60, T0 + 30000);
        station(B, -55, T0 + 30500);
        QCOMPARE(monitor->roams().size(), 2);
        QVERIFY(!monitor->roams().last().hardRoam);
        QCOMPARE(monitor->roams().last().reasonCode, -1);
    }

    // SSQ-002: NTP steps the wall clock back by 30 s during a roam.
    void wallClockJumpDoesNotAffectDuration()
    {
        MlmeEvent auth;
        auth.type = MlmeEvent::Authenticate;
        auth.ifindex = 3;
        auth.bssid = B;
        auth.authAlgorithm = 2;
        auth.statusCode = 0;
        auth.timestampMs = T0 + 1000;
        auth.monotonicMs = 50'000;
        monitor->handleMlmeEvent(auth);
        MlmeEvent conn = auth;
        conn.type = MlmeEvent::Connect;
        conn.timestampMs = T0 + 1000 - 30'000; // wall clock went back
        conn.monotonicMs = 50'025;
        monitor->handleMlmeEvent(conn);
        QCOMPARE(monitor->roams().size(), 1);
        QCOMPARE(monitor->roams().first().durationMs, 25);
        QCOMPARE(monitor->roams().first().timestampMs, T0 + 1000); // shown with the wall time of the start
    }

    // SSQ-005: the signal after a roam comes from the next sample of the new AP, no timer.
    void signalAfterRoamFromNextSample()
    {
        sendEvent(MlmeEvent::Authenticate, B, T0 + 1000, 0, 2);
        sendEvent(MlmeEvent::Connect, B, T0 + 1020, 0);
        QVERIFY(std::isnan(monitor->roams().first().toSignalDbm));
        station(QString(), NAN, T0 + 1100); // no link yet
        QVERIFY(std::isnan(monitor->roams().first().toSignalDbm));
        station(B, -52, T0 + 1500);
        QCOMPARE(monitor->roams().first().toSignalDbm, -52.0);
        station(B, -40, T0 + 2000); // only the first sample counts
        QCOMPARE(monitor->roams().first().toSignalDbm, -52.0);
    }

    void rejectedAssociation()
    {
        sendEvent(MlmeEvent::Authenticate, B, T0 + 1000, 0, 0);
        sendEvent(MlmeEvent::Connect, B, T0 + 1100, 17);
        QCOMPARE(monitor->roams().size(), 1);
        QVERIFY(!monitor->roams().first().success);
        QCOMPARE(monitor->roams().first().statusCode, 17);
    }

    void offloadedRoamDetectedByPolling()
    {
        station(B, -55, T0 + 500);
        QCOMPARE(monitor->roams().size(), 1);
        const RoamRecord r = monitor->roams().first();
        QCOMPARE(r.fromBssid, A);
        QCOMPARE(r.toBssid, B);
        QCOMPARE(r.durationMs, -1);
        QVERIFY(!r.note.isEmpty());
    }

    void attemptTimesOut()
    {
        sendEvent(MlmeEvent::Authenticate, B, T0 + 1000, 0, 0);
        station(QString(), NAN, T0 + 17000);
        QCOMPARE(monitor->roams().size(), 1);
        QVERIFY(!monitor->roams().first().success);
    }

    void otherInterfacesAreIgnored()
    {
        sendEvent(MlmeEvent::Authenticate, B, T0 + 1000, 0, 2, 99);
        sendEvent(MlmeEvent::Connect, B, T0 + 1010, 0, -1, 99);
        QVERIFY(monitor->roams().isEmpty());
        QVERIFY(monitor->events().isEmpty());
    }

    void stickyClient()
    {
        monitor->setLatestScan({makeBss(A, QStringLiteral("Lab"), -80), makeBss(B, QStringLiteral("Lab"), -50)}, T0);
        for (qint64 t = 0; t <= 12000; t += 500) {
            station(A, -80, T0 + t);
        }
        QCOMPARE(monitor->stickyWarnings().size(), 1);
        QCOMPARE(monitor->stickyWarnings().first().betterBssid, B);

        // Not repeated within a minute.
        for (qint64 t = 12500; t <= 30000; t += 500) {
            station(A, -80, T0 + t);
        }
        QCOMPARE(monitor->stickyWarnings().size(), 1);
    }

    void noStickyWithoutBetterAp()
    {
        monitor->setLatestScan({makeBss(A, QStringLiteral("Lab"), -80), makeBss(B, QStringLiteral("Lab"), -78)}, T0);
        for (qint64 t = 0; t <= 12000; t += 500) {
            station(A, -80, T0 + t);
        }
        QVERIFY(monitor->stickyWarnings().isEmpty());
    }

    void clearResetsLogs()
    {
        sendEvent(MlmeEvent::Authenticate, B, T0 + 1000, 0, 2);
        sendEvent(MlmeEvent::Connect, B, T0 + 1020, 0);
        monitor->clear();
        QVERIFY(monitor->roams().isEmpty());
        QVERIFY(monitor->events().isEmpty());
        QVERIFY(monitor->samples().isEmpty());
    }
};

QTEST_GUILESS_MAIN(RoamingTest)
#include "roamingtest.moc"
