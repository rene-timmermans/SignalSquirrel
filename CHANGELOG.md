# Changelog

## 1.3.0 (2026-12-23)

Floor plans straight from a PDF file, and a Spectrum page that shows how busy the air really is.

### Added

- A *Spectrum* page: how much of the time every channel is busy, how much of that the adapter could not decode as
  Wi-Fi, the noise floor, and the same channels over time. Channels that may suffer from interference get a remark.
  It uses the channel measurements of the Linux driver (nl80211 survey) and otherwise the load that access points report.
- The *Spectrum* page shows the real spectrum when a MetaGeek Wi-Spy is plugged in (first generation, 24x, 24i and
  DBx): current, average and maximum, a waterfall and the networks found. Linux packages install a udev rule for
  access without administrator rights; on Windows it goes through the HID driver.
  Wi-Spy support has been tested with simulated devices only.
- *Load Floor Plan* accepts PDF files. A file with more than one page shows a preview of each page to
  choose from, for instance one per floor. Large sheets are drawn at up to 5000 pixels.

## 1.2.0 (2026-12-23)

Measurements of different places stay apart, and SignalSquirrel is stricter with files and answers
from the network.

### Added

- Devices: *Scan when opened* can be switched off for networks where a scan of every address is
  not wanted. The choice is remembered.
- A message when Wi-Fi events were lost, because the roaming log may then be incomplete.
- `SECURITY.md`, and a signed statement of origin for every installer (`gh attestation verify`).

### Changed

- The Time Graph saved with a survey no longer mixes with new scans. Until *Resume* the saved hour
  stays as it was, also when you save again; *Resume* starts an empty graph. New, Open and loading
  the first floor plan start with an empty graph, so signals of one place do not end up in the
  survey of another. *Clear* also removes the saved hour.
- Releases no longer wait for a test on a Steam Deck. The SteamOS package is still built, installed
  and started in a container of the SteamOS baseline.
- *Delete Measurement Point* (Del) only works while the Site Survey page is open.
- *Open* asks for the file first and only then about unsaved changes.
- A floor plan of more than 50 megapixels is scaled down. Before, the survey could be saved but not
  opened again.

### Fixed

- Survey files are checked further when opened: size, number of points and access points, and text
  where a BSSID belongs. Tags in a name show up as text in every tooltip and dialog.
- A survey with a damaged floor plan opens with a warning, and Save no longer replaces the original.
- Devices: only answers to our own questions count, and many answers no longer slow down the page.
- A password in the address of a speed test server is no longer stored with the waiting time, and
  the page warns that the settings file holds it unprotected.
- CSV exports: a formula after a semicolon, tab or line break inside a value is neutralised too.
- The network list after an access point was listed twice, a measurement that kept waiting after
  the adapter was removed, and an event list that kept growing.
- A heatmap export only replaces an existing image when the new one is complete.
- Windows: the installer refuses a folder with other files and leaves files of your own alone on an
  update. It does not take over .ssq from another program.

## 1.1.0 (2026-12-13)

SignalSquirrel is now also available for Windows 10 and 11.

### Added

- Windows: an installer (`signalsquirrel-<version>-windows-x64-setup.exe`) and a portable zip.
  The installer installs for the current user without administrator rights, opens .ssq files
  with SignalSquirrel and offers to open the location settings. Scans, link statistics and
  roaming events come from the Windows Wi-Fi service; devices, the default gateway and the
  route of the speed test from the Windows network tables. Every page works.
- Windows: when Windows keeps Wi-Fi networks hidden because desktop apps may not use the
  location, the message has an *Open Location Settings* button.
- The `Windows` workflow builds, tests and packages every change on Windows and attaches the
  installer to a release.

### Changed

- Settings are written with `syncNow()` on KDE Frameworks 6.33 and newer.

## 1.0.0 (2026-12-10)

The first stable release. Surveys saved by any earlier version open, settings and the speed
test history survive updates, and every 1.x keeps it that way (`docs/compatibility.md`). The
speed test respects the limits of the test server, the application works with the keyboard
and a screen reader, and the Time Graph is saved with a survey.

### Added

- Channels: in 5 GHz the spectrum marks 5350–5470 MHz, between channels 64 and 100, as
  *Not available*, reserved for radar and aviation; hovering over it explains why.
- First start: a new installation opens an example survey of a made-up office, so the
  Site Survey page shows at once how it works. *Open Example* on the empty Site Survey page
  brings it back; an update does not open it.
- Keyboard: *View > Next Page* and *Previous Page* (Ctrl+PageDown, Ctrl+PageUp) switch
  pages, and Tab reaches every control, also the channel ratings and the Time Graph. On
  the Time Graph the arrow keys highlight one line after another, Escape shows all lines.
- Time Graph: saving a survey also saves the last hour of the Time Graph. Opening the
  survey shows it paused, ending at the right edge; *Resume* continues live. Older versions
  open such a survey and ignore the Time Graph.
- Speed test: *Export as CSV* beside the earlier results, also as *File > Export > Export
  Speed Test History as CSV*.
- Screenshots of a made-up office in the AppStream metadata, so software centres show
  them, and in the README; `scripts/screenshots.sh` recreates them.
- Screen readers: the channel spectrum, the Time Graph, the signal chart, the channel
  stars, the speed gauge and the connection score are described with their values.

### Changed

- Speed test: when a server answers "429 Too Many Requests", *Start Test* counts down the
  time it asks to wait in its Retry-After header (5 minutes when it does not say, at most
  2 hours) and stays disabled for that server until then, also after a restart. The error
  says from what time the server can be tested again. Another server can be tested
  meanwhile.
- Speed test: a server that answers with an HTTP error is reported as refusing the test,
  not as unreachable.
- Speed test: from five Cloudflare tests in the last hour the page warns that Cloudflare
  blocks an address that tests a lot, and points to an own LibreSpeed server.
- Speed test: the page and the handbook recommend an own LibreSpeed server for a test at
  every spot of a site survey; it measures only the Wi-Fi and has no limit. The handbook
  explains how to run one.
- Dutch: the application and the handbook address you informally ("je"), like the README.

### Documentation

- `docs/known-issues.md` lists the Wi-Fi hardware SignalSquirrel was tested on (Intel
  `iwlwifi`, Realtek `rtw88` in the Steam Deck); other drivers are not tested.

### Release tooling

- A GitHub release shows the summary from "What's new" in the README, also when it is
  published, instead of the text for a candidate awaiting the Steam Deck test.
- The upgrade acceptance starts from v0.5.1, and checks that the language, the Wi-Fi
  interface, the speed test server and the speed test history survive the update.
- `scripts/soak/` builds and runs an eight hour AddressSanitizer soak test on SteamOS and
  judges memory growth after the first hour.
- A survey saved by every published release (0.2.0 to 0.5.1) is kept in the tests and
  must open with all its content; `docs/compatibility.md` states what 1.x keeps.

### Fixed

- The window can be made narrow again. The Heatmap panel shrinks again after it was wide;
  rows of controls on Channels, Time Graph and Speed Test continue on a next line; long
  texts on Roaming and Devices wrap, and a long network name in the status bar is cut off
  with its full text in the tooltip.
- Handbook: the sections of "Roaming" and "All menu commands" were numbered 8.x and 11.x.
- Time Graph: with only connected access points above the per-band limit, trimming the
  history could read before the start of a list.

## 0.5.1 (2026-12-07)

Fixes from a code review of 0.5.0.

### Fixed

- Speed test: answers to the ping and to uploads are cut off above 64 KiB and the ping
  phase has a 20 second deadline, so a broken or hostile server can no longer fill the
  memory or keep the test waiting. Compression is not requested and a compressed answer
  is not unpacked, so it cannot inflate the download result. Redirects are refused.
- Speed test: a connection that fails or moves no data ends the test with an error that
  names the HTTP status, instead of a result based on the other connections. Empty
  answers no longer make the test request again in a tight loop.
- Speed test: no scans run while a test is in progress, neither from *Scan Continuously*
  nor from the Time Graph page; a scan takes the adapter off its channel.
- Speed test: *Via* and the warning show the interface towards the test server, not the
  default route. Only the server's own processing time is subtracted from the ping.
- Speed test: each direction now also stops after 200 MB down or 100 MB up, so a test
  transfers at most about 300 MB instead of several hundred megabytes per direction on
  a fast connection. Cloudflare limits the volume one address can test per hour.
- Speed test: no cookies are sent or kept, and every test opens new connections.
  Cloudflare could otherwise keep answering "429 Too Many Requests" for the rest of the
  session once it had limited one test. A 429 answer now says to try again later.
- Speed test: the server row keeps its shape when you switch between Cloudflare and an
  own server. The server list stays next to its label, the address field has a fixed
  width and *Start Test* has one size at the right edge.
- *Help > About SignalSquirrel* is one plain window in the style of the sister
  applications: mascot, version, makers, licence and website.
- Speed test: the stored history is checked when it is read; values out of range are not
  shown. Speeds are rounded before the unit is chosen (no more "1.000 Mbps").
- Time Graph: at most 256 access points per band are kept and 48 lines drawn, so a flood
  of fake beacons can no longer make the window hang. The graph runs on a clock that is
  not affected when the system time is changed, and a beacon kept in the kernel cache
  no longer turns into an extra point.
- Time Graph: the live scan stops while the window is minimised and does not try to
  scan without a Wi-Fi adapter.

### Changed

- A weekly CI run measures once against Cloudflare, to notice changes to its endpoints.

## 0.5.0 (2026-12-07)

0.4.4 was prepared but never published; its fixes are part of this release.

### Added

- Time Graph page: the signal of every access point in a band over time, one line
  per access point, coloured by SSID like the Channels page. While the page is shown
  and not paused it scans every 5 seconds; a legend entry can be clicked to highlight
  a line. The history covers the last hour and starts over on another interface.
- Channel rating on the Channels page: every channel the advice considers, with
  0 to 10 stars, the number of overlapping access points and the interference.
  Green stars mark the same recommended channels as the graph.
- Speed Test page: download, upload, ping and jitter against Cloudflare
  (speed.cloudflare.com) or your own LibreSpeed server. Runs only when started;
  the last 100 results are kept with the Wi-Fi connection they were measured on,
  and the page warns when internet traffic does not go through the Wi-Fi adapter.

### Fixed

- A measurement no longer takes the results of a scan that NetworkManager or
  wpa_supplicant had already started before the click; those were partly collected
  at the previous spot. The scanner asks again, at most twice, within the same time-out.
- Without NetworkManager, a scan request while another scan runs no longer fails with
  "Object busy": the scanner waits for that scan and then scans itself. The scan
  time-out now counts from the start of the application's own scan.
- Errors that the kernel returns for nl80211 requests are reported with their own
  message; the nl80211 connection is reused instead of opened for every query.

### Tests

- Measurements, selection and adapters are tested in the main window with a stand-in
  for the Wi-Fi hardware (New and Open during a measurement, switching or replugging an
  adapter). The GUI smoke test starts from a clean configuration.
- `docs/review-regressions.md` lists the test that guards every code review finding.

### Release tooling

- The previous installers used for the upgrade acceptance are checked against a
  SHA256 pinned in `packaging/platforms.json`, not only against the GitHub asset digest.

## 0.4.3 (2026-12-04)

### Security

- Network and device names are never rendered as rich text (labels, tooltips,
  diagnostics, channel graph).

### Fixed

- Roam detection records only real roams: a timeout without progress, a leave
  without a destination, a roam to the current BSSID and a disconnect from an unknown
  access point are no longer counted. The SSID lookup is retried while it finds nothing.
- WPA1 AKMs, FT-PSK-SHA384 and PSK-SHA384, the RSN default AKM and the FILS
  authentication algorithms are recognised; 160 and 80+80 MHz widths are read correctly.
- Wi-Fi adapters that are plugged in or removed are followed; a scan of a previous
  interface is discarded.
- No empty measurement point from stale scan results; file names with a dot get their
  extension.
- An access point counts once for roaming candidate, AP overlap and the roaming
  findings: candidates and overlap are compared within one band, several SSIDs on one
  radio are one access point.
- Plural forms, numeric sorting in the point details, case insensitive sorting of
  networks, network rows that keep their selection across scans, no pending marker in
  an export, a caption and unit in the exported legend, zoom on very large plans,
  signal chart clipping, legend redrawn on resize and theme change.
- Device discovery on /31 networks, workstation names without the MAC address,
  emoji in device names, Galaxy Book as a computer, Intelbras no longer as Intel.
- Measurement times are saved in UTC; CSV exports include the UTC offset.
- The chosen language also applies when `LC_ALL=C` is set.
- Tests no longer touch the user configuration; the roaming fuzzer covers
  disconnects by the access point.

## 0.4.2 (2026-12-04)

### Security

- CSV export: values starting with `=`, `+`, `-`, `@`, tab or CR are prefixed with `'`
  so spreadsheets do not evaluate them; BSSIDs are escaped as well.
- SSIDs: control, bidi and line separator characters are replaced; an SSID of only
  zero bytes (hidden network) counts as empty.
- Surveys: floor plans above 50 megapixels are refused, point ids and centre
  frequencies are bounded.

### Fixed

- A pending measurement no longer lands in a new or opened survey; a click during a
  running scan measures with the next scan.
- Coverage diagnostics count points where the network is not received.
- The analysis no longer takes other hidden networks for the current one, and no
  longer reports a 20 MHz connection from basic rates.
- 320 MHz channels are read from the EHT Operation element.
- Save and export ask before replacing a file when the extension is added.
- Selection reset after New/Open, unsaved changes kept when a language restart
  fails, channel ranking order, spans without a channel number, BSSID combo label,
  deterministic diagnostics, no ping-pong with an unknown access point, legend
  label position, one security classification for label and score.
- The roaming monitor looks up the SSID once per access point instead of every
  500 ms, and its event list is capped.

### Release tooling

- Actions pinned to commit SHAs; publication requires a build and tag on main;
  safer asset replacement; separate concurrency groups per event.

## 0.4.1 (2026-12-02)

- Separate native package builds for Arch, Manjaro stable and SteamOS 3.9.
- Arch runtime dependency versions follow the libraries used to build the executable.
- Test installed package resources, rendering, translations and survey save/reopen.
- Block publication without all native platform builds, automatic Debian/Ubuntu/Fedora GUI and upgrade acceptance, Arch/SteamOS user confirmations and matching checksums.
- Preserve immutable image IDs, package versions, test logs and source provenance.
- Require GCC/Clang, sanitizers, clang-format, clang-tidy, clazy and cppcheck; preserve exit codes and full logs.

## 0.4.0 (2026-12-02)

### Added

- *Analysis* tab: a score from 0 to 100 for the current connection (signal,
  speed, channel and security) with remarks in plain language. The speed is
  measured against the maximum of the link itself, from the MCS, spatial
  streams, width and Wi-Fi generation that nl80211 now reports.
- *Devices* tab: the devices on the network of the chosen interface, found
  without root through ARP, NetBIOS, mDNS and reverse DNS, with manufacturer
  (IEEE OUI list from hwdata or ieee-data) and type.
- Handbook chapters for both tabs, including how the scores are calculated.
- Fuzz target `fuzz_devices` for the mDNS, NetBIOS, ARP and route parsers;
  `fuzz_nl80211` also runs the connection analysis.

## 0.3.1 (2026-12-02)

### Changed

- The application starts on the Networks tab, which is useful without a floor
  plan; Site Survey is the second tab. Loading a floor plan, opening a survey or
  switching on Measure Mode switches to Site Survey.
- The Help menu no longer shows *What's This?*: no part of the window has such
  a text.

### Fixed

- The Heatmap and Measurement Points panels stayed closed after a restart when
  the application was closed on a tab other than Site Survey.
- Unit tests compared English messages while an installed Dutch catalog could
  translate them; they now run in the C locale.

## 0.3.0 (2026-12-02)

### Added

- Dutch translation of the whole application, and *Settings > Language* to
  choose between the system language, English and Nederlands. The application
  restarts after a change so menus, dialogs and the KDE and Qt components all
  follow the choice; the open survey is reopened.
- SignalSquirrel Handbook (F1): searchable manual in its own window, in English
  and Dutch, with contents, Previous/Next and highlighted search matches. It
  replaces the link to docs.kde.org.
- *View > Show Heatmap Panel* and *Show Measurement Points Panel* to bring back a
  closed panel.
- Dutch name and description in the desktop file and metainfo.

### Changed

- The Help menu no longer shows *Report Bug* and *Donate*.

### Fixed

- The *Fit to Page* toolbar button was missing (wrong action name).
- Four netlink error messages were not translatable.

## 0.2.1 (2026-12-02)

### Added

- Application icon, installed in the hicolor theme (16 to 512 px) and shown in
  the window, the About dialog and the launcher.
- Packages for Arch Linux, Debian 13, Ubuntu 26.04 LTS and Fedora 45, built and
  smoke tested in clean containers with `scripts/package.sh`.
- MIME type `application/x-signalsquirrel` for `.ssq` survey files.
- LICENSE file (GPL-3.0-or-later).

## 0.2.0 (2026-12-01)

First tagged release.

### Features

- Site survey on a floor plan with heatmaps: strongest signal, second strongest
  signal, access point overlap, a single BSSID and the link signal.
- Networks table with 802.11k, 802.11v and 802.11r support, mobility domain,
  BSS load and PHY standard per BSSID.
- Channels view in the style of a spectrum graph, with free channel advice per
  band and channel width (2.4 GHz: 1/6/11, 6 GHz: PSC channels, DFS marked).
- Roaming monitor based on nl80211 events: roam method (open, SAE, FT),
  duration, hard roams, sticky clients.
- Diagnostics: k/v/r consistency per SSID, FT misconfiguration, multiple
  mobility domains, coverage, roaming overlap, slow roams and ping-pong roaming.

### Fixed

- SSQ-001: ping-pong roaming was never detected.
- SSQ-002: negative roam duration after a backwards clock jump. Durations now
  use a monotonic clock.
- SSQ-003: out-of-range values in survey files caused undefined behaviour.
  Files are now validated when opened.
- SSQ-004: heap over-read on short nl80211 attributes.
- SSQ-005: memory growth in the roaming monitor over long sessions.
- SSQ-006: no SSID when the driver does not report it in GET_INTERFACE.
- SSQ-007: every roam through mac80211 was classified as a hard roam.
- SSQ-008: mobility domain was shown in reversed byte order.

### Compatibility

- The survey file format is now version 2. Version 1 files are converted when
  opened; files saved by 0.2.0 cannot be opened by older builds.

### Verification

- Unit tests, GUI smoke test and ASan/UBSan test run: pass.
- Integration tests in a KASAN/KFENCE/UBSAN/lockdep kernel with mac80211_hwsim,
  hostapd (FT-PSK, 11k, 11v) and wpa_supplicant: 7/7, kernel log clean.
- Quality gate (gcc and clang with -Werror, clang-format, clang-tidy, clazy,
  cppcheck): pass.
- Fuzzing: 15 minutes on all five targets without new findings; all 533
  stored reproducers from earlier runs pass.
