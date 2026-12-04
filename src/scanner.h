// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "wifitypes.h"

#include <QObject>
#include <QTimer>

class Nl80211Monitor;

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

private:
    void finish(bool fresh);

    Nl80211Monitor *m_monitor;
    WifiInterface m_iface;
    QTimer m_timeout;
    bool m_scanning = false;
};
