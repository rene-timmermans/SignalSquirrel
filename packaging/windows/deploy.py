#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Makes an installed SignalSquirrel tree self-contained for Windows.

Run after `cmake --install build --prefix <stage>` with the MSYS2 environment
the program was built in (UCRT64). Copies the Qt and KDE Frameworks plugins,
every DLL they and the program need, icons, colour schemes, translations and
the IEEE OUI list into <stage>, so that <stage>/bin runs on any Windows 10 or
11 computer and can be packed by the installer.

    deploy.py --msys <msys2 ucrt64 prefix> --stage <install prefix> [--oui oui.txt]
"""
import argparse
import shutil
import struct
import sys
from pathlib import Path

# Qt plugins the program uses: the Windows platform, styles (Breeze and the
# native fallback), SVG icons and images, TLS for the speed test and network
# reachability.
QT_PLUGINS = [
    "platforms/qwindows.dll",
    "styles/breeze6.dll",
    "styles/qmodernwindowsstyle.dll",
    "iconengines/qsvgicon.dll",
    "imageformats/qgif.dll",
    "imageformats/qico.dll",
    "imageformats/qjpeg.dll",
    "imageformats/qsvg.dll",
    "tls/qschannelbackend.dll",
    "tls/qcertonlybackend.dll",
    "networkinformation/qnetworklistmanager.dll",
    "kiconthemes6/iconengines/KIconEnginePlugin.dll",
]
# KDE Frameworks catalogs of the frameworks the program links, per language.
LANGUAGES = ["nl"]
KF_CATALOGS = [
    "kcolorscheme6.mo",
    "kconfig6_qt.qm",
    "kconfigwidgets6.mo",
    "kcoreaddons6_qt.qm",
    "ki18n6.mo",
    "kiconthemes6.mo",
    "kitemviews6_qt.qm",
    "kwidgetsaddons6_qt.qm",
    "kxmlgui6.mo",
    "kglobalaccel6_qt.qm",
    "kwindowsystem6_qt.qm",
]
QT_CATALOGS = ["qtbase_{}.qm", "qt_{}.qm"]


def imports(path):
    """Names of the DLLs a PE file imports (normal and delay loaded)."""
    data = path.read_bytes()
    pe = struct.unpack_from("<I", data, 0x3C)[0]
    if data[pe:pe + 4] != b"PE\0\0":
        raise SystemExit(f"{path}: not a PE file")
    sections = struct.unpack_from("<H", data, pe + 6)[0]
    optional_size = struct.unpack_from("<H", data, pe + 20)[0]
    optional = pe + 24
    magic = struct.unpack_from("<H", data, optional)[0]
    directories = optional + (112 if magic == 0x20B else 96)
    table = optional + optional_size

    def offset(rva):
        for i in range(sections):
            s = table + 40 * i
            size, address, raw_size, raw = struct.unpack_from("<IIII", data, s + 8)
            if address <= rva < address + max(size, raw_size):
                return rva - address + raw
        return None

    def name_at(rva):
        o = offset(rva)
        return data[o:data.index(b"\0", o)].decode() if o is not None else None

    names = []
    for index, entry_size, name_field in ((1, 20, 12), (13, 32, 4)):
        rva = struct.unpack_from("<I", data, directories + 8 * index)[0]
        o = offset(rva) if rva else None
        while o is not None:
            entry = data[o:o + entry_size]
            if entry == bytes(entry_size):
                break
            name = name_at(struct.unpack_from("<I", entry, name_field)[0])
            if name:
                names.append(name)
            o += entry_size
    return names


def copy(source, target):
    target.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(source, target)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--msys", required=True, type=Path, help="MSYS2 prefix, e.g. C:/msys64/ucrt64")
    parser.add_argument("--stage", required=True, type=Path, help="CMake install prefix of SignalSquirrel")
    parser.add_argument("--oui", type=Path, help="IEEE OUI list (oui.txt) for device vendors")
    args = parser.parse_args()
    msys = args.msys.resolve()
    stage = args.stage.resolve()
    bindir = stage / "bin"
    exe = bindir / "signalsquirrel.exe"
    if not exe.exists():
        raise SystemExit(f"{exe} is missing: run cmake --install first")

    plugin_root = msys / "share/qt6/plugins"
    for plugin in QT_PLUGINS:
        copy(plugin_root / plugin, bindir / plugin)
    # Plugins next to the program; translations in a folder of their own.
    (bindir / "qt.conf").write_text("[Paths]\nPrefix = .\nPlugins = .\nTranslations = translations\n")

    # Every DLL that is in the MSYS2 prefix; the rest is part of Windows.
    available = {p.name.lower(): p for p in (msys / "bin").glob("*.dll")}
    queue = [exe] + [bindir / p for p in QT_PLUGINS]
    done = set()
    while queue:
        binary = queue.pop()
        for name in imports(binary):
            key = name.lower()
            if key in done or key not in available:
                continue
            done.add(key)
            target = bindir / available[key].name
            copy(available[key], target)
            queue.append(target)

    data = bindir / "data"
    for item in ["icons/breeze/breeze-icons.rcc", "icontheme.rcc"]:
        copy(msys / "bin/data" / item, data / item)
    for scheme in (msys / "bin/data/color-schemes").glob("*.colors"):
        copy(scheme, data / "color-schemes" / scheme.name)
    for language in LANGUAGES:
        for catalog in KF_CATALOGS:
            source = msys / "bin/data/locale" / language / "LC_MESSAGES" / catalog
            if source.exists():
                copy(source, data / "locale" / language / "LC_MESSAGES" / catalog)
        for pattern in QT_CATALOGS:
            name = pattern.format(language)
            source = msys / "share/qt6/translations" / name
            if source.exists():
                copy(source, bindir / "translations" / name)
    if args.oui:
        copy(args.oui, data / "hwdata/oui.txt")

    # Import libraries and CMake files are of no use to the installed program.
    for leftover in [stage / "lib", stage / "include"]:
        shutil.rmtree(leftover, ignore_errors=True)
    print(f"{len(done)} DLLs, {len(QT_PLUGINS)} plugins deployed to {bindir}")


if __name__ == "__main__":
    sys.exit(main())
