#!/usr/bin/env bash
# Build candidates; publishing requires scripts/release.py verify as well.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
exec python3 "$ROOT/scripts/release.py" build --dist "${DIST:-$ROOT/dist}" "$@"
