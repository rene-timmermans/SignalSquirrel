# Everything that does not need widgets lives in a static library, shared by
# the application, the unit tests, the integration tests and the fuzzers.
add_library(signalsquirrel_core STATIC
    wifitypes.cpp
    filenames.cpp
    ieparser.cpp
    nl80211.cpp
    scanner.cpp
    roamingmonitor.cpp
    survey.cpp
    heatmap.cpp
    diagnostics.cpp
    channelplan.cpp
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
    Qt6::DBus
    Qt6::Network
    KF6::I18n
    KF6::NetworkManagerQt
    PkgConfig::LIBNL
)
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
    timegraph.cpp
    speedtestview.cpp
    analysisview.cpp
    devicesview.cpp
    language.cpp
    handbookwindow.cpp
    aboutdialog.cpp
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
target_compile_definitions(signalsquirrel PRIVATE TRANSLATION_DOMAIN="signalsquirrel")
target_link_libraries(signalsquirrel PRIVATE
    signalsquirrel_ui
    KF6::Crash
)

install(TARGETS signalsquirrel ${KDE_INSTALL_TARGETS_DEFAULT_ARGS})
