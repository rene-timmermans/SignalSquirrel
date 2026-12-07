// SPDX-License-Identifier: GPL-3.0-or-later
#include "scanner.h"

#include <QTest>

// The scan that ends must have started after the request; otherwise a
// measurement would take results that were partly collected at the
// previous spot.
class ScannerTest : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void ownScanIsTaken()
    {
        ScanTracker t;
        t.started(); // an earlier, unrelated scan: start notifications work
        t.requested();
        t.started();
        QVERIFY(!t.shouldRetry());
    }

    void scanRunningAtRequestIsRefused()
    {
        ScanTracker t;
        t.started(); // NetworkManager starts a background scan
        t.requested(); // the user clicks while it runs
        QVERIFY(t.shouldRetry()); // its results end the wait: ask again
        t.started(); // our scan starts
        QVERIFY(!t.shouldRetry());
    }

    void retriesAreBounded()
    {
        ScanTracker t;
        t.started();
        t.requested();
        for (int i = 0; i < ScanTracker::MaxRetries; ++i) {
            QVERIFY(t.shouldRetry());
        }
        QVERIFY(!t.shouldRetry());
    }

    void newRequestResetsRetries()
    {
        ScanTracker t;
        t.started();
        t.requested();
        for (int i = 0; i < ScanTracker::MaxRetries; ++i) {
            QVERIFY(t.shouldRetry());
        }
        QVERIFY(!t.shouldRetry());
        t.started();
        t.requested();
        QVERIFY(t.shouldRetry());
    }

    void busyInterfaceWaitsForItsOwnScan()
    {
        // A direct scan was refused with EBUSY; the running scan's start was
        // never seen (it began before the application listened).
        ScanTracker t;
        t.requested();
        t.busy();
        QVERIFY(t.shouldRetry());
        t.started();
        QVERIFY(!t.shouldRetry());
    }

    void withoutStartNotificationsResultsAreTaken()
    {
        // No start seen at all (monitor not running, or the scan began before
        // the application listened): there is nothing to judge.
        ScanTracker t;
        t.requested();
        QVERIFY(!t.shouldRetry());
    }
};

QTEST_GUILESS_MAIN(ScannerTest)
#include "scannertest.moc"
