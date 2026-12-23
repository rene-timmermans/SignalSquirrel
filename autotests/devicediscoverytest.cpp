// SPDX-License-Identifier: GPL-3.0-or-later
#include "devicediscovery.h"
#include "devicescanner.h"

#include <QSignalSpy>
#include <QTest>

using namespace DeviceDiscovery;

namespace
{
void be16(QByteArray &out, quint16 v)
{
    out += char(v >> 8);
    out += char(v & 0xFF);
}

void name(QByteArray &out, const QString &dotted)
{
    for (const auto &label : dotted.split(QLatin1Char('.'))) {
        const QByteArray b = label.toUtf8();
        out += char(b.size());
        out += b;
    }
    out += '\0';
}

// Header of a response with the given record count.
QByteArray response(int answers)
{
    QByteArray p;
    be16(p, 0);
    be16(p, 0x8400);
    be16(p, 0);
    be16(p, quint16(answers));
    be16(p, 0);
    be16(p, 0);
    return p;
}

void record(QByteArray &p, const QByteArray &owner, quint16 type, const QByteArray &rdata)
{
    p += owner;
    be16(p, type);
    be16(p, 1);
    p += QByteArray(4, '\0'); // TTL
    be16(p, quint16(rdata.size()));
    p += rdata;
}

QByteArray encoded(const QString &dotted)
{
    QByteArray b;
    name(b, dotted);
    return b;
}

QByteArray netbiosEntry(const QByteArray &n, quint8 suffix, quint16 flags)
{
    QByteArray e = n.leftJustified(15, ' ');
    e += char(suffix);
    be16(e, flags);
    return e;
}
} // namespace

class DeviceDiscoveryTest : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void targets()
    {
        // /24: 254 hosts minus the own address.
        auto t = probeTargets(QHostAddress(QStringLiteral("192.168.1.10")), 24);
        QCOMPARE(t.size(), 253);
        QVERIFY(!t.contains(QHostAddress(QStringLiteral("192.168.1.0"))));
        QVERIFY(!t.contains(QHostAddress(QStringLiteral("192.168.1.255"))));
        QVERIFY(!t.contains(QHostAddress(QStringLiteral("192.168.1.10"))));
        // /16: limited to the aligned block of 1024 around the own address.
        t = probeTargets(QHostAddress(QStringLiteral("172.16.7.47")), 16);
        QCOMPARE(t.size(), 1023);
        QCOMPARE(t.first(), QHostAddress(QStringLiteral("172.16.4.0")));
        QCOMPARE(t.last(), QHostAddress(QStringLiteral("172.16.7.255")));
        QVERIFY(probeTargets(QHostAddress(QStringLiteral("::1")), 64).isEmpty());
        // /31 point to point: the other end is the only peer. /32 has none.
        QCOMPARE(probeTargets(QHostAddress(QStringLiteral("10.0.0.1")), 31), QList<QHostAddress>({QHostAddress(QStringLiteral("10.0.0.0"))}));
        QCOMPARE(probeTargets(QHostAddress(QStringLiteral("10.0.0.2")), 31), QList<QHostAddress>({QHostAddress(QStringLiteral("10.0.0.3"))}));
        QVERIFY(probeTargets(QHostAddress(QStringLiteral("10.0.0.1")), 32).isEmpty());
    }

    void arpTable()
    {
        const QByteArray table =
            "IP address       HW type     Flags       HW address            Mask     Device\n"
            "192.168.1.47      0x1         0x2         00:00:5E:00:53:2a     *        wlan0\n"
            "192.168.1.48      0x1         0x0         00:00:00:00:00:00     *        wlan0\n"
            "192.168.1.254     0x1         0x2         00:00:5e:00:53:01     *        eth0\n"
            "garbage\n"
            "192.168.1.9       0x1         0x2         not-a-mac             *        wlan0\n";
        const auto entries = parseArpTable(table, QStringLiteral("wlan0"));
        QCOMPARE(entries.size(), 1);
        QCOMPARE(entries.first().address, QHostAddress(QStringLiteral("192.168.1.47")));
        QCOMPARE(entries.first().mac, QStringLiteral("00:00:5e:00:53:2a"));
    }

    void gateway()
    {
        const QByteArray table =
            "Iface\tDestination\tGateway \tFlags\tRefCnt\tUse\tMetric\tMask\t\tMTU\tWindow\tIRTT\n"
            "eth0\t00000000\t0101A8C0\t0003\t0\t0\t100\t00000000\t0\t0\t0\n"
            "wlan0\t0001A8C0\t00000000\t0001\t0\t0\t600\t00FFFFFF\t0\t0\t0\n"
            "wlan0\t00000000\tFE01A8C0\t0003\t0\t0\t600\t00000000\t0\t0\t0\n";
        QCOMPARE(parseDefaultGateway(table, QStringLiteral("wlan0")), QHostAddress(QStringLiteral("192.168.1.254")));
        QCOMPARE(parseDefaultGateway(table, QStringLiteral("eth0")), QHostAddress(QStringLiteral("192.168.1.1")));
        QVERIFY(parseDefaultGateway(table, QStringLiteral("wlan1")).isNull());
    }

    void oui()
    {
        OuiDatabase db;
        db.parse(
            "OUI/MA-L                                                    Organization\n"
            "28-6F-B9   (hex)\t\tNokia Shanghai Bell Co., Ltd.\n"
            "286FB9     (base 16)\t\tNokia Shanghai Bell Co., Ltd.\n"
            "\t\t\t\tNo.388 Ning Qiao Road\n"
            "0011D8     (base 16)\t\tASUSTek COMPUTER INC.\r\n"
            "001132     (base 16)\t\tSynology Incorporated\n");
        QCOMPARE(db.vendor(QStringLiteral("28:6f:b9:00:00:01")), QStringLiteral("Nokia Shanghai Bell"));
        QCOMPARE(db.vendor(QStringLiteral("00:11:d8:aa:bb:cc")), QStringLiteral("ASUSTek COMPUTER"));
        QCOMPARE(db.vendor(QStringLiteral("00:11:32:aa:bb:cc")), QStringLiteral("Synology Incorporated"));
        QVERIFY(db.vendor(QStringLiteral("02:00:00:00:00:00")).isEmpty());
        QVERIFY(db.vendor(QStringLiteral("zz")).isEmpty());

        QVERIFY(isRandomMac(QStringLiteral("da:a1:19:00:00:01")));
        QVERIFY(!isRandomMac(QStringLiteral("00:11:32:aa:bb:cc")));
    }

    void netbios()
    {
        const QByteArray request = netbiosStatusRequest(7);
        QCOMPARE(request.size(), 50);
        QCOMPARE(request.mid(12, 3),
                 QByteArray("\x20"
                            "CK"));

        QByteArray reply = response(1);
        name(reply, QStringLiteral("CKAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA"));
        be16(reply, 0x21);
        be16(reply, 1);
        reply += QByteArray(4, '\0');
        QByteArray rdata;
        rdata += char(2);
        rdata += netbiosEntry("WORKGROUP", 0x00, 0x8400); // group name: skipped
        rdata += netbiosEntry("DESKTOP-K3Y9", 0x00, 0x0400);
        rdata += QByteArray(46, '\0');
        be16(reply, quint16(rdata.size()));
        reply += rdata;
        QCOMPARE(parseNetbiosStatus(reply), QStringLiteral("DESKTOP-K3Y9"));

        // Truncated anywhere: no name, no crash.
        for (int i = 0; i < reply.size(); ++i) {
            QVERIFY(parseNetbiosStatus(reply.left(i)).isEmpty());
        }
        QVERIFY(parseNetbiosStatus(request).isEmpty()); // a query, not a reply
    }

    void onlyAnswersToOurQuestionsCount()
    {
        // Anyone on the network can send packets to a running scan.
        const QHostAddress own(QStringLiteral("192.168.1.10"));
        const QList<QHostAddress> targets{QHostAddress(QStringLiteral("192.168.1.1")), QHostAddress(QStringLiteral("192.168.1.2"))};
        const ReplyFilter filter(own, 24, targets, 0xFFFF);
        QCOMPARE(filter.transactionId(0), quint16(0xFFFF));
        QCOMPARE(filter.transactionId(1), quint16(0)); // wraps
        const auto reply = [](quint16 id) {
            QByteArray p;
            be16(p, id);
            p += QByteArray(10, '\0');
            return p;
        };
        QCOMPARE(netbiosTransactionId(netbiosStatusRequest(0x1234)), 0x1234);
        QCOMPARE(netbiosTransactionId("x"), -1);
        QVERIFY(filter.acceptsNetbios(targets.at(0), reply(0xFFFF)));
        QVERIFY(filter.acceptsNetbios(QHostAddress(QStringLiteral("::ffff:192.168.1.2")), reply(0)));
        QVERIFY(!filter.acceptsNetbios(targets.at(0), reply(0))); // the ID of another address
        QVERIFY(!filter.acceptsNetbios(targets.at(0), QByteArray()));
        QVERIFY(!filter.acceptsNetbios(QHostAddress(QStringLiteral("192.168.1.3")), reply(0xFFFF))); // never asked
        QVERIFY(!filter.acceptsNetbios(QHostAddress(QStringLiteral("2001:db8::1")), reply(0xFFFF)));

        QVERIFY(filter.acceptsMdns(QHostAddress(QStringLiteral("192.168.1.77"))));
        QVERIFY(!filter.acceptsMdns(QHostAddress(QStringLiteral("192.168.2.77"))));
        QVERIFY(!filter.acceptsMdns(QHostAddress(QStringLiteral("2001:db8::1"))));
        QVERIFY(!ReplyFilter().acceptsMdns(QHostAddress(QStringLiteral("192.168.1.77")))); // no scan yet
    }

    void namesFromDnsAreCleaned()
    {
        QCOMPARE(cleanText(QStringLiteral("host\u202Egpj.example")), QStringLiteral("host?gpj.example"));
        QCOMPARE(cleanText(QString(500, QLatin1Char('a'))).size(), 128);
    }

    void mdns()
    {
        QByteArray p = response(5);
        // PTR _googlecast._tcp.local -> instance, the instance name compressed.
        const QByteArray service = encoded(QStringLiteral("_googlecast._tcp.local"));
        const int serviceOffset = int(p.size());
        QByteArray instance;
        instance += char(17);
        instance += "Chromecast-a1b2c3";
        instance += char(0xC0);
        instance += char(serviceOffset);
        record(p, service, 12, instance);
        // TXT with the friendly name and model.
        QByteArray txt;
        for (const QByteArray &entry : {QByteArray("id=123"), QByteArray("md=Chromecast"), QByteArray("fn=Woonkamer TV"), QByteArray("noequals")}) {
            txt += char(entry.size());
            txt += entry;
        }
        record(p, encoded(QStringLiteral("Chromecast-a1b2c3._googlecast._tcp.local")), 16, txt);
        // SRV to the host, A for the host.
        QByteArray srv(6, '\0');
        srv += encoded(QStringLiteral("a1b2c3.local"));
        record(p, encoded(QStringLiteral("Chromecast-a1b2c3._googlecast._tcp.local")), 33, srv);
        record(p, encoded(QStringLiteral("a1b2c3.local")), 1, QByteArray("\xc0\xa8\x00\x05", 4));
        // Service enumeration.
        record(p, encoded(QStringLiteral("_services._dns-sd._udp.local")), 12, encoded(QStringLiteral("_androidtvremote2._tcp.local")));

        MdnsInfo info;
        QVERIFY(parseMdnsReply(p, info));
        QCOMPARE(info.friendlyName, QStringLiteral("Woonkamer TV"));
        QCOMPARE(info.model, QStringLiteral("Chromecast"));
        QCOMPARE(info.host, QStringLiteral("a1b2c3"));
        QCOMPARE(info.services, QStringList({QStringLiteral("_googlecast._tcp"), QStringLiteral("_androidtvremote2._tcp")}));

        NetworkDevice d;
        d.friendlyName = info.friendlyName;
        d.model = info.model;
        d.services = info.services;
        QCOMPARE(classify(d), DeviceKind::Media);

        // Reverse lookup answer.
        QByteArray r = response(1);
        record(r, encoded(reverseName(QHostAddress(QStringLiteral("192.168.0.5")))), 12, encoded(QStringLiteral("Brother-HL.local")));
        MdnsInfo reverse;
        QVERIFY(parseMdnsReply(r, reverse));
        QCOMPARE(reverse.host, QStringLiteral("Brother-HL"));
        QCOMPARE(reverseName(QHostAddress(QStringLiteral("192.168.0.5"))), QStringLiteral("5.0.168.192.in-addr.arpa"));

        // Truncations and a pointer loop are rejected without reading out of bounds.
        for (int i = 0; i < p.size(); ++i) {
            MdnsInfo partial;
            parseMdnsReply(p.left(i), partial);
        }
        QByteArray loop = response(1);
        loop += char(0xC0);
        loop += char(12); // points at itself
        MdnsInfo none;
        QVERIFY(!parseMdnsReply(loop, none));
        QVERIFY(!parseMdnsReply(mdnsQuery({{QStringLiteral("_ipp._tcp.local"), 12}}), none)); // a query
    }

    void mdnsInstanceNames()
    {
        // An Avahi workstation with its MAC in brackets, and an emoji name.
        auto instanceName = [](const QString &type, const QString &label) {
            QByteArray p = response(1);
            record(p, encoded(type), 12, encoded(label + u'.' + type));
            MdnsInfo info;
            parseMdnsReply(p, info);
            return info.friendlyName;
        };
        QCOMPARE(instanceName(QStringLiteral("_workstation._tcp.local"), QStringLiteral("office-pc [02:11:22:33:44:55]")), QStringLiteral("office-pc"));
        QCOMPARE(instanceName(QStringLiteral("_googlecast._tcp.local"), QStringLiteral("\U0001F4FA Living Room")), QStringLiteral("\U0001F4FA Living Room"));
        QCOMPARE(instanceName(QStringLiteral("_googlecast._tcp.local"), QStringLiteral("Bad\u0007Name")), QStringLiteral("Bad?Name"));
    }

    void classification_data()
    {
        QTest::addColumn<QString>("vendor");
        QTest::addColumn<QString>("name");
        QTest::addColumn<QString>("model");
        QTest::addColumn<QString>("service");
        QTest::addColumn<int>("kind");
        QTest::newRow("iphone model") << "Apple" << "" << "iPhone15,2" << "" << int(DeviceKind::Phone);
        QTest::newRow("macbook model") << "Apple" << "" << "MacBookPro18,1" << "" << int(DeviceKind::Computer);
        QTest::newRow("printer service") << "" << "" << "" << "_ipp._tcp" << int(DeviceKind::Printer);
        QTest::newRow("brother vendor") << "Brother Industries" << "" << "" << "" << int(DeviceKind::Printer);
        QTest::newRow("synology") << "Synology Incorporated" << "" << "" << "" << int(DeviceKind::Nas);
        QTest::newRow("galaxy tab") << "Samsung Electronics" << "Galaxy-Tab-S9" << "" << "" << int(DeviceKind::Tablet);
        QTest::newRow("galaxy phone") << "" << "Galaxy-S24" << "" << "" << int(DeviceKind::Phone);
        QTest::newRow("galaxy book") << "Samsung Electronics" << "Galaxy-Book4-Pro" << "" << "" << int(DeviceKind::Computer);
        QTest::newRow("intel") << "Intel Corporate" << "" << "" << "" << int(DeviceKind::Computer);
        QTest::newRow("intelbras is not intel") << "Intelbras" << "" << "" << "" << int(DeviceKind::Unknown);
        QTest::newRow("samsung name") << "" << "S25-van-Sam" << "" << "" << int(DeviceKind::Phone);
        QTest::newRow("samsung fe") << "" << "S20-FE-van-Alex" << "" << "" << int(DeviceKind::Phone);
        QTest::newRow("not a model") << "" << "AS250-backup" << "" << "" << int(DeviceKind::Unknown);
        QTest::newRow("motorola") << "Motorola Mobility LLC, a Lenovo Company" << "" << "" << "" << int(DeviceKind::Phone);
        QTest::newRow("ps5") << "" << "PS5-123" << "" << "" << int(DeviceKind::GameConsole);
        QTest::newRow("espressif") << "Espressif" << "" << "" << "" << int(DeviceKind::SmartHome);
        QTest::newRow("ring") << "Ring" << "" << "" << "" << int(DeviceKind::Camera);
        QTest::newRow("spring is not ring") << "Spring Technologies" << "" << "" << "" << int(DeviceKind::Unknown);
        QTest::newRow("windows pc") << "" << "DESKTOP-K3Y9" << "" << "" << int(DeviceKind::Computer);
        QTest::newRow("ubiquiti") << "Ubiquiti" << "" << "" << "" << int(DeviceKind::NetworkEquipment);
        QTest::newRow("nothing") << "" << "" << "" << "" << int(DeviceKind::Unknown);
    }

    void classification()
    {
        QFETCH(QString, vendor);
        QFETCH(QString, name);
        QFETCH(QString, model);
        QFETCH(QString, service);
        QFETCH(int, kind);
        NetworkDevice d;
        d.vendor = vendor;
        d.mdnsHost = name;
        d.model = model;
        if (!service.isEmpty()) {
            d.services << service;
        }
        QCOMPARE(int(classify(d)), kind);
        d.gateway = true;
        QCOMPARE(classify(d), DeviceKind::Router);
    }

    void displayName()
    {
        NetworkDevice d;
        QVERIFY(d.displayName().isEmpty());
        d.dnsName = QStringLiteral("host.office.example");
        QCOMPARE(d.displayName(), QStringLiteral("host"));
        d.netbiosName = QStringLiteral("HOST");
        QCOMPARE(d.displayName(), QStringLiteral("HOST"));
        d.friendlyName = QStringLiteral("Woonkamer TV");
        QCOMPARE(d.displayName(), QStringLiteral("Woonkamer TV"));
    }

    // Optional: SSQ_LIVE_DEVICES=<interface> scans that network for real.
    void liveScan()
    {
        const QString iface = qEnvironmentVariable("SSQ_LIVE_DEVICES");
        if (iface.isEmpty()) {
            QSKIP("set SSQ_LIVE_DEVICES=<interface> to scan a real network");
        }
        DeviceScanner scanner;
        QSignalSpy finished(&scanner, &DeviceScanner::finished);
        QString error;
        QVERIFY2(scanner.start(iface, &error), qPrintable(error));
        QVERIFY(finished.wait(30000));
        const auto devices = scanner.devices();
        QVERIFY(!devices.isEmpty());
        for (const auto &d : devices) {
            qInfo().noquote() << d.address.toString().leftJustified(15) << d.mac << deviceKindName(d.kind).leftJustified(18) << d.displayName() << "|"
                              << d.vendor << "|" << d.model << d.services.join(QLatin1Char(','));
        }
    }
};

QTEST_GUILESS_MAIN(DeviceDiscoveryTest)
#include "devicediscoverytest.moc"
