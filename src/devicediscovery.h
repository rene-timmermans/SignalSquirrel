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

// NetBIOS node status (NBSTAT) request for "*" and the parsed reply: the
// unique workstation name, or empty.
QByteArray netbiosStatusRequest(quint16 transactionId);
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
