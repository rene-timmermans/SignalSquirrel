// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QNetworkInterface>
#include <QString>

// Name of the loopback interface: "lo" on Linux, "loopback_0" or similar on Windows.
inline QString loopbackName()
{
    const auto interfaces = QNetworkInterface::allInterfaces();
    for (const auto &iface : interfaces) {
        if (iface.flags().testFlag(QNetworkInterface::IsLoopBack)) {
            return iface.name();
        }
    }
    return QStringLiteral("lo");
}
