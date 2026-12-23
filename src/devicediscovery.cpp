// SPDX-License-Identifier: GPL-3.0-or-later
#include "devicediscovery.h"

#include "wifitypes.h"

#include <KLocalizedString>

#include <QFile>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QtEndian>

#include <algorithm>

using namespace Qt::StringLiterals;

QString deviceKindName(DeviceKind kind)
{
    switch (kind) {
    case DeviceKind::Router:
        return i18nc("@item device type", "Router");
    case DeviceKind::NetworkEquipment:
        return i18nc("@item device type", "Network equipment");
    case DeviceKind::Computer:
        return i18nc("@item device type", "Computer");
    case DeviceKind::Phone:
        return i18nc("@item device type", "Phone");
    case DeviceKind::Tablet:
        return i18nc("@item device type", "Tablet");
    case DeviceKind::Printer:
        return i18nc("@item device type", "Printer");
    case DeviceKind::Media:
        return i18nc("@item device type", "TV or media player");
    case DeviceKind::Speaker:
        return i18nc("@item device type", "Speaker");
    case DeviceKind::Nas:
        return i18nc("@item device type", "NAS");
    case DeviceKind::Camera:
        return i18nc("@item device type", "Camera");
    case DeviceKind::GameConsole:
        return i18nc("@item device type", "Game console");
    case DeviceKind::SmartHome:
        return i18nc("@item device type", "Smart home");
    case DeviceKind::Unknown:
        break;
    }
    return i18nc("@item device type", "Unknown");
}

QString deviceKindIcon(DeviceKind kind)
{
    switch (kind) {
    case DeviceKind::Router:
        return u"network-wired"_s;
    case DeviceKind::NetworkEquipment:
        return u"network-workgroup"_s;
    case DeviceKind::Computer:
        return u"computer"_s;
    case DeviceKind::Phone:
        return u"smartphone"_s;
    case DeviceKind::Tablet:
        return u"tablet"_s;
    case DeviceKind::Printer:
        return u"printer"_s;
    case DeviceKind::Media:
        return u"video-television"_s;
    case DeviceKind::Speaker:
        return u"audio-speakers"_s;
    case DeviceKind::Nas:
        return u"network-server"_s;
    case DeviceKind::Camera:
        return u"camera-web"_s;
    case DeviceKind::GameConsole:
        return u"input-gaming"_s;
    case DeviceKind::SmartHome:
        return u"go-home"_s;
    case DeviceKind::Unknown:
        break;
    }
    return u"unknown"_s;
}

QString NetworkDevice::displayName() const
{
    for (const QString *name : {&friendlyName, &mdnsHost, &netbiosName}) {
        if (!name->isEmpty()) {
            return *name;
        }
    }
    // "laptop-12.office.example.com": the host part says enough.
    return dnsName.section(u'.', 0, 0);
}

namespace DeviceDiscovery
{
namespace
{
constexpr int MaxText = 128;

quint16 be16(const QByteArray &p, qsizetype at)
{
    return quint16((quint8(p[at]) << 8) | quint8(p[at + 1]));
}

// A DNS name with compression. Returns false on anything malformed: out of
// bounds, a loop, a label or name too long.
bool readName(const QByteArray &p, qsizetype &offset, QStringList *labels)
{
    qsizetype pos = offset;
    qsizetype after = -1;
    int jumps = 0;
    int total = 0;
    QStringList result;
    while (true) {
        if (pos >= p.size()) {
            return false;
        }
        const quint8 len = quint8(p[pos]);
        if (len == 0) {
            ++pos;
            break;
        }
        if ((len & 0xC0) == 0xC0) {
            if (pos + 1 >= p.size() || ++jumps > 32) {
                return false;
            }
            if (after < 0) {
                after = pos + 2;
            }
            pos = ((len & 0x3F) << 8) | quint8(p[pos + 1]);
            continue;
        }
        if ((len & 0xC0) != 0 || pos + 1 + len > p.size()) {
            return false;
        }
        total += len + 1;
        if (total > 255) {
            return false;
        }
        result << QString::fromUtf8(p.constData() + pos + 1, len);
        pos += 1 + len;
    }
    offset = after >= 0 ? after : pos;
    if (labels) {
        *labels = result;
    }
    return true;
}

QString stripLocal(QStringList labels)
{
    if (!labels.isEmpty() && labels.last().compare(u"local"_s, Qt::CaseInsensitive) == 0) {
        labels.removeLast();
    }
    return cleanText(labels.join(u'.'));
}

// "_ipp._tcp" from "_ipp._tcp.local" or "Name._ipp._tcp.local".
QString serviceType(const QStringList &labels)
{
    const qsizetype n = labels.size();
    if (n >= 3 && labels.at(n - 1).compare(u"local"_s, Qt::CaseInsensitive) == 0 && (labels.at(n - 2) == u"_tcp"_s || labels.at(n - 2) == u"_udp"_s)
        && labels.at(n - 3).startsWith(u'_')) {
        return cleanText(labels.at(n - 3) + u'.' + labels.at(n - 2));
    }
    return {};
}

void appendName(QByteArray &out, const QString &name)
{
    const QStringList labels = name.split(u'.', Qt::SkipEmptyParts);
    for (const QString &label : labels) {
        const QByteArray bytes = label.toUtf8().left(63);
        out += char(bytes.size());
        out += bytes;
    }
    out += '\0';
}

void appendBe16(QByteArray &out, quint16 v)
{
    out += char(v >> 8);
    out += char(v & 0xFF);
}

// A word that starts where no letter precedes it: "Ring" matches "Ring" and
// "Ring-Doorbell", not "Spring"; "Tab" matches "Galaxy-Tab", not "Table".
bool containsWord(const QString &text, QStringView word)
{
    qsizetype from = 0;
    while (true) {
        const qsizetype at = text.indexOf(word, from, Qt::CaseInsensitive);
        if (at < 0) {
            return false;
        }
        if (at == 0 || !text.at(at - 1).isLetter()) {
            return true;
        }
        from = at + 1;
    }
}

bool containsAny(const QString &text, std::initializer_list<const char16_t *> words)
{
    return std::any_of(words.begin(), words.end(), [&text](const char16_t *w) {
        return containsWord(text, QStringView(w));
    });
}

bool hasService(const NetworkDevice &d, std::initializer_list<const char16_t *> types)
{
    return std::any_of(types.begin(), types.end(), [&d](const char16_t *t) {
        return d.services.contains(QString::fromUtf16(t));
    });
}
} // namespace

QList<QHostAddress> probeTargets(const QHostAddress &address, int prefixLength, int maxHosts)
{
    QList<QHostAddress> result;
    bool ok = false;
    const quint32 ip = address.toIPv4Address(&ok);
    if (!ok || prefixLength < 8 || prefixLength > 31 || maxHosts <= 0) {
        return result;
    }
    const quint32 mask = prefixLength == 0 ? 0 : ~quint32(0) << (32 - prefixLength);
    const quint32 network = ip & mask;
    const quint32 broadcast = network | ~mask;

    // The aligned block around the own address, no larger than maxHosts + 2.
    int blockBits = 32 - prefixLength;
    while (blockBits > 1 && (quint64(1) << blockBits) > quint64(maxHosts) + 2) {
        --blockBits;
    }
    const quint32 blockMask = ~quint32(0) << blockBits;
    const quint32 first = ip & blockMask;
    const quint32 last = first | ~blockMask;
    for (quint64 a = first; a <= last; ++a) {
        const auto v = quint32(a);
        // A /31 (RFC 3021, point to point) has no network or broadcast address.
        if (v == ip || (prefixLength < 31 && (v == network || v == broadcast))) {
            continue;
        }
        result << QHostAddress(v);
        if (result.size() >= maxHosts) {
            break;
        }
    }
    return result;
}

QList<ArpEntry> parseArpTable(const QByteArray &table, const QString &interface)
{
    QList<ArpEntry> result;
    const QList<QByteArray> lines = table.split('\n');
    for (qsizetype i = 1; i < lines.size(); ++i) { // first line is the header
        const QList<QByteArray> f = lines.at(i).simplified().split(' ');
        if (f.size() < 6 || QString::fromLatin1(f.at(5)) != interface) {
            continue;
        }
        bool ok = false;
        const uint flags = f.at(2).toUInt(&ok, 16);
        const QHostAddress address(QString::fromLatin1(f.at(0)));
        const QString mac = QString::fromLatin1(f.at(3)).toLower();
        if (!ok || !(flags & 0x2) || address.protocol() != QAbstractSocket::IPv4Protocol || !isMacAddress(mac) || mac == u"00:00:00:00:00:00"_s) {
            continue;
        }
        result << ArpEntry{address, mac};
    }
    return result;
}

QHostAddress parseDefaultGateway(const QByteArray &table, const QString &interface)
{
    const QList<QByteArray> lines = table.split('\n');
    for (qsizetype i = 1; i < lines.size(); ++i) {
        const QList<QByteArray> f = lines.at(i).simplified().split(' ');
        if (f.size() < 4 || QString::fromLatin1(f.at(0)) != interface || f.at(1) != "00000000") {
            continue;
        }
        bool ok1 = false;
        bool ok2 = false;
        const quint32 gateway = f.at(2).toUInt(&ok1, 16);
        const uint flags = f.at(3).toUInt(&ok2, 16);
        if (ok1 && ok2 && (flags & 0x2) && gateway != 0) {
            // The kernel prints the address as a native integer of the
            // network order bytes.
            return QHostAddress(qFromBigEndian(gateway));
        }
    }
    return {};
}

bool isRandomMac(const QString &mac)
{
    bool ok = false;
    const uint first = mac.left(2).toUInt(&ok, 16);
    return ok && (first & 0x02);
}

QStringList OuiDatabase::defaultPaths()
{
#ifdef Q_OS_WIN
    // Shipped with the application, in its data folder.
    return {QStandardPaths::locate(QStandardPaths::GenericDataLocation, u"hwdata/oui.txt"_s)};
#else
    return {u"/usr/share/hwdata/oui.txt"_s, u"/usr/share/ieee-data/oui.txt"_s, u"/usr/share/misc/oui.txt"_s};
#endif
}

bool OuiDatabase::load(const QStringList &paths)
{
    for (const auto &path : paths) {
        QFile file(path);
        if (file.open(QIODevice::ReadOnly)) {
            parse(file.readAll());
            if (!m_vendors.isEmpty()) {
                return true;
            }
        }
    }
    return false;
}

void OuiDatabase::parse(const QByteArray &data)
{
    static const QRegularExpression suffix(u"[ ,]+(Co\\.?,? ?Ltd\\.?|Inc\\.?|Corporation|Corp\\.?|GmbH|Ltd\\.?|LLC|AG|B\\.V\\.|S\\.A\\.|Limited)$"_s,
                                           QRegularExpression::CaseInsensitiveOption);
    qsizetype start = 0;
    while (start < data.size()) {
        qsizetype end = data.indexOf('\n', start);
        if (end < 0) {
            end = data.size();
        }
        const QByteArrayView line(data.constData() + start, end - start);
        start = end + 1;
        const qsizetype marker = line.indexOf("(base 16)");
        if (marker < 6) {
            continue;
        }
        bool ok = false;
        const quint32 prefix = line.left(6).toUInt(&ok, 16);
        if (!ok) {
            continue;
        }
        QString name = QString::fromUtf8(line.mid(marker + 9)).trimmed();
        for (int i = 0; i < 2; ++i) {
            name.remove(suffix);
        }
        if (!name.isEmpty()) {
            m_vendors.insert(prefix, cleanText(name));
        }
    }
}

QString OuiDatabase::vendor(const QString &mac) const
{
    QString hex = mac;
    hex.remove(u':');
    bool ok = false;
    const quint32 prefix = hex.left(6).toUInt(&ok, 16);
    return ok && hex.size() >= 6 ? m_vendors.value(prefix) : QString();
}

bool OuiDatabase::isEmpty() const
{
    return m_vendors.isEmpty();
}

QString cleanText(const QString &text)
{
    // Per code point, so an emoji (a surrogate pair) survives and a pair is
    // never cut in half by the length limit.
    QString result;
    result.reserve(std::min<qsizetype>(text.size(), MaxText));
    const auto codePoints = text.toUcs4();
    for (const char32_t cp : codePoints) {
        const char32_t shown = QChar::isPrint(cp) ? cp : U'?';
        const qsizetype units = QChar::requiresSurrogates(shown) ? 2 : 1;
        if (result.size() + units > MaxText) {
            break;
        }
        result += QChar::fromUcs4(shown);
    }
    return result.trimmed();
}

int netbiosTransactionId(const QByteArray &reply)
{
    return reply.size() >= 2 ? be16(reply, 0) : -1;
}

ReplyFilter::ReplyFilter(const QHostAddress &own, int prefixLength, const QList<QHostAddress> &targets, quint16 firstId)
    : m_own(own)
    , m_prefixLength(prefixLength)
    , m_firstId(firstId)
{
    m_ids.reserve(targets.size());
    for (qsizetype i = 0; i < targets.size(); ++i) {
        m_ids.insert(targets.at(i).toIPv4Address(), transactionId(i));
    }
}

quint16 ReplyFilter::transactionId(qsizetype index) const
{
    return quint16(m_firstId + index);
}

bool ReplyFilter::acceptsNetbios(const QHostAddress &sender, const QByteArray &reply) const
{
    bool ok = false;
    const auto it = m_ids.constFind(sender.toIPv4Address(&ok));
    return ok && it != m_ids.cend() && netbiosTransactionId(reply) == *it;
}

bool ReplyFilter::acceptsMdns(const QHostAddress &sender) const
{
    bool ok = false;
    const QHostAddress address(sender.toIPv4Address(&ok));
    return ok && m_prefixLength >= 0 && address.isInSubnet(m_own, m_prefixLength);
}

QByteArray netbiosStatusRequest(quint16 transactionId)
{
    QByteArray out;
    appendBe16(out, transactionId);
    appendBe16(out, 0); // query
    appendBe16(out, 1); // one question
    appendBe16(out, 0);
    appendBe16(out, 0);
    appendBe16(out, 0);
    // "*" padded with zero bytes, first-level encoded (RFC 1001, 14.1).
    out += char(32);
    out += "CK";
    out += QByteArray(30, 'A');
    out += '\0';
    appendBe16(out, 0x21); // NBSTAT
    appendBe16(out, 1); // IN
    return out;
}

QString parseNetbiosStatus(const QByteArray &reply)
{
    if (reply.size() < 12 || !(quint8(reply[2]) & 0x80) || be16(reply, 6) == 0) {
        return {};
    }
    qsizetype pos = 12;
    if (!readName(reply, pos, nullptr) || pos + 10 > reply.size()) {
        return {};
    }
    if (be16(reply, pos) != 0x21) {
        return {};
    }
    const quint16 rdLength = be16(reply, pos + 8);
    pos += 10;
    if (rdLength < 1 || pos + rdLength > reply.size()) {
        return {};
    }
    const int count = quint8(reply[pos]);
    ++pos;
    for (int i = 0; i < count && pos + 18 <= reply.size(); ++i, pos += 18) {
        const quint8 suffix = quint8(reply[pos + 15]);
        const quint16 flags = be16(reply, pos + 16);
        if (suffix == 0x00 && !(flags & 0x8000)) {
            return cleanText(QString::fromLatin1(reply.constData() + pos, 15));
        }
    }
    return {};
}

QByteArray mdnsQuery(const QList<MdnsQuestion> &questions)
{
    QByteArray out;
    appendBe16(out, 0);
    appendBe16(out, 0);
    appendBe16(out, quint16(questions.size()));
    appendBe16(out, 0);
    appendBe16(out, 0);
    appendBe16(out, 0);
    for (const auto &q : questions) {
        appendName(out, q.name);
        appendBe16(out, q.type);
        appendBe16(out, 0x8001); // IN, unicast response requested
    }
    return out;
}

QString reverseName(const QHostAddress &address)
{
    const quint32 v = address.toIPv4Address();
    return u"%1.%2.%3.%4.in-addr.arpa"_s.arg(v & 0xFF).arg((v >> 8) & 0xFF).arg((v >> 16) & 0xFF).arg(v >> 24);
}

bool parseMdnsReply(const QByteArray &packet, MdnsInfo &info)
{
    if (packet.size() < 12 || !(quint8(packet[2]) & 0x80)) {
        return false;
    }
    const int questions = be16(packet, 4);
    const int records = be16(packet, 6) + be16(packet, 8) + be16(packet, 10);
    qsizetype pos = 12;
    for (int i = 0; i < questions; ++i) {
        if (!readName(packet, pos, nullptr) || pos + 4 > packet.size()) {
            return false;
        }
        pos += 4;
    }
    for (int i = 0; i < std::min(records, 256); ++i) {
        QStringList owner;
        if (!readName(packet, pos, &owner) || pos + 10 > packet.size()) {
            return false;
        }
        const quint16 type = be16(packet, pos);
        const quint16 rdLength = be16(packet, pos + 8);
        pos += 10;
        if (pos + rdLength > packet.size()) {
            return false;
        }
        const qsizetype rdata = pos;
        pos += rdLength;

        switch (type) {
        case 12: { // PTR
            qsizetype at = rdata;
            QStringList target;
            if (!readName(packet, at, &target) || target.isEmpty()) {
                break;
            }
            const bool reverse = owner.size() >= 2 && owner.last().compare(u"arpa"_s, Qt::CaseInsensitive) == 0;
            if (reverse) {
                info.host = stripLocal(target);
                break;
            }
            const QString ownerType = serviceType(owner);
            const QString service = owner.join(u'.') == u"_services._dns-sd._udp.local"_s ? serviceType(target) : ownerType;
            if (!service.isEmpty() && !info.services.contains(service) && info.services.size() < 32) {
                info.services << service;
            }
            // "Living Room._googlecast._tcp.local": the instance label.
            if (!ownerType.isEmpty() && target.size() > owner.size() && info.friendlyName.isEmpty() && ownerType != u"_device-info._tcp"_s) {
                // Avahi names workstations "host [aa:bb:cc:dd:ee:ff]"; the MAC is not a name.
                static const QRegularExpression macSuffix(u"\\s*\\[[0-9A-Fa-f]{2}(:[0-9A-Fa-f]{2}){5}\\]$"_s);
                info.friendlyName = cleanText(QString(target.first()).remove(macSuffix));
            }
            break;
        }
        case 1: // A
            if (info.host.isEmpty() && owner.size() >= 2) {
                info.host = stripLocal(owner);
            }
            break;
        case 33: { // SRV
            qsizetype at = rdata + 6;
            QStringList target;
            if (rdLength > 6 && readName(packet, at, &target) && info.host.isEmpty()) {
                info.host = stripLocal(target);
            }
            break;
        }
        case 16: { // TXT
            qsizetype at = rdata;
            while (at < rdata + rdLength) {
                const int len = quint8(packet[at]);
                ++at;
                if (at + len > rdata + rdLength) {
                    break;
                }
                const QString entry = QString::fromUtf8(packet.constData() + at, len);
                at += len;
                const qsizetype eq = entry.indexOf(u'=');
                if (eq <= 0) {
                    continue;
                }
                const QString key = entry.left(eq).toLower();
                const QString value = cleanText(entry.mid(eq + 1));
                if (value.isEmpty()) {
                    continue;
                }
                if (key == u"fn"_s) {
                    info.friendlyName = value; // Google Cast: the name the user chose
                } else if ((key == u"md"_s || key == u"model"_s || key == u"ty"_s || key == u"usb_mdl"_s) && info.model.isEmpty()) {
                    info.model = value;
                }
            }
            break;
        }
        default:
            break;
        }
    }
    return true;
}

QStringList knownServiceTypes()
{
    return {
        u"_device-info._tcp"_s,    u"_workstation._tcp"_s,     u"_smb._tcp"_s,     u"_afpovertcp._tcp"_s, u"_ssh._tcp"_s,        u"_rfb._tcp"_s,
        u"_companion-link._tcp"_s, u"_apple-mobdev2._tcp"_s,   u"_airplay._tcp"_s, u"_raop._tcp"_s,       u"_googlecast._tcp"_s, u"_androidtvremote2._tcp"_s,
        u"_amzn-wplay._tcp"_s,     u"_spotify-connect._tcp"_s, u"_sonos._tcp"_s,   u"_ipp._tcp"_s,        u"_ipps._tcp"_s,       u"_printer._tcp"_s,
        u"_pdl-datastream._tcp"_s, u"_uscan._tcp"_s,           u"_hap._tcp"_s,     u"_hue._tcp"_s,        u"_matter._tcp"_s,     u"_esphomelib._tcp"_s,
        u"_shelly._tcp"_s,         u"_axis-video._tcp"_s,      u"_rtsp._tcp"_s,    u"_qdiscover._tcp"_s,  u"_http._tcp"_s,
    };
}

DeviceKind classify(const NetworkDevice &d)
{
    if (d.gateway) {
        return DeviceKind::Router;
    }
    const QString model = d.model;
    const QString names = QStringList{d.friendlyName, d.mdnsHost, d.netbiosName, d.dnsName}.join(u' ');
    const QString vendor = d.vendor;

    // Apple publishes the model in _device-info.
    if (containsAny(model, {u"iPhone"})) {
        return DeviceKind::Phone;
    }
    if (containsAny(model, {u"iPad"})) {
        return DeviceKind::Tablet;
    }
    if (containsAny(model, {u"AppleTV"})) {
        return DeviceKind::Media;
    }
    if (containsAny(model, {u"AudioAccessory", u"HomePod"})) {
        return DeviceKind::Speaker;
    }
    if (containsAny(model, {u"MacBook", u"iMac", u"Macmini", u"MacPro", u"Mac"})) {
        return DeviceKind::Computer;
    }

    // Services say what a device does.
    if (hasService(d, {u"_ipp._tcp", u"_ipps._tcp", u"_printer._tcp", u"_pdl-datastream._tcp", u"_uscan._tcp"})) {
        return DeviceKind::Printer;
    }
    if (hasService(d, {u"_googlecast._tcp", u"_androidtvremote2._tcp", u"_amzn-wplay._tcp"})) {
        return containsAny(names + model, {u"Nest", u"Home Mini", u"Speaker", u"Audio"}) ? DeviceKind::Speaker : DeviceKind::Media;
    }
    if (hasService(d, {u"_sonos._tcp"})) {
        return DeviceKind::Speaker;
    }
    if (hasService(d, {u"_axis-video._tcp"})) {
        return DeviceKind::Camera;
    }
    if (hasService(d, {u"_qdiscover._tcp"}) || containsAny(vendor + u' ' + names, {u"Synology", u"QNAP", u"DiskStation", u"Western Digital"})) {
        return DeviceKind::Nas;
    }
    if (hasService(d, {u"_hap._tcp", u"_hue._tcp", u"_matter._tcp", u"_esphomelib._tcp", u"_shelly._tcp"})) {
        return DeviceKind::SmartHome;
    }

    // Names people and vendors give their devices.
    if (containsAny(names, {u"iPad", u"Galaxy-Tab", u"Galaxy Tab", u"Tab-", u"Tablet"})) {
        return DeviceKind::Tablet;
    }
    // Samsung laptops: "Galaxy-Book4", not a phone.
    if (containsAny(names, {u"Galaxy-Book", u"Galaxy Book", u"GalaxyBook"})) {
        return DeviceKind::Computer;
    }
    if (containsAny(names, {u"iPhone", u"Galaxy", u"Android", u"Pixel", u"OnePlus", u"Redmi", u"Phone"})) {
        return DeviceKind::Phone;
    }
    // Samsung names phones after the model: "S25-van-Sam", "A53", "Z-Fold5".
    static const QRegularExpression samsungModel(u"(^|[^A-Za-z0-9])([SAMZ]\\d{2}|S\\d{2}-FE|Z-?(Fold|Flip)\\d?)([^A-Za-z0-9]|$)"_s);
    if (samsungModel.match(names).hasMatch()) {
        return DeviceKind::Phone;
    }
    if (containsAny(names, {u"PlayStation", u"PS4", u"PS5", u"Xbox", u"Nintendo"})) {
        return DeviceKind::GameConsole;
    }
    if (containsAny(names, {u"Chromecast", u"Bravia", u"SmartTV", u"Smart-TV", u"[TV]", u"AppleTV", u"Apple-TV", u"FireTV", u"Roku"})) {
        return DeviceKind::Media;
    }
    if (containsAny(names, {u"Doorbell", u"Camera", u"IPCam", u"Cam-"})) {
        return DeviceKind::Camera;
    }
    if (containsAny(names, {u"Sonos", u"HomePod", u"Echo", u"Speaker"})) {
        return DeviceKind::Speaker;
    }
    if (containsAny(names, {u"Printer", u"LaserJet", u"OfficeJet", u"DeskJet", u"ENVY", u"BRN", u"BRW", u"EPSON", u"Canon", u"Kyocera"})
        && !containsAny(names, {u"Desktop", u"Laptop"})) {
        return DeviceKind::Printer;
    }
    if (containsAny(names, {u"MacBook", u"iMac", u"Desktop", u"Laptop", u"-PC", u"ThinkPad", u"Surface", u"raspberrypi"})) {
        return DeviceKind::Computer;
    }

    // Vendors that make one kind of device.
    if (containsAny(vendor, {u"Brother", u"Seiko Epson", u"Kyocera", u"Lexmark", u"Xerox", u"Ricoh", u"Konica", u"Canon", u"Zebra"})) {
        return DeviceKind::Printer;
    }
    if (containsAny(vendor, {u"Sonos", u"Bose", u"Harman"})) {
        return DeviceKind::Speaker;
    }
    if (containsAny(vendor, {u"Hikvision", u"Dahua", u"Axis Comm", u"Reolink", u"Ring", u"Arlo", u"Ezviz"})) {
        return DeviceKind::Camera;
    }
    if (containsAny(vendor, {u"Motorola Mobility", u"OnePlus", u"Xiaomi Communications", u"Fairphone", u"HMD Global"})) {
        return DeviceKind::Phone;
    }
    if (containsAny(vendor, {u"Sony Interactive", u"Nintendo"})) {
        return DeviceKind::GameConsole;
    }
    if (containsAny(vendor, {u"Roku", u"TCL", u"Vizio"})) {
        return DeviceKind::Media;
    }
    if (containsAny(vendor,
                    {u"Espressif",
                     u"Tuya",
                     u"Shelly",
                     u"Allterco",
                     u"Signify",
                     u"Philips Lighting",
                     u"IKEA",
                     u"Nest Labs",
                     u"ecobee",
                     u"Tado",
                     u"Netatmo",
                     u"Somfy",
                     u"Fibar"})) {
        return DeviceKind::SmartHome;
    }
    if (containsAny(vendor,
                    {u"Ubiquiti",
                     u"Fortinet",
                     u"Aruba",
                     u"Meraki",
                     u"Ruckus",
                     u"MikroTik",
                     u"Zyxel",
                     u"Juniper",
                     u"Extreme Networks",
                     u"Cisco",
                     u"NETGEAR",
                     u"Draytek",
                     u"AVM"})) {
        return DeviceKind::NetworkEquipment;
    }
    if (containsAny(vendor,
                    {u"Raspberry Pi",
                     u"Intel Corp", // not "Intelbras", which makes cameras and routers
                     u"Dell",
                     u"Lenovo",
                     u"ASUSTek",
                     u"Micro-Star",
                     u"GIGA-BYTE",
                     u"Liteon",
                     u"AzureWave",
                     u"Hon Hai",
                     u"Framework",
                     u"Realtek",
                     u"Elitegroup"})) {
        return DeviceKind::Computer;
    }
    if (hasService(d, {u"_workstation._tcp", u"_smb._tcp", u"_afpovertcp._tcp", u"_ssh._tcp", u"_rfb._tcp"}) || !d.netbiosName.isEmpty()) {
        return DeviceKind::Computer;
    }
    if (hasService(d, {u"_companion-link._tcp", u"_apple-mobdev2._tcp"})) {
        return DeviceKind::Phone;
    }
    if (hasService(d, {u"_airplay._tcp", u"_raop._tcp", u"_spotify-connect._tcp"})) {
        return DeviceKind::Speaker;
    }
    return DeviceKind::Unknown;
}
}
