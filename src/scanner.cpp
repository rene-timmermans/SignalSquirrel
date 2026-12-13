// SPDX-License-Identifier: GPL-3.0-or-later
#include "scanner.h"
#include "nl80211.h"

#include <KLocalizedString>

#ifndef Q_OS_WIN
#include <NetworkManagerQt/Manager>
#include <NetworkManagerQt/WirelessDevice>

#include <QDBusPendingCallWatcher>
#endif

using namespace Qt::StringLiterals;

namespace
{
constexpr int ScanTimeoutMs = 10000;
}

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

void ScanTracker::busy()
{
    m_seenStart = true;
}

bool ScanTracker::startedSinceRequest() const
{
    return m_startedSinceRequest;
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
    , m_timeoutMs(ScanTimeoutMs)
{
    m_timeout.setSingleShot(true);
    m_timeout.setInterval(m_timeoutMs);
    // A refused direct scan is tried again while no scan of ours has started:
    // the kernel may still be finishing the previous one.
    m_busyRetry.setSingleShot(true);
    m_busyRetry.setInterval(250);
    connect(&m_busyRetry, &QTimer::timeout, this, [this] {
        if (m_scanning && !m_tracker.startedSinceRequest()) {
            startScan();
        }
    });
    connect(&m_timeout, &QTimer::timeout, this, [this] {
        finish(false);
    });
    connect(m_monitor, &Nl80211Monitor::scanTriggered, this, [this](int ifindex) {
        if (ifindex != m_iface.ifindex) {
            return;
        }
        const bool first = !m_tracker.startedSinceRequest();
        m_tracker.started();
        if (m_scanning && first) {
            // The time-out is for the scan itself, not for waiting on a scan
            // that was already running.
            m_timeout.start(m_timeoutMs);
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
        m_busyRetry.stop();
        Q_EMIT scanCancelled();
    }
}

WifiInterface Scanner::interface() const
{
    return m_iface;
}

void Scanner::setTimeout(int ms)
{
    m_timeoutMs = ms;
    m_timeout.setInterval(ms);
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
    return readResults(error);
}

QList<BssInfo> Scanner::readResults(QString *error) const
{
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
    // A start notification still queued belongs to a scan that began before
    // this request: handle it first.
    m_monitor->drain();
    m_scanning = true;
    m_tracker.requested();
    m_timeout.start();
    Q_EMIT scanStarted();
    startScan();
}

void Scanner::startScan()
{
#ifdef Q_OS_WIN
    // The WLAN service queues the request; the end comes as a notification.
    QString error;
    if (Nl80211::triggerScan(m_iface.ifindex, &error)) {
        return;
    }
    m_scanning = false;
    m_timeout.stop();
    m_busyRetry.stop();
    Q_EMIT scanFailed(i18n("Cannot start a scan on %1: %2", interfaceLabel(m_iface.name), error));
#else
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
    bool busy = false;
    if (Nl80211::triggerScan(m_iface.ifindex, &error, &busy)) {
        return;
    }
    if (busy) {
        // Someone else is scanning: ask again when that scan ends, or shortly.
        m_tracker.busy();
        m_busyRetry.start();
        return;
    }
    m_scanning = false;
    m_timeout.stop();
    m_busyRetry.stop();
    Q_EMIT scanFailed(
        i18n("Cannot start a scan on %1: %2. The interface is not managed by NetworkManager and a direct scan "
             "requires CAP_NET_ADMIN.",
             m_iface.name,
             error));
#endif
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
    m_busyRetry.stop();
    QString error;
    const auto results = readResults(&error);
    if (!error.isEmpty() && results.isEmpty()) {
        Q_EMIT scanFailed(error);
        return;
    }
    Q_EMIT scanFinished(results, fresh);
}
