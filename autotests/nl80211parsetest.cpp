// SPDX-License-Identifier: GPL-3.0-or-later
#include "nl80211.h"
#include "testhelpers.h"

#include <QTest>

#include <linux/nl80211.h>
#include <netlink/genl/genl.h>

#include <algorithm>

namespace
{
const quint8 ApMac[6] = {0x02, 0x11, 0x22, 0x33, 0x44, 0x55};

struct Message {
    explicit Message(quint8 cmd)
    {
        msg = nlmsg_alloc();
        genlmsg_put(msg, 0, 0, 0x1c, 0, 0, cmd, 0);
    }
    ~Message()
    {
        nlmsg_free(msg);
    }
    int parse()
    {
        return Nl80211::Parse::genlAttributes(msg, tb);
    }
    nl_msg *msg;
    nlattr *tb[NL80211_ATTR_MAX + 1];
};
} // namespace

class Nl80211ParseTest : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void interfaceReply()
    {
        Message m(NL80211_CMD_NEW_INTERFACE);
        nla_put_u32(m.msg, NL80211_ATTR_IFINDEX, 7);
        nla_put_string(m.msg, NL80211_ATTR_IFNAME, "wlan0");
        nla_put_u32(m.msg, NL80211_ATTR_IFTYPE, NL80211_IFTYPE_STATION);
        nla_put(m.msg, NL80211_ATTR_MAC, 6, ApMac);
        nla_put(m.msg, NL80211_ATTR_SSID, 3, "Lab");
        nla_put_u32(m.msg, NL80211_ATTR_WIPHY_FREQ, 5180);
        m.parse();
        const auto iface = Nl80211::Parse::interfaceAttrs(m.tb);
        QVERIFY(iface);
        QCOMPARE(iface->ifindex, 7);
        QCOMPARE(iface->name, QStringLiteral("wlan0"));
        QCOMPARE(iface->iftype, int(NL80211_IFTYPE_STATION));
        QCOMPARE(iface->mac, QStringLiteral("02:11:22:33:44:55"));
        QCOMPARE(iface->ssid, QStringLiteral("Lab"));
        QCOMPARE(iface->freqMhz, 5180);
    }

    void interfaceWithoutIndexIsRejected()
    {
        Message m(NL80211_CMD_NEW_INTERFACE);
        nla_put_string(m.msg, NL80211_ATTR_IFNAME, "wlan0");
        m.parse();
        QVERIFY(!Nl80211::Parse::interfaceAttrs(m.tb));
    }

    void scanResult()
    {
        Message m(NL80211_CMD_NEW_SCAN_RESULTS);
        nla_put_u32(m.msg, NL80211_ATTR_IFINDEX, 7);
        nlattr *bss = nla_nest_start(m.msg, NL80211_ATTR_BSS);
        nla_put(m.msg, NL80211_BSS_BSSID, 6, ApMac);
        nla_put_u32(m.msg, NL80211_BSS_FREQUENCY, 2437);
        nla_put_u32(m.msg, NL80211_BSS_SIGNAL_MBM, quint32(-6150));
        nla_put_u32(m.msg, NL80211_BSS_SEEN_MS_AGO, 1200);
        nla_put_u32(m.msg, NL80211_BSS_STATUS, NL80211_BSS_STATUS_ASSOCIATED);
        nla_put_u16(m.msg, NL80211_BSS_CAPABILITY, 1 << 4);
        const QByteArray ies = ie(0, {'L', 'a', 'b'}) + rsnIe({2, 4}) + ie(54, {0x34, 0x12, 0x00}) + ie(70, {0x02, 0, 0, 0, 0});
        nla_put(m.msg, NL80211_BSS_INFORMATION_ELEMENTS, int(ies.size()), ies.constData());
        nla_nest_end(m.msg, bss);
        QCOMPARE(m.parse(), int(NL80211_CMD_NEW_SCAN_RESULTS));

        const auto info = Nl80211::Parse::scanAttrs(m.tb);
        QVERIFY(info);
        QCOMPARE(info->bssid, QStringLiteral("02:11:22:33:44:55"));
        QCOMPARE(info->freqMhz, 2437);
        QCOMPARE(info->channel, 6);
        QCOMPARE(info->signalDbm, -61.5);
        QCOMPARE(info->seenMsAgo, 1200);
        QVERIFY(info->associated);
        QVERIFY(info->privacy);
        QCOMPARE(info->ssid, QStringLiteral("Lab"));
        QVERIFY(info->ft());
        QVERIFY(info->rrmNeighborReport);
    }

    void scanResultFallsBackToBeaconIes()
    {
        Message m(NL80211_CMD_NEW_SCAN_RESULTS);
        nlattr *bss = nla_nest_start(m.msg, NL80211_ATTR_BSS);
        nla_put(m.msg, NL80211_BSS_BSSID, 6, ApMac);
        const QByteArray ies = ie(0, {'B'});
        nla_put(m.msg, NL80211_BSS_BEACON_IES, int(ies.size()), ies.constData());
        nla_nest_end(m.msg, bss);
        m.parse();
        const auto info = Nl80211::Parse::scanAttrs(m.tb);
        QVERIFY(info);
        QCOMPARE(info->ssid, QStringLiteral("B"));
    }

    void survey()
    {
        Message m(NL80211_CMD_NEW_SURVEY_RESULTS);
        nlattr *info = nla_nest_start(m.msg, NL80211_ATTR_SURVEY_INFO);
        nla_put_u32(m.msg, NL80211_SURVEY_INFO_FREQUENCY, 2437);
        nla_put_u8(m.msg, NL80211_SURVEY_INFO_NOISE, quint8(qint8(-92)));
        nla_put_flag(m.msg, NL80211_SURVEY_INFO_IN_USE);
        nla_put_u64(m.msg, NL80211_SURVEY_INFO_TIME, 5000000000ULL);
        nla_put_u64(m.msg, NL80211_SURVEY_INFO_TIME_BUSY, 1200);
        nla_put_u32(m.msg, NL80211_SURVEY_INFO_TIME_RX, 7); // too short for a counter
        nla_nest_end(m.msg, info);
        m.parse();
        const auto s = Nl80211::Parse::surveyAttrs(m.tb);
        QVERIFY(s);
        QCOMPARE(s->freqMhz, 2437);
        QVERIFY(s->inUse);
        QCOMPARE(s->noiseDbm.value_or(0), -92);
        QCOMPARE(s->timeMs.value_or(0), quint64(5000000000ULL));
        QCOMPARE(s->busyMs.value_or(0), quint64(1200));
        QVERIFY(!s->rxMs);
        QVERIFY(!s->txMs);
    }

    void surveyWithoutFrequencyIsRejected()
    {
        Message m(NL80211_CMD_NEW_SURVEY_RESULTS);
        m.parse();
        QVERIFY(!Nl80211::Parse::surveyAttrs(m.tb));
        nlattr *info = nla_nest_start(m.msg, NL80211_ATTR_SURVEY_INFO);
        nla_put_u8(m.msg, NL80211_SURVEY_INFO_NOISE, 0);
        nla_nest_end(m.msg, info);
        m.parse();
        QVERIFY(!Nl80211::Parse::surveyAttrs(m.tb));
    }

    void station()
    {
        Message m(NL80211_CMD_NEW_STATION);
        nla_put(m.msg, NL80211_ATTR_MAC, 6, ApMac);
        nlattr *sta = nla_nest_start(m.msg, NL80211_ATTR_STA_INFO);
        nla_put_u8(m.msg, NL80211_STA_INFO_SIGNAL, quint8(qint8(-55)));
        nla_put_u8(m.msg, NL80211_STA_INFO_SIGNAL_AVG, quint8(qint8(-57)));
        nlattr *rate = nla_nest_start(m.msg, NL80211_STA_INFO_TX_BITRATE);
        nla_put_u32(m.msg, NL80211_RATE_INFO_BITRATE32, 8667);
        nla_put_flag(m.msg, NL80211_RATE_INFO_80_MHZ_WIDTH);
        nla_put_u8(m.msg, NL80211_RATE_INFO_VHT_MCS, 9);
        nla_put_u8(m.msg, NL80211_RATE_INFO_VHT_NSS, 2);
        nla_nest_end(m.msg, rate);
        nlattr *rx = nla_nest_start(m.msg, NL80211_STA_INFO_RX_BITRATE);
        nla_put_u16(m.msg, NL80211_RATE_INFO_BITRATE, 1300);
        nla_put_u8(m.msg, NL80211_RATE_INFO_MCS, 15); // HT: two streams, MCS 7
        nla_put_flag(m.msg, NL80211_RATE_INFO_40_MHZ_WIDTH);
        nla_nest_end(m.msg, rx);
        nla_put_u32(m.msg, NL80211_STA_INFO_TX_PACKETS, 1000);
        nla_put_u32(m.msg, NL80211_STA_INFO_TX_RETRIES, 42);
        nla_put_u32(m.msg, NL80211_STA_INFO_BEACON_LOSS, 3);
        nla_nest_end(m.msg, sta);
        m.parse();
        StationInfo st;
        Nl80211::Parse::stationAttrs(m.tb, st);
        QVERIFY(st.valid);
        QCOMPARE(st.bssid, QStringLiteral("02:11:22:33:44:55"));
        QCOMPARE(st.signalDbm, -55.0);
        QCOMPARE(st.signalAvgDbm, -57.0);
        QCOMPARE(st.txBitrateMbps, 866.7);
        QCOMPARE(st.txRate.mode, LinkRate::VHT);
        QCOMPARE(st.txRate.mcs, 9);
        QCOMPARE(st.txRate.nss, 2);
        QCOMPARE(st.txRate.widthMhz, 80);
        QCOMPARE(st.rxRate.mode, LinkRate::HT);
        QCOMPARE(st.rxRate.mcs, 7);
        QCOMPARE(st.rxRate.nss, 2);
        QCOMPARE(st.rxRate.widthMhz, 40);
        QCOMPARE(st.rxBitrateMbps, 130.0);
        QCOMPARE(st.txPackets, 1000u);
        QCOMPARE(st.txRetries, 42u);
        QCOMPARE(st.beaconLoss, 3u);
    }

    void authenticateEventCarriesAlgorithm()
    {
        Message m(NL80211_CMD_AUTHENTICATE);
        nla_put_u32(m.msg, NL80211_ATTR_IFINDEX, 7);
        quint8 frame[30] = {0xb0, 0x00};
        memcpy(frame + 16, ApMac, 6);
        frame[24] = 2; // FT
        frame[26] = 2; // transaction sequence
        frame[28] = 0; // status
        nla_put(m.msg, NL80211_ATTR_FRAME, sizeof(frame), frame);
        const int cmd = m.parse();
        MlmeEvent ev;
        QCOMPARE(Nl80211::Parse::eventAttrs(cmd, m.tb, ev), Nl80211::Parse::EventKind::Mlme);
        QCOMPARE(ev.type, MlmeEvent::Authenticate);
        QCOMPARE(ev.ifindex, 7);
        QCOMPARE(ev.bssid, QStringLiteral("02:11:22:33:44:55"));
        QCOMPARE(ev.authAlgorithm, 2);
        QCOMPARE(ev.statusCode, 0);
    }

    void deauthDirection()
    {
        const quint8 own[6] = {0x02, 0xaa, 0xbb, 0xcc, 0xdd, 0xee};
        for (const bool fromAp : {true, false}) {
            Message m(NL80211_CMD_DEAUTHENTICATE);
            nla_put_u32(m.msg, NL80211_ATTR_IFINDEX, 7);
            quint8 frame[26] = {0xc0, 0x00};
            memcpy(frame + 4, fromAp ? own : ApMac, 6); // DA
            memcpy(frame + 10, fromAp ? ApMac : own, 6); // SA
            memcpy(frame + 16, ApMac, 6); // BSSID
            frame[24] = 3; // reason: leaving
            nla_put(m.msg, NL80211_ATTR_FRAME, sizeof(frame), frame);
            const int cmd = m.parse();
            MlmeEvent ev;
            QCOMPARE(Nl80211::Parse::eventAttrs(cmd, m.tb, ev), Nl80211::Parse::EventKind::Mlme);
            QCOMPARE(ev.type, MlmeEvent::Deauthenticate);
            QCOMPARE(ev.reasonCode, 3);
            QCOMPARE(ev.byAp, fromAp);
            QCOMPARE(ev.bssid, QStringLiteral("02:11:22:33:44:55"));
        }
    }

    // SSQ-004: attributes shorter than their type must not be read past.
    void shortAttributesAreIgnored()
    {
        Message m(NL80211_CMD_NEW_INTERFACE);
        const quint8 half[2] = {7, 0};
        nla_put(m.msg, NL80211_ATTR_IFINDEX, 2, half); // u32 with 2 bytes
        nla_put(m.msg, NL80211_ATTR_IFNAME, 5, "wlan0"); // not NUL terminated
        nla_put(m.msg, NL80211_ATTR_MAC, 3, ApMac); // MAC with 3 bytes
        m.parse();
        QVERIFY(!Nl80211::Parse::interfaceAttrs(m.tb)); // no usable ifindex

        Message ev(NL80211_CMD_CONNECT);
        nla_put_u32(ev.msg, NL80211_ATTR_IFINDEX, 7);
        nla_put(ev.msg, NL80211_ATTR_MAC, 3, ApMac);
        nla_put(ev.msg, NL80211_ATTR_STATUS_CODE, 1, half);
        const int cmd = ev.parse();
        MlmeEvent e;
        QCOMPARE(Nl80211::Parse::eventAttrs(cmd, ev.tb, e), Nl80211::Parse::EventKind::Mlme);
        QVERIFY(e.bssid.isEmpty());
        QCOMPARE(e.statusCode, -1);

        Message name(NL80211_CMD_NEW_INTERFACE);
        nla_put_u32(name.msg, NL80211_ATTR_IFINDEX, 7);
        nla_put(name.msg, NL80211_ATTR_IFNAME, 5, "wlan0");
        name.parse();
        QCOMPARE(Nl80211::Parse::interfaceAttrs(name.tb)->name, QStringLiteral("wlan0"));
    }

    void disconnectEvent()
    {
        Message m(NL80211_CMD_DISCONNECT);
        nla_put_u32(m.msg, NL80211_ATTR_IFINDEX, 7);
        nla_put_u16(m.msg, NL80211_ATTR_REASON_CODE, 8);
        nla_put_flag(m.msg, NL80211_ATTR_DISCONNECTED_BY_AP);
        const int cmd = m.parse();
        MlmeEvent ev;
        QCOMPARE(Nl80211::Parse::eventAttrs(cmd, m.tb, ev), Nl80211::Parse::EventKind::Mlme);
        QCOMPARE(ev.type, MlmeEvent::Disconnect);
        QCOMPARE(ev.reasonCode, 8);
        QVERIFY(ev.byAp);
    }

    void messageThatIsTooShortHasNoAttributes()
    {
        Message m(NL80211_CMD_NEW_SCAN_RESULTS);
        nla_put_u32(m.msg, NL80211_ATTR_IFINDEX, 9);
        std::fill_n(m.tb, NL80211_ATTR_MAX + 1, reinterpret_cast<nlattr *>(quintptr(1)));
        nlmsg_hdr(m.msg)->nlmsg_len = NLMSG_HDRLEN + 1; // less than a generic netlink header
        QCOMPARE(m.parse(), int(NL80211_CMD_UNSPEC));
        QVERIFY(std::all_of(std::begin(m.tb), std::end(m.tb), [](const nlattr *a) {
            return a == nullptr;
        }));
    }

    void notificationsStayInOrder()
    {
        // A slot that starts a scan reads the socket again. What was already
        // read is then handled first, and every notification only once.
        class Monitor : public Nl80211Monitor
        {
        public:
            using Nl80211Monitor::dispatchPending;
            using Nl80211Monitor::enqueue;
        } monitor;
        using Kind = Nl80211::Parse::EventKind;
        QStringList seen;
        connect(&monitor, &Nl80211Monitor::scanResultsReady, this, [&](int ifindex) {
            seen << QStringLiteral("results %1").arg(ifindex);
            if (ifindex == 1) {
                MlmeEvent later;
                later.ifindex = 3;
                monitor.enqueue(Kind::ScanTriggered, later); // as drain() inside the slot does
                monitor.dispatchPending();
            }
        });
        connect(&monitor, &Nl80211Monitor::scanTriggered, this, [&](int ifindex) {
            seen << QStringLiteral("triggered %1").arg(ifindex);
        });
        connect(&monitor, &Nl80211Monitor::mlmeEvent, this, [&](const MlmeEvent &e) {
            seen << QStringLiteral("mlme %1").arg(e.ifindex);
        });
        MlmeEvent e;
        e.ifindex = 1;
        monitor.enqueue(Kind::ScanResults, e);
        e.ifindex = 2;
        monitor.enqueue(Kind::Mlme, e);
        monitor.enqueue(Kind::None, e);
        QVERIFY(seen.isEmpty()); // nothing runs inside libnl
        monitor.dispatchPending();
        QCOMPARE(seen, (QStringList{QStringLiteral("results 1"), QStringLiteral("mlme 2"), QStringLiteral("triggered 3")}));
    }

    void scanNotifications()
    {
        {
            Message m(NL80211_CMD_NEW_SCAN_RESULTS);
            nla_put_u32(m.msg, NL80211_ATTR_IFINDEX, 9);
            const int cmd = m.parse();
            MlmeEvent ev;
            QCOMPARE(Nl80211::Parse::eventAttrs(cmd, m.tb, ev), Nl80211::Parse::EventKind::ScanResults);
            QCOMPARE(ev.ifindex, 9);
        }
        {
            Message m(NL80211_CMD_TRIGGER_SCAN);
            nla_put_u32(m.msg, NL80211_ATTR_IFINDEX, 9);
            const int cmd = m.parse();
            MlmeEvent ev;
            QCOMPARE(Nl80211::Parse::eventAttrs(cmd, m.tb, ev), Nl80211::Parse::EventKind::ScanTriggered);
            QCOMPARE(ev.ifindex, 9);
        }
        {
            Message m(NL80211_CMD_GET_WIPHY);
            const int cmd = m.parse();
            MlmeEvent ev;
            QCOMPARE(Nl80211::Parse::eventAttrs(cmd, m.tb, ev), Nl80211::Parse::EventKind::None);
        }
    }
};

QTEST_GUILESS_MAIN(Nl80211ParseTest)
#include "nl80211parsetest.moc"
