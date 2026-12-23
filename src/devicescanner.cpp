// SPDX-License-Identifier: GPL-3.0-or-later
#include "devicescanner.h"
#include "wifitypes.h"

#include <KLocalizedString>

#include <QFile>
#include <QHostInfo>
#include <QNetworkDatagram>
#include <QNetworkInterface>
#include <QRandomGenerator>
#include <QSysInfo>
#include <QUdpSocket>

#include <algorithm>

#ifdef Q_OS_WIN
#include <QtEndian>

// clang-format off
#include <winsock2.h>
#include <ws2ipdef.h>
#include <windows.h>
#include <iphlpapi.h>
#include <netioapi.h>
// clang-format on
#endif

using namespace Qt::StringLiterals;
using namespace DeviceDiscovery;

namespace
{
constexpr int BatchSize = 32;
constexpr quint16 NetbiosPort = 137;
constexpr quint16 MdnsPort = 5353;
constexpr int ReverseQuestionsPerPacket = 32;
constexpr int ChangedIntervalMs = 200;
constexpr quint16 TypePtr = 12;

#ifdef Q_OS_WIN
// The neighbour cache of one interface: the entries Windows has resolved.
QList<ArpEntry> arpEntries(const QString &interfaceName)
{
    QList<ArpEntry> result;
    const int index = QNetworkInterface::interfaceIndexFromName(interfaceName);
    MIB_IPNET_TABLE2 *table = nullptr;
    if (index <= 0 || GetIpNetTable2(AF_INET, &table) != NO_ERROR) {
        return result;
    }
    for (ULONG i = 0; i < table->NumEntries; ++i) {
        const MIB_IPNET_ROW2 &row = table->Table[i];
        const bool resolved =
            row.State == NlnsReachable || row.State == NlnsStale || row.State == NlnsDelay || row.State == NlnsProbe || row.State == NlnsPermanent;
        // Group addresses (broadcast, multicast) are no devices.
        if (int(row.InterfaceIndex) != index || !resolved || row.PhysicalAddressLength != 6 || (row.PhysicalAddress[0] & 0x01)) {
            continue;
        }
        const quint8 *m = row.PhysicalAddress;
        if (!(m[0] | m[1] | m[2] | m[3] | m[4] | m[5])) {
            continue;
        }
        ArpEntry entry;
        entry.address = QHostAddress(qFromBigEndian<quint32>(&row.Address.Ipv4.sin_addr));
        entry.mac = QString::asprintf("%02x:%02x:%02x:%02x:%02x:%02x", m[0], m[1], m[2], m[3], m[4], m[5]);
        result << entry;
    }
    FreeMibTable(table);
    return result;
}

QHostAddress defaultGateway(const QString &interfaceName)
{
    QHostAddress best;
    const int index = QNetworkInterface::interfaceIndexFromName(interfaceName);
    MIB_IPFORWARD_TABLE2 *table = nullptr;
    if (index <= 0 || GetIpForwardTable2(AF_INET, &table) != NO_ERROR) {
        return best;
    }
    ULONG bestMetric = ULONG_MAX;
    for (ULONG i = 0; i < table->NumEntries; ++i) {
        const MIB_IPFORWARD_ROW2 &row = table->Table[i];
        const quint32 hop = qFromBigEndian<quint32>(&row.NextHop.Ipv4.sin_addr);
        if (int(row.InterfaceIndex) == index && row.DestinationPrefix.PrefixLength == 0 && hop != 0 && row.Metric < bestMetric) {
            bestMetric = row.Metric;
            best = QHostAddress(hop);
        }
    }
    FreeMibTable(table);
    return best;
}
#else
QByteArray readProc(const char *path)
{
    QFile file(QString::fromLatin1(path));
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

QList<ArpEntry> arpEntries(const QString &interfaceName)
{
    return parseArpTable(readProc("/proc/net/arp"), interfaceName);
}

QHostAddress defaultGateway(const QString &interfaceName)
{
    return parseDefaultGateway(readProc("/proc/net/route"), interfaceName);
}
#endif
} // namespace

DeviceScanner::DeviceScanner(QObject *parent)
    : QObject(parent)
{
    m_batchTimer.setInterval(m_batchIntervalMs);
    connect(&m_batchTimer, &QTimer::timeout, this, &DeviceScanner::sendBatch);
    m_stepTimer.setSingleShot(true);
    m_changedTimer.setSingleShot(true);
    m_changedTimer.setInterval(ChangedIntervalMs);
    connect(&m_changedTimer, &QTimer::timeout, this, &DeviceScanner::devicesChanged);
}

DeviceScanner::~DeviceScanner() = default;

void DeviceScanner::setTimings(int batchIntervalMs, int arpWaitMs, int mdnsWaitMs)
{
    m_batchIntervalMs = batchIntervalMs;
    m_batchTimer.setInterval(batchIntervalMs);
    m_arpWaitMs = arpWaitMs;
    m_mdnsWaitMs = mdnsWaitMs;
}

bool DeviceScanner::isRunning() const
{
    return m_running;
}

QList<NetworkDevice> DeviceScanner::devices() const
{
    QList<NetworkDevice> list = m_devices.values();
    std::sort(list.begin(), list.end(), [](const NetworkDevice &a, const NetworkDevice &b) {
        return a.address.toIPv4Address() < b.address.toIPv4Address();
    });
    return list;
}

QDateTime DeviceScanner::lastScan() const
{
    return m_lastScan;
}

QString DeviceScanner::interfaceName() const
{
    return m_interface;
}

bool DeviceScanner::start(const QString &interfaceName, QString *error)
{
    if (m_running && interfaceName == m_interface) {
        return true;
    }
    stop(); // a scan of another interface is of no use any more

    const QNetworkInterface iface = QNetworkInterface::interfaceFromName(interfaceName);
    QNetworkAddressEntry entry;
    const QList<QNetworkAddressEntry> entries = iface.addressEntries();
    for (const auto &e : entries) {
        if (e.ip().protocol() == QAbstractSocket::IPv4Protocol && !e.ip().isLoopback()) {
            entry = e;
            break;
        }
    }
    if (entry.ip().isNull()) {
        if (error) {
            *error = i18n("%1 has no IPv4 address. Connect to a network first.", interfaceLabel(interfaceName));
        }
        return false;
    }

    if (!m_ouiLoaded) {
        m_ouiLoaded = true;
        if (!m_oui.load()) {
            qWarning("no IEEE OUI list found (install hwdata or ieee-data); vendors will be missing");
        }
    }

    ++m_generation;
    m_interface = interfaceName;
    m_ownAddress = entry.ip();
    m_ownMac = iface.hardwareAddress().toLower();
    m_gateway = defaultGateway(interfaceName);
    m_targets = probeTargets(m_ownAddress, entry.prefixLength());
    // A random start, so an answer cannot be made up without seeing the request.
    m_filter = ReplyFilter(m_ownAddress, entry.prefixLength(), m_targets, quint16(QRandomGenerator::global()->bounded(0x10000)));
    m_next = 0;
    m_devices.clear();
    m_netbiosNames.clear();
    m_mdns.clear();

    delete m_netbios;
    m_netbios = new QUdpSocket(this);
    if (!m_netbios->bind(QHostAddress::AnyIPv4, 0)) {
        if (error) {
            *error = m_netbios->errorString();
        }
        return false;
    }
    connect(m_netbios, &QUdpSocket::readyRead, this, &DeviceScanner::readNetbios);

    m_running = true;
    Q_EMIT started();

    // The computer itself.
    NetworkDevice &self = deviceFor(m_ownAddress);
    self.self = true;
    self.mac = m_ownMac;
    self.netbiosName = QSysInfo::machineHostName();
    update(self);
    Q_EMIT devicesChanged();

    m_batchTimer.start();
    sendBatch();
    return true;
}

void DeviceScanner::sendBatch()
{
    if (!m_netbios) {
        m_batchTimer.stop();
        return;
    }
    for (int i = 0; i < BatchSize && m_next < m_targets.size(); ++i, ++m_next) {
        m_netbios->writeDatagram(netbiosStatusRequest(m_filter.transactionId(m_next)), m_targets.at(m_next), NetbiosPort);
    }
    if (m_next >= m_targets.size()) {
        m_batchTimer.stop();
        m_stepTimer.disconnect();
        connect(&m_stepTimer, &QTimer::timeout, this, &DeviceScanner::readArp);
        m_stepTimer.start(m_arpWaitMs);
    }
}

NetworkDevice &DeviceScanner::deviceFor(const QHostAddress &address)
{
    const quint32 key = address.toIPv4Address();
    auto it = m_devices.find(key);
    if (it == m_devices.end()) {
        NetworkDevice device;
        device.address = QHostAddress(key);
        it = m_devices.insert(key, device);
    }
    return *it;
}

void DeviceScanner::update(NetworkDevice &device)
{
    const quint32 key = device.address.toIPv4Address();
    if (device.vendor.isEmpty() && !device.mac.isEmpty()) {
        device.randomMac = isRandomMac(device.mac);
        device.vendor = m_oui.vendor(device.mac);
    }
    device.gateway = device.address == m_gateway;
    if (const auto it = m_netbiosNames.constFind(key); it != m_netbiosNames.cend() && device.netbiosName.isEmpty()) {
        device.netbiosName = *it;
    }
    if (const auto it = m_mdns.constFind(key); it != m_mdns.cend()) {
        device.mdnsHost = it->host;
        device.friendlyName = it->friendlyName;
        device.model = it->model;
        device.services = it->services;
    }
    device.kind = classify(device);
}

void DeviceScanner::readArp()
{
    const auto entries = arpEntries(m_interface);
    for (const auto &e : entries) {
        if (e.address == m_ownAddress) {
            continue;
        }
        NetworkDevice &device = deviceFor(e.address);
        device.mac = e.mac;
        update(device);
    }
    Q_EMIT devicesChanged();

    // Reverse DNS for every device the router may know by name.
    const int generation = m_generation;
    for (const auto &device : std::as_const(m_devices)) {
        if (device.self || !device.dnsName.isEmpty()) {
            continue;
        }
        const quint32 key = device.address.toIPv4Address();
        QHostInfo::lookupHost(device.address.toString(), this, [this, key, generation](const QHostInfo &info) {
            if (generation != m_generation || info.error() != QHostInfo::NoError) {
                return;
            }
            const auto it = m_devices.find(key);
            const QString name = info.hostName();
            if (it == m_devices.end() || name.isEmpty() || QHostAddress(name) == it->address) {
                return;
            }
            it->dnsName = cleanText(name);
            update(*it);
            changedSoon();
        });
    }
    sendMdns();
}

void DeviceScanner::sendMdns()
{
    delete m_multicast;
    m_multicast = new QUdpSocket(this);
    // A random source port makes this a "legacy unicast" query (RFC 6762,
    // 6.7): devices answer to this socket directly, no port 5353 needed.
    if (m_multicast->bind(QHostAddress::AnyIPv4, 0)) {
        m_multicast->setSocketOption(QAbstractSocket::MulticastTtlOption, 255);
        m_multicast->setMulticastInterface(QNetworkInterface::interfaceFromName(m_interface));
        connect(m_multicast, &QUdpSocket::readyRead, this, &DeviceScanner::readMdns);
        const QHostAddress group(u"224.0.0.251"_s);

        QList<MdnsQuestion> services{{u"_services._dns-sd._udp.local"_s, TypePtr}};
        const QStringList types = knownServiceTypes();
        for (const auto &type : types) {
            services.append({type + u".local"_s, TypePtr});
        }
        m_multicast->writeDatagram(mdnsQuery(services), group, MdnsPort);

        QList<MdnsQuestion> reverse;
        for (const auto &device : std::as_const(m_devices)) {
            if (!device.self) {
                reverse.append({reverseName(device.address), TypePtr});
            }
            if (reverse.size() == ReverseQuestionsPerPacket) {
                m_multicast->writeDatagram(mdnsQuery(reverse), group, MdnsPort);
                reverse.clear();
            }
        }
        if (!reverse.isEmpty()) {
            m_multicast->writeDatagram(mdnsQuery(reverse), group, MdnsPort);
        }
    }
    m_stepTimer.disconnect();
    connect(&m_stepTimer, &QTimer::timeout, this, &DeviceScanner::finish);
    m_stepTimer.start(m_mdnsWaitMs);
}

void DeviceScanner::stop()
{
    if (!m_running) {
        return;
    }
    ++m_generation; // late reverse DNS answers belong to the abandoned scan
    m_changedTimer.stop();
    m_batchTimer.stop();
    m_stepTimer.stop();
    m_stepTimer.disconnect();
    delete m_netbios;
    delete m_multicast;
    m_devices.clear();
    m_running = false;
    Q_EMIT devicesChanged();
    Q_EMIT finished();
}

void DeviceScanner::finish()
{
    // Devices that only showed up through mDNS are in the ARP table by now.
    const auto entries = arpEntries(m_interface);
    for (const auto &e : entries) {
        if (e.address != m_ownAddress) {
            NetworkDevice &device = deviceFor(e.address);
            device.mac = e.mac;
        }
    }
    for (auto &device : m_devices) {
        update(device);
    }
    // Answers from addresses outside the ARP table (another subnet, a VPN)
    // are not devices of this network.
    m_devices.removeIf([](const QHash<quint32, NetworkDevice>::iterator it) {
        return it->mac.isEmpty() && !it->self;
    });
    m_running = false;
    m_changedTimer.stop(); // everything is reported below
    m_lastScan = QDateTime::currentDateTime();
    // Keep the sockets a little longer for late answers is not worth it: the
    // next scan starts fresh.
    delete m_netbios;
    delete m_multicast;
    Q_EMIT devicesChanged();
    Q_EMIT finished();
}

void DeviceScanner::readNetbios()
{
    while (m_netbios && m_netbios->hasPendingDatagrams()) {
        const QNetworkDatagram datagram = m_netbios->receiveDatagram(1500);
        if (!m_filter.acceptsNetbios(datagram.senderAddress(), datagram.data())) {
            continue; // not an answer to one of our questions
        }
        const QString name = parseNetbiosStatus(datagram.data());
        const quint32 key = datagram.senderAddress().toIPv4Address();
        if (name.isEmpty()) {
            continue;
        }
        m_netbiosNames.insert(key, name);
        if (const auto it = m_devices.find(key); it != m_devices.end()) {
            update(*it);
            changedSoon();
        }
    }
}

void DeviceScanner::readMdns()
{
    while (m_multicast && m_multicast->hasPendingDatagrams()) {
        const QNetworkDatagram datagram = m_multicast->receiveDatagram(9000);
        const quint32 key = datagram.senderAddress().toIPv4Address();
        if (!m_filter.acceptsMdns(datagram.senderAddress()) || (!m_devices.contains(key) && m_devices.size() >= ReplyFilter::MaxDevices)) {
            continue;
        }
        MdnsInfo info = m_mdns.value(key);
        if (!parseMdnsReply(datagram.data(), info)) {
            continue;
        }
        m_mdns.insert(key, info);
        NetworkDevice &device = deviceFor(datagram.senderAddress());
        update(device);
        changedSoon();
    }
}

void DeviceScanner::changedSoon()
{
    if (!m_changedTimer.isActive()) {
        m_changedTimer.start();
    }
}
