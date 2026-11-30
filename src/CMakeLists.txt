# Everything that does not need widgets lives in a static library, shared by
# the application, the unit tests, the integration tests and the fuzzers.
add_library(signalsquirrel_core STATIC
    wifitypes.cpp
    ieparser.cpp
    nl80211.cpp
    scanner.cpp
    roamingmonitor.cpp
    survey.cpp
    heatmap.cpp
    diagnostics.cpp
)
target_include_directories(signalsquirrel_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(signalsquirrel_core PRIVATE TRANSLATION_DOMAIN="signalsquirrel")
target_link_libraries(signalsquirrel_core PUBLIC
    Qt6::Core
    Qt6::Gui
    Qt6::DBus
    KF6::I18n
    KF6::NetworkManagerQt
    PkgConfig::LIBNL
)
if(SIGNALSQUIRREL_FUZZ)
    target_compile_options(signalsquirrel_core PRIVATE -fsanitize=fuzzer-no-link)
endif()

add_executable(signalsquirrel
    main.cpp
    floorplanview.cpp
    networkmodel.cpp
    signalchart.cpp
    heatmappanel.cpp
    mainwindow.cpp
    signalsquirrel.qrc
)

target_include_directories(signalsquirrel PRIVATE ${CMAKE_BINARY_DIR})
target_compile_definitions(signalsquirrel PRIVATE TRANSLATION_DOMAIN="signalsquirrel")

target_link_libraries(signalsquirrel PRIVATE
    signalsquirrel_core
    Qt6::Widgets
    KF6::CoreAddons
    KF6::XmlGui
    KF6::ConfigWidgets
    KF6::WidgetsAddons
    KF6::IconThemes
    KF6::Crash
)

install(TARGETS signalsquirrel ${KDE_INSTALL_TARGETS_DEFAULT_ARGS})
