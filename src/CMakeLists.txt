add_library(mediaplayer_engine STATIC
    engine/actions.cpp
    engine/clock.cpp
    engine/control.cpp
    engine/director.cpp
    engine/drivers.cpp
    engine/fidelity.cpp
    engine/history.cpp
    engine/library.cpp
    engine/memory.cpp
    engine/mpv.cpp
    engine/output.cpp
    engine/playlist.cpp
    engine/settings.cpp
    engine/sound.cpp
    engine/thumbnails.cpp
    engine/wayland.cpp
)
add_wayland_protocol(mediaplayer_engine "${CMAKE_SOURCE_DIR}/protocols/kde-output-device-v2.xml" kde-output-device-v2)
add_wayland_protocol(mediaplayer_engine "${CMAKE_SOURCE_DIR}/protocols/plasma-window-management.xml" plasma-window-management)
add_wayland_protocol(mediaplayer_engine "${WAYLAND_PROTOCOLS_DIR}/unstable/idle-inhibit/idle-inhibit-unstable-v1.xml" idle-inhibit-unstable-v1)
add_wayland_protocol(mediaplayer_engine "${WAYLAND_PROTOCOLS_DIR}/staging/single-pixel-buffer/single-pixel-buffer-v1.xml" single-pixel-buffer-v1)
target_include_directories(mediaplayer_engine PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_options(mediaplayer_engine PRIVATE -ffunction-sections -fdata-sections)
target_link_libraries(mediaplayer_engine PUBLIC
    Qt6::Core
    Qt6::Gui
    PkgConfig::MPV
    PkgConfig::FFMPEG
    PkgConfig::WAYLAND_CLIENT
)

add_executable(mediaplayer
    captionglyph.cpp
    film.cpp
    main.cpp
    mpris.cpp
    nightlight.cpp
    shadow.cpp
    window.cpp
)
file(GLOB icons RELATIVE ${CMAKE_CURRENT_SOURCE_DIR} CONFIGURE_DEPENDS icons/*.svg)
file(GLOB pages RELATIVE ${CMAKE_CURRENT_SOURCE_DIR} CONFIGURE_DEPENDS qml/*.qml)
set_source_files_properties(qml/Actions.qml qml/Fidelity.qml qml/Format.qml qml/Look.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
foreach(page ${pages})
    get_filename_component(name ${page} NAME)
    set_source_files_properties(${page} PROPERTIES QT_RESOURCE_ALIAS ${name})
endforeach()
set_source_files_properties(${PROJECT_SOURCE_DIR}/data/mediaplayer.svg PROPERTIES QT_RESOURCE_ALIAS mediaplayer.svg)
qt_add_qml_module(mediaplayer
    URI org.mediaplayer.ui
    VERSION 1.0
    NO_PLUGIN
    QML_FILES ${pages}
    RESOURCES ${icons} ${PROJECT_SOURCE_DIR}/data/mediaplayer.svg
)
# With spaces: the definitions are a list themselves.
list(JOIN MIME_TYPES " " types)
target_compile_definitions(mediaplayer PRIVATE VERSION="${PROJECT_VERSION}" MIME_TYPES="${types}")
target_link_libraries(mediaplayer PRIVATE
    mediaplayer_engine
    Qt6::DBus Qt6::GuiPrivate Qt6::Quick Qt6::QuickControls2 Qt6::Widgets
    KF6::CoreAddons KF6::Crash KF6::DBusAddons KF6::I18n KF6::I18nQml KF6::IconThemes KF6::WindowSystem
)
# The libraries that dev.sh leaves next to the program go before those of the system, also for each other.
# Once installed they are in a folder of their own, because the system may have another mpv.
set_target_properties(mediaplayer PROPERTIES
    BUILD_RPATH "$ORIGIN/../runtime"
    BUILD_RPATH_USE_ORIGIN ON
    INSTALL_RPATH "$ORIGIN/../${KDE_INSTALL_LIBDIR}/mediaplayer")
target_compile_options(mediaplayer PRIVATE -ffunction-sections -fdata-sections)
target_link_options(mediaplayer PRIVATE -Wl,--disable-new-dtags -Wl,--gc-sections)
install(TARGETS mediaplayer ${KDE_INSTALL_TARGETS_DEFAULT_ARGS})
install(FILES ${PROJECT_SOURCE_DIR}/LICENSE DESTINATION ${KDE_INSTALL_DATADIR}/licenses/mediaplayer)
# The licence of the icons asks for it to go with every copy.
install(FILES icons/LICENSE DESTINATION ${KDE_INSTALL_DATADIR}/licenses/mediaplayer RENAME fluentui-system-icons.txt)
