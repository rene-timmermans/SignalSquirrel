// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "wifitypes.h"

#include <QHash>
#include <QObject>
#include <QTimer>

struct SignalSample {
    qint64 timestampMs = 0;
    double signalDbm = NAN;
    QString bssid;
};

struct RoamRecord {
    qint64 timestampMs = 0; // wall clock at the start of the roam, for display
    qint64 monotonicMs = 0; // steady clock at the start, for ordering and windows
    QString fromBssid;
    QString toBssid;
    double fromSignalDbm = NAN;
    double toSignalDbm = NAN;
    int authAlgorithm = -1; // -1: no authentication frame seen
    qint64 durationMs = -1; // first roam related event until reassociation
    qint64 authorizedMs = -1; // until the port was authorized (if reported)
    bool success = true;
    bool hardRoam = false; // connection was lost before the new association
    int statusCode = -1;
    int reasonCode = -1;
    QString note;

    QString methodLabel() const;
};

struct StickyWarning {
    qint64 timestampMs = 0;
    QString currentBssid;
    double currentSignalDbm = NAN;
    QString betterBssid;
    double betterSignalDbm = NAN;
};

// Tracks link quality and reconstructs roams from nl80211 MLME events.
class RoamingMonitor : public QObject
{
    Q_OBJECT
public:
    // Events kept, here and in the list on the Roaming page: far more than
    // four hours of normal roaming.
    static constexpr int MaxEvents = 20000;

    explicit RoamingMonitor(QObject *parent = nullptr);

    void setInterface(const WifiInterface &iface);
    // nowMs is on the monotonic clock (monotonicMs()); 0 means now.
    void setLatestScan(const QList<BssInfo> &scan, qint64 nowMs = 0);

    // Disables reading the kernel; tests and fuzzers feed processStation() instead.
    void setPollingEnabled(bool enabled);
    // One link sample, normally produced by the poll timer. wallMs is shown to the
    // user; durations use monoMs (defaults to wallMs, as tests use one clock).
    void processStation(const StationInfo &station, qint64 wallMs, qint64 monoMs = -1);

    const QList<SignalSample> &samples() const;
    const QList<RoamRecord> &roams() const;
    const QList<MlmeEvent> &events() const;
    const QList<StickyWarning> &stickyWarnings() const;
    StationInfo currentStation() const;
    QString currentSsid() const;

    void clear();

    // Thresholds for the sticky client detection
    void setStickyThreshold(double dbm);
    void setStickyMargin(double db);

public Q_SLOTS:
    void handleMlmeEvent(const MlmeEvent &event);

Q_SIGNALS:
    void stationUpdated(const StationInfo &station);
    void sampleAdded(const SignalSample &sample);
    void eventAdded(const MlmeEvent &event);
    void roamRecorded(int index);
    void roamUpdated(int index);
    void stickyClientDetected(const StickyWarning &warning);
    void cleared();

protected:
    // One poll of the kernel: station, interfaces and, when the driver does not
    // report the SSID, a lookup. The readers are replaced in tests.
    void poll();
    virtual StationInfo readStation() const;
    virtual QList<WifiInterface> readInterfaces() const;
    virtual QString lookupSsid(int *freqMhz) const;
    virtual qint64 clockMs() const;

private:
    // Records the roam, or only takes the new BSSID when there was nothing to
    // roam from (the first connection). Returns whether a record was added.
    bool completeRoam(const QString &toBssid, qint64 now, qint64 wall, int statusCode);
    void resetAttempt();
    void checkSticky(qint64 now, qint64 wall);
    void noteAttemptProgress(qint64 now);

    WifiInterface m_iface;
    QTimer m_pollTimer;
    bool m_pollingEnabled = true;
    StationInfo m_station;
    QString m_currentBssid;
    // BSSID the SSID in m_iface was last looked up for, so the scan dump that
    // some drivers need for it runs once per connection, not every poll.
    QString m_ssidBssid;
    int m_ssidFreqMhz = 0;
    qint64 m_ssidLookupMs = 0; // monotonic time of the last lookup
    double m_lastGoodSignal = NAN;

    QList<SignalSample> m_samples;
    QList<RoamRecord> m_roams;
    QList<MlmeEvent> m_events;
    QList<StickyWarning> m_sticky;
    QList<BssInfo> m_latestScan;
    qint64 m_latestScanMs = 0;

    // In-flight roam attempt. All *Ms times below are monotonic, except where noted.
    qint64 m_attemptStartMs = 0;
    qint64 m_attemptStartWallMs = 0;
    QString m_attemptTarget;
    int m_attemptAuthAlg = -1;
    bool m_attemptAfterDisconnect = false;
    // mac80211 deauthenticates locally ("disconnect from AP for new auth") before every
    // roam. Such a leave is part of the roam when the next step follows quickly.
    bool m_attemptLocalLeave = false;
    qint64 m_attemptLeaveMs = 0;
    int m_attemptReason = -1;
    QString m_attemptFrom;
    double m_attemptFromSignal = NAN;
    // An Authenticate or Associate was seen: the client really tried to connect.
    // A disconnect without that is no roam (Wi-Fi off, suspend, out of range).
    bool m_attemptProgress = false;
    int m_attemptStatus = -1; // first failing authentication status, -1 when none

    // Signal after a roam is taken from the first link sample of the new AP.
    int m_pendingSignalIndex = -1;
    QString m_pendingSignalBssid;

    qint64 m_weakSinceMs = 0;
    qint64 m_lastStickyMs = 0;
    double m_stickyThreshold = -72.0;
    double m_stickyMargin = 8.0;
};
