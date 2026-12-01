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

### SSQ-004: heap over-read on short nl80211 attributes
- Severity: medium (read-only out-of-bounds; input is trusted, only the kernel or root can send
  to our generic netlink sockets, so no security impact)
- Found by: `fuzz_nl80211` first long run, 30 Nov 2026 (309 crash files, all this class:
  38 of 40 sampled in `Parse::eventAttrs`, one each in `interfaceAttrs` and `scanAttrs`)
- Target: next release (0.2.0)
- Details: the parsers call `nla_parse` without a policy and then read fixed sizes
  (`macToString` 6 bytes, `nla_get_u32/u16`) without checking `nla_len`. A driver or kernel bug
  sending a short attribute makes us read past it.
- Fix: pass `nla_policy` tables (NLA_U32, NLA_U16, `minlen = ETH_ALEN` for MAC/BSSID) to
  `nla_parse`/`nla_parse_nested`, and use `strnlen` for IFNAME. Then rerun
  `build-fuzz/bin/fuzz_nl80211 fuzz/artifacts/fuzz_nl80211/*` to confirm all reproducers are gone.

### SSQ-005: fuzz_roaming reports out-of-memory and slow units over long runs
- Severity: low (test harness; no single input reproduces it)
- Found by: `fuzz_roaming` first long run, 30 Nov 2026 (33 `oom-*`, 5 `slow-unit-*`)
- Target: next release (0.2.0)
- Details: each artifact runs in a few milliseconds on its own. Memory grows across iterations in
  one fuzzing process. Likely cause: `RoamingMonitor::completeRoam` schedules a
  `QTimer::singleShot` per roam, and without a running event loop in the harness those timers
  never fire. In the application the event loop runs them after one second.
- Next step: in the harness call `QCoreApplication::sendPostedEvents` and destroy pending timers
  per iteration (or inject a timer factory); confirm with `-rss_limit_mb` on a long run.

### SSQ-006: no SSID when the driver does not report it in GET_INTERFACE
- Severity: medium (missing result on some drivers; trusted input)
- Found by: integration test `interfaceReportsAssociation`, 1 Dec 2026 (mac80211_hwsim; iwlwifi on
  the workstation does report it)
- Target: next release (0.2.0)
- Effect: empty SSID in the interface selector and status bar, and the sticky client detection
  never fires because it compares scan SSIDs with the (empty) interface SSID.
- Fix: fall back to the SSID of the BSS with `NL80211_BSS_STATUS_ASSOCIATED` in the scan dump,
  as `iw dev <if> link` does.

### SSQ-008: mobility domain shown in reversed byte order
- Severity: low (display only; equality checks between APs are unaffected)
- Found by: integration test `scanSeesBothApsWithRoamingFeatures`, 1 Dec 2026
- Target: next release (0.2.0)
- Details: hostapd `mobility_domain=a1b2` sends the octets a1 b2; wpa_supplicant and hostapd show
  "a1 b2". We read a little endian integer and show 0xb2a1, which does not match what an admin
  configured. Fix: format the two octets in wire order.

## Fixed

### SSQ-007: every roam through mac80211 is classified as a hard roam
- Severity: medium (wrong diagnostic result on practically all Linux drivers; trusted input, no
  security impact). Note: this affects the core roaming diagnostics, see the maintainer's choice.
- Found by: integration test `fastTransitionRoamIsReconstructed`, 1 Dec 2026
- Fixed: 1 Dec 2026, on the maintainer's decision (not deferred)
- Details: mac80211 logs "disconnect from AP X for new auth to Y" and emits a locally generated
  NL80211_CMD_DEAUTHENTICATE before authenticating with the target, also for FT. `RoamingMonitor`
  treats any deauth/disassoc/disconnect before the authentication as a hard roam, so the roam
  list shows "(after disconnect)" and diagnostics warn about hard roams that are normal roams.
- Fix: the deauth/disassoc direction is taken from the frame (SA equals BSSID means sent by the AP).
  A local leave with reason 1 (mac80211 "for new auth/assoc", confirmed in net/mac80211/mlme.c) or
  3 (leaving) followed within one second by authentication or association is part of the roam.
  AP-initiated disconnects, reason 4 (connection loss) and longer gaps stay hard roams. The
  duration still starts at the local leave. Verified by unit tests and the integration test.
