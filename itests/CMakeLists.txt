# Integration tests: run inside a virtme-ng VM with mac80211_hwsim, see itests/run.sh.
find_package(Threads REQUIRED)
add_executable(ssq-itest itest.cpp)
target_link_libraries(ssq-itest PRIVATE signalsquirrel_core Qt6::Test)
target_compile_definitions(ssq-itest PRIVATE TRANSLATION_DOMAIN="signalsquirrel")

# The USB spectrum analyser, with a made-up device: see README.md.
add_executable(fake-wispy fake-wispy.cpp)
target_link_libraries(fake-wispy PRIVATE Threads::Threads)
add_executable(ssq-wispy-itest wispyitest.cpp)
target_link_libraries(ssq-wispy-itest PRIVATE signalsquirrel_core Qt6::Test)
