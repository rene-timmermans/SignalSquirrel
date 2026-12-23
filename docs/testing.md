# Testing and stability

| Layer | Tool | Command | Runs |
|---|---|---|---|
| Unit tests | QtTest via ECM | `ctest --test-dir build` | every change |
| GUI smoke test | QtTest, offscreen; `SSQ_SCREENSHOT_DIR=<dir>` saves a PNG per page and of the handbook; measurement, selection and adapter changes run against a stand-in for the Wi-Fi hardware (`MainWindow::Backend`) | part of `ctest` | every change |
| Language switching | one process per case (Dutch on an English system, English on a Dutch system, system default both ways); checks this application, KDE Frameworks and Qt strings | part of `ctest` (`languagetest_*`) | every change |
| Connection analysis | scores, link rate maxima per Wi-Fi generation, rate history, idle detection and remarks | part of `ctest` (`connectionanalysistest`) | every change |
| Device discovery | mDNS/NetBIOS/ARP/route parsers with truncated and looping input, OUI list, classification; `SSQ_LIVE_DEVICES=<interface>` also scans that real network and prints the result | part of `ctest` (`devicediscoverytest`) | every change |
| Scan freshness | a scan that was already running when a scan was requested is not taken for it (bounded retries) | part of `ctest` (`scannertest`) | every change |
| Translations | every source string present and translated in each catalog | part of `ctest` (`translationstest`) | every change |
| Handbook | same topics in every language, no broken links, every menu command described, navigation and search | part of `ctest` (`handbooktest`) | every change |
| Sanitized unit tests | ASan + UBSan (clang) | `scripts/quality.sh` | every change |
| Static analysis | gcc/clang `-Werror`, clang-tidy, clazy, cppcheck, clang-format | `scripts/quality.sh` | every change |
| Fuzzing | libFuzzer + ASan + UBSan | `scripts/fuzz.sh [seconds] [workers]` | before a release, long runs |
| Integration | virtme-ng VM, KASAN/KFENCE/UBSAN/lockdep kernel, mac80211_hwsim, hostapd, wpa_supplicant | `itests/run.sh` | before a release |

## Mandatory source-quality evidence

`scripts/quality.sh` requires GCC, Clang, clang-format, clang-tidy, clazy and cppcheck.
Missing tools and nonzero exits fail. Unfiltered diagnostics are saved in
`build-quality/` (override `QUALITY_OUTPUT_DIR`); parallelism defaults to two jobs
and is configurable with `QUALITY_JOBS`. CI runs the same script and retains a
checksum-bound report. Its commit and source must match all release candidates.
No static analysis result substitutes for an installed-package startup test.

## Package compatibility

See [releasing.md](releasing.md) for the executable platform matrix and release gate. Run
`python3 scripts/test_release.py` to check rejection of incomplete or stale release evidence.
The internal `signalsquirrel --check-installation` probe exercises the installed executable,
assets, translations, pages, handbook and survey save/reopen. It runs with temporary settings.
The container gate requires all named tests and rejects skipped required tests
(the opt-in LAN discovery probe is exempt). Desktop, Wi-Fi and
upgrade acceptance follow the agreed coverage policy in `releasing.md`: automated X11/upgrade
checks for Debian, Ubuntu and Fedora, the confirmed Arch baseline and an optional exact-candidate Steam Deck confirmation.

## Fuzz targets

Ordered by exposure:

1. `fuzz_ieparser`: information elements from beacons/probe responses. Anyone in radio range
   controls this input, so it is the primary attack surface.
2. `fuzz_survey`: `.ssq` survey files, including a save/load round-trip check, heatmap rendering and
   diagnostics on the loaded data.
3. `fuzz_nl80211`: nl80211 replies and notifications. Only the kernel or root can send these; the
   harness links `fuzz/nlshim.cpp` so the libnl attribute accessors are instrumented.
4. `fuzz_roaming`: arbitrary MLME event orders, clock jumps and link samples into the roam
   state machine, with invariant checks.
5. `fuzz_heatmap`: interpolation with arbitrary point layouts and values.
6. `fuzz_devices`: mDNS and NetBIOS replies, which any device on the connected network can send
   (guest and public networks included), plus the ARP, route and OUI list parsers.

The GUI tests set `SSQ_DEVICE_SCAN=manual`, so opening the Devices page in a test never scans the
network the tests run on.

Seeds are synthetic (`scripts/make-seeds.py`); no captured network data is committed.
Crashes land in `fuzz/artifacts/<target>/`, reproduce with `build-fuzz/bin/<target> <file>`.

## Triage

See `docs/known-issues.md` for severity definitions and the open issues. High and critical
findings stop the cycle and go to the maintainer; medium and low findings without security
impact move to the next release. Harnesses may skip a known, deferred issue so that a long run
keeps finding new ones; every such guard references the issue ID and is removed with the fix.

## Further ideas

- Coverage guided review: `-DSIGNALSQUIRREL_COVERAGE=ON` plus `llvm-cov` on the fuzz corpus
  shows which parser branches the fuzzers never reach.
- Hostile radio environment in the VM: a third hostapd with deliberately broken elements
  (oversized SSID, truncated RSN, MDIE without FT AKM) to test the full kernel→app path.
- Long running soak test: the itest VM roaming back and forth for hours, watching memory growth
  (samples list) and kmemleak.
- Valgrind/heaptrack on a recorded session for leaks and allocation hot spots.

Review findings keep their regression tests: see [review-regressions.md](review-regressions.md).
A fix for a review finding adds a test and lists it there; listed tests are never removed or skipped.

## Soak test

`scripts/soak/build.sh DIR` builds an AddressSanitizer binary in the SteamOS baseline and puts it,
with the libasan of that baseline (SteamOS has no static one), in `DIR` with `run.sh` and
`summarize.py`. On the machine under test,
in a desktop session, `./run.sh [HOURS]` starts it with its own settings, inhibits sleep, and logs
memory, threads and open files every minute while you keep the Time Graph open with continuous
scanning. `result.json` passes when the run lasted the full time without AddressSanitizer errors and
the memory stayed flat after the first hour (under 1 MB per hour, at most 5 % or 5 MB growth).

The leak check of `scripts/quality.sh` uses `autotests/lsan.supp`: one suppression for the desktop
notification KMessageBox sends with every question, which KDE frees only after the notification
server answered.
