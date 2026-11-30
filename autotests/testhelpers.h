// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "wifitypes.h"

#include <QByteArray>
#include <initializer_list>

// Builds one information element.
inline QByteArray ie(quint8 id, std::initializer_list<quint8> body)
{
    QByteArray out;
    out.append(char(id));
    out.append(char(body.size()));
    for (quint8 b : body) {
        out.append(char(b));
    }
    return out;
}

inline QByteArray rsnIe(std::initializer_list<quint8> akmTypes)
{
    QByteArray body;
    auto add = [&body](std::initializer_list<quint8> bytes) {
        for (quint8 b : bytes) {
            body.append(char(b));
        }
    };
    add({0x01, 0x00, 0x00, 0x0f, 0xac, 0x04, 0x01, 0x00, 0x00, 0x0f, 0xac, 0x04});
    body.append(char(akmTypes.size()));
    body.append(char(0));
    for (quint8 t : akmTypes) {
        add({0x00, 0x0f, 0xac, t});
    }
    add({0x00, 0x00});
    QByteArray out;
    out.append(char(48));
    out.append(char(body.size()));
    out.append(body);
    return out;
}

inline BssInfo makeBss(const QString &bssid, const QString &ssid, double signal, bool ft = false, bool rrm = true, bool btm = true)
{
    BssInfo b;
    b.bssid = bssid;
    b.ssid = ssid;
    b.freqMhz = 5180;
    b.channel = 36;
    b.signalDbm = signal;
    b.rsn = true;
    b.akms = ft ? QStringList{QStringLiteral("PSK"), QStringLiteral("FT-PSK")} : QStringList{QStringLiteral("PSK")};
    b.ftAkm = ft;
    b.mdiePresent = ft;
    b.mobilityDomain = ft ? 0x1234 : -1;
    b.rrm = rrm;
    b.rrmNeighborReport = rrm;
    b.btm = btm;
    return b;
}
