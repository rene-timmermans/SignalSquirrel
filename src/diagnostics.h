// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "roamingmonitor.h"
#include "survey.h"

struct Finding {
    enum Severity {
        Ok,
        Info,
        Warning,
        Error
    };
    Severity severity = Info;
    QString scope; // SSID, BSSID or "Roaming"
    QString title;
    QString detail;
};

namespace Diagnostics
{
QList<Finding> analyse(const QHash<QString, BssInfo> &catalogue,
                       const QList<MeasurementPoint> &points,
                       const QList<RoamRecord> &roams,
                       const QList<StickyWarning> &sticky,
                       double coverageThresholdDbm);
}
