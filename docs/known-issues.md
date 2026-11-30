# Known issues

Triage policy

| Severity | Meaning | Handling |
|---|---|---|
| Critical | Memory corruption or code execution reachable from untrusted input (beacons, survey files) | Stop, report to the maintainer, who decides: fix now and restart the test cycle, or defer |
| High | Crash or hang reachable from untrusted input, data loss, wrong security verdict | Same as critical |
| Medium | Crash or wrong result that needs trusted input (kernel, root) or unusual local state | Deferred to the next release |
| Low | Cosmetic, diagnostics imprecise, robustness without user impact | Deferred to the next release |

Medium and low issues with a security impact are handled like high.

Untrusted inputs: information elements in beacons and probe responses (anyone in radio range),
`.ssq` survey files (exchanged between people). Trusted inputs: nl80211 messages (only the kernel
or root can send to our netlink sockets), local configuration.

## Open

### SSQ-001: ping-pong roaming is never detected
- Severity: low (diagnostics incomplete, no security impact)
- Found by: unit test `diagnosticstest::roamFindings`, 30 Nov 2026
- Target: next release (0.2.0)
- Details: `Diagnostics::analyse` compares `roams[i-2].fromBssid` with the current target and
  `roams[i-1].toBssid` with the current source. For A→B, B→A that pattern never matches; the check
  should compare the current roam with the previous one (reversed pair within 30 s).
- Test is marked `QEXPECT_FAIL`; remove the marker with the fix.

### SSQ-002: negative roam duration after a backwards clock jump
- Severity: low (wrong value displayed, no untrusted input involved)
- Found by: `fuzz_roaming` smoke run, 30 Nov 2026
- Target: next release (0.2.0)
- Details: `RoamingMonitor` timestamps events with the wall clock (`QDateTime::currentMSecsSinceEpoch`).
  When NTP steps the clock back during a roam, `durationMs` / `authorizedMs` become negative.
  Fix: use a monotonic clock (`QElapsedTimer` / `CLOCK_MONOTONIC`) for durations and keep wall
  clock only for display.
- Reproducer: `fuzz/seeds/fuzz_roaming/clockjump`. The fuzz harness skips the invariant when the
  clock went back; remove that guard with the fix.

### SSQ-003: out-of-range signal values cause undefined behaviour in qRound()
- Severity: medium (UB reachable from an untrusted `.ssq` file; on x86-64 the conversion yields
  INT_MIN, so the effect is a nonsense value in the UI, no crash and no memory safety impact)
- Found by: `fuzz_heatmap` smoke run (UBSan float-cast-overflow), 30 Nov 2026
- Target: next release (0.2.0)
- Details: `Heatmap::formatValue`, `MainWindow::refreshPointList` and several diagnostics
  messages call `qRound()` on signal values read from survey files without range checks.
  Fix: validate on load (`Survey::loadFromData`: reject or clamp signals outside -150..+30 dBm,
  coordinates outside the floor plan, non-finite numbers) and clamp before rounding.
- The heatmap harness clamps values to ±1e9; remove that guard with the fix.
