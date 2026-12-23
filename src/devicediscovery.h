// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QHash>
#include <QHostAddress>
#include <QList>
#include <QString>
#include <QStringList>

// Parsing and classification for the Devices page. Everything here works on
// plain bytes, so it can be unit tested and fuzzed; the sockets live in
// DeviceScanner.

enum class DeviceKind {
    Unknown,
    Router,
    NetworkEquipment,
    Computer,
    Phone,
    Tablet,
    Printer,
    Media, // TV, streaming stick
    Speaker,
    Nas,
    Camera,
    GameConsole,
    SmartHome,
};

QString deviceKindName(DeviceKind kind);
QString deviceKindIcon(DeviceKind kind);

struct NetworkDevice {
    QHostAddress address;
    QString mac; // lower case, colon separated
    QString vendor;
    bool randomMac = false; // locally administered: a private (random) address
    bool gateway = false;
    bool self = false;

    QString dnsName; // reverse DNS
    QString netbiosName;
    QString mdnsHost; // "name.local" without ".local"
    QString friendlyName; // from mDNS service instances or TXT "fn"
    QString model; // TXT "md", "model", "ty"
    QStringList services; // "_ipp._tcp" and so on

    DeviceKind kind = DeviceKind::Unknown;

    // Best name to show: friendly name, mDNS, NetBIOS, DNS; empty if none.
    QString displayName() const;
};

namespace DeviceDiscovery
{
// Addresses to probe: the hosts of the subnet of address/prefix, at most
// maxHosts, taken from the aligned block around address when the subnet is
// larger. Network, broadcast and the own address are left out.
QList<QHostAddress> probeTargets(const QHostAddress &address, int prefixLength, int maxHosts = 1024);

// Which answers belong to a scan. Anyone can send to the sockets of a running
// scan, so only answers that match a question are used.
class ReplyFilter
{
public:
    // Devices kept from mDNS answers alone; the ARP table adds the real ones.
    static constexpr int MaxDevices = 2048;

    ReplyFilter() = default;
    // firstId: transaction ID of the request to targets[0], the next target
    // gets the next one.
    ReplyFilter(const QHostAddress &own, int prefixLength, const QList<QHostAddress> &targets, quint16 firstId);

    // The transaction ID of the NetBIOS request to targets[index].
    quint16 transactionId(qsizetype index) const;
    // An answer from an address that was asked, with the ID it was asked with.
    bool acceptsNetbios(const QHostAddress &sender, const QByteArray &reply) const;
    // mDNS goes to the whole subnet: any address in it may answer.
    bool acceptsMdns(const QHostAddress &sender) const;

private:
    QHostAddress m_own;
    int m_prefixLength = 32;
    quint16 m_firstId = 0;
    QHash<quint32, quint16> m_ids; // by address
};

struct ArpEntry {
    QHostAddress address;
    QString mac;
};
// /proc/net/arp: complete entries (flag 0x2) of one interface.
QList<ArpEntry> parseArpTable(const QByteArray &table, const QString &interface);

// /proc/net/route: the default gateway of one interface, null if none.
QHostAddress parseDefaultGateway(const QByteArray &table, const QString &interface);

bool isRandomMac(const QString &mac);

// IEEE OUI list (hwdata or ieee-data).
class OuiDatabase
{
public:
    // Loads the first file that exists; false when none could be read.
    bool load(const QStringList &paths = defaultPaths());
    // Reads the "XXXXXX (base 16) Organization" lines of the IEEE text format.
    void parse(const QByteArray &data);
    QString vendor(const QString &mac) const;
    bool isEmpty() const;
    static QStringList defaultPaths();

private:
    QHash<quint32, QString> m_vendors;
};

// Text from the network as it may be shown: printable characters only, at
// most 128 units.
QString cleanText(const QString &text);

// NetBIOS node status (NBSTAT) request for "*" and the parsed reply: the
// unique workstation name, or empty.
QByteArray netbiosStatusRequest(quint16 transactionId);
// The transaction ID a reply answers, -1 when the packet is too short.
int netbiosTransactionId(const QByteArray &reply);
QString parseNetbiosStatus(const QByteArray &reply);

// mDNS: one query with several questions, unicast response requested.
struct MdnsQuestion {
    QString name;
    quint16 type = 0;
};
QByteArray mdnsQuery(const QList<MdnsQuestion> &questions);
// PTR name for reverse lookups: "4.3.2.1.in-addr.arpa".
QString reverseName(const QHostAddress &address);

// What one mDNS reply says about the device that sent it.
struct MdnsInfo {
    QString host; // without ".local"
    QString friendlyName;
    QString model;
    QStringList services;
};
// Merges a reply into info; false when the packet is not a valid response.
bool parseMdnsReply(const QByteArray &packet, MdnsInfo &info);

// Common service types queried to recognise devices.
QStringList knownServiceTypes();

// Fills kind from the gateway flag, services, model, names and vendor.
DeviceKind classify(const NetworkDevice &device);
}
