#!/usr/bin/env bash
# Runs all libFuzzer targets in parallel.
#   scripts/fuzz.sh [seconds per target] [workers per target] [targets...]
# Crashes land in fuzz/artifacts/<target>/, the growing corpus in fuzz/corpus/<target>/.
set -euo pipefail
cd "$(dirname "$0")/.."

SECONDS_PER_TARGET=${1:-3600}
WORKERS=${2:-3}
shift $(( $# > 2 ? 2 : $# )) || true
TARGETS=("$@")
[ ${#TARGETS[@]} -eq 0 ] && TARGETS=(fuzz_ieparser fuzz_survey fuzz_nl80211 fuzz_roaming fuzz_heatmap)

if [ ! -x build-fuzz/bin/fuzz_ieparser ]; then
    CC=clang CXX=clang++ cmake -S . -B build-fuzz -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo \
        -DSIGNALSQUIRREL_FUZZ=ON -DBUILD_TESTING=OFF >/dev/null
fi
ninja -C build-fuzz >/dev/null
python3 scripts/make-seeds.py >/dev/null

export ASAN_OPTIONS=${ASAN_OPTIONS:-detect_leaks=0:abort_on_error=1:symbolize=1}
export UBSAN_OPTIONS=${UBSAN_OPTIONS:-print_stacktrace=1:halt_on_error=1}
export QT_QPA_PLATFORM=offscreen
export QT_LOGGING_RULES="*.debug=false;*.warning=false"

pids=()
for t in "${TARGETS[@]}"; do
    mkdir -p "fuzz/corpus/$t" "fuzz/artifacts/$t" "fuzz/logs"
    (
        cd "fuzz/logs"
        nice -n 19 "../../build-fuzz/bin/$t" "../corpus/$t" "../seeds/$t" \
            -artifact_prefix="../artifacts/$t/" \
            -max_total_time="$SECONDS_PER_TARGET" \
            -workers="$WORKERS" -jobs=1000000 -rss_limit_mb=4096 -timeout=10 \
            -print_final_stats=1 > "$t.log" 2>&1
    ) &
    pids+=($!)
done
status=0
for p in "${pids[@]}"; do wait "$p" || status=1; done

echo "== artifacts"
find fuzz/artifacts -type f | sort || true
exit $status
