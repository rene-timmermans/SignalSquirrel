# Development

C++20, Qt 6 Widgets and KDE Frameworks 6 (KXmlGui), so SignalSquirrel looks and behaves like any other KDE
application.

## Requirements

- KDE Frameworks >= 6.11, Qt >= 6.8
- libnl 3 (`libnl-3.0`, `libnl-genl-3.0`)
- NetworkManager (used to request scans without root)
- gettext (translations)

On Arch: `pacman -S --needed base-devel cmake extra-cmake-modules ninja gettext libnl networkmanager-qt kxmlgui kconfigwidgets kiconthemes kcrash ki18n`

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
