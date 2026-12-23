#!/usr/bin/env bash
# Builds, tests and packages SignalSquirrel for Windows (x64).
#
# Runs in an MSYS2 UCRT64 shell with the packages of .github/workflows/windows.yml.
#
#   scripts/windows-package.sh [dist directory]
#
# Produces in dist/windows: the installer (signalsquirrel-<version>-windows-x64-setup.exe),
# a portable zip, the test results and the versions used. The tests run in the build tree; the
# installation check runs on the deployed tree with only Windows itself on the
# PATH, and again after a silent installation of the installer.
set -euo pipefail

ROOT=$(cd "$(dirname "$0")/.." && pwd)
DIST=$(mkdir -p "${1:-$ROOT/dist}/windows" && cd "${1:-$ROOT/dist}/windows" && pwd)
BUILD=$ROOT/build-windows
STAGE=$BUILD/stage
VERSION=$(sed -n 's/^project(signalsquirrel VERSION \([0-9.]*\).*/\1/p' "$ROOT/CMakeLists.txt")
JOBS=${JOBS:-$(nproc)}
[ -n "$VERSION" ] || { echo "no version in CMakeLists.txt" >&2; exit 1; }

# The installer is tried out below, which would replace and then remove an
# installation this computer already has.
UNINSTALL='Software\Microsoft\Windows\CurrentVersion\Uninstall\{3B7E5C21-9D4A-4F0E-8A61-2C5D7F9E4B13}_is1'
for hive in HKCU HKLM; do
    if reg.exe query "$hive\\$UNINSTALL" > /dev/null 2>&1; then
        echo "SignalSquirrel is installed on this computer; uninstall it before running this script" >&2
        exit 1
    fi
done

# Logs next to the packages, also when a step fails.
keep_logs() {
    cp "$BUILD/Testing/Temporary/LastTest.log" "$DIST/tests.log" 2>/dev/null || true
    cp "$BUILD/setup.log" "$DIST/setup.log" 2>/dev/null || true
}
trap keep_logs EXIT
pacman -Q > "$DIST/build-versions.txt"

echo "== Build $VERSION"
rm -rf "$BUILD"
cmake -G Ninja -S "$ROOT" -B "$BUILD" -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON \
    -DSIGNALSQUIRREL_WERROR=ON -DCMAKE_INSTALL_PREFIX="$STAGE"
cmake --build "$BUILD" -j "$JOBS"

echo "== Tests"
ctest --test-dir "$BUILD" --output-on-failure --timeout 600 -j "$JOBS" --output-junit "$(cygpath -m "$DIST")/tests.xml"

echo "== Deploy"
cmake --install "$BUILD"
OUI=$BUILD/oui.txt
# hwdata v0.414. Refresh the commit and the checksum together.
curl -fsSL --retry 3 -o "$OUI" https://raw.githubusercontent.com/vcrhonek/hwdata/bd71208464bc968670687bfd0fa1b70eaa833dae/oui.txt
echo "9273ba1bd0f6dcb56031888e278a58ac77ec7f33e3efd3062e4986157bd9375c *$OUI" | sha256sum --check
python "$ROOT/packaging/windows/deploy.py" --msys "$(cygpath -m /ucrt64)" --stage "$(cygpath -m "$STAGE")" --oui "$(cygpath -m "$OUI")"

# Only Windows on the PATH: a DLL the deployment missed makes the check fail.
SYSTEM_PATH="$(cygpath -u "$SYSTEMROOT")/System32:$(cygpath -u "$SYSTEMROOT")"
check() {
    local exe=$1
    for language in en_US nl; do
        echo "-- installation check ($language): $exe"
        env PATH="$SYSTEM_PATH" SSQ_CHECK_LANGUAGE=$language "$exe" --check-installation
    done
}
check "$STAGE/bin/signalsquirrel.exe"

echo "== Portable zip"
ZIP=$DIST/signalsquirrel-$VERSION-windows-x64.zip
rm -f "$ZIP"
rm -rf "$BUILD/zip" && mkdir -p "$BUILD/zip" && cp -r "$STAGE/bin" "$BUILD/zip/SignalSquirrel"
(cd "$BUILD/zip" && zip -qr9 "$ZIP" SignalSquirrel)

echo "== Installer"
# The workflow installs a pinned version and names it in ISCC_EXE.
ISCC=${ISCC_EXE:+$(cygpath -u "$ISCC_EXE")}
[ -n "$ISCC" ] || ISCC=$(command -v iscc || command -v ISCC || true)
for candidate in "/c/Program Files/Inno Setup 7/ISCC.exe" "/c/Program Files (x86)/Inno Setup 6/ISCC.exe" "/c/Program Files/Inno Setup 6/ISCC.exe"; do
    [ -n "$ISCC" ] || { [ -x "$candidate" ] && ISCC=$candidate; }
done
[ -n "$ISCC" ] || { echo "Inno Setup (ISCC.exe) not found" >&2; exit 1; }
# MSYS2 would turn the /Q and /D options into paths; leave every argument as it is.
MSYS2_ARG_CONV_EXCL='*' "$ISCC" /Q "/DAppVersion=$VERSION" "/DAppFiles=$(cygpath -w "$STAGE/bin")" "/DOutputDir=$(cygpath -w "$DIST")" \
    "$(cygpath -w "$ROOT/packaging/windows/signalsquirrel.iss")"
SETUP=$DIST/signalsquirrel-$VERSION-windows-x64-setup.exe

echo "== Install, check and uninstall the installer"
install_to() {
    "$SETUP" //VERYSILENT //SUPPRESSMSGBOXES //NORESTART //CURRENTUSER "//DIR=$(cygpath -w "$1")" "//LOG=$(cygpath -w "$BUILD/setup.log")"
}
# A folder with someone's files is refused and stays as it is.
FOREIGN=$BUILD/foreign
mkdir -p "$FOREIGN/data"
echo keep > "$FOREIGN/data/keep.txt"
echo keep > "$FOREIGN/other.dll"
if install_to "$FOREIGN"; then echo "the installer accepted a folder with other files" >&2; exit 1; fi
[ -e "$FOREIGN/data/keep.txt" ] && [ -e "$FOREIGN/other.dll" ] && [ ! -e "$FOREIGN/signalsquirrel.exe" ] \
    || { echo "the installer changed a folder with other files" >&2; exit 1; }

TARGET=$BUILD/installed
install_to "$TARGET"
check "$TARGET/signalsquirrel.exe"
# An update removes program files of the old version, not the user's own.
echo survey > "$TARGET/mine.ssq"
echo old > "$TARGET/stale.dll"
install_to "$TARGET"
check "$TARGET/signalsquirrel.exe"
[ ! -e "$TARGET/stale.dll" ] || { echo "the update left an old DLL behind" >&2; exit 1; }
[ "$(cat "$TARGET/mine.ssq")" = survey ] || { echo "the update removed a file of the user" >&2; exit 1; }
"$TARGET/unins000.exe" //VERYSILENT //SUPPRESSMSGBOXES //NORESTART
for _ in $(seq 30); do [ -e "$TARGET/signalsquirrel.exe" ] || break; sleep 1; done
[ ! -e "$TARGET/signalsquirrel.exe" ] || { echo "uninstaller left the program behind" >&2; exit 1; }

[ -e "$TARGET/mine.ssq" ] || { echo "the uninstaller removed a file of the user" >&2; exit 1; }

(cd "$DIST" && sha256sum ./*.exe ./*.zip)
