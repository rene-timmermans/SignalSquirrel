#!/bin/bash
# Runs as root inside the VM: wispy-guest.sh <build directory> <results directory>
set -u
BUILD=$1
OUT=$2
status=0
export QT_LOGGING_RULES="signalsquirrel.analyzer*=true" LC_ALL=C.UTF-8 HOME=/tmp
modprobe dummy_hcd && modprobe raw_gadget && modprobe usbhid || exit 1

node() { # the device file of the made-up Wi-Spy
    for d in /sys/bus/usb/devices/*/; do
        if [ "$(cat "$d/idVendor" 2>/dev/null)" = 1dd5 ]; then
            printf '/dev/bus/usb/%03d/%03d\n' "$(cat "$d/busnum")" "$(cat "$d/devnum")"
        fi
    done
}

for product in 5000 5001 5002; do
    echo "== product $product"
    "$BUILD/bin/fake-wispy" $product 12 >"$OUT/device-$product.log" 2>&1 &
    fake=$!
    for _ in $(seq 50); do [ -n "$(node)" ] && break; sleep 0.1; done
    sleep 1
    readlink "$(dirname "$(grep -l 1dd5 /sys/bus/usb/devices/*/idVendor)")"/*:1.0/driver
    chmod 600 "$(node)"
    setpriv --reuid=65534 --regid=65534 --clear-groups env SSQ_ITEST_ACCESS=0 "$BUILD/bin/ssq-wispy-itest" || status=1
    chmod 666 "$(node)" # what the udev rule does for the user who is logged in
    setpriv --reuid=65534 --regid=65534 --clear-groups "$BUILD/bin/ssq-wispy-itest" || status=1
    wait $fake
done
dmesg | grep -E 'KASAN|UBSAN|WARNING|BUG:|Oops' && status=1
echo "guest exit status: $status"
echo $status >"$OUT/status"
