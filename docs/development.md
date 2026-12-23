# Development

C++20, Qt 6 Widgets and KDE Frameworks 6 (KXmlGui), so SignalSquirrel looks and behaves like any other KDE
application.

## Requirements

- KDE Frameworks >= 6.11, Qt >= 6.8
- libnl 3 (`libnl-3.0`, `libnl-genl-3.0`)
- Poppler with its Qt 6 library (`poppler-qt6`), for floor plans in PDF files
- NetworkManager (used to request scans without root)
- gettext (translations)

On Arch: `pacman -S --needed base-devel cmake extra-cmake-modules ninja gettext libnl poppler-qt6 networkmanager-qt kxmlgui kconfigwidgets kiconthemes kcrash ki18n`

## Build

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
ninja -C build
./build/bin/signalsquirrel
```

Run from the build tree, the application uses the translations compiled into `build/locale`. Install system
wide with `sudo ninja -C build install`.

## Tests

See [testing.md](testing.md) for every test layer (unit tests, GUI smoke test, language switching, handbook,
sanitizers, static analysis, fuzzing and the KASAN integration tests) and [known-issues.md](known-issues.md)
for the triage policy.

## Translations

Strings are translated with KI18n (gettext). After changing user-visible text, run
`scripts/translations.sh` to update `po/signalsquirrel.pot` and merge it into `po/<lang>/signalsquirrel.po`,
then translate the new entries. The test `translationstest` fails while a catalog has missing, fuzzy or
untranslated strings.

The language choice (*Settings > Language*) is stored in `~/.config/klanguageoverridesrc`, where KDE's own
language dialog keeps it, and applied before `QApplication` is created (`src/language.cpp`), so KDE
Frameworks and Qt load their catalogs in the same language.

The handbook lives in `src/handbook/handbook-<lang>.html`. `handbooktest` fails when a menu command has no
entry (`<a name="action-...">`) in every language, when the languages have different topics, or when a link
points nowhere.

## Packages

`scripts/package.sh [arch] [manjaro] [steamos] [debian] [ubuntu] [fedora]` builds candidates
with Podman. Set `DIST` to a new directory for each run. Packaging inputs live in `packaging/`.
Every candidate must pass the installed-package probe and its own platform checks. Building a subset
cannot qualify a release. See [releasing.md](releasing.md) for the support matrix, desktop acceptance,
upgrade tests, evidence collection, publication gate and CI workflows.

## Windows

The Windows version is built with MSYS2 (UCRT64), which ships Qt 6 and KDE Frameworks 6. Instead of
nl80211 and NetworkManager it uses the Native Wi-Fi API (`src/wlan_win.cpp` implements the functions and
the monitor of `src/nl80211.h`), the IP Helper API for the neighbour cache, the default gateway and the
routes, and it bundles the IEEE OUI list. Everything else is shared.

In an MSYS2 UCRT64 shell with the packages listed in `.github/workflows/windows.yml`:

```sh
scripts/windows-package.sh dist
```

builds with warnings as errors, runs the unit and GUI tests, deploys every DLL, plugin, icon and catalog
next to the program (`packaging/windows/deploy.py`), runs `--check-installation` in English and Dutch with
only Windows on the PATH, and makes the installer (Inno Setup, `packaging/windows/signalsquirrel.iss`) and
a portable zip. The installer is installed silently, checked again and uninstalled. It also
checks that an update keeps files of the user and that a folder with other files is refused, so the script
does not run on a computer where SignalSquirrel is installed. The `Package compatibility` workflow does
this on every push to main and every pull request; the files go through the release gate with the Linux packages.

What Windows does not report: MCS, spatial streams and channel width of the link (the Analysis tab
describes the speed without a link maximum), the authentication method of a roam, beacon loss and
signal averages. Scans need location access for desktop apps (Windows 11 24H2 and later).
`icons/signalsquirrel.ico` is made from the PNG icons by `packaging/windows/make-ico.py`.

## Privileges

No root needed. Scans are requested through NetworkManager (polkit), results and link statistics are read via
nl80211, and roaming events come from the nl80211 `mlme` multicast group. A direct nl80211 scan (interfaces
not managed by NetworkManager) requires `CAP_NET_ADMIN`.

## Limitations

- 802.11v BTM requests and 802.11k neighbour report frames are handled inside wpa_supplicant and are not
  visible through nl80211; the application shows what the access points advertise, not the frames exchanged.
- FT over the DS produces no authentication frame, so the method is reported as unknown for those roams.
- Roam duration is measured from the first roam related MLME event until the (re)association; for PSK/EAP
  without FT the 4-way handshake follows after that and is only included when the driver reports
  *port authorized*.

Release notes: [CHANGELOG.md](../CHANGELOG.md).
