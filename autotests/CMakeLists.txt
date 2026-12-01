include(ECMAddTests)

ecm_add_tests(
    ieparsertest.cpp
    nl80211parsetest.cpp
    surveytest.cpp
    roamingtest.cpp
    diagnosticstest.cpp
    heatmaptest.cpp
    channelplantest.cpp
    LINK_LIBRARIES signalsquirrel_core Qt6::Test
)

# Heatmap and survey tests touch QImage/QPainter; run without a display.
set_tests_properties(heatmaptest surveytest PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# Opens the main window, walks every tab and action-free view. Set
# SSQ_SCREENSHOT_DIR to save a PNG per tab (run without the offscreen platform
# to get the real desktop theme).
ecm_add_test(guismoketest.cpp ${CMAKE_SOURCE_DIR}/src/signalsquirrel.qrc
    TEST_NAME guismoketest
    LINK_LIBRARIES signalsquirrel_ui Qt6::Test)
set_tests_properties(guismoketest PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
