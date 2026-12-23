// SPDX-License-Identifier: GPL-3.0-or-later
#include "wifitypes.h"

#include <KLocalizedString>

#include <QNetworkInterface>
#include <QRegularExpression>

#include <algorithm>
#include <chrono>
#include <cmath>

using namespace Qt::StringLiterals;

int channelFromFrequency(int f)
{
    if (f == 2484) {
        return 14;
    }
    if (f >= 2412 && f <= 2472) {
        return (f - 2407) / 5;
    }
    if (f == 5935) {
        return 2;
    }
    if (f >= 5955 && f <= 7115) {
        return (f - 5950) / 5;
    }
    if (f >= 5000 && f < 5935) {
        return (f - 5000) / 5;
    }
    if (f >= 4910 && f <= 4980) {
        return (f - 4000) / 5;
    }
    return 0;
}

Band bandFromFrequency(int f)
{
    if (f >= 2400 && f < 2500) {
        return Band::Band24;
    }
    if (f >= 4900 && f < 5935) {
        return Band::Band5;
    }
    if (f >= 5935 && f <= 7125) {
        return Band::Band6;
    }
    return Band::Unknown;
}

Band BssInfo::band() const
{
    return bandFromFrequency(freqMhz);
}

QString BssInfo::bandName() const
{
    switch (band()) {
    case Band::Band24:
        return u"2.4 GHz"_s;
    case Band::Band5:
        return u"5 GHz"_s;
    case Band::Band6:
        return u"6 GHz"_s;
    case Band::Unknown:
        break;
    }
    return i18nc("@item unknown band", "Unknown");
}

SecurityKind BssInfo::securityKind() const
{
    SecurityKind k;
    if (!rsn && !wpa1) {
        k.open = !privacy;
        k.wep = privacy;
        return k;
    }
    k.wpa1Only = wpa1 && !rsn;
    for (const auto &akm : akms) {
        if (akm == u"PSK"_s || akm == u"FT-PSK"_s || akm == u"PSK-SHA256"_s || akm == u"PSK-SHA384"_s || akm == u"FT-PSK-SHA384"_s) {
            k.psk = true;
        } else if (akm.contains(u"SAE"_s)) {
            k.sae = true; // SAE, FT-SAE, SAE-EXT, FT-SAE-EXT
        } else if (akm.contains(u"SuiteB"_s)) {
            k.eap = k.suiteB = true;
        } else if (akm.contains(u"802.1X"_s) || akm.contains(u"FILS"_s)) {
            k.eap = true;
            k.eapStrong = k.eapStrong || akm.contains(u"SHA"_s);
        } else if (akm == u"OWE"_s) {
            k.owe = true;
        }
    }
    return k;
}

QString BssInfo::securityLabel() const
{
    const SecurityKind k = securityKind();
    if (k.open) {
        return i18nc("@item security", "Open");
    }
    if (k.wep) {
        return u"WEP"_s;
    }
    QStringList parts;
    const bool sae = k.sae;
    const bool psk = k.psk;
    const bool eap = k.eap;
    const bool owe = k.owe;
    if (owe) {
        parts << u"OWE"_s;
    }
    if (eap) {
        parts << (rsn ? u"WPA2/3-Enterprise"_s : u"WPA-Enterprise"_s);
    }
    if (sae && psk) {
        parts << u"WPA2/WPA3-Personal"_s;
    } else if (sae) {
        parts << u"WPA3-Personal"_s;
    } else if (psk) {
        parts << (rsn ? u"WPA2-Personal"_s : u"WPA-Personal"_s);
    }
    if (parts.isEmpty()) {
        parts << (rsn ? u"RSN"_s : u"WPA"_s);
    }
    return parts.join(u", "_s);
}

QString authAlgorithmName(int alg)
{
    switch (alg) {
    case 0:
        return i18nc("@item 802.11 auth algorithm", "Open System");
    case 1:
        return i18nc("@item 802.11 auth algorithm", "Shared Key");
    case 2:
        return i18nc("@item 802.11 auth algorithm", "Fast Transition (802.11r)");
    case 3:
        return u"SAE"_s;
    case 4:
        return u"FILS"_s;
    case 5:
        return i18nc("@item 802.11 auth algorithm", "FILS with PFS");
    case 6:
        return i18nc("@item 802.11 auth algorithm", "FILS public key");
    default:
        return i18nc("@item unknown auth algorithm", "Unknown");
    }
}

QString mlmeEventName(MlmeEvent::Type type)
{
    switch (type) {
    case MlmeEvent::Authenticate:
        return i18nc("@item mlme event", "Authenticate");
    case MlmeEvent::Associate:
        return i18nc("@item mlme event", "Associate");
    case MlmeEvent::Connect:
        return i18nc("@item mlme event", "Connect");
    case MlmeEvent::Roam:
        return i18nc("@item mlme event", "Roam");
    case MlmeEvent::Disconnect:
        return i18nc("@item mlme event", "Disconnect");
    case MlmeEvent::Deauthenticate:
        return i18nc("@item mlme event", "Deauthenticate");
    case MlmeEvent::Disassociate:
        return i18nc("@item mlme event", "Disassociate");
    case MlmeEvent::PortAuthorized:
        return i18nc("@item mlme event", "Port authorized");
    case MlmeEvent::ChannelSwitch:
        return i18nc("@item mlme event", "Channel switch");
    }
    return {};
}

QString interfaceLabel(const QString &name)
{
#ifdef Q_OS_WIN
    const QString alias = QNetworkInterface::interfaceFromName(name).humanReadableName();
    if (!alias.isEmpty()) {
        return alias;
    }
#endif
    return name;
}

qint64 monotonicMs()
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

QString ssidFromBytes(const QByteArray &bytes)
{
    if (std::all_of(bytes.cbegin(), bytes.cend(), [](char c) {
            return c == 0;
        })) {
        return {};
    }
    return cleanSsid(QString::fromUtf8(bytes));
}

QString cleanSsid(const QString &ssid)
{
    QString result = ssid;
    for (QChar &c : result) {
        const auto category = c.category();
        const bool joiner = c.unicode() == 0x200C || c.unicode() == 0x200D;
        if (!joiner
            && (category == QChar::Other_Control || category == QChar::Other_Format || category == QChar::Separator_Line
                || category == QChar::Separator_Paragraph)) {
            c = QChar::ReplacementCharacter;
        }
    }
    return result;
}

bool isMacAddress(const QString &text)
{
    static const QRegularExpression pattern(QStringLiteral("\\A(?:[0-9a-f]{2}:){5}[0-9a-f]{2}\\z"));
    return pattern.match(text).hasMatch();
}

QString csvField(const QString &value)
{
    QString field = value;
    if (!field.isEmpty() && QStringView(u"=+-@\t\r").contains(field.front())) {
        field.prepend(u'\'');
    }
    static const QRegularExpression formulaInNextCell(QStringLiteral("([;\\t\\r\\n][\\s\"']*)(?=[=+\\-@])"));
    field.replace(formulaInNextCell, QStringLiteral("\\1'"));
    if (field.contains(u',') || field.contains(u';') || field.contains(u'"') || field.contains(u'\n') || field.contains(u'\r')) {
        field.replace(u'"', QStringLiteral("\"\""));
        field = u'"' + field + u'"';
    }
    return field;
}

int boundedRound(double value)
{
    if (std::isnan(value)) {
        return 0;
    }
    return int(std::lround(std::clamp(value, -1.0e6, 1.0e6)));
}

QString mobilityDomainText(int mobilityDomain)
{
    return QStringLiteral("%1").arg(mobilityDomain & 0xffff, 4, 16, QLatin1Char('0'));
}
