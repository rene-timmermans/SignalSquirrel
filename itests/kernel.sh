#!/usr/bin/env bash
# Builds the integration test kernel from a LOCAL tarball: KASAN, KFENCE, UBSAN,
# lockdep and list debugging, with cfg80211/mac80211/mac80211_hwsim built in.
#   itests/kernel.sh [tarball]
# Output: ~/.cache/signalsquirrel/kernel/linux-<version>/arch/x86/boot/bzImage
set -euo pipefail
TARBALL=${1:-$(ls -1 "$HOME"/.config/kernelbuild/linux/linux-*.tar.xz | sort -V | tail -1)}
CACHE=${SSQ_KERNEL_CACHE:-$HOME/.cache/signalsquirrel/kernel}
VERSION=$(basename "$TARBALL" .tar.xz)
SRC=$CACHE/$VERSION
mkdir -p "$CACHE"

if [ ! -d "$SRC" ]; then
    echo "Extracting $TARBALL"
    tar -C "$CACHE" -xf "$TARBALL"
fi
cd "$SRC"

# Minimal virtme-ng guest config, then the debugging and wireless options on top.
vng --kconfig \
    --configitem CONFIG_KASAN=y --configitem CONFIG_KASAN_GENERIC=y --configitem CONFIG_KASAN_INLINE=y \
    --configitem CONFIG_KASAN_VMALLOC=y --configitem CONFIG_KFENCE=y \
    --configitem CONFIG_UBSAN=y --configitem CONFIG_UBSAN_BOUNDS=y --configitem CONFIG_UBSAN_SHIFT=y \
    --configitem CONFIG_PROVE_LOCKING=y --configitem CONFIG_DEBUG_ATOMIC_SLEEP=y \
    --configitem CONFIG_DEBUG_LIST=y --configitem CONFIG_SLUB_DEBUG=y --configitem CONFIG_DEBUG_KMEMLEAK=y \
    --configitem CONFIG_DEBUG_KMEMLEAK_DEFAULT_OFF=y \
    --configitem CONFIG_PANIC_ON_OOPS=y \
    --configitem CONFIG_WLAN=y --configitem CONFIG_WIRELESS=y --configitem CONFIG_CFG80211=y --configitem CONFIG_CFG80211_DEBUGFS=y \
    --configitem CONFIG_MAC80211=y --configitem CONFIG_MAC80211_DEBUGFS=y --configitem CONFIG_MAC80211_HWSIM=y \
    --configitem CONFIG_RFKILL=y --configitem CONFIG_CRYPTO_CCM=y --configitem CONFIG_CRYPTO_GCM=y \
    --configitem CONFIG_CRYPTO_CMAC=y --configitem CONFIG_CRYPTO_AES=y \
    --configitem CONFIG_PACKET=y --configitem CONFIG_UNIX=y

make olddefconfig >/dev/null
for opt in KASAN MAC80211_HWSIM PROVE_LOCKING UBSAN KFENCE; do
    grep -q "^CONFIG_$opt=y" .config || { echo "CONFIG_$opt did not survive olddefconfig" >&2; exit 1; }
done
nice -n 10 make -j"$(nproc)" bzImage
echo "$SRC/arch/x86/boot/bzImage"
