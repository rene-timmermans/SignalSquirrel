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
    qint64 timestampMs = 0;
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
    explicit RoamingMonitor(QObject *parent = nullptr);

    void setInterface(const WifiInterface &iface);
    void setLatestScan(const QList<BssInfo> &scan, qint64 nowMs = 0);

    // Disables reading the kernel; tests and fuzzers feed processStation() instead.
    void setPollingEnabled(bool enabled);
    // One link sample, normally produced by the poll timer.
    void processStation(const StationInfo &station, qint64 nowMs);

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

private:
    void poll();
    void completeRoam(const QString &toBssid, qint64 now, int statusCode);
    void checkSticky(qint64 now);
    void noteAttemptProgress(qint64 now);

    WifiInterface m_iface;
    QTimer m_pollTimer;
    bool m_pollingEnabled = true;
    StationInfo m_station;
    QString m_currentBssid;
    double m_lastGoodSignal = NAN;

    QList<SignalSample> m_samples;
    QList<RoamRecord> m_roams;
    QList<MlmeEvent> m_events;
    QList<StickyWarning> m_sticky;
    QList<BssInfo> m_latestScan;
    qint64 m_latestScanMs = 0;

    // In-flight roam attempt
    qint64 m_attemptStartMs = 0;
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

    qint64 m_weakSinceMs = 0;
    qint64 m_lastStickyMs = 0;
    double m_stickyThreshold = -72.0;
    double m_stickyMargin = 8.0;
};
