# Integration tests: run inside a virtme-ng VM with mac80211_hwsim, see itests/run.sh.
add_executable(ssq-itest itest.cpp)
target_link_libraries(ssq-itest PRIVATE signalsquirrel_core Qt6::Test)
target_compile_definitions(ssq-itest PRIVATE TRANSLATION_DOMAIN="signalsquirrel")
