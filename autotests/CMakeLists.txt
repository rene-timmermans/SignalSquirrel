include(ECMAddTests)

ecm_add_tests(
    ieparsertest.cpp
    surveytest.cpp
    roamingtest.cpp
    diagnosticstest.cpp
    heatmaptest.cpp
    channelplantest.cpp
    channelloadtest.cpp
    wispytest.cpp
    connectionanalysistest.cpp
    devicediscoverytest.cpp
    scannertest.cpp
    signalhistorytest.cpp
    speedtesttest.cpp
    LINK_LIBRARIES signalsquirrel_core Qt6::Test
)
# The nl80211 parsers exist only on Linux.
if(NOT WIN32)
    ecm_add_test(nl80211parsetest.cpp LINK_LIBRARIES signalsquirrel_core Qt6::Test)
endif()

# These tests compare English messages. Run them in the C locale so an
# installed translation (/usr/share/locale) cannot change the outcome.
set_tests_properties(ieparsertest surveytest roamingtest diagnosticstest heatmaptest channelplantest channelloadtest wispytest connectionanalysistest devicediscoverytest scannertest signalhistorytest speedtesttest PROPERTIES
    ENVIRONMENT "LC_ALL=C.UTF-8"
    ENVIRONMENT_MODIFICATION "LANGUAGE=unset:")
if(NOT WIN32)
    set_tests_properties(nl80211parsetest PROPERTIES ENVIRONMENT "LC_ALL=C.UTF-8" ENVIRONMENT_MODIFICATION "LANGUAGE=unset:")
endif()
# Heatmap and survey tests touch QImage/QPainter; run without a display.
set_property(TEST heatmaptest surveytest APPEND PROPERTY ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# Opens the main window, walks every tab and action-free view. Set
# SSQ_SCREENSHOT_DIR to save a PNG per tab (run without the offscreen platform
# to get the real desktop theme).
ecm_add_test(guismoketest.cpp ${CMAKE_SOURCE_DIR}/src/signalsquirrel.qrc
    TEST_NAME guismoketest
    LINK_LIBRARIES signalsquirrel_ui Qt6::Test)
# SSQ_DEVICE_SCAN=manual: opening the Devices page must not scan the network
# the tests run on.
set_tests_properties(guismoketest PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;SSQ_DEVICE_SCAN=manual")
target_compile_definitions(guismoketest PRIVATE SSQ_BUILD_LOCALE_DIR="${CMAKE_BINARY_DIR}/locale")
add_dependencies(guismoketest pofiles)

# Language switching. Each case is a separate process because the choice is
# applied before QApplication exists; the locale variables are set explicitly
# so the build environment cannot influence the outcome.
add_executable(languagetest languagetest.cpp ${CMAKE_SOURCE_DIR}/src/signalsquirrel.qrc)
target_link_libraries(languagetest PRIVATE signalsquirrel_ui Qt6::Test)
target_compile_definitions(languagetest PRIVATE
    TRANSLATION_DOMAIN="signalsquirrel"
    SSQ_BUILD_LOCALE_DIR="${CMAKE_BINARY_DIR}/locale")
add_dependencies(languagetest pofiles)
# The third field, when present, is LC_ALL.
# Fields separated by "|", so that the cases can be kept in a list.
set(language_cases "nl|en_US.UTF-8" "en_US|nl_NL.UTF-8" "system|nl_NL.UTF-8" "system|en_US.UTF-8" "nl|C.UTF-8" "nl|C.UTF-8|C")
if(WIN32)
    # Windows takes the system language from its settings, not from LANG, and
    # has no C locale for messages: only the explicit choices apply.
    set(language_cases "nl|en_US.UTF-8" "en_US|nl_NL.UTF-8")
endif()
foreach(packed IN LISTS language_cases)
    string(REPLACE "|" ";" case "${packed}")
    list(GET case 0 choice)
    list(GET case 1 lang)
    string(REGEX REPLACE "\\..*" "" langname "${lang}")
    set(name "languagetest_${choice}_${langname}")
    set(lcall "LC_ALL=unset:")
    list(LENGTH case fields)
    if(fields GREATER 2)
        list(GET case 2 all)
        set(name "${name}_all")
        set(lcall "LC_ALL=set:${all}")
    endif()
    add_test(NAME ${name} COMMAND languagetest)
    set_tests_properties(${name} PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;SSQ_DEVICE_SCAN=manual;SSQ_TEST_CHOICE=${choice};LANG=${lang}"
        ENVIRONMENT_MODIFICATION "LANGUAGE=unset:;${lcall};LC_MESSAGES=unset:")
    if(WIN32)
        # On Windows every case keeps its settings in the one test mode folder
        # of QStandardPaths: run them one at a time.
        set_tests_properties(${name} PROPERTIES RESOURCE_LOCK qttest-settings)
    endif()
endforeach()

# Every translatable string is in each catalog and translated (skipped without gettext).
if(NOT WIN32)
    add_test(NAME translationstest COMMAND ${CMAKE_SOURCE_DIR}/scripts/translations.sh --check)
    set_tests_properties(translationstest PROPERTIES SKIP_RETURN_CODE 77)
endif()

# The handbook describes every command in every language, and its window works.
ecm_add_test(handbooktest.cpp ${CMAKE_SOURCE_DIR}/src/signalsquirrel.qrc
    TEST_NAME handbooktest
    LINK_LIBRARIES signalsquirrel_ui Qt6::Test)
set_tests_properties(handbooktest PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;SSQ_DEVICE_SCAN=manual")
if(WIN32)
    # The GUI and handbook tests use the same test mode folder as the language tests.
    set_tests_properties(guismoketest handbooktest PROPERTIES RESOURCE_LOCK qttest-settings)
endif()
