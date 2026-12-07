// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "wifitypes.h"

#include <QObject>
#include <QTimer>

class Nl80211Monitor;

// Tells whether a scan that just ended was started after the last request.
// NetworkManager and wpa_supplicant also scan on their own; when such a scan
// is already running at the moment of a request, the kernel refuses a second
// one and the results that follow were partly collected before the request.
// For a measurement that means they may describe the previous spot.
class ScanTracker
{
public:
    // Results of a scan that started before the request are refused this many
    // times; after that they are taken, so a busy interface cannot stall a scan.
    static constexpr int MaxRetries = 2;

    void requested();
    void started();
    // Our request was refused because a scan is already running: that scan
    // started before the request, whether or not its start was seen.
    void busy();
    // True when the ended scan started before the request and a new scan
    // should be requested. Counts the retry.
    bool shouldRetry();
    // A scan started since the last request.
    bool startedSinceRequest() const;

private:
    bool m_seenStart = false;
    bool m_startedSinceRequest = false;
    int m_retries = 0;
};

// Requests scans (through NetworkManager, falling back to nl80211) and
// collects the results from the kernel BSS cache.
class Scanner : public QObject
{
    Q_OBJECT
public:
    explicit Scanner(Nl80211Monitor *monitor, QObject *parent = nullptr);

    void setInterface(const WifiInterface &iface);
    WifiInterface interface() const;

    bool isScanning() const;
    // How long a scan may take, counted from its start (default 10 s).
    void setTimeout(int ms);

    // Starts an active scan; scanFinished() is emitted when results are in.
    void requestScan();
    // Reads the kernel cache immediately without triggering a scan.
    QList<BssInfo> cachedResults(QString *error = nullptr) const;

Q_SIGNALS:
    void scanStarted();
    void scanFinished(const QList<BssInfo> &results, bool fresh);
    void scanFailed(const QString &message);
    // A running scan was dropped because the interface changed.
    void scanCancelled();

protected:
    // Asks the hardware for a scan; the end is reported by the monitor.
    // Virtual so that tests can stand in for the hardware.
    virtual void startScan();
    // The current kernel scan results of the interface.
    virtual QList<BssInfo> readResults(QString *error) const;

private:
    void scanEnded(bool fresh);
    void finish(bool fresh);

    Nl80211Monitor *m_monitor;
    WifiInterface m_iface;
    QTimer m_timeout;
    int m_timeoutMs;
    QTimer m_busyRetry;
    ScanTracker m_tracker;
    bool m_scanning = false;
};
