cmake_minimum_required(VERSION 3.22)

project(signalsquirrel VERSION 1.2.0 LANGUAGES CXX)

set(QT_MIN_VERSION "6.8.0")
set(KF_MIN_VERSION "6.11.0")

find_package(ECM ${KF_MIN_VERSION} REQUIRED NO_MODULE)
set(CMAKE_MODULE_PATH ${ECM_MODULE_PATH})

include(KDEInstallDirs)
include(KDECMakeSettings)
include(KDECompilerSettings NO_POLICY_SCOPE)
include(ECMSetupVersion)
include(FeatureSummary)
include(KDEClangFormat)
include(ECMInstallIcons)

option(SIGNALSQUIRREL_SANITIZE "Build with AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
option(SIGNALSQUIRREL_FUZZ "Build the libFuzzer targets (clang only, implies sanitizers)" OFF)
option(SIGNALSQUIRREL_WERROR "Treat compiler warnings as errors" OFF)
option(SIGNALSQUIRREL_COVERAGE "Build with clang source based coverage" OFF)

if(SIGNALSQUIRREL_SANITIZE OR SIGNALSQUIRREL_FUZZ)
    # Abort on the first UB report so tests and fuzzers fail loudly.
    add_compile_options(-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer)
    add_link_options(-fsanitize=address,undefined)
endif()
if(SIGNALSQUIRREL_FUZZ AND NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    message(FATAL_ERROR "SIGNALSQUIRREL_FUZZ requires clang (libFuzzer)")
endif()
if(SIGNALSQUIRREL_WERROR)
    add_compile_options(-Werror)
endif()
if(SIGNALSQUIRREL_COVERAGE)
    add_compile_options(-fprofile-instr-generate -fcoverage-mapping)
    add_link_options(-fprofile-instr-generate)
endif()

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# On Windows the Native Wi-Fi API takes the place of nl80211 and NetworkManager.
if(WIN32)
    find_package(Qt6 ${QT_MIN_VERSION} REQUIRED COMPONENTS Core Gui Widgets Network)
else()
    find_package(Qt6 ${QT_MIN_VERSION} REQUIRED COMPONENTS Core Gui Widgets DBus Network)
endif()
if(BUILD_TESTING)
    find_package(Qt6 ${QT_MIN_VERSION} REQUIRED COMPONENTS Test)
endif()
find_package(KF6 ${KF_MIN_VERSION} REQUIRED COMPONENTS
    CoreAddons
    I18n
    XmlGui
    ConfigWidgets
    WidgetsAddons
    IconThemes
    Crash
)
find_package(PkgConfig REQUIRED)
# Floor plans in PDF files.
pkg_check_modules(POPPLER REQUIRED IMPORTED_TARGET poppler-qt6)
if(NOT WIN32)
    find_package(KF6 ${KF_MIN_VERSION} REQUIRED COMPONENTS NetworkManagerQt)
    pkg_check_modules(LIBNL REQUIRED IMPORTED_TARGET libnl-3.0 libnl-genl-3.0)
endif()

ecm_setup_version(${PROJECT_VERSION} VARIABLE_PREFIX SIGNALSQUIRREL VERSION_HEADER ${CMAKE_CURRENT_BINARY_DIR}/signalsquirrel_version.h)

add_subdirectory(src)
ki18n_install(po)
if(BUILD_TESTING)
    add_subdirectory(autotests)
    # The integration tests drive mac80211_hwsim in a Linux VM.
    if(NOT WIN32)
        add_subdirectory(itests)
    endif()
endif()
if(SIGNALSQUIRREL_FUZZ)
    add_subdirectory(fuzz)
endif()

file(GLOB_RECURSE ALL_CLANG_FORMAT_SOURCE_FILES src/*.cpp src/*.h autotests/*.cpp fuzz/*.cpp itests/*.cpp)
kde_clang_format(${ALL_CLANG_FORMAT_SOURCE_FILES})

ecm_install_icons(ICONS
    icons/16-apps-com.infodatek.signalsquirrel.png
    icons/22-apps-com.infodatek.signalsquirrel.png
    icons/24-apps-com.infodatek.signalsquirrel.png
    icons/32-apps-com.infodatek.signalsquirrel.png
    icons/48-apps-com.infodatek.signalsquirrel.png
    icons/64-apps-com.infodatek.signalsquirrel.png
    icons/128-apps-com.infodatek.signalsquirrel.png
    icons/256-apps-com.infodatek.signalsquirrel.png
    icons/512-apps-com.infodatek.signalsquirrel.png
    DESTINATION ${KDE_INSTALL_ICONDIR}
    THEME hicolor)
install(FILES com.infodatek.signalsquirrel.desktop DESTINATION ${KDE_INSTALL_APPDIR})
install(FILES com.infodatek.signalsquirrel.metainfo.xml DESTINATION ${KDE_INSTALL_METAINFODIR})
install(FILES com.infodatek.signalsquirrel.mime.xml DESTINATION ${KDE_INSTALL_MIMEDIR} RENAME com.infodatek.signalsquirrel.xml)
if(NOT WIN32)
    # Access to a Wi-Spy without administrator rights. udev only reads this
    # folder below /usr; the number has to be below 73, where uaccess is handled.
    install(FILES 70-signalsquirrel-wispy.rules DESTINATION lib/udev/rules.d)
endif()

feature_summary(WHAT ALL INCLUDE_QUIET_PACKAGES FATAL_ON_MISSING_REQUIRED_PACKAGES)
