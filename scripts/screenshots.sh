#!/usr/bin/env bash
# Recreate docs/screenshots from the made-up office in guismoketest
# (screenshotsForSoftwareCentres): no real network appears in them.
# The metainfo and the README link to these files on the main branch. The same
# survey becomes src/example/office.ssq, the example the application opens on
# its first start; rebuild afterwards.
#
#   scripts/screenshots.sh [build directory, default: build]
set -euo pipefail

ROOT=$(cd "$(dirname "$0")/.." && pwd)
BUILD=${1:-$ROOT/build}
cmake --build "$BUILD" --target guismoketest
# Use the same theme as the screenshots on OddWare.
export SSQ_DEVICE_SCAN=manual QT_STYLE_OVERRIDE=Breeze SSQ_SCREENSHOT_THEME=BreezeDark
# Use the same theme as the screenshots on OddWare.
export SSQ_DEVICE_SCAN=manual QT_STYLE_OVERRIDE=Breeze SSQ_SCREENSHOT_THEME=BreezeDark
SSQ_SCREENSHOT_DIR="$ROOT/docs/screenshots" SSQ_EXAMPLE_OUT="$ROOT/src/example/office.ssq" LANG=en_US.UTF-8 LC_ALL=en_US.UTF-8 LANGUAGE=en_US \
    QT_QPA_PLATFORM=offscreen "$BUILD/bin/guismoketest" screenshotsForSoftwareCentres
ls -l "$ROOT/docs/screenshots"
