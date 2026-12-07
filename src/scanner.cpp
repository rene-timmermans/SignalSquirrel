// SPDX-License-Identifier: GPL-3.0-or-later
#include "scanner.h"
#include "nl80211.h"

#include <KLocalizedString>

#include <NetworkManagerQt/Manager>
#include <NetworkManagerQt/WirelessDevice>

#include <QDBusPendingCallWatcher>

using namespace Qt::StringLiterals;

void ScanTracker::requested()
{
    m_startedSinceRequest = false;
    m_retries = 0;
}

void ScanTracker::started()
{
    m_seenStart = true;
    m_startedSinceRequest = true;
}

bool ScanTracker::shouldRetry()
{
    // Without any start notification (monitor not running, or the scan began
    // before we listened) there is nothing to judge: take the results.
    if (!m_seenStart || m_startedSinceRequest || m_retries >= MaxRetries) {
        return false;
    }
    ++m_retries;
    return true;
}

Scanner::Scanner(Nl80211Monitor *monitor, QObject *parent)
    : QObject(parent)
    , m_monitor(monitor)
{
    m_timeout.setSingleShot(true);
    m_timeout.setInterval(10000);
    connect(&m_timeout, &QTimer::timeout, this, [this] {
        finish(false);
    });
    connect(m_monitor, &Nl80211Monitor::scanTriggered, this, [this](int ifindex) {
        if (ifindex == m_iface.ifindex) {
            m_tracker.started();
        }
    });
    connect(m_monitor, &Nl80211Monitor::scanResultsReady, this, [this](int ifindex) {
        if (m_scanning && ifindex == m_iface.ifindex) {
            scanEnded(true);
        }
    });
    connect(m_monitor, &Nl80211Monitor::scanAborted, this, [this](int ifindex) {
        if (m_scanning && ifindex == m_iface.ifindex) {
            scanEnded(false);
        }
    });
}

void Scanner::setInterface(const WifiInterface &iface)
{
    const bool changed = iface.ifindex != m_iface.ifindex;
    m_iface = iface;
    if (changed) {
        m_tracker = {};
    }
    if (changed && m_scanning) {
        // The running scan belongs to the old interface; its results must not
        // be taken for the new one, and requestScan() must not wait for it.
        m_scanning = false;
        m_timeout.stop();
        Q_EMIT scanCancelled();
    }
}

WifiInterface Scanner::interface() const
{
    return m_iface;
}

bool Scanner::isScanning() const
{
    return m_scanning;
}

QList<BssInfo> Scanner::cachedResults(QString *error) const
{
    if (m_iface.ifindex <= 0) {
        if (error) {
            *error = i18n("No wireless interface selected.");
        }
        return {};
    }
    return Nl80211::scanDump(m_iface.ifindex, error);
}

void Scanner::requestScan()
{
    if (m_scanning) {
        return;
    }
    if (m_iface.ifindex <= 0) {
        Q_EMIT scanFailed(i18n("No wireless interface selected."));
        return;
    }
    m_scanning = true;
    m_tracker.requested();
    m_timeout.start();
    Q_EMIT scanStarted();
    startScan();
}

void Scanner::startScan()
{
    NetworkManager::WirelessDevice::Ptr device;
    const auto devices = NetworkManager::networkInterfaces();
    for (const auto &d : devices) {
        if (d->interfaceName() == m_iface.name) {
            device = d.objectCast<NetworkManager::WirelessDevice>();
            break;
        }
    }
    if (device) {
        auto *watcher = new QDBusPendingCallWatcher(device->requestScan(), this);
        connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
            w->deleteLater();
            if (w->isError() && m_scanning) {
                // NetworkManager rate-limits user scans or refuses while busy.
                // The kernel may still deliver results from a scan in progress,
                // so keep waiting briefly instead of failing outright.
                m_timeout.start(3000);
            }
        });
        return;
    }

    QString error;
    if (!Nl80211::triggerScan(m_iface.ifindex, &error)) {
        m_scanning = false;
        m_timeout.stop();
        Q_EMIT scanFailed(
            i18n("Cannot start a scan on %1: %2. The interface is not managed by NetworkManager and a direct scan "
                 "requires CAP_NET_ADMIN.",
                 m_iface.name,
                 error));
    }
}

void Scanner::scanEnded(bool fresh)
{
    if (m_tracker.shouldRetry()) {
        // A scan of NetworkManager or wpa_supplicant ended that was already
        // running when we asked; ours was refused or queued. Ask again within
        // the same time-out.
        startScan();
        return;
    }
    finish(fresh);
}

void Scanner::finish(bool fresh)
{
    if (!m_scanning) {
        return;
    }
    m_scanning = false;
    m_timeout.stop();
    QString error;
    const auto results = Nl80211::scanDump(m_iface.ifindex, &error);
    if (!error.isEmpty() && results.isEmpty()) {
        Q_EMIT scanFailed(error);
        return;
    }
    Q_EMIT scanFinished(results, fresh);
}
