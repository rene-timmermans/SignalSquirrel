// SPDX-License-Identifier: GPL-3.0-or-later
#include "roamingmonitor.h"
#include "nl80211.h"

#include <KLocalizedString>

#include <QDateTime>

using namespace Qt::StringLiterals;

namespace
{
constexpr int PollIntervalMs = 500;
constexpr int MaxSamples = 4 * 3600 * (1000 / PollIntervalMs); // four hours
constexpr int MaxEvents = 20000; // far more than four hours of normal roaming
// When the scan dump did not hold the associated BSS yet, try again this often.
constexpr qint64 SsidRetryMs = 5000;
constexpr int StickyDurationMs = 10000;
constexpr int StickyRepeatMs = 60000;
constexpr int ScanValidityMs = 60000;
constexpr int AttemptTimeoutMs = 15000;
// Maximum gap between a local "leaving" deauth and the next authentication or
// association for the pair to count as one normal roam.
constexpr int LocalLeaveWindowMs = 1000;
// Reason codes of a local deauth that may be the start of a roam: mac80211 uses
// 1 (unspecified) for "disconnect from AP ... for new auth/assoc", supplicants and
// other drivers use 3 (leaving). Connection loss uses 4 (inactivity) and stays a hard roam.
bool isLeavingReason(int reason)
{
    return reason == 1 || reason == 3;
}
} // namespace

QString RoamRecord::methodLabel() const
{
    if (!success) {
        return i18nc("@item roam method", "Failed");
    }
    if (authAlgorithm >= 0) {
        return authAlgorithmName(authAlgorithm);
    }
    return i18nc("@item roam method", "Unknown (FT over DS or offloaded)");
}

RoamingMonitor::RoamingMonitor(QObject *parent)
    : QObject(parent)
{
    m_pollTimer.setInterval(PollIntervalMs);
    connect(&m_pollTimer, &QTimer::timeout, this, &RoamingMonitor::poll);
}

void RoamingMonitor::setInterface(const WifiInterface &iface)
{
    m_iface = iface;
    m_currentBssid.clear();
    m_ssidBssid.clear();
    m_ssidFreqMhz = 0;
    m_ssidLookupMs = 0;
    resetAttempt();
    m_lastGoodSignal = NAN;
    m_weakSinceMs = 0;
    m_pendingSignalIndex = -1;
    m_pendingSignalBssid.clear();
    if (m_iface.ifindex > 0 && m_pollingEnabled) {
        m_pollTimer.start();
        poll();
    } else {
        m_pollTimer.stop();
    }
}

void RoamingMonitor::setLatestScan(const QList<BssInfo> &scan, qint64 nowMs)
{
    m_latestScan = scan;
    m_latestScanMs = nowMs ? nowMs : monotonicMs();
}

void RoamingMonitor::setPollingEnabled(bool enabled)
{
    m_pollingEnabled = enabled;
    if (!enabled) {
        m_pollTimer.stop();
    } else if (m_iface.ifindex > 0 && !m_pollTimer.isActive()) {
        m_pollTimer.start();
    }
}

const QList<SignalSample> &RoamingMonitor::samples() const
{
    return m_samples;
}

const QList<RoamRecord> &RoamingMonitor::roams() const
{
    return m_roams;
}

const QList<MlmeEvent> &RoamingMonitor::events() const
{
    return m_events;
}

const QList<StickyWarning> &RoamingMonitor::stickyWarnings() const
{
    return m_sticky;
}

StationInfo RoamingMonitor::currentStation() const
{
    return m_station;
}

QString RoamingMonitor::currentSsid() const
{
    return m_iface.ssid;
}

void RoamingMonitor::setStickyThreshold(double dbm)
{
    m_stickyThreshold = dbm;
}

void RoamingMonitor::setStickyMargin(double db)
{
    m_stickyMargin = db;
}

void RoamingMonitor::clear()
{
    m_samples.clear();
    m_roams.clear();
    m_events.clear();
    m_sticky.clear();
    m_pendingSignalIndex = -1;
    m_pendingSignalBssid.clear();
    Q_EMIT cleared();
}

StationInfo RoamingMonitor::readStation() const
{
    return Nl80211::station(m_iface.ifindex);
}

QList<WifiInterface> RoamingMonitor::readInterfaces() const
{
    return Nl80211::interfaces(nullptr, false);
}

QString RoamingMonitor::lookupSsid(int *freqMhz) const
{
    return Nl80211::associatedSsid(m_iface.ifindex, freqMhz);
}

qint64 RoamingMonitor::clockMs() const
{
    return monotonicMs();
}

void RoamingMonitor::poll()
{
    // Refresh SSID and frequency from the interface (keeps the status bar accurate).
    const StationInfo station = readStation();
    const auto ifaces = readInterfaces();
    for (const auto &i : ifaces) {
        if (i.ifindex != m_iface.ifindex) {
            continue;
        }
        const bool connected = station.valid && !station.bssid.isEmpty();
        if (!i.ssid.isEmpty()) {
            m_iface.ssid = i.ssid;
        } else if (!connected) {
            m_iface.ssid.clear();
            m_ssidBssid.clear();
        } else if (station.bssid != m_ssidBssid || (m_iface.ssid.isEmpty() && clockMs() - m_ssidLookupMs >= SsidRetryMs)) {
            // The driver does not report the SSID (SSQ-006): look it up once per
            // BSS, and again every few seconds while the lookup found nothing.
            m_ssidFreqMhz = 0;
            m_iface.ssid = lookupSsid(&m_ssidFreqMhz);
            m_ssidBssid = station.bssid;
            m_ssidLookupMs = clockMs();
        }
        m_iface.freqMhz = i.freqMhz != 0 ? i.freqMhz : (connected && station.bssid == m_ssidBssid ? m_ssidFreqMhz : 0);
    }
    processStation(station, QDateTime::currentMSecsSinceEpoch(), clockMs());
}

void RoamingMonitor::processStation(const StationInfo &station, qint64 wall, qint64 mono)
{
    const qint64 now = mono >= 0 ? mono : wall;
    m_station = station;

    if (m_pendingSignalIndex >= 0 && m_station.valid && m_station.bssid == m_pendingSignalBssid) {
        if (m_pendingSignalIndex < m_roams.size()) {
            m_roams[m_pendingSignalIndex].toSignalDbm = m_station.signalDbm;
            Q_EMIT roamUpdated(m_pendingSignalIndex);
        }
        m_pendingSignalIndex = -1;
    }

    if (m_station.valid) {
        if (m_currentBssid.isEmpty()) {
            m_currentBssid = m_station.bssid;
        } else if (m_station.bssid != m_currentBssid && m_attemptStartMs == 0) {
            // A roam that produced no MLME events (fully offloaded to firmware).
            m_attemptStartMs = now;
            m_attemptStartWallMs = wall;
            m_attemptFrom = m_currentBssid;
            m_attemptFromSignal = m_lastGoodSignal;
            m_attemptAuthAlg = -1;
            if (completeRoam(m_station.bssid, now, wall, 0)) {
                m_roams.last().durationMs = -1;
                m_roams.last().note = i18n("Detected by polling; no MLME events were reported by the driver.");
                Q_EMIT roamUpdated(int(m_roams.size()) - 1);
            }
        }
        m_lastGoodSignal = m_station.signalDbm;
    }

    SignalSample sample;
    sample.timestampMs = wall;
    sample.signalDbm = m_station.valid ? m_station.signalDbm : NAN;
    sample.bssid = m_station.valid ? m_station.bssid : QString();
    m_samples << sample;
    if (m_samples.size() > MaxSamples) {
        m_samples.remove(0, m_samples.size() - MaxSamples);
    }

    if (m_attemptStartMs != 0 && now - m_attemptStartMs > AttemptTimeoutMs && !m_attemptProgress) {
        // Only a disconnect, no attempt to connect again: Wi-Fi switched off,
        // suspend or out of range. That is no roam.
        const bool reconnected = m_station.valid && !m_station.bssid.isEmpty();
        if (reconnected && m_station.bssid != m_attemptFrom) {
            // Connected elsewhere without MLME events (offloaded): a roam after all.
            if (completeRoam(m_station.bssid, now, wall, 0)) {
                m_roams.last().durationMs = -1;
                m_roams.last().note = i18n("Detected by polling; no MLME events were reported by the driver.");
                Q_EMIT roamUpdated(int(m_roams.size()) - 1);
            }
        } else {
            m_currentBssid = reconnected ? m_station.bssid : QString();
            resetAttempt();
        }
    } else if (m_attemptStartMs != 0 && now - m_attemptStartMs > AttemptTimeoutMs) {
        // Attempt never finished: report as failed.
        RoamRecord r;
        r.timestampMs = m_attemptStartWallMs;
        r.monotonicMs = m_attemptStartMs;
        r.fromBssid = m_attemptFrom;
        r.toBssid = m_attemptTarget;
        r.fromSignalDbm = m_attemptFromSignal;
        r.authAlgorithm = m_attemptAuthAlg;
        r.success = false;
        r.hardRoam = m_attemptAfterDisconnect || m_attemptLocalLeave; // nothing followed the local leave
        r.reasonCode = m_attemptReason;
        if (m_attemptStatus > 0) {
            r.statusCode = m_attemptStatus;
        }
        r.note = i18n("No successful (re)association within %1 seconds.", AttemptTimeoutMs / 1000);
        m_roams << r;
        resetAttempt();
        if (!m_station.valid) {
            m_currentBssid.clear(); // the next connection is a new one, not a roam
        }
        Q_EMIT roamRecorded(int(m_roams.size()) - 1);
    }

    checkSticky(now, wall);
    Q_EMIT stationUpdated(m_station);
    Q_EMIT sampleAdded(sample);
}

void RoamingMonitor::handleMlmeEvent(const MlmeEvent &event)
{
    if (event.ifindex != m_iface.ifindex) {
        return;
    }
    m_events << event;
    if (m_events.size() > MaxEvents) {
        m_events.remove(0, m_events.size() - MaxEvents);
    }
    Q_EMIT eventAdded(event);

    // Durations and windows on the monotonic clock; the wall clock only for display (SSQ-002).
    const qint64 now = event.monotonicMs > 0 ? event.monotonicMs : event.timestampMs;
    const qint64 wall = event.timestampMs;
    auto beginAttempt = [&](bool afterDisconnect) {
        if (m_attemptStartMs != 0) {
            return;
        }
        m_attemptStartMs = now;
        m_attemptStartWallMs = wall;
        m_attemptFrom = m_currentBssid;
        m_attemptFromSignal = m_lastGoodSignal;
        m_attemptAuthAlg = -1;
        m_attemptTarget.clear();
        m_attemptAfterDisconnect = afterDisconnect;
        m_attemptLocalLeave = false;
        m_attemptLeaveMs = 0;
        m_attemptReason = event.reasonCode;
        m_attemptProgress = false;
        m_attemptStatus = -1;
    };

    switch (event.type) {
    case MlmeEvent::Authenticate:
        // Within an attempt also to the current AP: after a deauth by the AP the
        // client authenticates to the same AP again.
        if (m_attemptStartMs != 0 || event.bssid != m_currentBssid || m_currentBssid.isEmpty()) {
            noteAttemptProgress(now);
            beginAttempt(false);
            m_attemptTarget = event.bssid;
            m_attemptProgress = true;
            if (event.authAlgorithm >= 0) {
                m_attemptAuthAlg = event.authAlgorithm;
            }
            if (event.statusCode > 0 && m_attemptStatus < 0) {
                m_attemptStatus = event.statusCode;
            }
        }
        break;
    case MlmeEvent::Associate:
        noteAttemptProgress(now);
        if (m_attemptStartMs == 0 && event.bssid != m_currentBssid) {
            beginAttempt(false);
        }
        if (m_attemptStartMs != 0) {
            m_attemptTarget = event.bssid;
            m_attemptProgress = true;
        }
        break;
    case MlmeEvent::Deauthenticate:
    case MlmeEvent::Disassociate:
    case MlmeEvent::Disconnect: {
        // A late frame from an AP the client already left, or a disconnect while
        // not connected, is not about the current connection.
        const bool known =
            event.bssid.isEmpty() || event.bssid == m_currentBssid || event.bssid == m_attemptTarget || (m_attemptStartMs != 0 && event.bssid == m_attemptFrom);
        if (!known || (m_currentBssid.isEmpty() && m_attemptStartMs == 0)) {
            break;
        }
        const bool localLeave = !event.byAp && isLeavingReason(event.reasonCode);
        if (m_attemptStartMs == 0) {
            // A local leave is only a hard roam if nothing follows quickly (noteAttemptProgress).
            beginAttempt(!localLeave);
            m_attemptLocalLeave = localLeave;
            m_attemptLeaveMs = now;
        } else if (!localLeave) {
            // Kicked by the AP or lost the link while roaming.
            m_attemptAfterDisconnect = true;
            m_attemptLocalLeave = false;
        }
        m_attemptReason = event.reasonCode;
        break;
    }
    case MlmeEvent::Connect:
        noteAttemptProgress(now);
        if (event.statusCode == 0) {
            if (m_attemptStartMs == 0 && (m_currentBssid.isEmpty() || event.bssid == m_currentBssid)) {
                // The initial connection, or a late event for a roam that
                // polling has already recorded.
                m_currentBssid = event.bssid;
            } else {
                if (m_attemptStartMs == 0) {
                    beginAttempt(false);
                }
                completeRoam(event.bssid, now, wall, 0);
            }
        } else if (m_attemptStartMs != 0) {
            RoamRecord r;
            r.timestampMs = m_attemptStartWallMs;
            r.monotonicMs = m_attemptStartMs;
            r.fromBssid = m_attemptFrom;
            r.toBssid = event.bssid;
            r.fromSignalDbm = m_attemptFromSignal;
            r.authAlgorithm = m_attemptAuthAlg;
            r.durationMs = now - m_attemptStartMs;
            r.success = false;
            r.hardRoam = m_attemptAfterDisconnect;
            r.statusCode = event.statusCode;
            r.note = event.timedOut ? i18n("Timed out") : i18n("Association rejected with status %1", event.statusCode);
            r.reasonCode = m_attemptReason;
            m_roams << r;
            resetAttempt();
            Q_EMIT roamRecorded(int(m_roams.size()) - 1);
        }
        break;
    case MlmeEvent::Roam:
        noteAttemptProgress(now);
        if (m_attemptStartMs == 0 && event.bssid == m_currentBssid) {
            break; // polling saw this roam first and recorded it
        }
        if (m_attemptStartMs == 0) {
            beginAttempt(false);
        }
        completeRoam(event.bssid, now, wall, 0);
        break;
    case MlmeEvent::PortAuthorized:
        if (!m_roams.isEmpty()) {
            auto &last = m_roams.last();
            if (last.success && last.authorizedMs < 0 && now - last.monotonicMs < AttemptTimeoutMs) {
                last.authorizedMs = now - last.monotonicMs;
                Q_EMIT roamUpdated(int(m_roams.size()) - 1);
            }
        }
        break;
    case MlmeEvent::ChannelSwitch:
        break;
    }
}

bool RoamingMonitor::completeRoam(const QString &toBssid, qint64 now, qint64 wall, int statusCode)
{
    if (m_attemptFrom.isEmpty()) {
        // Nothing to roam from: the first connection after start or after a
        // disconnect. Not a roam.
        m_currentBssid = toBssid;
        resetAttempt();
        m_weakSinceMs = 0;
        return false;
    }
    RoamRecord r;
    r.timestampMs = m_attemptStartMs ? m_attemptStartWallMs : wall;
    r.monotonicMs = m_attemptStartMs ? m_attemptStartMs : now;
    r.fromBssid = m_attemptFrom;
    r.toBssid = toBssid;
    r.fromSignalDbm = m_attemptFromSignal;
    r.authAlgorithm = m_attemptAuthAlg;
    r.durationMs = m_attemptStartMs ? now - m_attemptStartMs : -1;
    r.success = statusCode == 0;
    r.statusCode = statusCode;
    r.hardRoam = m_attemptAfterDisconnect;
    r.reasonCode = m_attemptReason;
    if (r.fromBssid == r.toBssid) {
        r.note = i18n("Reconnected to the same access point.");
    }
    m_currentBssid = toBssid;
    resetAttempt();
    m_weakSinceMs = 0;

    m_roams << r;
    const int index = int(m_roams.size()) - 1;
    // The signal on the new AP comes from the next link sample of that AP (SSQ-005:
    // no timer per roam, which piled up when no event loop ran).
    m_pendingSignalIndex = index;
    m_pendingSignalBssid = toBssid;
    Q_EMIT roamRecorded(index);
    return true;
}

void RoamingMonitor::resetAttempt()
{
    m_attemptStartMs = 0;
    m_attemptStartWallMs = 0;
    m_attemptTarget.clear();
    m_attemptAuthAlg = -1;
    m_attemptAfterDisconnect = false;
    m_attemptLocalLeave = false;
    m_attemptLeaveMs = 0;
    m_attemptReason = -1;
    m_attemptFrom.clear();
    m_attemptFromSignal = NAN;
    m_attemptProgress = false;
    m_attemptStatus = -1;
}

void RoamingMonitor::noteAttemptProgress(qint64 now)
{
    // The first step after a local leave decides: quick means a normal roam,
    // a longer gap means the client was really without a connection.
    if (m_attemptStartMs != 0 && m_attemptLocalLeave) {
        if (now - m_attemptLeaveMs > LocalLeaveWindowMs) {
            m_attemptAfterDisconnect = true;
        }
        m_attemptLocalLeave = false;
    }
}

void RoamingMonitor::checkSticky(qint64 now, qint64 wall)
{
    if (!m_station.valid || std::isnan(m_station.signalDbm) || m_station.signalDbm > m_stickyThreshold) {
        m_weakSinceMs = 0;
        return;
    }
    if (m_weakSinceMs == 0) {
        m_weakSinceMs = now;
        return;
    }
    if (now - m_weakSinceMs < StickyDurationMs || now - m_lastStickyMs < StickyRepeatMs || now - m_latestScanMs > ScanValidityMs) {
        return;
    }
    const BssInfo *best = nullptr;
    for (const auto &bss : std::as_const(m_latestScan)) {
        if (bss.ssid != m_iface.ssid || bss.bssid == m_station.bssid || std::isnan(bss.signalDbm)) {
            continue;
        }
        if (!best || bss.signalDbm > best->signalDbm) {
            best = &bss;
        }
    }
    if (best && best->signalDbm >= m_station.signalDbm + m_stickyMargin) {
        StickyWarning w;
        w.timestampMs = wall;
        w.currentBssid = m_station.bssid;
        w.currentSignalDbm = m_station.signalDbm;
        w.betterBssid = best->bssid;
        w.betterSignalDbm = best->signalDbm;
        m_sticky << w;
        m_lastStickyMs = now;
        Q_EMIT stickyClientDetected(w);
    }
}
