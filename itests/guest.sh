#!/usr/bin/env bash
# Runs INSIDE the virtme-ng guest as root. Sets up two FT/11k/11v access points
# and a station on mac80211_hwsim radios, runs the integration tests and checks
# the kernel log for KASAN, UBSAN, lockdep and WARN reports.
#   guest.sh <build dir> <output dir>
set -uo pipefail
# As root on a real system this would reconfigure its network: only in the VM.
if ! grep -qw ssq_itest_guest=1 /proc/cmdline; then
    echo "guest.sh runs inside the test VM; start itests/run.sh instead" >&2
    exit 2
fi
BUILD=$1
OUT=$2
WORK=$(mktemp -d)
mkdir -p "$OUT"
log() { echo "[guest] $*"; }

dmesg -C
modprobe mac80211_hwsim radios=3 2>/dev/null || true
sleep 1
AP1_IF=$(iw dev | awk '/Interface/ {print $2}' | sort | sed -n 1p)
AP2_IF=$(iw dev | awk '/Interface/ {print $2}' | sort | sed -n 2p)
STA_IF=$(iw dev | awk '/Interface/ {print $2}' | sort | sed -n 3p)
[ -n "$STA_IF" ] || { log "mac80211_hwsim did not create three radios"; iw dev; exit 2; }
for i in "$AP1_IF" "$AP2_IF" "$STA_IF"; do ip link set "$i" up 2>/dev/null || true; done

SSID=ssq-itest
PSK=correct-horse-battery
AP1_BSSID=$(cat /sys/class/net/"$AP1_IF"/address)
AP2_BSSID=$(cat /sys/class/net/"$AP2_IF"/address)
STA_MAC=$(cat /sys/class/net/"$STA_IF"/address)

ap_conf() { # iface channel bssid nas_id other_bssid other_nas
    cat <<CONF
interface=$1
driver=nl80211
ctrl_interface=$WORK/hostapd
ssid=$SSID
hw_mode=g
channel=$2
wpa=2
wpa_key_mgmt=WPA-PSK FT-PSK
rsn_pairwise=CCMP
wpa_passphrase=$PSK
ieee80211w=1
mobility_domain=a1b2
ft_over_ds=0
ft_psk_generate_local=1
nas_identifier=$4
r1_key_holder=${3//:/}
pmk_r1_push=0
rrm_neighbor_report=1
rrm_beacon_report=1
bss_transition=1
wnm_sleep_mode=0
CONF
}
ap_conf "$AP1_IF" 1 "$AP1_BSSID" ap1 >"$WORK/ap1.conf"
ap_conf "$AP2_IF" 6 "$AP2_BSSID" ap2 >"$WORK/ap2.conf"
hostapd -d -B -P "$WORK/ap1.pid" -f "$OUT/hostapd-ap1.log" "$WORK/ap1.conf" || { log "hostapd ap1 failed"; cat "$OUT/hostapd-ap1.log"; exit 2; }
hostapd -d -B -P "$WORK/ap2.pid" -f "$OUT/hostapd-ap2.log" "$WORK/ap2.conf" || { log "hostapd ap2 failed"; cat "$OUT/hostapd-ap2.log"; exit 2; }

cat >"$WORK/sta.conf" <<CONF
ctrl_interface=$WORK/wpas
network={
    ssid="$SSID"
    psk="$PSK"
    key_mgmt=FT-PSK WPA-PSK
    ieee80211w=1
    bssid=$AP1_BSSID
}
CONF
wpa_supplicant -B -i "$STA_IF" -c "$WORK/sta.conf" -f "$OUT/wpa_supplicant.log" -dd
for _ in $(seq 1 30); do
    wpa_cli -p "$WORK/wpas" -i "$STA_IF" status 2>/dev/null | grep -q wpa_state=COMPLETED && break
    sleep 1
done
wpa_cli -p "$WORK/wpas" -i "$STA_IF" status | grep -q wpa_state=COMPLETED || { log "station did not connect"; exit 2; }
# Allow roaming to any BSS of the ESS after the initial association.
wpa_cli -p "$WORK/wpas" -i "$STA_IF" set_network 0 bssid any >/dev/null

# wpa_cli / hostapd_cli in the test use the default socket dirs.
ln -sfn "$WORK/wpas" /var/run/wpa_supplicant
ln -sfn "$WORK/hostapd" /var/run/hostapd

export SSQ_SSID=$SSID SSQ_STA_IF=$STA_IF SSQ_AP1_IF=$AP1_IF SSQ_AP2_IF=$AP2_IF
export SSQ_AP1_BSSID=$AP1_BSSID SSQ_AP2_BSSID=$AP2_BSSID
export ASAN_OPTIONS=detect_leaks=1:abort_on_error=1 UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1
export QT_QPA_PLATFORM=offscreen
log "sta=$STA_IF ($STA_MAC) ap1=$AP1_IF ($AP1_BSSID) ap2=$AP2_IF ($AP2_BSSID)"

"$BUILD/bin/ssq-itest" -o "$OUT/itest.txt,txt" -o "$OUT/itest.xml,junitxml" -o -,txt
test_status=$?

dmesg >"$OUT/dmesg.txt"
kernel_status=0
if grep -E "BUG: KASAN|UBSAN:|WARNING: CPU|possible circular locking|BUG: |general protection|kernel BUG" "$OUT/dmesg.txt" >"$OUT/kernel-reports.txt"; then
    log "kernel reports found:"
    cat "$OUT/kernel-reports.txt"
    kernel_status=3
fi
log "itest exit $test_status, kernel check $kernel_status"
[ $test_status -ne 0 ] && exit $test_status
exit $kernel_status
