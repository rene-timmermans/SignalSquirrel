#!/usr/bin/env bash
# Mandatory source-quality gate; full logs and exit codes are release evidence.
set -uo pipefail
cd "$(dirname "$0")/.."
ROOT=$PWD
OUT=${QUALITY_OUTPUT_DIR:-$ROOT/build-quality}
JOBS=${QUALITY_JOBS:-2}
mkdir -p "$OUT"
OUT=$(cd "$OUT" && pwd)
declare -A result
step() {
    local name=$1
    shift
    echo "== $name"
    if "$@" >"$OUT/$name.log" 2>&1; then
        result[$name]=passed
    else
        result[$name]=failed
        tail -n 40 "$OUT/$name.log"
    fi
}

toolcheck() {
    local missing=0 tool
    for tool in gcc g++ clang clang++ cmake ninja clang-format run-clang-tidy clazy-standalone cppcheck git python3; do
        if command -v "$tool"; then :; else echo "REQUIRED TOOL MISSING: $tool"; missing=1; fi
    done
    if [[ $missing == 0 ]]; then
        gcc --version
        clang --version
        clang-format --version
        clang-tidy --version
        clazy-standalone --version
        cppcheck --version
    fi
    return "$missing"
}
step toolcheck toolcheck

build() {
    local dir=$1
    shift
    cmake -S . -B "$dir" -G Ninja -DBUILD_TESTING=ON "$@" && cmake --build "$dir" --parallel "$JOBS"
}

step gcc-werror build build-gcc -DCMAKE_BUILD_TYPE=RelWithDebInfo -DSIGNALSQUIRREL_WERROR=ON \
    -DCMAKE_CXX_COMPILER=g++
step clang-werror build build-clang -DCMAKE_BUILD_TYPE=RelWithDebInfo -DSIGNALSQUIRREL_WERROR=ON \
    -DCMAKE_CXX_COMPILER=clang++
step unittests ctest --test-dir build-gcc --no-tests=error --output-on-failure --output-junit "$OUT/gcc-tests.xml"
step asan-build build build-asan -DCMAKE_BUILD_TYPE=Debug -DSIGNALSQUIRREL_SANITIZE=ON \
    -DCMAKE_CXX_COMPILER=clang++
step asan-unittests env ASAN_OPTIONS=detect_leaks=1 LSAN_OPTIONS="suppressions=$ROOT/autotests/lsan.supp" ctest --test-dir build-asan --no-tests=error \
    --output-on-failure --output-junit "$OUT/asan-tests.xml"

mapfile -d '' -t FILES < <(git ls-files -z 'src/*.cpp' 'src/*.h' 'autotests/*.cpp' 'autotests/*.h' 'fuzz/*.cpp' 'itests/*.cpp')
format() {
    [[ ${#FILES[@]} -gt 0 ]] || { echo 'No tracked source files found'; return 1; }
    clang-format --dry-run --Werror "${FILES[@]}"
}
step clang-format format

tidy() {
    local rc=0
    # Keep the original status and unfiltered diagnostics, even for crashes or
    # configuration errors that do not contain the word "warning" or "error".
    run-clang-tidy -p build-clang -quiet -j "$JOBS" "$ROOT/src/" > "$OUT/clang-tidy-full.txt" 2>&1 || rc=$?
    cat "$OUT/clang-tidy-full.txt"
    if grep -Eq 'warning:|error:' "$OUT/clang-tidy-full.txt"; then return 1; fi
    return "$rc"
}
step clang-tidy tidy

clazy_run() {
    local rc=0 file code
    local -a sources
    mapfile -d '' -t sources < <(git ls-files -z 'src/*.cpp')
    [[ ${#sources[@]} -gt 0 ]] || return 1
    : > "$OUT/clazy-full.txt"
    for file in "${sources[@]}"; do
        # Windows-only sources are not in this Linux build; the Windows workflow builds them.
        [[ $file == *_win.cpp ]] && continue
        printf '\nFILE: %s\n' "$file" >> "$OUT/clazy-full.txt"
        code=0
        # level1 includes level0. The removed Qt 5->6 migration check used here
        # previously is not a valid check in current clazy and must not hide a
        # failed analysis behind an empty grep result.
        clazy-standalone -p build-clang --checks=level1 "$file" >> "$OUT/clazy-full.txt" 2>&1 || code=$?
        [[ $code == 0 ]] || rc=1
    done
    cat "$OUT/clazy-full.txt"
    if grep -Eq 'warning:|error:' "$OUT/clazy-full.txt"; then return 1; fi
    return "$rc"
}
step clazy clazy_run

cppcheck_run() {
    # Select translation units explicitly: a lowercase path filter previously
    # missed the uppercase SignalSquirrel checkout and could check zero files.
    python3 - <<'PY'
import json
from pathlib import Path
root = Path.cwd()
commands = json.loads((root / 'build-clang/compile_commands.json').read_text())
selected = [c for c in commands if any(Path(c['file']).is_relative_to(root / d) for d in ('src', 'autotests', 'itests'))]
if not selected:
    raise SystemExit('cppcheck: no source files selected')
(root / 'build-clang/cppcheck-commands.json').write_text(json.dumps(selected))
print('cppcheck translation units:', len(selected))
PY
    [[ $? == 0 ]] || return 1
    cppcheck --project=build-clang/cppcheck-commands.json --library=qt \
        --enable=warning,performance,portability --inline-suppr \
        --suppress=missingIncludeSystem --suppress=unknownMacro --suppress=preprocessorErrorDirective --suppress=returnByReference \
        --error-exitcode=1 -q -j "$JOBS"
}
step cppcheck cppcheck_run

# Preserve detailed unit-test logs, including individual QtTest skips.
for kind in gcc asan; do
    if [[ -f build-$kind/Testing/Temporary/LastTest.log ]]; then
        cp "build-$kind/Testing/Temporary/LastTest.log" "$OUT/$kind-tests.log"
    fi
done
: > "$OUT/steps.tsv"
status=0
for name in toolcheck gcc-werror clang-werror unittests asan-build asan-unittests clang-format clang-tidy clazy cppcheck; do
    printf '%s\t%s\n' "$name" "${result[$name]:-failed}" | tee -a "$OUT/steps.tsv"
    [[ ${result[$name]:-failed} == passed ]] || status=1
done
python3 - "$OUT" "$status" <<'PY'
import datetime, hashlib, subprocess, sys
from pathlib import Path
sys.path.insert(0, str(Path.cwd() / 'scripts'))
from release import archive_sources, digest, write_json
out = Path(sys.argv[1])
version, source = archive_sources()
dirty = bool(subprocess.check_output(['git', 'status', '--porcelain'], text=True).strip())
report = dict(schema=1, version=version,
              commit=subprocess.check_output(['git', 'rev-parse', 'HEAD'], text=True).strip(),
              dirty=dirty,
              source_sha256=hashlib.sha256(source).hexdigest(),
              status='passed' if sys.argv[2] == '0' and not dirty else 'failed',
              timestamp=datetime.datetime.now(datetime.timezone.utc).isoformat(),
              steps=dict(line.split('\t') for line in (out / 'steps.tsv').read_text().splitlines()))
report['files'] = {p.name: digest(p) for p in out.iterdir() if p.is_file() and p.name != 'quality.json'}
write_json(out / 'quality.json', report)
if dirty:
    raise SystemExit('Quality gate requires a clean source tree')
PY
[[ $? == 0 ]] || status=1
exit "$status"
