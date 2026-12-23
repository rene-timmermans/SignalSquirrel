#!/usr/bin/env bash
# Host side of the integration tests. Builds the tests (with ASan/UBSan), makes
# sure the KASAN kernel exists and runs itests/guest.sh inside virtme-ng.
# Requires: virtme-ng, hostapd, iw, wpa_supplicant, qemu, KVM access.
#   itests/run.sh
set -euo pipefail
cd "$(dirname "$0")/.."
ROOT=$PWD
CACHE=${SSQ_KERNEL_CACHE:-$HOME/.cache/signalsquirrel/kernel}

for tool in vng hostapd hostapd_cli iw wpa_supplicant wpa_cli qemu-system-x86_64; do
    command -v "$tool" >/dev/null || { echo "missing: $tool (see itests/README.md)" >&2; exit 2; }
done

KERNEL=$(ls -1d "$CACHE"/linux-*/arch/x86/boot/bzImage 2>/dev/null | sort -V | tail -1 || true)
if [ -z "$KERNEL" ]; then
    itests/kernel.sh
    KERNEL=$(ls -1d "$CACHE"/linux-*/arch/x86/boot/bzImage | sort -V | tail -1)
fi
KSRC=${KERNEL%/arch/x86/boot/bzImage}

CC=clang CXX=clang++ cmake -S . -B build-itest -G Ninja -DCMAKE_BUILD_TYPE=Debug \
    -DSIGNALSQUIRREL_SANITIZE=ON -DBUILD_TESTING=ON >/dev/null
ninja -C build-itest ssq-itest

OUT=$ROOT/build-itest/itest-results/$(date +%Y%m%d-%H%M%S)
mkdir -p "$OUT"
cd "$KSRC"
set +e
# Pass the image explicitly: "vng --run" without an argument boots the HOST kernel.
vng --run "$KERNEL" --user root --cpus 4 --memory 4G --append "mac80211_hwsim.radios=3 ssq_itest_guest=1" --rwdir "$OUT" --cwd "$ROOT" \
    --exec "$(printf 'bash %q %q %q' "$ROOT/itests/guest.sh" "$ROOT/build-itest" "$OUT")"
status=$?
set -e
echo "results: $OUT (exit $status)"
exit $status
