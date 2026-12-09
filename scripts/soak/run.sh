#!/usr/bin/env bash
# Soak test of the AddressSanitizer build (1.0 criterion A6), on the machine
# under test as the normal user, in a desktop session.
#
#   ./run.sh [HOURS]          default 8
#
# The application gets its own settings in the result directory, so the
# installed SignalSquirrel and its settings are not touched. Sleep and idle are
# inhibited while it runs. Every minute the resident memory, threads and open
# files are written to memory.csv; at the end summarize.py writes result.json.
set -euo pipefail

DIR=$(cd "$(dirname "$0")" && pwd)
HOURS=${1:-8}
[[ $HOURS =~ ^[0-9]+$ && $HOURS -ge 2 ]] || { echo "HOURS must be a whole number of at least 2" >&2; exit 2; }
OUT="$DIR/result-$(date +%Y%m%d-%H%M)"
mkdir -p "$OUT"/{config,state,cache,data}

export XDG_CONFIG_HOME="$OUT/config" XDG_STATE_HOME="$OUT/state" XDG_CACHE_HOME="$OUT/cache" XDG_DATA_HOME="$OUT/data"
# No crash dialog from KCrash: AddressSanitizer reports errors itself.
export KDE_DEBUG=1
export ASAN_OPTIONS="log_path=$OUT/asan:halt_on_error=1:detect_leaks=1:print_summary=1"

seconds=$((HOURS * 3600))
systemd-inhibit --what=idle:sleep:handle-lid-switch --who=SignalSquirrel --why="Soak test" \
    sleep $((seconds + 900)) &
inhibitor=$!
"$DIR/signalsquirrel-asan" > "$OUT/app.log" 2>&1 &
app=$!
trap 'kill "$inhibitor" 2>/dev/null || true' EXIT

echo
echo "SignalSquirrel (AddressSanitizer build) is starting."
echo "In its window: open the Time Graph page and switch on Survey > Scan Continuously."
echo "Leave the window open (not minimised) and keep the charger connected."
read -r -p "Press Enter when both are done... "
kill -0 "$app" 2>/dev/null || { echo "The application already stopped, see $OUT/app.log" >&2; exit 1; }

echo "elapsed_s,rss_kb,hwm_kb,threads,fds" > "$OUT/memory.csv"
start=$(date +%s)
echo "Measuring for $HOURS hours, until $(date -d "@$((start + seconds))" '+%H:%M'). Results: $OUT"
status=running
while true; do
    now=$(date +%s)
    elapsed=$((now - start))
    if ! kill -0 "$app" 2>/dev/null; then
        status=stopped
        break
    fi
    rss=$(awk '/^VmRSS:/ {print $2}' "/proc/$app/status")
    hwm=$(awk '/^VmHWM:/ {print $2}' "/proc/$app/status")
    threads=$(awk '/^Threads:/ {print $2}' "/proc/$app/status")
    fds=$(find "/proc/$app/fd" -mindepth 1 -maxdepth 1 2>/dev/null | wc -l)
    echo "$elapsed,$rss,$hwm,$threads,$fds" >> "$OUT/memory.csv"
    if ((elapsed >= seconds)); then
        status=completed
        break
    fi
    sleep 60
done
if [[ $status == completed ]]; then
    kill -TERM "$app" 2>/dev/null || true
fi
exit_code=0
wait "$app" || exit_code=$?
echo "$status $exit_code" > "$OUT/end.txt"
python3 "$DIR/summarize.py" "$OUT" --hours "$HOURS" --binary "$DIR/signalsquirrel-asan"
