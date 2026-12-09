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
`.ssq` survey files (exchanged between people), HTTP answers of the speed test server (any server
a user enters, or anything on the path), the speed test history in the state file. Trusted inputs: nl80211 messages (only the kernel
or root can send to our netlink sockets), local configuration.

## Limitations

### Wi-Fi hardware tested

Tested on real hardware with two driver families:

| Adapter | Driver | Where |
|---|---|---|
| Intel Meteor Lake CNVi (8086:7e40) | `iwlwifi` | Arch Linux laptop |
| Realtek RTL8822CE | `rtw88` | Steam Deck LCD (Jupiter), SteamOS 3.9 |

Other drivers (`mt76`, `rtw89`, `ath11k`/`ath12k`, `brcmfmac` and more) are not tested. They
behave differently when scanning (how long a scan takes, `EBUSY` while connecting), in what
they report about the connection and in roaming events. SignalSquirrel reads everything
through the standard nl80211 interface, so most adapters should work; a report with the
adapter, driver and what went wrong is welcome as an issue.

## Open

None.

## Fixed

### SSQ-001: ping-pong roaming is never detected
- Severity: low
- Found by: unit test `diagnosticstest::roamFindings`
- Fixed: 1 Dec 2026
- Fix: Compares each successful roam with the previous successful one: a reversed pair within 30 s (monotonic clock) is ping-pong, reported once per AP pair.
- Covered by: `diagnosticstest::roamFindings`, `noPingPongWhenSlowOrForward`

### SSQ-002: negative roam duration after a backwards clock jump
- Severity: low
- Found by: `fuzz_roaming` smoke run
- Fixed: 1 Dec 2026
- Fix: Events and link samples carry a monotonic timestamp (`CLOCK_MONOTONIC`) next to the wall clock. Durations, windows and time-outs use only the monotonic clock; the wall clock is kept for display.
- Covered by: `roamingtest::wallClockJumpDoesNotAffectDuration`; `fuzz_roaming` now jumps the wall clock in both directions and checks the invariant without a guard

### SSQ-003: out-of-range signal values cause undefined behaviour in qRound()
- Severity: medium
- Found by: `fuzz_heatmap` smoke run (UBSan)
- Fixed: 1 Dec 2026
- Fix: `Survey::loadFromData` validates every number: signals outside -150..+30 dBm become "unknown", points without a finite position within ±1e6 are dropped, duplicate or invalid ids are renumbered, scale, bitrate, width and utilisation are range checked. All roundings of signal values and coordinates go through `boundedRound()`, which is defined for any double.
- Covered by: `surveytest::implausibleValuesAreRejected`; `fuzz_heatmap` without the clamp guard

### SSQ-004: heap over-read on short nl80211 attributes
- Severity: medium
- Found by: `fuzz_nl80211`
- Fixed: 1 Dec 2026
- Fix: All `nla_get_*` calls are replaced by checked accessors (`attrInt<T>`, `attrMac`, `attrString` with `strnlen`, `attrBytes`) that verify `nla_len` first; a short attribute yields no value instead of a read past it.
- Covered by: `nl80211parsetest::shortAttributesAreIgnored`; all 481 stored reproducers pass

### SSQ-005: fuzz_roaming reports out-of-memory and slow units over long runs
- Severity: low
- Found by: `fuzz_roaming` long run
- Fixed: 1 Dec 2026
- Fix: The cause was in the application, not only the harness: every roam scheduled a `QTimer::singleShot` to fill in the signal after the roam. The signal is now taken from the first link sample of the new AP, so no timers exist per roam.
- Covered by: `roamingtest::signalAfterRoamFromNextSample`; 15 minute fuzz run without OOM

### SSQ-006: no SSID when the driver does not report it in GET_INTERFACE
- Severity: medium
- Found by: integration test `interfaceReportsAssociation`
- Fixed: 1 Dec 2026
- Fix: `Nl80211::interfaces()` falls back to the SSID of the associated BSS in the scan results, as `iw dev <if> link` does.
- Covered by: integration test `interfaceReportsAssociation` on mac80211_hwsim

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

### SSQ-008: mobility domain shown in reversed byte order
- Severity: low
- Found by: integration test `scanSeesBothApsWithRoamingFeatures`
- Fixed: 1 Dec 2026
- Fix: The MDID is stored and shown in wire order ("a1b2", like hostapd and wpa_supplicant). Survey format version 2; version 1 files are converted on load.
- Covered by: `surveytest::version1MobilityDomainIsConverted`, `ieparsertest`, integration test against hostapd `mobility_domain=a1b2`

### SSQ-009: speed test reads server answers without a limit
- Severity: high
- Found by: code review of v0.5.0 (R1)
- Fixed: 7 Dec 2026
- Fix: Answers to the ping and to uploads are cut off above 64 KiB, the ping phase has a deadline, compression and redirects are refused, and a stream that fails or moves no data ends the test with an error.
- Covered by: `speedtesttest::endlessPingBodyFails`, `slowPingHitsTheDeadline`, `endlessUploadAnswerFails`, `gzipAnswerIsNotInflated`, `emptyDownloadsDoNotLoop`

### SSQ-010: time graph slows down with very many access points
- Severity: high
- Found by: code review of v0.5.0 (R2)
- Fixed: 7 Dec 2026
- Fix: The signal history keeps at most 256 access points per band, the graph draws at most 48 lines (the strongest, the connection and the highlighted one) and is not rebuilt while hidden. SSID colours come from a hash instead of a list search.
- Covered by: `signalhistorytest::seriesAreCapped`, `guismoketest::timeGraphCapsLines`
