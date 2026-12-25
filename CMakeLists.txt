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
include(CTest)

set(QT_NO_PRIVATE_MODULE_WARNING ON)
find_package(Qt6 6.8 REQUIRED COMPONENTS Core DBus Gui GuiPrivate Qml Quick QuickControls2 Widgets)
find_package(KF6 6.18 REQUIRED COMPONENTS CoreAddons Crash DBusAddons I18n IconThemes Kirigami WindowSystem)
find_package(PkgConfig REQUIRED)
pkg_check_modules(MPV REQUIRED IMPORTED_TARGET mpv>=2.7)
pkg_check_modules(FFMPEG REQUIRED IMPORTED_TARGET libavformat libavcodec libswscale libavutil)
pkg_check_modules(WAYLAND_CLIENT REQUIRED IMPORTED_TARGET wayland-client)
pkg_check_modules(WAYLAND_PROTOCOLS REQUIRED wayland-protocols)
pkg_get_variable(WAYLAND_PROTOCOLS_DIR wayland-protocols pkgdatadir)
find_program(WAYLAND_SCANNER wayland-scanner REQUIRED)

qt_policy(SET QTP0001 NEW)
qt_policy(SET QTP0004 NEW)

add_definitions(-DTRANSLATION_DOMAIN="mediaplayer")

# Helper to generate Wayland client protocol C headers and sources at build time.
function(add_wayland_protocol target xml_file basename)
    set(out_dir "${CMAKE_CURRENT_BINARY_DIR}/protocols")
    file(MAKE_DIRECTORY "${out_dir}")
    set(hdr "${out_dir}/${basename}-client-protocol.h")
    set(src "${out_dir}/${basename}-protocol.c")
    add_custom_command(
        OUTPUT "${hdr}"
        COMMAND "${WAYLAND_SCANNER}" client-header "${xml_file}" "${hdr}"
        DEPENDS "${xml_file}"
        COMMENT "Generating Wayland header ${basename}-client-protocol.h"
    )
    add_custom_command(
        OUTPUT "${src}"
        COMMAND "${WAYLAND_SCANNER}" private-code "${xml_file}" "${src}"
        DEPENDS "${xml_file}"
        COMMENT "Generating Wayland source ${basename}-protocol.c"
    )
    target_sources(${target} PRIVATE "${src}" "${hdr}")
    target_include_directories(${target} PRIVATE "${out_dir}")
endfunction()

# What it opens, for the desktop file and for MPRIS. Some have two names: the old one is still in use.
set(MIME_TYPES
    application/mxf application/vnd.ms-asf application/vnd.rn-realmedia application/x-matroska video/3gpp video/3gpp2
    video/matroska video/matroska-3d video/mp2t video/mp4 video/mpeg video/ogg video/quicktime video/vnd.avi video/webm
    video/x-flv video/x-m4v video/x-matroska video/x-matroska-3d video/x-ms-asf video/x-ms-wmv video/x-msvideo
    video/x-ogm+ogg)

add_subdirectory(src)

if(BUILD_TESTING)
    add_executable(test_engine tests/test_engine.cpp)
    target_compile_definitions(test_engine PRIVATE SOURCE_DIR="${CMAKE_SOURCE_DIR}")
    target_include_directories(test_engine PRIVATE src)
    target_link_libraries(test_engine PRIVATE mediaplayer_engine Qt6::Core Qt6::Gui)
    set_target_properties(test_engine PROPERTIES
        BUILD_RPATH "$ORIGIN/../runtime"
        BUILD_RPATH_USE_ORIGIN ON)
    target_link_options(test_engine PRIVATE -Wl,--disable-new-dtags)
    add_test(NAME engine_and_translations COMMAND test_engine)

    add_executable(poke tools/poke/main.cpp)
    add_wayland_protocol(poke "${CMAKE_SOURCE_DIR}/protocols/fake-input.xml" fake-input)
    add_wayland_protocol(poke "${WAYLAND_PROTOCOLS_DIR}/stable/xdg-shell/xdg-shell.xml" xdg-shell)
    add_wayland_protocol(poke "${CMAKE_SOURCE_DIR}/protocols/wlr-layer-shell-unstable-v1.xml" wlr-layer-shell-unstable-v1)
    add_wayland_protocol(poke "${WAYLAND_PROTOCOLS_DIR}/stable/viewporter/viewporter.xml" viewporter)
    add_wayland_protocol(poke "${WAYLAND_PROTOCOLS_DIR}/staging/single-pixel-buffer/single-pixel-buffer-v1.xml" single-pixel-buffer-v1)
    add_wayland_protocol(poke "${WAYLAND_PROTOCOLS_DIR}/staging/ext-idle-notify/ext-idle-notify-v1.xml" ext-idle-notify-v1)
    target_link_libraries(poke PRIVATE PkgConfig::WAYLAND_CLIENT)
    set_target_properties(poke PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/tools")
endif()

ki18n_install(po)
# KWin only lets a program keep its window on top if its file says so with its whole path.
configure_file(data/mediaplayer.desktop.in mediaplayer.desktop @ONLY)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/mediaplayer.desktop DESTINATION ${KDE_INSTALL_APPDIR})
install(FILES data/mediaplayer.svg DESTINATION ${KDE_INSTALL_ICONDIR}/hicolor/scalable/apps)

feature_summary(WHAT ALL FATAL_ON_MISSING_REQUIRED_PACKAGES)
