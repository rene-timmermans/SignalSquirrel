# Everything that does not need widgets lives in a static library, shared by
# the application, the unit tests, the integration tests and the fuzzers.
add_library(signalsquirrel_core STATIC
    wifitypes.cpp
    filenames.cpp
    ieparser.cpp
    scanner.cpp
    roamingmonitor.cpp
    survey.cpp
    pdfplan.cpp
    heatmap.cpp
    diagnostics.cpp
    channelplan.cpp
    channelload.cpp
    wispy.cpp
    sweephistory.cpp
    signalshapes.cpp
    analyzerreader.cpp
    connectionanalysis.cpp
    devicediscovery.cpp
    devicescanner.cpp
    signalhistory.cpp
    speedtest.cpp
)
target_include_directories(signalsquirrel_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(signalsquirrel_core PRIVATE TRANSLATION_DOMAIN="signalsquirrel")
target_link_libraries(signalsquirrel_core PUBLIC
    Qt6::Core
    Qt6::Gui
    Qt6::Network
    KF6::I18n
)
# Only pdfplan.cpp uses Poppler.
target_link_libraries(signalsquirrel_core PRIVATE PkgConfig::POPPLER)
if(WIN32)
    # nl80211.h declares the monitor; listed so that automoc finds it.
    target_sources(signalsquirrel_core PRIVATE wlan_win.cpp nl80211.h analyzerport_win.cpp)
    target_compile_definitions(signalsquirrel_core PUBLIC WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00)
    target_link_libraries(signalsquirrel_core PUBLIC wlanapi iphlpapi ws2_32 hid setupapi)
else()
    target_sources(signalsquirrel_core PRIVATE nl80211.cpp analyzerport_linux.cpp)
    target_link_libraries(signalsquirrel_core PUBLIC Qt6::DBus KF6::NetworkManagerQt PkgConfig::LIBNL)
endif()
if(SIGNALSQUIRREL_FUZZ)
    target_compile_options(signalsquirrel_core PRIVATE -fsanitize=fuzzer-no-link)
endif()

# Widgets, shared by the application and the GUI smoke test.
add_library(signalsquirrel_ui STATIC
    floorplanview.cpp
    networkmodel.cpp
    signalchart.cpp
    flowlayout.cpp
    heatmappanel.cpp
    channelgraph.cpp
    channelrating.cpp
    channelaxis.cpp
    spectrumview.cpp
    sweepview.cpp
    sweepgraph.cpp
    sweepnavigator.cpp
    utilizationgraph.cpp
    waterfall.cpp
    timegraph.cpp
    speedtestview.cpp
    analysisview.cpp
    devicesview.cpp
    language.cpp
    handbookwindow.cpp
    aboutdialog.cpp
    pdfpagedialog.cpp
    mainwindow.cpp
)
target_include_directories(signalsquirrel_ui PUBLIC ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_BINARY_DIR})
target_compile_definitions(signalsquirrel_ui PRIVATE TRANSLATION_DOMAIN="signalsquirrel")
target_link_libraries(signalsquirrel_ui PUBLIC
    signalsquirrel_core
    Qt6::Widgets
    KF6::CoreAddons
    KF6::XmlGui
    KF6::ConfigWidgets
    KF6::WidgetsAddons
    KF6::IconThemes
)
# The user manual, one HTML file per language.
# Qt's static-resource helper inherits this include path and can compile before
# the library's automoc step creates it. Keep warnings-as-errors builds reliable.
file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/signalsquirrel_ui_autogen/include")
qt_add_resources(signalsquirrel_ui handbook
    PREFIX /handbook
    BASE handbook
    FILES
        handbook/handbook-en.html
        handbook/handbook-nl.html
)

add_executable(signalsquirrel
    main.cpp
    installationcheck.cpp
    signalsquirrel.qrc
)
if(WIN32)
    # A GUI program with the application icon and version information.
    set_target_properties(signalsquirrel PROPERTIES WIN32_EXECUTABLE ON)
    configure_file(signalsquirrel_win.rc.in ${CMAKE_CURRENT_BINARY_DIR}/signalsquirrel_win.rc @ONLY)
    target_sources(signalsquirrel PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/signalsquirrel_win.rc)
endif()
target_compile_definitions(signalsquirrel PRIVATE TRANSLATION_DOMAIN="signalsquirrel")
target_link_libraries(signalsquirrel PRIVATE
    signalsquirrel_ui
    KF6::Crash
)

install(TARGETS signalsquirrel ${KDE_INSTALL_TARGETS_DEFAULT_ARGS})
