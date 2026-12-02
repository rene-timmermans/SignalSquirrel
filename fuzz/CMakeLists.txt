# libFuzzer targets. Configure with -DSIGNALSQUIRREL_FUZZ=ON and clang, see scripts/fuzz.sh.
function(signalsquirrel_add_fuzzer name)
    add_executable(${name} ${name}.cpp ${ARGN})
    target_link_libraries(${name} PRIVATE signalsquirrel_core)
    target_compile_options(${name} PRIVATE -fsanitize=fuzzer)
    target_link_options(${name} PRIVATE -fsanitize=fuzzer)
endfunction()

signalsquirrel_add_fuzzer(fuzz_ieparser)
signalsquirrel_add_fuzzer(fuzz_survey)
# nlshim.cpp re-implements the libnl attribute accessors with instrumentation,
# so out-of-bounds reads inside attributes are visible to AddressSanitizer.
signalsquirrel_add_fuzzer(fuzz_nl80211 nlshim.cpp)
signalsquirrel_add_fuzzer(fuzz_roaming)
signalsquirrel_add_fuzzer(fuzz_heatmap)
signalsquirrel_add_fuzzer(fuzz_devices)
