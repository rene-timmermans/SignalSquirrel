#!/usr/bin/env bash
# Runs only inside the disposable package-test container.
set -euo pipefail
phase=$1
fixture=$2
output=/tmp/ssq-gui/$phase
profile=/tmp/ssq-gui/profile
install -d -o ssq-test -g ssq-test "$output" "$profile" /tmp/ssq-gui/runtime
chmod 700 /tmp/ssq-gui/runtime
runuser -u ssq-test -- env DISPLAY=:91 QT_QPA_PLATFORM=xcb \
    XDG_RUNTIME_DIR=/tmp/ssq-gui/runtime SSQ_DEVICE_SCAN=manual \
    dbus-run-session -- python3 /release/scripts/acceptance/gui-check.py \
    --output "$output" --fixture "$fixture" --phase "$phase" --profile "$profile"
