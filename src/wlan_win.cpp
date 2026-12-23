// SPDX-License-Identifier: GPL-3.0-or-later
// The Windows counterpart of nl80211.cpp: the same queries and notifications,
// through the Native Wi-Fi API (wlanapi) instead of nl80211.
#include "ieparser.h"
#include "nl80211.h"

#include <KLocalizedString>

#include <QCoreApplication>
#include <QDateTime>
#include <QMetaObject>
#include <QPointer>

// clang-format off
#include <winsock2.h>
#include <ws2ipdef.h>
#include <windows.h>
#include <iphlpapi.h>
#include <netioapi.h>
#include <wlanapi.h>
// clang-format on

#include <memory>

using namespace Qt::StringLiterals;

namespace
{
QString macToString(const unsigned char *m)
{
    return QString::asprintf("%02x:%02x:%02x:%02x:%02x:%02x", m[0], m[1], m[2], m[3], m[4], m[5]);
}

QString ssidOf(const DOT11_SSID &ssid)
{
    const auto length = qsizetype(std::min<ULONG>(ssid.uSSIDLength, DOT11_SSID_MAX_LENGTH));
    return ssidFromBytes(QByteArray(reinterpret_cast<const char *>(ssid.ucSSID), length));
}

template<typename T>
struct WlanFree {
    void operator()(T *p) const
    {
        if (p) {
            WlanFreeMemory(p);
        }
    }
};
template<typename T>
using WlanPtr = std::unique_ptr<T, WlanFree<T>>;

// Since Windows 11 24H2 the Wi-Fi API refuses desktop applications that the
// user did not give access to the location.
QString errorText(DWORD code)
{
    if (code == ERROR_ACCESS_DENIED) {
        return Nl80211::locationDeniedMessage();
    }
    if (code == ERROR_SERVICE_NOT_ACTIVE || code == RPC_S_SERVER_UNAVAILABLE) {
        return i18n("The WLAN AutoConfig service (WlanSvc) is not running.");
    }
    wchar_t *buffer = nullptr;
    const DWORD length = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
                                        nullptr,
                                        code,
                                        0,
                                        reinterpret_cast<wchar_t *>(&buffer),
                                        0,
                                        nullptr);
    QString text = length ? QString::fromWCharArray(buffer, int(length)).trimmed() : i18n("Error %1", qulonglong(code));
    LocalFree(buffer);
    return text;
}

void setError(QString *error, DWORD code)
{
    if (error) {
        *error = errorText(code);
    }
}

// One client handle for all queries of the process; wlanapi is thread safe.
class WlanClient
{
public:
    WlanClient()
    {
        DWORD negotiated = 0;
        m_error = WlanOpenHandle(2, nullptr, &negotiated, &m_handle);
        if (m_error != ERROR_SUCCESS) {
            m_handle = nullptr;
        }
    }
    ~WlanClient()
    {
        if (m_handle) {
            WlanCloseHandle(m_handle, nullptr);
        }
    }
    WlanClient(const WlanClient &) = delete;
    WlanClient &operator=(const WlanClient &) = delete;

    HANDLE handle() const
    {
        return m_handle;
    }
    DWORD error() const
    {
        return m_error;
    }

private:
    HANDLE m_handle = nullptr;
    DWORD m_error = ERROR_SUCCESS;
};

WlanClient &client()
{
    static WlanClient c;
    return c;
}

int indexOfGuid(const GUID &guid)
{
    NET_LUID luid;
    NET_IFINDEX index = 0;
    if (ConvertInterfaceGuidToLuid(&guid, &luid) != NO_ERROR || ConvertInterfaceLuidToIndex(&luid, &index) != NO_ERROR) {
        return 0;
    }
    return int(index);
}

struct Adapter {
    GUID guid{};
    int ifindex = 0;
    QString name;
    QString mac;
    bool connected = false;
};

QList<Adapter> adapters(QString *error)
{
    QList<Adapter> result;
    if (!client().handle()) {
        setError(error, client().error());
        return result;
    }
    WLAN_INTERFACE_INFO_LIST *raw = nullptr;
    const DWORD rc = WlanEnumInterfaces(client().handle(), nullptr, &raw);
    const WlanPtr<WLAN_INTERFACE_INFO_LIST> list(raw);
    if (rc != ERROR_SUCCESS) {
        setError(error, rc);
        return result;
    }
    for (DWORD i = 0; i < list->dwNumberOfItems; ++i) {
        const WLAN_INTERFACE_INFO &info = list->InterfaceInfo[i];
        Adapter a;
        a.guid = info.InterfaceGuid;
        NET_LUID luid;
        NET_IFINDEX index = 0;
        if (ConvertInterfaceGuidToLuid(&info.InterfaceGuid, &luid) != NO_ERROR || ConvertInterfaceLuidToIndex(&luid, &index) != NO_ERROR) {
            continue;
        }
        a.ifindex = int(index);
        // The same name as QNetworkInterface::name(), so that the speed test
        // and the device scan find this adapter by it.
        wchar_t name[NDIS_IF_MAX_STRING_SIZE + 1] = {};
        if (ConvertInterfaceLuidToNameW(&luid, name, NDIS_IF_MAX_STRING_SIZE + 1) == NO_ERROR) {
            a.name = QString::fromWCharArray(name);
        }
        if (a.name.isEmpty()) {
            a.name = QString::fromWCharArray(info.strInterfaceDescription);
        }
        MIB_IF_ROW2 row = {};
        row.InterfaceLuid = luid;
        if (GetIfEntry2(&row) == NO_ERROR && row.PhysicalAddressLength == 6) {
            a.mac = macToString(row.PhysicalAddress);
        }
        a.connected = info.isState == wlan_interface_state_connected;
        result << a;
    }
    return result;
}

bool guidOf(int ifindex, GUID *guid, QString *error)
{
    const auto all = adapters(error);
    for (const auto &a : all) {
        if (a.ifindex == ifindex) {
            *guid = a.guid;
            return true;
        }
    }
    if (error && error->isEmpty()) {
        *error = i18n("The Wi-Fi adapter is no longer present.");
    }
    return false;
}

// The current association, or nothing when not connected.
WlanPtr<WLAN_CONNECTION_ATTRIBUTES> connection(const GUID &guid)
{
    DWORD size = 0;
    void *data = nullptr;
    WLAN_OPCODE_VALUE_TYPE type;
    if (WlanQueryInterface(client().handle(), &guid, wlan_intf_opcode_current_connection, nullptr, &size, &data, &type) != ERROR_SUCCESS) {
        return nullptr;
    }
    WlanPtr<WLAN_CONNECTION_ATTRIBUTES> attributes(static_cast<WLAN_CONNECTION_ATTRIBUTES *>(data));
    if (size < sizeof(WLAN_CONNECTION_ATTRIBUTES) || attributes->isState != wlan_interface_state_connected) {
        return nullptr;
    }
    return attributes;
}

template<typename T>
bool queryValue(const GUID &guid, WLAN_INTF_OPCODE opcode, T *value)
{
    DWORD size = 0;
    void *data = nullptr;
    WLAN_OPCODE_VALUE_TYPE type;
    if (WlanQueryInterface(client().handle(), &guid, opcode, nullptr, &size, &data, &type) != ERROR_SUCCESS) {
        return false;
    }
    const bool ok = size >= sizeof(T);
    if (ok) {
        std::memcpy(value, data, sizeof(T));
    }
    WlanFreeMemory(data);
    return ok;
}

QList<BssInfo> bssList(const GUID &guid, const QString &associatedBssid, QString *error)
{
    QList<BssInfo> result;
    WLAN_BSS_LIST *raw = nullptr;
    const DWORD rc = WlanGetNetworkBssList(client().handle(), &guid, nullptr, dot11_BSS_type_any, FALSE, nullptr, &raw);
    const WlanPtr<WLAN_BSS_LIST> list(raw);
    if (rc != ERROR_SUCCESS) {
        setError(error, rc);
        return result;
    }
    // Host timestamps are FILETIME ticks of 100 ns.
    FILETIME now;
    GetSystemTimeAsFileTime(&now);
    const quint64 nowTicks = (quint64(now.dwHighDateTime) << 32) | now.dwLowDateTime;
    for (DWORD i = 0; i < list->dwNumberOfItems; ++i) {
        const WLAN_BSS_ENTRY &entry = list->wlanBssEntries[i];
        BssInfo info;
        info.bssid = macToString(entry.dot11Bssid);
        info.ssid = ssidOf(entry.dot11Ssid);
        info.freqMhz = int(entry.ulChCenterFrequency / 1000);
        info.channel = channelFromFrequency(info.freqMhz);
        info.signalDbm = entry.lRssi;
        if (entry.ullHostTimestamp > 0 && nowTicks > entry.ullHostTimestamp) {
            info.seenMsAgo = int(std::min<quint64>((nowTicks - entry.ullHostTimestamp) / 10000, quint64(INT_MAX)));
        }
        info.associated = !associatedBssid.isEmpty() && info.bssid == associatedBssid;
        info.privacy = entry.usCapabilityInformation & (1 << 4);
        // The elements lie behind the entries, within the list as a whole.
        const quint64 entryOffset = quint64(reinterpret_cast<const char *>(&entry) - reinterpret_cast<const char *>(list.get()));
        if (entry.ulIeSize > 0 && entryOffset + entry.ulIeOffset + entry.ulIeSize <= list->dwTotalSize) {
            const auto *ies = reinterpret_cast<const char *>(&entry) + entry.ulIeOffset;
            parseInformationElements(QByteArray(ies, qsizetype(entry.ulIeSize)), info);
        }
        result << info;
    }
    return result;
}

QString associatedBssid(const GUID &guid)
{
    const auto attributes = connection(guid);
    return attributes ? macToString(attributes->wlanAssociationAttributes.dot11Bssid) : QString();
}

// Frequency of a channel number; the band is unknown, so a 6 GHz channel is
// taken for one in 2.4 or 5 GHz. Only used when the scan list lacks the AP.
int frequencyOfChannel(int channel)
{
    if (channel == 14) {
        return 2484;
    }
    if (channel >= 1 && channel <= 13) {
        return 2407 + 5 * channel;
    }
    return channel > 0 ? 5000 + 5 * channel : 0;
}
} // namespace

QString Nl80211::locationDeniedMessage()
{
    return i18n(
        "Windows does not let SignalSquirrel see Wi-Fi networks. Turn on Location services and "
        "\"Let desktop apps access your location\" under Settings > Privacy & security > Location.");
}

QList<WifiInterface> Nl80211::interfaces(QString *error, bool ssidFromScan)
{
    Q_UNUSED(ssidFromScan) // Windows always reports the SSID of the connection.
    QList<WifiInterface> result;
    const auto all = adapters(error);
    for (const auto &a : all) {
        WifiInterface iface;
        iface.ifindex = a.ifindex;
        iface.name = a.name;
        iface.mac = a.mac;
        iface.iftype = 2; // NL80211_IFTYPE_STATION, the only kind listed
        if (a.connected) {
            if (const auto attributes = connection(a.guid)) {
                iface.ssid = ssidOf(attributes->wlanAssociationAttributes.dot11Ssid);
                const QString bssid = macToString(attributes->wlanAssociationAttributes.dot11Bssid);
                const auto bsses = bssList(a.guid, bssid, nullptr);
                for (const auto &bss : bsses) {
                    if (bss.associated) {
                        iface.freqMhz = bss.freqMhz;
                        break;
                    }
                }
                ULONG channel = 0;
                if (iface.freqMhz == 0 && queryValue(a.guid, wlan_intf_opcode_channel_number, &channel)) {
                    iface.freqMhz = frequencyOfChannel(int(channel));
                }
            }
        }
        result << iface;
    }
    return result;
}

QString Nl80211::associatedSsid(int ifindex, int *freqMhz)
{
    GUID guid;
    if (!guidOf(ifindex, &guid, nullptr)) {
        return {};
    }
    const auto attributes = connection(guid);
    if (!attributes) {
        return {};
    }
    if (freqMhz) {
        const auto bsses = bssList(guid, macToString(attributes->wlanAssociationAttributes.dot11Bssid), nullptr);
        for (const auto &bss : bsses) {
            if (bss.associated) {
                *freqMhz = bss.freqMhz;
            }
        }
    }
    return ssidOf(attributes->wlanAssociationAttributes.dot11Ssid);
}

QList<BssInfo> Nl80211::scanDump(int ifindex, QString *error)
{
    GUID guid;
    if (!guidOf(ifindex, &guid, error)) {
        return {};
    }
    return bssList(guid, associatedBssid(guid), error);
}

StationInfo Nl80211::station(int ifindex, QString *error)
{
    StationInfo result;
    GUID guid;
    if (!guidOf(ifindex, &guid, error)) {
        return result;
    }
    const auto attributes = connection(guid);
    if (!attributes) {
        return result;
    }
    const WLAN_ASSOCIATION_ATTRIBUTES &association = attributes->wlanAssociationAttributes;
    result.valid = true;
    result.bssid = macToString(association.dot11Bssid);
    LONG rssi = 0;
    if (queryValue(guid, wlan_intf_opcode_rssi, &rssi) && rssi < 0) {
        result.signalDbm = rssi;
    } else {
        // Link quality 0 to 100 runs linearly from -100 to -50 dBm.
        result.signalDbm = -100.0 + association.wlanSignalQuality / 2.0;
    }
    // Rates in kbit/s. Windows reports neither MCS, streams nor channel width,
    // so the mode stays unknown and no link maximum is guessed.
    result.txBitrateMbps = association.ulTxRate / 1000.0;
    result.rxBitrateMbps = association.ulRxRate / 1000.0;
    result.txRate.mbps = result.txBitrateMbps;
    result.rxRate.mbps = result.rxBitrateMbps;

    DWORD size = 0;
    void *data = nullptr;
    WLAN_OPCODE_VALUE_TYPE type;
    if (WlanQueryInterface(client().handle(), &guid, wlan_intf_opcode_statistics, nullptr, &size, &data, &type) == ERROR_SUCCESS) {
        const WlanPtr<WLAN_STATISTICS> statistics(static_cast<WLAN_STATISTICS *>(data));
        const DWORD phy = association.uDot11PhyIndex;
        const size_t needed = offsetof(WLAN_STATISTICS, PhyCounters) + (size_t(phy) + 1) * sizeof(WLAN_PHY_FRAME_STATISTICS);
        if (phy < statistics->dwNumberOfPhys && size >= needed) {
            const WLAN_PHY_FRAME_STATISTICS &counters = statistics->PhyCounters[phy];
            result.txPackets = quint32(counters.ullTransmittedFrameCount);
            result.rxPackets = quint32(counters.ullReceivedFrameCount);
            result.txRetries = quint32(counters.ullRetryCount);
            result.txFailed = quint32(counters.ullFailedCount);
        }
    }
    return result;
}

QList<ChannelSurvey> Nl80211::channelSurveys(int, QString *)
{
    return {}; // the Native Wi-Fi API does not report the load or the noise
}

bool Nl80211::triggerScan(int ifindex, QString *error, bool *busy)
{
    if (busy) {
        *busy = false;
    }
    GUID guid;
    if (!guidOf(ifindex, &guid, error)) {
        return false;
    }
    const DWORD rc = WlanScan(client().handle(), &guid, nullptr, nullptr, nullptr);
    if (rc != ERROR_SUCCESS) {
        setError(error, rc);
        return false;
    }
    return true;
}

// ---------------------------------------------------------------------------

namespace
{
// Runs on a thread of the WLAN service; hands everything to the monitor's thread.
void CALLBACK notification(PWLAN_NOTIFICATION_DATA data, PVOID context)
{
    if (!data || !context) {
        return;
    }
    auto *monitor = static_cast<Nl80211Monitor *>(context);
    const int ifindex = indexOfGuid(data->InterfaceGuid);
    const auto post = [monitor](auto function) {
        QMetaObject::invokeMethod(monitor, function, Qt::QueuedConnection);
    };

    if (data->NotificationSource == WLAN_NOTIFICATION_SOURCE_ACM) {
        switch (data->NotificationCode) {
        case wlan_notification_acm_scan_complete:
            post([monitor, ifindex] {
                Q_EMIT monitor->scanResultsReady(ifindex);
            });
            break;
        case wlan_notification_acm_scan_fail:
            post([monitor, ifindex] {
                Q_EMIT monitor->scanAborted(ifindex);
            });
            break;
        case wlan_notification_acm_interface_arrival:
        case wlan_notification_acm_interface_removal:
            post([monitor] {
                Q_EMIT monitor->interfacesChanged();
            });
            break;
        default:
            break;
        }
        return;
    }
    if (data->NotificationSource != WLAN_NOTIFICATION_SOURCE_MSM || data->dwDataSize < sizeof(WLAN_MSM_NOTIFICATION_DATA) || !data->pData) {
        return;
    }
    const auto *msm = static_cast<const WLAN_MSM_NOTIFICATION_DATA *>(data->pData);
    MlmeEvent ev;
    ev.ifindex = ifindex;
    ev.timestampMs = QDateTime::currentMSecsSinceEpoch();
    ev.monotonicMs = monotonicMs();
    ev.bssid = macToString(msm->dot11MacAddr);
    // How the media specific module steps map onto the nl80211 events the
    // roaming monitor reconstructs roams from.
    switch (data->NotificationCode) {
    case wlan_notification_msm_associating:
        ev.type = MlmeEvent::Associate;
        ev.statusCode = 0;
        break;
    case wlan_notification_msm_connected:
        ev.type = MlmeEvent::Connect;
        ev.statusCode = msm->wlanReasonCode == WLAN_REASON_CODE_SUCCESS ? 0 : 1;
        break;
    case wlan_notification_msm_roaming_end:
        if (msm->wlanReasonCode == WLAN_REASON_CODE_SUCCESS) {
            ev.type = MlmeEvent::Roam;
            ev.statusCode = 0;
        } else {
            ev.type = MlmeEvent::Connect;
            ev.statusCode = 1; // unspecified failure
        }
        break;
    case wlan_notification_msm_disconnected:
        ev.type = MlmeEvent::Disconnect;
        break;
    default:
        return;
    }
    post([monitor, ev] {
        Q_EMIT monitor->mlmeEvent(ev);
    });
}
} // namespace

Nl80211Monitor::Nl80211Monitor(QObject *parent)
    : QObject(parent)
{
}

Nl80211Monitor::~Nl80211Monitor()
{
    if (m_handle) {
        // Unregistering waits for a callback that is running; the callbacks
        // only post events, so this cannot block on this thread.
        WlanRegisterNotification(m_handle, WLAN_NOTIFICATION_SOURCE_NONE, TRUE, nullptr, nullptr, nullptr, nullptr);
        WlanCloseHandle(m_handle, nullptr);
    }
}

bool Nl80211Monitor::isRunning() const
{
    return m_handle != nullptr;
}

bool Nl80211Monitor::start(QString *error)
{
    if (m_handle) {
        return true;
    }
    HANDLE handle = nullptr;
    DWORD negotiated = 0;
    DWORD rc = WlanOpenHandle(2, nullptr, &negotiated, &handle);
    if (rc != ERROR_SUCCESS) {
        setError(error, rc);
        return false;
    }
    rc = WlanRegisterNotification(handle, WLAN_NOTIFICATION_SOURCE_ACM | WLAN_NOTIFICATION_SOURCE_MSM, TRUE, &notification, this, nullptr, nullptr);
    if (rc != ERROR_SUCCESS) {
        WlanCloseHandle(handle, nullptr);
        setError(error, rc);
        return false;
    }
    m_handle = handle;
    return true;
}

void Nl80211Monitor::drain()
{
    // Notifications reach this thread as queued calls.
    QCoreApplication::sendPostedEvents(this, QEvent::MetaCall);
}
