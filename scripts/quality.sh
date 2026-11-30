#!/usr/bin/env bash
# Local quality gate. Runs everything that does not need a VM:
#   warnings as errors (gcc and clang), unit tests (plain and ASan/UBSan),
#   clang-format, clang-tidy, clazy and cppcheck (when installed).
# Exit status is non-zero when any step fails; a summary is printed at the end.
set -uo pipefail
cd "$(dirname "$0")/.."

declare -A result
step() {
    local name=$1
    shift
    echo "== $name"
    if "$@"; then result[$name]=ok; else result[$name]=FAILED; fi
}

build() {
    local dir=$1
    shift
    cmake -S . -B "$dir" -G Ninja -DBUILD_TESTING=ON "$@" >/dev/null && ninja -C "$dir"
}

step gcc-werror build build-gcc -DCMAKE_BUILD_TYPE=RelWithDebInfo -DSIGNALSQUIRREL_WERROR=ON \
    -DCMAKE_C_COMPILER=gcc -DCMAKE_CXX_COMPILER=g++
step clang-werror build build-clang -DCMAKE_BUILD_TYPE=RelWithDebInfo -DSIGNALSQUIRREL_WERROR=ON \
    -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++
step unittests ctest --test-dir build-gcc --output-on-failure
step asan-build build build-asan -DCMAKE_BUILD_TYPE=Debug -DSIGNALSQUIRREL_SANITIZE=ON \
    -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++
step asan-unittests env ASAN_OPTIONS=detect_leaks=1 ctest --test-dir build-asan --output-on-failure

FILES=$(git ls-files 'src/*.cpp' 'src/*.h' 'autotests/*.cpp' 'autotests/*.h' 'fuzz/*.cpp' 'itests/*.cpp')
step clang-format clang-format --dry-run --Werror $FILES

tidy() {
    run-clang-tidy -p build-clang -quiet -j "$(nproc)" 'signalsquirrel/src/' 2>/dev/null \
        | grep -E "warning:|error:" | sort -u | tee build-clang/clang-tidy.txt
    [ ! -s build-clang/clang-tidy.txt ]
}
step clang-tidy tidy

if command -v clazy-standalone >/dev/null; then
    clazy_run() {
        local out=build-clang/clazy.txt
        : >"$out"
        for f in $(git ls-files 'src/*.cpp'); do
            clazy-standalone -p build-clang --checks=level1,qt6-deprecated-api-fixes "$f" 2>&1 \
                | grep -E "warning:|error:" >>"$out"
        done
        sort -u -o "$out" "$out"
        cat "$out"
        [ ! -s "$out" ]
    }
    step clazy clazy_run
else
    result[clazy]=skipped
fi

if command -v cppcheck >/dev/null; then
    cppcheck_run() {
        # Only our own sources; moc output and Qt macros are configured away.
        cppcheck --project=build-clang/compile_commands.json --library=qt \
            --file-filter='*/signalsquirrel/src/*' --file-filter='*/signalsquirrel/autotests/*' \
            --file-filter='*/signalsquirrel/itests/*' \
            --enable=warning,performance,portability --inline-suppr \
            --suppress=missingIncludeSystem --suppress=unknownMacro --suppress=preprocessorErrorDirective --suppress=returnByReference \
            --error-exitcode=1 -q -j "$(nproc)"
    }
    step cppcheck cppcheck_run
else
    result[cppcheck]=skipped
fi

echo
echo "== summary"
status=0
for k in gcc-werror clang-werror unittests asan-build asan-unittests clang-format clang-tidy clazy cppcheck; do
    printf '%-16s %s\n' "$k" "${result[$k]:-not run}"
    [ "${result[$k]:-}" = FAILED ] && status=1
done
exit $status
