#!/usr/bin/env bash
# Builds, tests and packages SignalSquirrel for Windows (x64).
#
# Runs in an MSYS2 UCRT64 shell with the packages of .github/workflows/windows.yml.
#
#   scripts/windows-package.sh [dist directory]
#
# Produces in dist/windows: the installer (signalsquirrel-<version>-windows-x64-setup.exe),
# a portable zip and SHA256SUMS. The tests run in the build tree; the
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

echo "== Build $VERSION"
rm -rf "$BUILD"
cmake -G Ninja -S "$ROOT" -B "$BUILD" -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON \
    -DSIGNALSQUIRREL_WERROR=ON -DCMAKE_INSTALL_PREFIX="$STAGE"
cmake --build "$BUILD" -j "$JOBS"

echo "== Tests"
ctest --test-dir "$BUILD" --output-on-failure --timeout 600 -j "$JOBS"

echo "== Deploy"
cmake --install "$BUILD"
OUI=$BUILD/oui.txt
curl -fsSL --retry 3 -o "$OUI" https://raw.githubusercontent.com/vcrhonek/hwdata/master/oui.txt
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
ISCC=$(command -v iscc || command -v ISCC || true)
for candidate in "/c/Program Files/Inno Setup 7/ISCC.exe" "/c/Program Files (x86)/Inno Setup 6/ISCC.exe" "/c/Program Files/Inno Setup 6/ISCC.exe"; do
    [ -n "$ISCC" ] || { [ -x "$candidate" ] && ISCC=$candidate; }
done
[ -n "$ISCC" ] || { echo "Inno Setup (ISCC.exe) not found" >&2; exit 1; }
# MSYS2 would turn the /Q and /D options into paths; leave every argument as it is.
MSYS2_ARG_CONV_EXCL='*' "$ISCC" /Q "/DAppVersion=$VERSION" "/DAppFiles=$(cygpath -w "$STAGE/bin")" "/DOutputDir=$(cygpath -w "$DIST")" \
    "$(cygpath -w "$ROOT/packaging/windows/signalsquirrel.iss")"
SETUP=$DIST/signalsquirrel-$VERSION-windows-x64-setup.exe

echo "== Install, check and uninstall the installer"
TARGET=$BUILD/installed
"$SETUP" //VERYSILENT //SUPPRESSMSGBOXES //NORESTART //CURRENTUSER "//DIR=$(cygpath -w "$TARGET")" "//LOG=$(cygpath -w "$BUILD/setup.log")"
check "$TARGET/signalsquirrel.exe"
"$TARGET/unins000.exe" //VERYSILENT //SUPPRESSMSGBOXES //NORESTART
for _ in $(seq 30); do [ -e "$TARGET/signalsquirrel.exe" ] || break; sleep 1; done
[ ! -e "$TARGET/signalsquirrel.exe" ] || { echo "uninstaller left the program behind" >&2; exit 1; }

(cd "$DIST" && sha256sum ./*.exe ./*.zip > SHA256SUMS)
cat "$DIST/SHA256SUMS"
