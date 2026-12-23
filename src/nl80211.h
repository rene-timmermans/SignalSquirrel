// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "wifitypes.h"

#include <QList>
#include <QObject>

#include <optional>

class QSocketNotifier;
struct nl_sock;
struct nl_msg;
struct nlattr;

// Synchronous nl80211 queries. None of these require elevated privileges,
// except triggerScan() which needs CAP_NET_ADMIN.
namespace Nl80211
{
// ssidFromScan: when the driver does not report the SSID, look it up in the
// scan results (a full scan dump per interface, so not for frequent polling).
QList<WifiInterface> interfaces(QString *error = nullptr, bool ssidFromScan = true);
// SSID (and frequency, when freqMhz is given) of the associated BSS in the scan
// results; empty when not associated.
QString associatedSsid(int ifindex, int *freqMhz = nullptr);
QList<BssInfo> scanDump(int ifindex, QString *error = nullptr);
StationInfo station(int ifindex, QString *error = nullptr);
// Load and noise per channel. Empty when the driver does not measure them, and
// always on Windows, which has no call for it.
QList<ChannelSurvey> channelSurveys(int ifindex, QString *error = nullptr);
// busy: set when the interface is already scanning (EBUSY).
bool triggerScan(int ifindex, QString *error = nullptr, bool *busy = nullptr);
#ifdef Q_OS_WIN
// The error text when Windows refuses Wi-Fi access because the application may
// not use the location.
QString locationDeniedMessage();
#endif

// Pure parsers for nl80211 replies and notifications (no I/O).
// tb must hold NL80211_ATTR_MAX + 1 entries.
namespace Parse
{
enum class EventKind {
    None,
    ScanTriggered,
    ScanResults,
    ScanAborted,
    Mlme
};

int genlAttributes(nl_msg *msg, nlattr **tb);
std::optional<WifiInterface> interfaceAttrs(nlattr **tb);
std::optional<BssInfo> scanAttrs(nlattr **tb);
void stationAttrs(nlattr **tb, StationInfo &station);
std::optional<ChannelSurvey> surveyAttrs(nlattr **tb);
EventKind eventAttrs(int cmd, nlattr **tb, MlmeEvent &event);
}
}

// On Windows the Native Wi-Fi API stands in for nl80211 (wlan_win.cpp).
// Listens to the nl80211 "mlme" and "scan" multicast groups.
class Nl80211Monitor : public QObject
{
    Q_OBJECT
public:
    explicit Nl80211Monitor(QObject *parent = nullptr);
    ~Nl80211Monitor() override;

    bool start(QString *error = nullptr);
    bool isRunning() const;
    // Handles the notifications that are already queued, now instead of in a
    // later event loop pass, so that their order relative to a request is kept.
    void drain();

Q_SIGNALS:
    // A scan started on the interface, requested by anyone (us, NetworkManager, wpa_supplicant).
    void scanTriggered(int ifindex);
    void scanResultsReady(int ifindex);
    void scanAborted(int ifindex);
    void mlmeEvent(const MlmeEvent &event);
    // A Wi-Fi adapter was added or removed. Only Windows reports this here;
    // on Linux NetworkManager does.
    void interfacesChanged();
    // The kernel dropped notifications because we did not read them in time.
    void eventsLost();

#ifndef Q_OS_WIN
protected:
    // Notifications wait here until libnl has returned: a slot may ask for a
    // scan, which reads the socket again. In order, also when that happens.
    void enqueue(Nl80211::Parse::EventKind kind, const MlmeEvent &event);
    void dispatchPending();
#endif

private:
#ifdef Q_OS_WIN
    void *m_handle = nullptr; // WLAN client handle that receives the notifications
#else
    static int handleMessage(nl_msg *msg, void *arg);
    void readSocket();

    nl_sock *m_sock = nullptr;
    QSocketNotifier *m_notifier = nullptr;
    struct Pending {
        Nl80211::Parse::EventKind kind = Nl80211::Parse::EventKind::None;
        MlmeEvent event;
    };
    QList<Pending> m_pending;
#endif
};
