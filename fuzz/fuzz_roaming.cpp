// SPDX-License-Identifier: GPL-3.0-or-later
// Drives the roam reconstruction state machine with arbitrary event orders,
// including clock jumps, and checks its invariants.
#include "diagnostics.h"
#include "roamingmonitor.h"

#include <QCoreApplication>

#include <cstddef>
#include <cstdint>

namespace
{
const QString Bssids[] = {
    QStringLiteral("02:00:00:00:00:01"),
    QStringLiteral("02:00:00:00:00:02"),
    QStringLiteral("02:00:00:00:00:03"),
    QString(),
};
}

extern "C" int LLVMFuzzerInitialize(int *, char ***)
{
    // Qt may rewrite argc/argv; give it its own copy, never libFuzzer's.
    static int qtArgc = 1;
    static char qtName[] = "fuzz_roaming";
    static char *qtArgv[] = {qtName, nullptr};
    static QCoreApplication app(qtArgc, qtArgv);
    return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    RoamingMonitor monitor;
    monitor.setPollingEnabled(false);
    WifiInterface iface;
    iface.ifindex = 3;
    iface.name = QStringLiteral("wlan0");
    iface.ssid = QStringLiteral("Fuzz");
    monitor.setInterface(iface);

    QList<BssInfo> scan;
    for (int i = 0; i < 3; ++i) {
        BssInfo b;
        b.bssid = Bssids[i];
        b.ssid = iface.ssid;
        b.signalDbm = -40 - 10 * i;
        scan << b;
    }

    // The wall clock may jump in both directions (NTP); the monotonic clock only moves forward.
    qint64 wall = 1'700'000'000'000;
    qint64 mono = 1'000'000;
    monitor.setLatestScan(scan, mono);

    // 6 bytes per step: kind, bssid, status, reason/alg, time delta (2 bytes)
    for (size_t off = 0; off + 6 <= size; off += 6) {
        const uint8_t *s = data + off;
        // Signed time delta lets the wall clock jump backwards like NTP does.
        const int16_t delta = int16_t(uint16_t(s[4]) | (uint16_t(s[5]) << 8));
        wall += delta;
        mono += delta < 0 ? -delta : delta;
        if (s[0] % 11 == 10) {
            StationInfo st;
            st.valid = s[1] % 5 != 4;
            st.bssid = Bssids[s[1] % 4];
            st.signalDbm = -30 - s[2] % 70;
            monitor.processStation(st, wall, mono);
            continue;
        }
        MlmeEvent ev;
        ev.type = MlmeEvent::Type(s[0] % 9);
        ev.ifindex = s[3] & 0x80 ? 4 : 3;
        ev.timestampMs = wall;
        ev.monotonicMs = mono;
        ev.bssid = Bssids[s[1] % 4];
        ev.statusCode = s[2] % 4 == 0 ? 0 : s[2];
        ev.reasonCode = s[3] & 0x3f;
        ev.authAlgorithm = (s[3] & 0x07) - 1;
        ev.timedOut = s[2] & 0x80;
        ev.byAp = s[3] & 0x40; // the only bit of this byte that is otherwise unused
        monitor.handleMlmeEvent(ev);
    }

    for (const auto &r : monitor.roams()) {
        if (r.durationMs < -1 || r.authorizedMs < -1 || (r.success && r.fromBssid.isEmpty())) {
            // A successful roam always starts at a known access point.
            // A negative duration other than the "unknown" marker is a logic error.
            __builtin_trap();
        }
    }
    (void)Diagnostics::analyse({}, {}, monitor.roams(), monitor.stickyWarnings(), -67);
    return 0;
}
