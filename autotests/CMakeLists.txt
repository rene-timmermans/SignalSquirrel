include(ECMAddTests)

ecm_add_tests(
    ieparsertest.cpp
    nl80211parsetest.cpp
    surveytest.cpp
    roamingtest.cpp
    diagnosticstest.cpp
    heatmaptest.cpp
    LINK_LIBRARIES signalsquirrel_core Qt6::Test
)

# Heatmap and survey tests touch QImage/QPainter; run without a display.
set_tests_properties(heatmaptest surveytest PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
