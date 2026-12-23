// SPDX-License-Identifier: GPL-3.0-or-later
#include "nl80211.h"
#include "ieparser.h"

#include <KLocalizedString>

#include <QDateTime>
#include <QSocketNotifier>

#include <linux/nl80211.h>
#include <netlink/genl/ctrl.h>
#include <netlink/genl/genl.h>
#include <netlink/netlink.h>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <functional>
#include <memory>
#include <optional>
#include <system_error>

using namespace Qt::StringLiterals;

namespace
{
QString macToString(const void *data)
{
    const auto *m = static_cast<const quint8 *>(data);
    return QString::asprintf("%02x:%02x:%02x:%02x:%02x:%02x", m[0], m[1], m[2], m[3], m[4], m[5]);
}

// Checked attribute accessors: the kernel is trusted, but a driver bug must not make us
// read past an attribute (SSQ-004). A missing or too short attribute yields no value.
template<typename T>
std::optional<T> attrInt(const nlattr *a)
{
    if (!a || nla_len(a) < int(sizeof(T))) {
        return std::nullopt;
    }
    T v;
    std::memcpy(&v, nla_data(a), sizeof(T));
    return v;
}

QString attrMac(const nlattr *a)
{
    if (!a || nla_len(a) < 6) {
        return {};
    }
    return macToString(nla_data(a));
}

QString attrString(const nlattr *a)
{
    if (!a || nla_len(a) <= 0) {
        return {};
    }
    const auto *d = static_cast<const char *>(nla_data(a));
    return QString::fromLocal8Bit(d, qsizetype(strnlen(d, size_t(nla_len(a)))));
}

QByteArray attrBytes(const nlattr *a)
{
    if (!a || nla_len(a) <= 0) {
        return {};
    }
    return QByteArray(static_cast<const char *>(nla_data(a)), nla_len(a));
}

class GenlSocket
{
public:
    GenlSocket()
    {
        m_sock = nl_socket_alloc();
        if (!m_sock) {
            return;
        }
        if (genl_connect(m_sock) < 0) {
            nl_socket_free(m_sock);
            m_sock = nullptr;
            return;
        }
        m_family = genl_ctrl_resolve(m_sock, "nl80211");
    }
    ~GenlSocket()
    {
        if (m_sock) {
            nl_socket_free(m_sock);
        }
    }
    GenlSocket(const GenlSocket &) = delete;
    GenlSocket &operator=(const GenlSocket &) = delete;

    bool isValid() const
    {
        return m_sock && m_family >= 0 && !m_broken;
    }

    // errno of the last refused request (0 when the kernel accepted it).
    int lastErrno() const
    {
        return m_lastErrno;
    }

    using Handler = std::function<void(nlattr **tb)>;

    // Sends a request and calls handler for every reply message.
    // Returns true on success, fills error otherwise.
    bool request(quint8 cmd, int flags, int ifindex, const Handler &handler, QString *error)
    {
        if (!isValid()) {
            if (error) {
                *error = i18n("nl80211 is not available");
            }
            return false;
        }
        nl_msg *msg = nlmsg_alloc();
        if (!msg) {
            if (error) {
                *error = i18n("Out of memory");
            }
            return false;
        }
        const auto outOfMemory = [&] {
            nlmsg_free(msg);
            if (error) {
                *error = i18n("Out of memory");
            }
            return false;
        };
        if (!genlmsg_put(msg, NL_AUTO_PORT, NL_AUTO_SEQ, m_family, 0, flags, cmd, 0)
            || (ifindex > 0 && nla_put_u32(msg, NL80211_ATTR_IFINDEX, quint32(ifindex)) < 0)) {
            return outOfMemory();
        }

        struct Context {
            const Handler *handler = nullptr;
            int status = 1; // 1 = pending, 0 = done, <0 = -errno
        } ctx{&handler};

        nl_cb *cb = nl_cb_alloc(NL_CB_DEFAULT);
        if (!cb) {
            return outOfMemory();
        }
        nl_cb_set(
            cb,
            NL_CB_VALID,
            NL_CB_CUSTOM,
            [](nl_msg *m, void *arg) -> int {
                auto *c = static_cast<Context *>(arg);
                nlattr *tb[NL80211_ATTR_MAX + 1];
                Nl80211::Parse::genlAttributes(m, tb);
                (*c->handler)(tb);
                return NL_OK;
            },
            &ctx);
        nl_cb_set(
            cb,
            NL_CB_FINISH,
            NL_CB_CUSTOM,
            [](nl_msg *, void *arg) -> int {
                static_cast<Context *>(arg)->status = 0;
                return NL_SKIP;
            },
            &ctx);
        nl_cb_set(
            cb,
            NL_CB_ACK,
            NL_CB_CUSTOM,
            [](nl_msg *, void *arg) -> int {
                static_cast<Context *>(arg)->status = 0;
                return NL_STOP;
            },
            &ctx);
        nl_cb_err(
            cb,
            NL_CB_CUSTOM,
            [](sockaddr_nl *, nlmsgerr *err, void *arg) -> int {
                static_cast<Context *>(arg)->status = err->error;
                return NL_STOP;
            },
            &ctx);

        m_lastErrno = 0;
        int rc = nl_send_auto(m_sock, msg);
        nlmsg_free(msg);
        if (rc < 0) {
            // The socket is reused: after a transport error it may hold part of
            // a reply, so it must not serve the next request.
            m_broken = true;
            nl_cb_put(cb);
            if (error) {
                *error = QString::fromLocal8Bit(nl_geterror(rc));
            }
            return false;
        }
        while (ctx.status > 0) {
            rc = nl_recvmsgs(m_sock, cb);
            if (rc < 0 && ctx.status < 0) {
                // The kernel refused the request; libnl reports that as a
                // failure too, but the reply was read completely.
                break;
            }
            if (rc < 0) {
                m_broken = true;
                nl_cb_put(cb);
                if (error) {
                    *error = QString::fromLocal8Bit(nl_geterror(rc));
                }
                return false;
            }
        }
        nl_cb_put(cb);
        if (ctx.status < 0) {
            m_lastErrno = -ctx.status;
            if (error) {
                *error = QString::fromStdString(std::generic_category().message(-ctx.status));
            }
            return false;
        }
        return true;
    }

private:
    nl_sock *m_sock = nullptr;
    int m_family = -1;
    bool m_broken = false;
    int m_lastErrno = 0;
};

// One connection per thread, kept for the next request: the roaming monitor
// queries every 500 ms. Replaced when it failed or could not be opened.
GenlSocket &sharedSocket()
{
    thread_local std::unique_ptr<GenlSocket> sock;
    if (!sock || !sock->isValid()) {
        sock = std::make_unique<GenlSocket>();
    }
    return *sock;
}

LinkRate rateFrom(nlattr *rateAttr)
{
    LinkRate result;
    nlattr *rate[NL80211_RATE_INFO_MAX + 1];
    if (nla_parse_nested(rate, NL80211_RATE_INFO_MAX, rateAttr, nullptr) < 0) {
        return result;
    }
    if (const auto v = attrInt<quint32>(rate[NL80211_RATE_INFO_BITRATE32])) {
        result.mbps = *v / 10.0;
    } else if (const auto v = attrInt<quint16>(rate[NL80211_RATE_INFO_BITRATE])) {
        result.mbps = *v / 10.0;
    }

    // Width flags; 20 MHz has none.
    if (rate[NL80211_RATE_INFO_320_MHZ_WIDTH]) {
        result.widthMhz = 320;
    } else if (rate[NL80211_RATE_INFO_160_MHZ_WIDTH] || rate[NL80211_RATE_INFO_80P80_MHZ_WIDTH]) {
        result.widthMhz = 160;
    } else if (rate[NL80211_RATE_INFO_80_MHZ_WIDTH]) {
        result.widthMhz = 80;
    } else if (rate[NL80211_RATE_INFO_40_MHZ_WIDTH]) {
        result.widthMhz = 40;
    }

    // Values outside the ranges the standards define are ignored, so a broken
    // driver cannot produce nonsense percentages later on.
    auto inRange = [](std::optional<quint8> v, int high) {
        return v && *v <= high ? int(*v) : -1;
    };
    if (const int mcs = inRange(attrInt<quint8>(rate[NL80211_RATE_INFO_EHT_MCS]), 15); mcs >= 0) {
        result.mode = LinkRate::EHT;
        result.mcs = mcs;
        result.nss = inRange(attrInt<quint8>(rate[NL80211_RATE_INFO_EHT_NSS]), 8);
    } else if (const int mcs = inRange(attrInt<quint8>(rate[NL80211_RATE_INFO_HE_MCS]), 11); mcs >= 0) {
        result.mode = LinkRate::HE;
        result.mcs = mcs;
        result.nss = inRange(attrInt<quint8>(rate[NL80211_RATE_INFO_HE_NSS]), 8);
    } else if (const int mcs = inRange(attrInt<quint8>(rate[NL80211_RATE_INFO_VHT_MCS]), 11); mcs >= 0) {
        result.mode = LinkRate::VHT;
        result.mcs = mcs;
        result.nss = inRange(attrInt<quint8>(rate[NL80211_RATE_INFO_VHT_NSS]), 8);
    } else if (const int mcs = inRange(attrInt<quint8>(rate[NL80211_RATE_INFO_MCS]), 31); mcs >= 0) {
        // HT numbers the streams into the MCS: 0-7 one stream, 8-15 two, ...
        result.mode = LinkRate::HT;
        result.mcs = mcs % 8;
        result.nss = mcs / 8 + 1;
    } else if (result.mbps > 0) {
        result.mode = LinkRate::Legacy;
    }
    if (result.mode != LinkRate::Legacy && result.mode != LinkRate::Unknown && result.nss <= 0) {
        result.nss = 1;
    }
    return result;
}
} // namespace

// ---------------------------------------------------------------------------
// Message parsing, separated from the socket code so it can be fuzzed.

int Nl80211::Parse::genlAttributes(nl_msg *msg, nlattr **tb)
{
    std::fill_n(tb, NL80211_ATTR_MAX + 1, nullptr);
    nlmsghdr *header = nlmsg_hdr(msg);
    if (!genlmsg_valid_hdr(header, 0)) {
        return NL80211_CMD_UNSPEC; // too short for a generic netlink header
    }
    auto *gnlh = static_cast<genlmsghdr *>(nlmsg_data(header));
    if (nla_parse(tb, NL80211_ATTR_MAX, genlmsg_attrdata(gnlh, 0), genlmsg_attrlen(gnlh, 0), nullptr) < 0) {
        std::fill_n(tb, NL80211_ATTR_MAX + 1, nullptr);
        return NL80211_CMD_UNSPEC;
    }
    return gnlh->cmd;
}

std::optional<WifiInterface> Nl80211::Parse::interfaceAttrs(nlattr **tb)
{
    const auto ifindex = attrInt<quint32>(tb[NL80211_ATTR_IFINDEX]);
    const QString name = attrString(tb[NL80211_ATTR_IFNAME]);
    if (!ifindex || name.isEmpty()) {
        return std::nullopt;
    }
    WifiInterface iface;
    iface.ifindex = int(*ifindex);
    iface.name = name;
    iface.wiphy = int(attrInt<quint32>(tb[NL80211_ATTR_WIPHY]).value_or(quint32(-1)));
    iface.iftype = int(attrInt<quint32>(tb[NL80211_ATTR_IFTYPE]).value_or(0));
    iface.mac = attrMac(tb[NL80211_ATTR_MAC]);
    iface.ssid = ssidFromBytes(attrBytes(tb[NL80211_ATTR_SSID]));
    iface.freqMhz = int(attrInt<quint32>(tb[NL80211_ATTR_WIPHY_FREQ]).value_or(0));
    return iface;
}

std::optional<BssInfo> Nl80211::Parse::scanAttrs(nlattr **tb)
{
    if (!tb[NL80211_ATTR_BSS]) {
        return std::nullopt;
    }
    nlattr *bss[NL80211_BSS_MAX + 1];
    if (nla_parse_nested(bss, NL80211_BSS_MAX, tb[NL80211_ATTR_BSS], nullptr) < 0) {
        return std::nullopt;
    }
    BssInfo info;
    info.bssid = attrMac(bss[NL80211_BSS_BSSID]);
    if (info.bssid.isEmpty()) {
        return std::nullopt;
    }
    if (const auto v = attrInt<quint32>(bss[NL80211_BSS_FREQUENCY])) {
        info.freqMhz = int(*v);
        info.channel = channelFromFrequency(info.freqMhz);
    }
    if (const auto v = attrInt<qint32>(bss[NL80211_BSS_SIGNAL_MBM])) {
        info.signalDbm = *v / 100.0;
    }
    info.seenMsAgo = int(attrInt<quint32>(bss[NL80211_BSS_SEEN_MS_AGO]).value_or(0));
    if (const auto v = attrInt<quint32>(bss[NL80211_BSS_STATUS])) {
        info.associated = *v == NL80211_BSS_STATUS_ASSOCIATED || *v == NL80211_BSS_STATUS_AUTHENTICATED;
    }
    if (const auto v = attrInt<quint16>(bss[NL80211_BSS_CAPABILITY])) {
        info.privacy = *v & (1 << 4);
    }
    const QByteArray ies = attrBytes(bss[NL80211_BSS_INFORMATION_ELEMENTS]);
    parseInformationElements(ies.isEmpty() ? attrBytes(bss[NL80211_BSS_BEACON_IES]) : ies, info);
    return info;
}

void Nl80211::Parse::stationAttrs(nlattr **tb, StationInfo &result)
{
    const QString bssid = attrMac(tb[NL80211_ATTR_MAC]);
    if (!tb[NL80211_ATTR_STA_INFO] || bssid.isEmpty()) {
        return;
    }
    nlattr *sta[NL80211_STA_INFO_MAX + 1];
    if (nla_parse_nested(sta, NL80211_STA_INFO_MAX, tb[NL80211_ATTR_STA_INFO], nullptr) < 0) {
        return;
    }
    result.valid = true;
    result.bssid = bssid;
    if (const auto v = attrInt<qint8>(sta[NL80211_STA_INFO_SIGNAL])) {
        result.signalDbm = *v;
    }
    if (const auto v = attrInt<qint8>(sta[NL80211_STA_INFO_SIGNAL_AVG])) {
        result.signalAvgDbm = *v;
    }
    if (const auto v = attrInt<qint8>(sta[NL80211_STA_INFO_BEACON_SIGNAL_AVG])) {
        result.beaconSignalAvgDbm = *v;
    }
    if (sta[NL80211_STA_INFO_TX_BITRATE]) {
        result.txRate = rateFrom(sta[NL80211_STA_INFO_TX_BITRATE]);
        result.txBitrateMbps = result.txRate.mbps;
    }
    if (sta[NL80211_STA_INFO_RX_BITRATE]) {
        result.rxRate = rateFrom(sta[NL80211_STA_INFO_RX_BITRATE]);
        result.rxBitrateMbps = result.rxRate.mbps;
    }
    result.txPackets = attrInt<quint32>(sta[NL80211_STA_INFO_TX_PACKETS]).value_or(0);
    result.rxPackets = attrInt<quint32>(sta[NL80211_STA_INFO_RX_PACKETS]).value_or(0);
    result.txRetries = attrInt<quint32>(sta[NL80211_STA_INFO_TX_RETRIES]).value_or(0);
    result.txFailed = attrInt<quint32>(sta[NL80211_STA_INFO_TX_FAILED]).value_or(0);
    result.beaconLoss = attrInt<quint32>(sta[NL80211_STA_INFO_BEACON_LOSS]).value_or(0);
    result.connectedSeconds = attrInt<quint32>(sta[NL80211_STA_INFO_CONNECTED_TIME]).value_or(0);
}

std::optional<ChannelSurvey> Nl80211::Parse::surveyAttrs(nlattr **tb)
{
    nlattr *info[NL80211_SURVEY_INFO_MAX + 1];
    if (!tb[NL80211_ATTR_SURVEY_INFO] || nla_parse_nested(info, NL80211_SURVEY_INFO_MAX, tb[NL80211_ATTR_SURVEY_INFO], nullptr) < 0) {
        return std::nullopt;
    }
    const auto freq = attrInt<quint32>(info[NL80211_SURVEY_INFO_FREQUENCY]);
    if (!freq || *freq > 100000) {
        return std::nullopt;
    }
    ChannelSurvey survey;
    survey.freqMhz = int(*freq);
    survey.inUse = info[NL80211_SURVEY_INFO_IN_USE] != nullptr;
    // 0 dBm or more is not a noise floor but a driver that filled nothing in.
    if (const auto v = attrInt<qint8>(info[NL80211_SURVEY_INFO_NOISE]); v && *v < 0) {
        survey.noiseDbm = *v;
    }
    survey.timeMs = attrInt<quint64>(info[NL80211_SURVEY_INFO_TIME]);
    survey.busyMs = attrInt<quint64>(info[NL80211_SURVEY_INFO_TIME_BUSY]);
    survey.rxMs = attrInt<quint64>(info[NL80211_SURVEY_INFO_TIME_RX]);
    survey.txMs = attrInt<quint64>(info[NL80211_SURVEY_INFO_TIME_TX]);
    return survey;
}

QList<WifiInterface> Nl80211::interfaces(QString *error, bool ssidFromScan)
{
    GenlSocket &sock = sharedSocket();
    QList<WifiInterface> result;
    sock.request(
        NL80211_CMD_GET_INTERFACE,
        NLM_F_DUMP,
        0,
        [&result](nlattr **tb) {
            if (auto iface = Nl80211::Parse::interfaceAttrs(tb); iface && iface->iftype == NL80211_IFTYPE_STATION) {
                result << *iface;
            }
        },
        error);
    // Not every driver reports the SSID of the current connection here (SSQ-006);
    // take it from the associated BSS in the scan results, as "iw dev <if> link" does.
    for (auto &iface : result) {
        if (ssidFromScan && iface.ssid.isEmpty()) {
            iface.ssid = associatedSsid(iface.ifindex, iface.freqMhz == 0 ? &iface.freqMhz : nullptr);
        }
    }
    return result;
}

QString Nl80211::associatedSsid(int ifindex, int *freqMhz)
{
    const auto bsses = scanDump(ifindex);
    for (const auto &bss : bsses) {
        if (bss.associated) {
            if (freqMhz) {
                *freqMhz = bss.freqMhz;
            }
            return bss.ssid;
        }
    }
    return {};
}

QList<BssInfo> Nl80211::scanDump(int ifindex, QString *error)
{
    GenlSocket &sock = sharedSocket();
    QList<BssInfo> result;
    sock.request(
        NL80211_CMD_GET_SCAN,
        NLM_F_DUMP,
        ifindex,
        [&result](nlattr **tb) {
            if (auto bss = Nl80211::Parse::scanAttrs(tb)) {
                result << *bss;
            }
        },
        error);
    return result;
}

StationInfo Nl80211::station(int ifindex, QString *error)
{
    GenlSocket &sock = sharedSocket();
    StationInfo result;
    sock.request(
        NL80211_CMD_GET_STATION,
        NLM_F_DUMP,
        ifindex,
        [&result](nlattr **tb) {
            Nl80211::Parse::stationAttrs(tb, result);
        },
        error);
    return result;
}

QList<ChannelSurvey> Nl80211::channelSurveys(int ifindex, QString *error)
{
    GenlSocket &sock = sharedSocket();
    QList<ChannelSurvey> result;
    sock.request(
        NL80211_CMD_GET_SURVEY,
        NLM_F_DUMP,
        ifindex,
        [&result](nlattr **tb) {
            if (auto survey = Nl80211::Parse::surveyAttrs(tb)) {
                result << *survey;
            }
        },
        error);
    return result;
}

bool Nl80211::triggerScan(int ifindex, QString *error, bool *busy)
{
    GenlSocket &sock = sharedSocket();
    const bool ok = sock.request(NL80211_CMD_TRIGGER_SCAN, 0, ifindex, [](nlattr **) { }, error);
    if (busy) {
        *busy = !ok && sock.lastErrno() == EBUSY;
    }
    return ok;
}

// ---------------------------------------------------------------------------

Nl80211Monitor::Nl80211Monitor(QObject *parent)
    : QObject(parent)
{
}

Nl80211Monitor::~Nl80211Monitor()
{
    delete m_notifier;
    if (m_sock) {
        nl_socket_free(m_sock);
    }
}

bool Nl80211Monitor::isRunning() const
{
    return m_sock != nullptr;
}

bool Nl80211Monitor::start(QString *error)
{
    if (m_sock) {
        return true;
    }
    nl_sock *sk = nl_socket_alloc();
    if (!sk || genl_connect(sk) < 0) {
        if (sk) {
            nl_socket_free(sk);
        }
        if (error) {
            *error = i18n("Cannot connect to generic netlink");
        }
        return false;
    }
    for (const char *group : {"mlme", "scan"}) {
        const int id = genl_ctrl_resolve_grp(sk, "nl80211", group);
        if (id < 0 || nl_socket_add_membership(sk, id) < 0) {
            nl_socket_free(sk);
            if (error) {
                *error = i18n("Cannot join nl80211 multicast group %1", QLatin1String(group));
            }
            return false;
        }
    }
    nl_socket_disable_seq_check(sk);
    nl_socket_set_nonblocking(sk);
    nl_socket_modify_cb(sk, NL_CB_VALID, NL_CB_CUSTOM, &Nl80211Monitor::handleMessage, this);

    m_sock = sk;
    m_notifier = new QSocketNotifier(nl_socket_get_fd(sk), QSocketNotifier::Read, this);
    connect(m_notifier, &QSocketNotifier::activated, this, &Nl80211Monitor::readSocket);
    return true;
}

void Nl80211Monitor::drain()
{
    if (m_sock) {
        readSocket();
    }
}

void Nl80211Monitor::readSocket()
{
    // Drain everything that is pending; non-blocking socket returns -NLE_AGAIN when empty.
    bool lost = false;
    for (int i = 0; i < 64; ++i) {
        const int rc = nl_recvmsgs_default(m_sock);
        if (rc == -NLE_NOMEM) {
            lost = true; // ENOBUFS: the socket overflowed; what is left can still be read
        } else if (rc < 0) {
            break;
        }
    }
    dispatchPending();
    if (lost) {
        Q_EMIT eventsLost();
    }
}

void Nl80211Monitor::enqueue(Nl80211::Parse::EventKind kind, const MlmeEvent &event)
{
    if (kind != Nl80211::Parse::EventKind::None) {
        m_pending.append({kind, event});
    }
}

void Nl80211Monitor::dispatchPending()
{
    // A slot can end up here again through drain(): that call handles the rest
    // first, in order, and this loop then finds the list empty.
    while (!m_pending.isEmpty()) {
        const Pending next = m_pending.takeFirst();
        switch (next.kind) {
        case Nl80211::Parse::EventKind::ScanTriggered:
            Q_EMIT scanTriggered(next.event.ifindex);
            break;
        case Nl80211::Parse::EventKind::ScanResults:
            Q_EMIT scanResultsReady(next.event.ifindex);
            break;
        case Nl80211::Parse::EventKind::ScanAborted:
            Q_EMIT scanAborted(next.event.ifindex);
            break;
        case Nl80211::Parse::EventKind::Mlme:
            Q_EMIT mlmeEvent(next.event);
            break;
        case Nl80211::Parse::EventKind::None:
            break;
        }
    }
}

int Nl80211Monitor::handleMessage(nl_msg *msg, void *arg)
{
    auto *self = static_cast<Nl80211Monitor *>(arg);
    nlattr *tb[NL80211_ATTR_MAX + 1];
    const int cmd = Nl80211::Parse::genlAttributes(msg, tb);
    MlmeEvent ev;
    const auto kind = Nl80211::Parse::eventAttrs(cmd, tb, ev);
    self->enqueue(kind, ev);
    return NL_OK;
}

Nl80211::Parse::EventKind Nl80211::Parse::eventAttrs(int cmd, nlattr **tb, MlmeEvent &ev)
{
    const int ifindex = int(attrInt<quint32>(tb[NL80211_ATTR_IFINDEX]).value_or(0));

    ev.ifindex = ifindex;
    ev.timestampMs = QDateTime::currentMSecsSinceEpoch();
    ev.monotonicMs = monotonicMs();
    ev.bssid = attrMac(tb[NL80211_ATTR_MAC]);
    ev.timedOut = tb[NL80211_ATTR_TIMED_OUT] != nullptr;

    // Management frame layout: fc(2) dur(2) da(6) sa(6) bssid(6) seq(2) body...
    const QByteArray frame = attrBytes(tb[NL80211_ATTR_FRAME]);
    const auto *f = reinterpret_cast<const quint8 *>(frame.constData());
    auto frameU16 = [&](int off) -> int {
        if (frame.size() < off + 2) {
            return -1;
        }
        return int(f[off]) | (int(f[off + 1]) << 8);
    };
    // The frame came from the AP when its source address (SA) equals the BSSID;
    // a locally generated deauth/disassoc carries our own address as SA.
    auto frameFromAp = [&]() {
        return frame.size() >= 22 && std::memcmp(f + 10, f + 16, 6) == 0;
    };
    if (frame.size() >= 22 && ev.bssid.isEmpty()) {
        ev.bssid = macToString(f + 16);
    }

    switch (cmd) {
    case NL80211_CMD_TRIGGER_SCAN:
        return EventKind::ScanTriggered;
    case NL80211_CMD_NEW_SCAN_RESULTS:
        return EventKind::ScanResults;
    case NL80211_CMD_SCAN_ABORTED:
        return EventKind::ScanAborted;
    case NL80211_CMD_AUTHENTICATE:
        ev.type = MlmeEvent::Authenticate;
        ev.authAlgorithm = frameU16(24);
        ev.statusCode = frameU16(28);
        break;
    case NL80211_CMD_ASSOCIATE:
        ev.type = MlmeEvent::Associate;
        ev.statusCode = frameU16(26);
        break;
    case NL80211_CMD_CONNECT:
        ev.type = MlmeEvent::Connect;
        if (const auto v = attrInt<quint16>(tb[NL80211_ATTR_STATUS_CODE])) {
            ev.statusCode = *v;
        }
        break;
    case NL80211_CMD_ROAM:
        ev.type = MlmeEvent::Roam;
        ev.statusCode = 0;
        break;
    case NL80211_CMD_DISCONNECT:
        ev.type = MlmeEvent::Disconnect;
        if (const auto v = attrInt<quint16>(tb[NL80211_ATTR_REASON_CODE])) {
            ev.reasonCode = *v;
        }
        ev.byAp = tb[NL80211_ATTR_DISCONNECTED_BY_AP] != nullptr;
        break;
    case NL80211_CMD_DEAUTHENTICATE:
        ev.type = MlmeEvent::Deauthenticate;
        ev.reasonCode = frameU16(24);
        ev.byAp = frameFromAp();
        break;
    case NL80211_CMD_DISASSOCIATE:
        ev.type = MlmeEvent::Disassociate;
        ev.reasonCode = frameU16(24);
        ev.byAp = frameFromAp();
        break;
    case NL80211_CMD_PORT_AUTHORIZED:
        ev.type = MlmeEvent::PortAuthorized;
        break;
    case NL80211_CMD_CH_SWITCH_NOTIFY:
        ev.type = MlmeEvent::ChannelSwitch;
        if (const auto v = attrInt<quint32>(tb[NL80211_ATTR_WIPHY_FREQ])) {
            ev.statusCode = int(*v);
        }
        break;
    default:
        return EventKind::None;
    }
    return EventKind::Mlme;
}
