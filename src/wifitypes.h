// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QList>
#include <QMetaType>
#include <QString>
#include <QStringList>

#include <cmath>

struct WifiInterface {
    int ifindex = 0;
    QString name;
    int wiphy = -1;
    int iftype = 0;
    QString mac;
    QString ssid;
    int freqMhz = 0;
};

enum class Band {
    Unknown,
    Band24,
    Band5,
    Band6
};

struct BssInfo {
    QString bssid;
    QString ssid;
    int freqMhz = 0;
    int channel = 0;
    int widthMhz = 20;
    int centerFreqMhz = 0; // centre of the whole (possibly wide) channel, 0 when unknown
    double signalDbm = NAN;
    int seenMsAgo = 0;
    bool associated = false;

    // Security
    bool privacy = false;
    bool rsn = false;
    bool wpa1 = false;
    QStringList akms;
    bool ftAkm = false;

    // 802.11k / v / r
    bool rrm = false;
    bool rrmNeighborReport = false;
    bool rrmBeaconReport = false;
    bool btm = false;
    bool mdiePresent = false;
    int mobilityDomain = -1;
    bool ftOverDs = false;

    // BSS load
    int stationCount = -1;
    int channelUtilization = -1; // percent

    QString phy; // "a/b/g", "n", "ac", "ax", "be"

    bool ft() const
    {
        return mdiePresent && ftAkm;
    }
    Band band() const;
    QString bandName() const;
    QString securityLabel() const;
};

struct StationInfo {
    bool valid = false;
    QString bssid;
    double signalDbm = NAN;
    double signalAvgDbm = NAN;
    double beaconSignalAvgDbm = NAN;
    double txBitrateMbps = 0;
    double rxBitrateMbps = 0;
    quint32 txRetries = 0;
    quint32 txFailed = 0;
    quint32 beaconLoss = 0;
    quint32 connectedSeconds = 0;
};

struct MlmeEvent {
    enum Type {
        Authenticate,
        Associate,
        Connect,
        Roam,
        Disconnect,
        Deauthenticate,
        Disassociate,
        PortAuthorized,
        ChannelSwitch,
    };
    Type type = Connect;
    int ifindex = 0;
    qint64 timestampMs = 0;
    QString bssid;
    int statusCode = -1;
    int reasonCode = -1;
    int authAlgorithm = -1;
    bool byAp = false;
    bool timedOut = false;
};

Q_DECLARE_METATYPE(BssInfo)
Q_DECLARE_METATYPE(MlmeEvent)

int channelFromFrequency(int freqMhz);
Band bandFromFrequency(int freqMhz);
QString authAlgorithmName(int alg);
QString mlmeEventName(MlmeEvent::Type type);
