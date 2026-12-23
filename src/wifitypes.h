// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QList>
#include <QMetaType>
#include <QString>
#include <QStringList>

#include <cmath>
#include <optional>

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

// What the AKM suites of a BSS amount to. One classification for the label
// and the security score, so the two cannot disagree.
struct SecurityKind {
    bool open = false;
    bool wep = false;
    bool wpa1Only = false;
    bool psk = false;
    bool sae = false;
    bool eap = false; // 802.1X, including FILS
    bool eapStrong = false; // SHA-256 or SHA-384 based 802.1X
    bool suiteB = false;
    bool owe = false;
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
    int mobilityDomain = -1; // MDID octets in wire order: a1 b2 is 0xa1b2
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
    SecurityKind securityKind() const;
    QString securityLabel() const;
};

// One direction of the link as the driver reports it (NL80211_RATE_INFO_*).
struct LinkRate {
    enum Mode {
        Unknown,
        Legacy, // 802.11a/b/g
        HT, // Wi-Fi 4
        VHT, // Wi-Fi 5
        HE, // Wi-Fi 6
        EHT, // Wi-Fi 7
    };
    double mbps = 0;
    Mode mode = Unknown;
    int mcs = -1;
    int nss = 0;
    int widthMhz = 20;
};

struct StationInfo {
    bool valid = false;
    QString bssid;
    double signalDbm = NAN;
    double signalAvgDbm = NAN;
    double beaconSignalAvgDbm = NAN;
    double txBitrateMbps = 0;
    double rxBitrateMbps = 0;
    LinkRate txRate;
    LinkRate rxRate;
    quint32 txPackets = 0;
    quint32 rxPackets = 0;
    quint32 txRetries = 0;
    quint32 txFailed = 0;
    quint32 beaconLoss = 0;
    quint32 connectedSeconds = 0;
};

// What the driver measured on one channel (NL80211_SURVEY_INFO_*). The times are
// counters in milliseconds; drivers leave out what they do not measure.
struct ChannelSurvey {
    int freqMhz = 0;
    bool inUse = false;
    std::optional<int> noiseDbm;
    std::optional<quint64> timeMs; // the radio was on this channel
    std::optional<quint64> busyMs; // of which the channel was busy
    std::optional<quint64> rxMs; // of which it received frames
    std::optional<quint64> txMs; // of which it sent frames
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
    qint64 timestampMs = 0; // wall clock, for display
    qint64 monotonicMs = 0; // steady clock, for durations; 0 when unknown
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

// Mobility domain as hostapd writes it: four hex digits in wire order, e.g. "a1b2".
QString mobilityDomainText(int mobilityDomain);

// qRound() for values that may come from files: NaN becomes 0 and the result is
// clamped, so the conversion to int is always defined (SSQ-003).
int boundedRound(double value);

// SSID bytes as text. All zero bytes (how hidden networks pad the SSID) give an
// empty SSID; see cleanSsid() for the characters that are replaced.
QString ssidFromBytes(const QByteArray &bytes);
// Control, format (bidi) and line separator characters become U+FFFD, so an
// SSID cannot reorder, break or hide the text it is shown in. Zero width
// joiners stay, emoji sequences use them.
QString cleanSsid(const QString &ssid);

// A MAC address the way macToString() writes it: lower case, colon separated.
bool isMacAddress(const QString &text);

// One CSV field. Quoted when it contains a separator, quote or line break; a
// value starting with = + - @ tab or CR gets a ' in front so spreadsheets do
// not evaluate it as a formula. The same after a ';', tab or line break inside the value:
// a spreadsheet that separates on those starts a new cell there, and the
// quotes do not stop it because the line itself does not start with one.
QString csvField(const QString &value);

// Name of a network interface as people know it: on Windows the alias
// ("Wi-Fi") instead of the internal name; elsewhere the name itself.
QString interfaceLabel(const QString &name);

// Milliseconds on a clock that never jumps (CLOCK_MONOTONIC), for durations.
qint64 monotonicMs();
Band bandFromFrequency(int freqMhz);
QString authAlgorithmName(int alg);
QString mlmeEventName(MlmeEvent::Type type);
