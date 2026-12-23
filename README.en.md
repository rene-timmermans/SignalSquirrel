# SignalSquirrel

[Nederlands](README.md) · **English**

<img src="icons/256-apps-com.infodatek.signalsquirrel.png" width="64" alt="SignalSquirrel icon">

Wi-Fi site survey for Linux (KDE Plasma) and Windows. Walk through a building with your laptop, click on the floor plan
where you are standing and see straight away where coverage is good, which channels are free and how smoothly
your connection roams from one access point to the next, with 802.11k, 802.11v and 802.11r.

![Heatmap of a site survey on a floor plan](docs/screenshots/site-survey.png)

More: [networks](docs/screenshots/networks.png) · [channels](docs/screenshots/channels.png) ·
[speed test](docs/screenshots/speed-test.png). The office in these pictures is made up.

## What it does

**Site survey**
- Load a floor plan (any common image: a scan, a PDF export or a photo of the evacuation plan), switch on
  Measure Mode and click where you are standing. Every click runs a scan and records every access point
  received, plus your own connection.
- Measurement points coloured by their value; for each point you see everything measured there, with the
  access point you were connected to in bold. Delete points with Del or the right mouse button.
- Zoom with Ctrl and the mouse wheel, move by dragging.

**Heatmaps**
- Five views: signal strength of the best access point (coverage), the roaming candidate (the second best
  access point), AP overlap above a threshold, the reach of a single access point and the signal of your own
  connection.
- Filter by network and band (2.4, 5 or 6 GHz), with an adjustable threshold, opacity and spread, and values
  next to the points.
- Export as PNG with a legend, for a report.

**Networks**
- Every access point around you, with band, channel, channel width, signal, security (with the AKM suites),
  802.11k (neighbour report), 802.11v (BSS Transition Management), 802.11r (over the air or over DS),
  mobility domain, number of clients and channel utilisation, and the Wi-Fi standard up to Wi-Fi 7.
- Filter by SSID, BSSID, channel or security; double-click an access point to see its reach on the heatmap.

**Analysis**
- A score from 0 to 100 for the connection you have right now, with partial scores for signal, speed,
  channel and security, and in plain language what is good and what could be better.
- The speed is compared with what your own connection can do (Wi-Fi generation, MCS, spatial streams and
  channel width), and you are told about a stronger access point your laptop does not switch to, a
  better band of the same network, many retransmitted frames and missing 802.11k/v/r.

**Devices**
- Who else is on your network: phones, computers, printers, TVs, cameras and more, with IP address,
  name, manufacturer and type of device.
- No administrator rights needed: ARP, NetBIOS, mDNS (Bonjour) and reverse DNS.

**Channels**
- A spectrum graph per band, like a Wi-Fi analyser app: every network drawn over the frequencies its (wide)
  channel really occupies, as high as its signal, with a colour per SSID.
- Advice on the least used channels for the channel width you want to use. In 2.4 GHz only 1, 6 and 11, in
  6 GHz only the preferred scanning channels; DFS channels are marked.
- Channel rating beside the graph: every channel with 0 to 10 stars, the number of access points and the interference.

**Time Graph**
- The signal of every access point in a band over the last minutes up to an hour, one line per access point.
  While the page is open, SignalSquirrel scans every 5 seconds; pausing freezes the graph.

**Speed Test**
- Download, upload, ping and jitter, against Cloudflare or your own LibreSpeed server (for example on the LAN,
  to measure only the Wi-Fi). Every result is kept with the SSID, channel and signal at that moment. The test only
  runs when you click Start.

**Roaming**
- Live signal chart of your connection, with every roam marked.
- Every roam recorded from the Linux kernel's events: from which access point to which, the method (full
  authentication, Fast Transition, SAE or FILS), the duration, the time until the connection could carry data
  again, and the signal before and after. Hard and failed roams stand out.
- Sticky client warning: your laptop holds on to a weak access point while a much stronger access point of
  the same network is nearby.
- Every raw MLME event, and export as CSV.

**Diagnostics**
- A list of findings per network: 802.11k/v/r not set up the same on every access point, an incomplete
  802.11r configuration, multiple mobility domains, mixed security, a busy channel, weak coverage, little
  roaming overlap, slow, hard or failed roams, ping-pong roaming and sticky clients.

**Files**
- Surveys are saved as .ssq files, floor plan included; double-click one to open it. Measurements and the
  roaming log can be exported as CSV.

**Help**
- Extensive handbook in English and Dutch (F1), covering every function and every menu command. Numbered
  chapters, a clickable table of contents, search with every match highlighted and the Contents, Previous
  and Next buttons; the window stays open next to your work.

**Workspace**
- Looks and works like any other KDE application: Breeze icons, your own colour scheme, toolbars and
  shortcuts to your liking, and panels you can detach and place anywhere.
- No administrator rights needed: scans go through NetworkManager, on Windows through the Windows Wi-Fi service.

## Installing

Download the package for your distribution from the latest
[release](https://github.com/rene-timmermans/SignalSquirrel/releases/latest). Your package manager installs
everything SignalSquirrel needs along with it. SignalSquirrel then appears in the menu (Internet), or start it
with `signalsquirrel`.

| Distribution | Install | Remove |
|---|---|---|
| Arch, EndeavourOS (updated) | `sudo pacman -U signalsquirrel-<version>-<release>-x86_64.pkg.tar.zst` | `sudo pacman -R signalsquirrel` |
| Manjaro stable (updated) | `sudo pacman -U signalsquirrel-manjaro-<version>-<release>-x86_64.pkg.tar.zst` | `sudo pacman -R signalsquirrel` |
| SteamOS 3.9.5+ (3.9) stable, Steam Deck desktop mode | `sudo pacman -U signalsquirrel-steamos-<version>-<release>-x86_64.pkg.tar.zst` | `sudo pacman -R signalsquirrel` |
| Debian 13 | `sudo apt install ./signalsquirrel_<version>-<release>.debian13_amd64.deb` | `sudo apt remove signalsquirrel` |
| Ubuntu 26.04 LTS | `sudo apt install ./signalsquirrel_<version>-<release>.ubuntu26.04_amd64.deb` | `sudo apt remove signalsquirrel` |
| Fedora 45 | `sudo dnf install ./signalsquirrel-<version>-<release>.fc45.x86_64.rpm` | `sudo dnf remove signalsquirrel` |

Use the package for your distribution and version; do not use the Arch package on Manjaro or SteamOS.
If a release has no matching package, that platform combination has not been approved for that release.
SteamOS requires a writable system; SteamOS updates can remove locally installed packages.

You need a Wi-Fi adapter, NetworkManager and KDE Frameworks 6.11 or newer. Tested with Intel
(`iwlwifi`) and Realtek (`rtw88`, Steam Deck) adapters; other drivers should work but are not
tested, see [known issues](docs/known-issues.md#wi-fi-hardware-tested). Older versions such as
Ubuntu 24.04 are outside the support matrix. New releases must pass the
[platform and release checks](docs/releasing.md): installation and execution of the final package, plus
automated X11 and upgrade checks on Debian, Ubuntu and Fedora. Arch uses the confirmed functional
baseline; the SteamOS package is tested in a container, not on a Steam Deck for every release. Checksums and test evidence ship
with the release. Existing releases are not retroactively certified: the original 0.4.0-1 Arch package
requires Qt 6.12 and is unsuitable for SteamOS with Qt 6.11. Use the separate SteamOS build instead.

### Windows

For Windows 10 and 11 (64-bit) the release has `signalsquirrel-<version>-windows-x64-setup.exe`. The
installer installs for you only by default, without administrator rights, and opens .ssq files with
SignalSquirrel. You can also unpack the zip and start `signalsquirrel.exe` directly. Remove it under
Settings > Apps.

Windows shows Wi-Fi networks only to apps that may use your location. Turn on *Location services* and
*Let desktop apps access your location* under Settings > Privacy & security > Location; the installer
offers to open that page straight away. On Windows, Analysis shows the speed of your connection without
MCS, spatial streams and channel width, which Windows does not report.

## Language

SignalSquirrel is available in English and Dutch. By default it follows the language of your desktop. Choose a
fixed language under **Settings > Language**: SignalSquirrel then restarts, so everything in the window,
including the menus, dialogs and the handbook, uses the new language. Your open survey is opened again.

## What's new

**1.2.0** Measurements of different places stay apart: the hour of Time Graph saved with a survey no longer
mixes with new scans, and New and Open start with an empty graph. A very large floor plan is scaled down,
so the survey always opens again. *Scan when opened* on the Devices page can be switched off.

**1.1.0** SignalSquirrel is now also available for Windows 10 and 11, with an installer that installs
without administrator rights and opens .ssq files with a double click. Every page works on Windows: site
survey, heatmaps, networks, channels, devices, speed test and roaming. When Windows keeps the Wi-Fi
networks hidden, the message opens the location settings with one click.

**1.0.0** The first stable release. Surveys saved by any earlier version open, and settings and the
speed test history survive updates; every 1.x keeps it that way. After a "too many requests" answer,
*Start Test* counts down the time the server asks to wait; from five Cloudflare tests in an hour the
page warns, and for a site survey it recommends your own LibreSpeed server. Every page works with the
keyboard and the graphs are read out by a screen reader. The Time Graph is saved with a survey, and
the speed test history can be exported as CSV. A first start opens an example survey of a made-up
office, so you see at once how it works.

**0.5.1** A sturdier speed test and time graph. The speed test transfers at most about 300 MB per test, no longer reads without limit what a
server sends back, refuses compression and redirects, and reports a failed connection as an error
instead of a result that is too low. No scans run during the test, and *Via* shows the interface
towards the test server. The time graph stays fast with very many access points and no longer jumps
when the clock is changed. *About SignalSquirrel* is a plain window like in the sister applications.

**0.5.0** New Time Graph and Speed Test pages, and a channel rating with stars on the Channels page.
Also more accurate measurements: a measurement now always uses a scan that started after
your click, not one that NetworkManager was already running and that was partly collected at
the previous spot. Without NetworkManager, a scan waits for a scan already in progress instead of failing.

**0.4.3** Fixes from a second code review. Roams are detected more accurately, the heatmap counts an
access point with several bands or SSIDs once, a Wi-Fi adapter you plug in or remove is followed, and
measurement times are correct in another time zone. Network names are never shown as formatted text.

**0.4.2** Fixes from a code review. A CSV export can no longer contain spreadsheet formulas from
network names, network names with unusual characters and hidden networks are handled correctly, Wi-Fi 7
on 320 MHz is shown with its real width, and the coverage diagnosis also counts the spots where the
network is not received at all. Save and export ask before replacing an existing file.

**0.4.1** Separate packages for Arch, Manjaro and SteamOS on the Steam Deck, so SignalSquirrel starts on
each of them. Every release is now installed and tested on all supported systems before it is published.

**0.4.0** Two new tabs. Analysis gives your current connection a score from 0 to 100, with partial scores
for signal, speed, channel and security and in plain language what is good and what could be better.
Devices shows who else is on your network: phones, computers, printers, TVs and more, with name, IP
address, manufacturer and type.

**0.3.1** SignalSquirrel starts on the Networks tab, which shows something straight away, even without a
floor plan; loading a floor plan, opening a survey or switching on Measure Mode takes you to Site Survey. The
Heatmap and Measurement Points panels no longer stay away after closing on another tab, and What's This? is
gone from the Help menu.

**0.3.0** Fully available in Dutch, with a language choice under Settings > Language that the whole window
follows. A handbook of its own (F1) in English and Dutch, in a separate window with search, table of contents
and the Contents, Previous and Next buttons. A closed panel comes back through the View menu. Report Bug and
Donate are gone from the Help menu, and the Fit to Page button is back in the toolbar.

**0.2.1** An application icon of its own, packages for Arch, Debian, Ubuntu and Fedora, and .ssq files open
with a double click.

**0.2.0** First release: site survey with heatmaps, networks, channels with free channel advice, roaming
diagnostics and a list of findings.

## Licence

SignalSquirrel is free software under the [GNU General Public License v3.0 or later](LICENSE).

Building, testing or translating it yourself: see [docs/development.md](docs/development.md).
