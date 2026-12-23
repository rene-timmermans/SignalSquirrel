#!/usr/bin/env bash
# Build an AddressSanitizer binary for the soak test on SteamOS.
# It is built in the same frozen SteamOS baseline as the release package. SteamOS
# has no static libasan, so the libasan of that baseline goes along and is found
# next to the binary (rpath $ORIGIN); it runs beside the installed package on a Deck.
#
#   scripts/soak/build.sh OUTPUT_DIRECTORY
#
# The output directory receives signalsquirrel-asan, its libasan, run.sh, summarize.py and
# build-info.txt: copy that directory to the Deck and start run.sh there.
set -euo pipefail

ROOT=$(cd "$(dirname "$0")/../.." && pwd)
OUT=${1:?usage: scripts/soak/build.sh OUTPUT_DIRECTORY}
mkdir -p "$OUT"
OUT=$(cd "$OUT" && pwd)
IMAGE=$(python3 "$ROOT/scripts/release.py" image steamos)
WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT

podman run --rm -v "$ROOT:/release:ro" -v "$OUT:/out" -v "$WORK:/work" \
    -e CMAKE_BUILD_PARALLEL_LEVEL="$(nproc)" "$IMAGE" bash -euo pipefail -c '
    bash /release/scripts/container-package.sh prepare arch steamos > /work/prepare.log
    pacman -S --noconfirm --needed base-devel cmake extra-cmake-modules ninja gettext \
        qt6-base kcoreaddons ki18n kxmlgui kconfigwidgets kwidgetsaddons kiconthemes \
        kcrash networkmanager-qt libnl poppler-qt6 > /work/deps.log
    # Same guard as the release build: never newer than the SteamOS baseline.
    while read -r name baseline; do
        installed=$(pacman -Q "$name")
        if [[ $(vercmp "${installed#* }" "$baseline") -gt 0 ]]; then
            echo "SteamOS baseline drift: $installed exceeds $baseline" >&2
            exit 1
        fi
    done < /release/packaging/steamos/baseline-versions.txt
    cmake -S /release -B /work/build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DBUILD_TESTING=OFF \
        -DCMAKE_CXX_FLAGS="-fsanitize=address -fno-omit-frame-pointer" \
        -DCMAKE_EXE_LINKER_FLAGS="-fsanitize=address" -DCMAKE_BUILD_RPATH="\$ORIGIN" > /work/configure.log
    cmake --build /work/build --target signalsquirrel
    # Resolve libasan from the baseline, not from an earlier copy next to the binary.
    rm -f /out/libasan.so*
    install -m 755 /work/build/bin/signalsquirrel /out/signalsquirrel-asan
    asan=$(ldd /out/signalsquirrel-asan | awk "/libasan/ {print \$3}")
    test -n "$asan"
    install -m 644 "$asan" "/out/$(basename "$asan")"
    readelf -d /out/signalsquirrel-asan | grep -q "RUNPATH.*\$ORIGIN"
    { grep -E "^(NAME|VERSION_ID|BUILD_ID)=" /etc/os-release; pacman -Q qt6-base glibc gcc-libs; } > /out/build-info.txt
'
install -m 755 "$ROOT/scripts/soak/run.sh" "$OUT/run.sh"
install -m 644 "$ROOT/scripts/soak/summarize.py" "$OUT/summarize.py"
{
    echo "source: $(git -C "$ROOT" describe --always --dirty)"
    echo "binary sha256: $(sha256sum "$OUT/signalsquirrel-asan" | cut -d" " -f1)"
} >> "$OUT/build-info.txt"
cat "$OUT/build-info.txt"
