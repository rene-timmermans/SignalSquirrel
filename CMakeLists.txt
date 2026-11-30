cmake_minimum_required(VERSION 3.22)

project(signalsquirrel VERSION 0.1.0 LANGUAGES CXX)

set(QT_MIN_VERSION "6.8.0")
set(KF_MIN_VERSION "6.11.0")

find_package(ECM ${KF_MIN_VERSION} REQUIRED NO_MODULE)
set(CMAKE_MODULE_PATH ${ECM_MODULE_PATH})

include(KDEInstallDirs)
include(KDECMakeSettings)
include(KDECompilerSettings NO_POLICY_SCOPE)
include(ECMSetupVersion)
include(FeatureSummary)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Qt6 ${QT_MIN_VERSION} REQUIRED COMPONENTS Core Gui Widgets DBus)
find_package(KF6 ${KF_MIN_VERSION} REQUIRED COMPONENTS
    CoreAddons
    I18n
    XmlGui
    ConfigWidgets
    WidgetsAddons
    IconThemes
    Crash
    NetworkManagerQt
)

find_package(PkgConfig REQUIRED)
pkg_check_modules(LIBNL REQUIRED IMPORTED_TARGET libnl-3.0 libnl-genl-3.0)

ecm_setup_version(${PROJECT_VERSION} VARIABLE_PREFIX SIGNALSQUIRREL VERSION_HEADER ${CMAKE_CURRENT_BINARY_DIR}/signalsquirrel_version.h)

add_subdirectory(src)

install(FILES com.infodatek.signalsquirrel.desktop DESTINATION ${KDE_INSTALL_APPDIR})
install(FILES com.infodatek.signalsquirrel.metainfo.xml DESTINATION ${KDE_INSTALL_METAINFODIR})

feature_summary(WHAT ALL INCLUDE_QUIET_PACKAGES FATAL_ON_MISSING_REQUIRED_PACKAGES)
