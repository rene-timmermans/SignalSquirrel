#!/usr/bin/env bash
# Runs all libFuzzer targets in parallel.
#   scripts/fuzz.sh [seconds per target] [workers per target] [targets...]
# Exits 1 when the run produced new crash/oom/timeout artifacts.
# Crashes land in fuzz/artifacts/<target>/, the growing corpus in fuzz/corpus/<target>/.
set -euo pipefail
cd "$(dirname "$0")/.."

SECONDS_PER_TARGET=${1:-3600}
WORKERS=${2:-3}
shift $(( $# > 2 ? 2 : $# )) || true
TARGETS=("$@")
[ ${#TARGETS[@]} -eq 0 ] && TARGETS=(fuzz_ieparser fuzz_survey fuzz_nl80211 fuzz_roaming fuzz_heatmap fuzz_devices)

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

mkdir -p fuzz/logs
touch fuzz/logs/.started
pids=()
for t in "${TARGETS[@]}"; do
    mkdir -p "fuzz/corpus/$t" "fuzz/artifacts/$t" "fuzz/logs/$t"
    (
        cd "fuzz/logs/$t"
        # Jobs mode: every job restarts after a crash, so a long run keeps collecting
        # artifacts. -max_total_time applies per job there, so the total duration is
        # enforced with timeout, which signals the whole process group. (libFuzzer's
        # -fork mode crashes in its parent process with the Qt GUI harnesses.)
        timeout --kill-after=30 "$SECONDS_PER_TARGET" \
            nice -n 19 "../../../build-fuzz/bin/$t" "../../corpus/$t" "../../seeds/$t" \
            -artifact_prefix="../../artifacts/$t/" \
            -max_total_time="$SECONDS_PER_TARGET" \
            -workers="$WORKERS" -jobs=1000000 \
            -rss_limit_mb=4096 -timeout=10 -print_final_stats=1 > "../$t.log" 2>&1
        true # the timeout ending the run is the normal case
    ) &
    pids+=($!)
done
for p in "${pids[@]}"; do wait "$p" || true; done

# Exit status: 0 when this run produced no new artifacts, 1 otherwise.
status=0
echo "== artifacts per target (new this run / total)"
for t in "${TARGETS[@]}"; do
    total=$(find "fuzz/artifacts/$t" -type f | wc -l)
    new=$(find "fuzz/artifacts/$t" -type f -newer "fuzz/logs/.started" | wc -l)
    printf '%-16s %5s / %s\n' "$t" "$new" "$total"
    [ "$new" -gt 0 ] && status=1
done
exit $status
