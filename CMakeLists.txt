cmake_minimum_required(VERSION 3.22)
project(mediaplayer VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(ECM 6.16 REQUIRED NO_MODULE)
list(APPEND CMAKE_MODULE_PATH ${ECM_MODULE_PATH})
include(KDEInstallDirs)
include(KDECMakeSettings)
include(KDECompilerSettings NO_POLICY_SCOPE)
include(FeatureSummary)

set(QT_NO_PRIVATE_MODULE_WARNING ON)
find_package(Qt6 6.8 REQUIRED COMPONENTS Core DBus Gui GuiPrivate Qml Quick QuickControls2 Widgets)
find_package(KF6 6.18 REQUIRED COMPONENTS CoreAddons Crash DBusAddons I18n IconThemes Kirigami WindowSystem)
find_package(PkgConfig REQUIRED)
pkg_check_modules(Libraries REQUIRED IMPORTED_TARGET mpv>=2.7 wayland-client wayland-egl egl)
qt_policy(SET QTP0001 NEW)
qt_policy(SET QTP0004 NEW)

add_definitions(-DTRANSLATION_DOMAIN="mediaplayer")

# The engine is Rust, and Cargo knows by itself when there is something to compile.
set(ENGINE ${CMAKE_BINARY_DIR}/cargo/release/libengine.a)
add_custom_target(engine_build
    COMMAND cargo build --release --locked --offline --quiet --package engine --target-dir ${CMAKE_BINARY_DIR}/cargo
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    BYPRODUCTS ${ENGINE}
    USES_TERMINAL)
add_library(engine INTERFACE)
add_dependencies(engine engine_build)
target_include_directories(engine INTERFACE engine/include)
target_link_libraries(engine INTERFACE ${ENGINE} PkgConfig::Libraries)

add_subdirectory(src)
ki18n_install(po)
install(FILES data/mediaplayer.svg DESTINATION ${KDE_INSTALL_ICONDIR}/hicolor/scalable/apps)

feature_summary(WHAT ALL FATAL_ON_MISSING_REQUIRED_PACKAGES)
