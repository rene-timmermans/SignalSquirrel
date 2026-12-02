# SignalSquirrel

<img src="icons/256-apps-com.infodatek.signalsquirrel.png" width="64" alt="SignalSquirrel icon">

Wi-Fi site survey, heatmaps and IEEE 802.11k/v/r roaming diagnostics for KDE Plasma.
C++20, Qt 6 Widgets and KDE Frameworks 6 (KXmlGui), so it looks and behaves like any other KDE application.

## Features

- **Site survey**: load a floor plan, enable *Measure Mode* and click where you stand. Each click runs an active scan and stores every BSS heard at that spot.
- **Heatmaps** (inverse distance weighting): best signal, roaming candidate (2nd best AP), AP overlap above a threshold, a single BSSID, or the associated link. Filter by SSID and band.
- **Networks**: live BSS table with band, channel, width, security/AKM, 802.11k (neighbour report), 802.11v (BTM), 802.11r (FT over the air / over DS), mobility domain, BSS Load clients and utilisation, PHY generation.
- **Channels**: spectrum style view per band (2.4, 5, 6 GHz) like classic Wi-Fi analyzers: every BSS is drawn over the frequencies its (wide) channel really occupies, as high as its signal. The least used channels for a chosen width are listed and marked; 2.4 GHz only considers 1/6/11, 6 GHz 20 MHz only Preferred Scanning Channels, DFS channels are flagged.
- **Roaming**: live link signal chart, roam reconstruction from nl80211 MLME events (authentication algorithm reveals FT vs. full auth, duration, port authorisation, hard roams), sticky client detection.
- **Diagnostics**: per SSID consistency of k/v/r, FT misconfiguration (MDIE without FT AKM and vice versa), multiple mobility domains, mixed security, channel utilisation, coverage and overlap from the survey, slow/failed/ping-pong roams.
- Export heatmap (PNG with legend), measurements and roaming log (CSV). Surveys are saved as `.ssq` (JSON with embedded floor plan).

## Requirements

- KDE Frameworks >= 6.11, Qt >= 6.8
- libnl 3 (`libnl-3.0`, `libnl-genl-3.0`)
- NetworkManager (used to request scans without root)

On Arch: `pacman -S --needed base-devel cmake extra-cmake-modules ninja libnl networkmanager-qt kxmlgui kconfigwidgets kiconthemes kcrash ki18n`

## Install

Packages are attached to each GitHub release:

| Distribution | Package | Install |
|---|---|---|
| Arch Linux | `signalsquirrel-<version>-1-x86_64.pkg.tar.zst` | `sudo pacman -U <file>` |
| Debian 13 (trixie) | `signalsquirrel_<version>-1.debian13_amd64.deb` | `sudo apt install ./<file>` |
| Ubuntu 26.04 LTS | `signalsquirrel_<version>-1.ubuntu26.04_amd64.deb` | `sudo apt install ./<file>` |
| Fedora 45 | `signalsquirrel-<version>-1.fc45.x86_64.rpm` | `sudo dnf install ./<file>` |

KDE Frameworks 6.11 or newer is required, so older releases such as Ubuntu
24.04 are not supported. `SHA256SUMS` lists the checksums.

To build the packages yourself, run `scripts/package.sh` (needs podman). Each
package is built in a clean container of its distribution, with the unit tests
in the package check, and then installed in a second clean container where the
app must start. The results land in `dist/`. Packaging files are in
`packaging/`.

## Build

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
ninja -C build
./build/bin/signalsquirrel
```

Install system wide with `sudo ninja -C build install`.

## Privileges

No root needed. Scans are requested through NetworkManager (polkit), results and link statistics are read via nl80211, and roaming events come from the nl80211 `mlme` multicast group. A direct nl80211 scan (interfaces not managed by NetworkManager) requires `CAP_NET_ADMIN`.

## Limitations

- 802.11v BTM requests and 802.11k neighbour report frames are handled inside wpa_supplicant and are not visible through nl80211; the app shows what the APs advertise, not the frames exchanged.
- FT over the DS produces no authentication frame, so the method is reported as unknown for those roams.
- Roam duration is measured from the first roam related MLME event until the (re)association; for PSK/EAP without FT the 4-way handshake follows after that and is only included when the driver reports *port authorized*.

See [CHANGELOG.md](CHANGELOG.md) for release notes.
