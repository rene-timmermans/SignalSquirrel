// SPDX-License-Identifier: GPL-3.0-or-later
#include "ieparser.h"

#include <cstdlib>

using namespace Qt::StringLiterals;

namespace
{
enum ElementId : quint8 {
    EidSsid = 0,
    EidBssLoad = 11,
    EidHtCapabilities = 45,
    EidRsn = 48,
    EidMobilityDomain = 54,
    EidHtOperation = 61,
    EidRmEnabledCapabilities = 70,
    EidExtendedCapabilities = 127,
    EidVhtCapabilities = 191,
    EidVhtOperation = 192,
    EidVendor = 221,
    EidExtension = 255,
};

enum ExtElementId : quint8 {
    ExtHeCapabilities = 35,
    ExtHeOperation = 36,
    ExtEhtOperation = 106,
    ExtEhtCapabilities = 108,
};

quint16 le16(const quint8 *p)
{
    return quint16(p[0]) | (quint16(p[1]) << 8);
}

QString akmName(quint32 suite)
{
    // The WPA (version 1) vendor element uses Microsoft's OUI 00-50-F2 with
    // the same numbers for the two suites it knows.
    if ((suite >> 8) == 0x0050F2) {
        switch (suite & 0xFF) {
        case 1:
            return u"802.1X"_s;
        case 2:
            return u"PSK"_s;
        default:
            return u"Vendor"_s;
        }
    }
    // OUI 00-0F-AC, suite type in low byte
    if ((suite >> 8) != 0x000FAC) {
        return u"Vendor"_s;
    }
    switch (suite & 0xFF) {
    case 1:
        return u"802.1X"_s;
    case 2:
        return u"PSK"_s;
    case 3:
        return u"FT-802.1X"_s;
    case 4:
        return u"FT-PSK"_s;
    case 5:
        return u"802.1X-SHA256"_s;
    case 6:
        return u"PSK-SHA256"_s;
    case 8:
        return u"SAE"_s;
    case 9:
        return u"FT-SAE"_s;
    case 11:
        return u"802.1X-SuiteB"_s;
    case 12:
        return u"802.1X-SuiteB-192"_s;
    case 13:
        return u"FT-802.1X-SHA384"_s;
    case 14:
        return u"FILS-SHA256"_s;
    case 15:
        return u"FILS-SHA384"_s;
    case 16:
        return u"FT-FILS-SHA256"_s;
    case 17:
        return u"FT-FILS-SHA384"_s;
    case 18:
        return u"OWE"_s;
    case 19:
        return u"FT-PSK-SHA384"_s;
    case 20:
        return u"PSK-SHA384"_s;
    case 24:
        return u"SAE-EXT"_s;
    case 25:
        return u"FT-SAE-EXT"_s;
    default:
        return u"AKM-%1"_s.arg(suite & 0xFF);
    }
}

void parseRsn(const quint8 *p, int len, BssInfo &bss)
{
    // version(2) group(4) pairwise_count(2) pairwise(4n) akm_count(2) akm(4n) caps(2)
    // Fields may be left out from the end; a missing AKM list means 802.1X
    // (IEEE 802.11 9.4.2.24.1).
    auto defaultAkm = [&bss]() {
        if (bss.akms.isEmpty()) {
            bss.akms << u"802.1X"_s;
        }
    };
    int off = 2 + 4;
    if (len < off + 2) {
        defaultAkm();
        return;
    }
    const int pairwiseCount = le16(p + off);
    off += 2 + 4 * pairwiseCount;
    if (len < off + 2) {
        defaultAkm();
        return;
    }
    const int akmCount = le16(p + off);
    off += 2;
    for (int i = 0; i < akmCount && off + 4 <= len; ++i, off += 4) {
        const quint32 suite = (quint32(p[off]) << 24) | (quint32(p[off + 1]) << 16) | (quint32(p[off + 2]) << 8) | quint32(p[off + 3]);
        const QString name = akmName(suite);
        if (!bss.akms.contains(name)) {
            bss.akms << name;
        }
        if (name.startsWith(u"FT-"_s)) {
            bss.ftAkm = true;
        }
    }
}

int vhtWidth(const quint8 *p, int len)
{
    if (len < 3) {
        return 0;
    }
    switch (p[0]) {
    case 1:
        // 80 MHz, or with CCFS1 set (new signalling) 160 MHz when CCFS1 is the
        // centre of a contiguous block 8 channels from CCFS0, otherwise 80+80:
        // two separate 80 MHz segments, drawn as the primary one.
        return p[2] != 0 && std::abs(int(p[2]) - int(p[1])) == 8 ? 160 : 80;
    case 2:
        return 160; // old signalling: CCFS0 is the centre of the 160 MHz block
    case 3:
        return 80; // old 80+80 signalling
    default:
        return 0;
    }
}
struct OperatingChannel {
    int widthMhz = 0;
    int ccfs0 = 0; // channel number of the (primary 80 MHz) segment centre
    int ccfs1 = 0; // channel number of the 160 MHz centre, 0 when unused
};

// 6 GHz Operation Information inside the HE Operation element.
OperatingChannel he6GhzOperation(const quint8 *p, int len)
{
    // ext id(1) HE operation parameters(3) BSS color(1) basic HE-MCS(2) [VHT op(3)] [co-hosted(1)] [6 GHz op(5)]
    if (len < 7) {
        return {};
    }
    const quint32 params = quint32(p[1]) | (quint32(p[2]) << 8) | (quint32(p[3]) << 16);
    int off = 7;
    if (params & (1u << 14)) {
        off += 3;
    }
    if (params & (1u << 15)) {
        off += 1;
    }
    if (!(params & (1u << 17)) || len < off + 5) {
        return {};
    }
    // primary channel(1) control(1) ccfs0(1) ccfs1(1) min rate(1)
    int width = 20 << (p[off + 1] & 0x03);
    const int ccfs0 = p[off + 2];
    const int ccfs1 = p[off + 3];
    if (width == 160 && ccfs1 != 0 && std::abs(ccfs1 - ccfs0) != 8) {
        width = 80; // 80+80: two segments, drawn as the primary one
    }
    return {width, ccfs0, ccfs1};
}

// EHT Operation element (802.11be 9.4.2.311).
OperatingChannel ehtOperation(const quint8 *p, int len)
{
    // ext id(1) parameters(1) basic EHT-MCS and NSS set(4) [control(1) ccfs0(1) ccfs1(1) [disabled subchannels(2)]]
    if (len < 9 || !(p[1] & 0x01)) {
        return {};
    }
    const int code = p[6] & 0x07; // 0 = 20, 1 = 40, 2 = 80, 3 = 160, 4 = 320 MHz
    if (code > 4) {
        return {};
    }
    return {20 << code, p[7], p[8]};
}
} // namespace

void parseInformationElements(const QByteArray &ies, BssInfo &bss)
{
    const auto *data = reinterpret_cast<const quint8 *>(ies.constData());
    const int total = ies.size();
    bool ht = false;
    bool vht = false;
    bool he = false;
    bool eht = false;
    int width = 20;
    int htSecondaryOffset = 0;
    OperatingChannel vhtOp;
    OperatingChannel he6Op;
    OperatingChannel ehtOp;

    int pos = 0;
    while (pos + 2 <= total) {
        const quint8 id = data[pos];
        const quint8 len = data[pos + 1];
        const quint8 *body = data + pos + 2;
        if (pos + 2 + len > total) {
            break;
        }
        switch (id) {
        case EidSsid:
            if (bss.ssid.isEmpty() && len > 0) {
                bss.ssid = ssidFromBytes(QByteArray(reinterpret_cast<const char *>(body), len));
            }
            break;
        case EidBssLoad:
            if (len >= 5) {
                bss.stationCount = le16(body);
                bss.channelUtilization = qRound(body[2] * 100.0 / 255.0);
            }
            break;
        case EidHtCapabilities:
            ht = true;
            break;
        case EidHtOperation:
            if (len >= 2) {
                const int secondaryOffset = body[1] & 0x03;
                const bool anyWidth = body[1] & 0x04;
                if (anyWidth && (secondaryOffset == 1 || secondaryOffset == 3)) {
                    width = std::max(width, 40);
                    htSecondaryOffset = secondaryOffset;
                }
            }
            break;
        case EidRsn:
            bss.rsn = true;
            parseRsn(body, len, bss);
            break;
        case EidMobilityDomain:
            if (len >= 3) {
                bss.mdiePresent = true;
                // Wire order, as hostapd (mobility_domain=a1b2) and wpa_supplicant show it (SSQ-008).
                bss.mobilityDomain = (int(body[0]) << 8) | int(body[1]);
                bss.ftOverDs = body[2] & 0x01;
            }
            break;
        case EidRmEnabledCapabilities:
            bss.rrm = true;
            if (len >= 1) {
                bss.rrmNeighborReport = body[0] & 0x02;
                bss.rrmBeaconReport = body[0] & (0x10 | 0x20 | 0x40);
            }
            break;
        case EidExtendedCapabilities:
            // bit 19: BSS Transition (802.11v)
            if (len >= 3) {
                bss.btm = body[2] & 0x08;
            }
            break;
        case EidVhtCapabilities:
            vht = true;
            break;
        case EidVhtOperation:
            width = std::max(width, vhtWidth(body, len));
            if (len >= 3) {
                vhtOp = {vhtWidth(body, len), body[1], body[2]};
            }
            break;
        case EidVendor:
            // Microsoft WPA IE: 00:50:F2 type 1
            if (len >= 4 && body[0] == 0x00 && body[1] == 0x50 && body[2] == 0xF2 && body[3] == 0x01) {
                bss.wpa1 = true;
                if (!bss.rsn) {
                    parseRsn(body + 4, len - 4, bss);
                }
            }
            break;
        case EidExtension:
            if (len >= 1) {
                switch (body[0]) {
                case ExtHeCapabilities:
                    he = true;
                    break;
                case ExtEhtCapabilities:
                    eht = true;
                    break;
                case ExtHeOperation:
                    he6Op = he6GhzOperation(body, len);
                    width = std::max(width, he6Op.widthMhz);
                    break;
                case ExtEhtOperation:
                    ehtOp = ehtOperation(body, len);
                    width = std::max(width, ehtOp.widthMhz);
                    break;
                default:
                    break;
                }
            }
            break;
        default:
            break;
        }
        pos += 2 + len;
    }

    bss.widthMhz = width;

    // Centre of the whole channel, so wide channels are drawn where they really are.
    auto centreOf = [width](const OperatingChannel &op, int base) {
        const int ch = (width >= 160 && op.ccfs1 != 0) ? op.ccfs1 : op.ccfs0;
        return ch > 0 ? base + 5 * ch : 0;
    };
    bss.centerFreqMhz = 0;
    if (bss.band() == Band::Band6 && ehtOp.widthMhz == width && width > 20) {
        bss.centerFreqMhz = centreOf(ehtOp, 5950);
    } else if (bss.band() == Band::Band5 && ehtOp.widthMhz == width && width >= 80) {
        bss.centerFreqMhz = centreOf(ehtOp, 5000);
    } else if (bss.band() == Band::Band6 && he6Op.widthMhz == width && width > 20) {
        bss.centerFreqMhz = centreOf(he6Op, 5950);
    } else if (bss.band() == Band::Band5 && vhtOp.widthMhz == width && width >= 80) {
        bss.centerFreqMhz = centreOf(vhtOp, 5000);
    } else if (width == 40 && htSecondaryOffset != 0 && bss.freqMhz > 0) {
        bss.centerFreqMhz = bss.freqMhz + (htSecondaryOffset == 1 ? 10 : -10);
    } else if (width == 20) {
        bss.centerFreqMhz = bss.freqMhz;
    }
    // Reject anything that does not contain the primary channel.
    if (bss.centerFreqMhz != 0 && std::abs(bss.centerFreqMhz - bss.freqMhz) > width / 2) {
        bss.centerFreqMhz = 0;
    }
    if (eht) {
        bss.phy = u"be"_s;
    } else if (he) {
        bss.phy = u"ax"_s;
    } else if (vht) {
        bss.phy = u"ac"_s;
    } else if (ht) {
        bss.phy = u"n"_s;
    } else {
        bss.phy = bss.band() == Band::Band24 ? u"b/g"_s : u"a"_s;
    }
}
