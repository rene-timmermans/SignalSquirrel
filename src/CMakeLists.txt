add_executable(signalsquirrel
    main.cpp
    wifitypes.cpp
    ieparser.cpp
    nl80211.cpp
    scanner.cpp
    roamingmonitor.cpp
    survey.cpp
    heatmap.cpp
    diagnostics.cpp
    floorplanview.cpp
    networkmodel.cpp
    signalchart.cpp
    heatmappanel.cpp
    mainwindow.cpp
    signalsquirrel.qrc
)

target_include_directories(signalsquirrel PRIVATE ${CMAKE_BINARY_DIR})

target_link_libraries(signalsquirrel PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::DBus
    KF6::CoreAddons
    KF6::I18n
    KF6::XmlGui
    KF6::ConfigWidgets
    KF6::WidgetsAddons
    KF6::IconThemes
    KF6::Crash
    KF6::NetworkManagerQt
    PkgConfig::LIBNL
)

install(TARGETS signalsquirrel ${KDE_INSTALL_TARGETS_DEFAULT_ARGS})
