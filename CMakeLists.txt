cmake_minimum_required(VERSION 3.22)
project(mediaplayer VERSION 0.0.1 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)

set(QT_NO_PRIVATE_MODULE_WARNING ON)
find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui GuiPrivate Qml Quick)
find_package(PkgConfig REQUIRED)
pkg_check_modules(Libraries REQUIRED IMPORTED_TARGET mpv>=2.7 wayland-client wayland-egl egl)
qt_policy(SET QTP0001 NEW)
qt_policy(SET QTP0004 NEW)

# The engine is Rust, and Cargo knows by itself when there is something to compile.
set(ENGINE ${CMAKE_BINARY_DIR}/cargo/release/libengine.a)
add_custom_target(engine_build
    COMMAND cargo build --release --locked --offline --quiet --target-dir ${CMAKE_BINARY_DIR}/cargo
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    BYPRODUCTS ${ENGINE}
    USES_TERMINAL)
add_library(engine INTERFACE)
add_dependencies(engine engine_build)
target_include_directories(engine INTERFACE engine/include)
target_link_libraries(engine INTERFACE ${ENGINE} PkgConfig::Libraries)

qt_add_executable(mediaplayer src/main.cpp)
qt_add_qml_module(mediaplayer URI org.mediaplayer.ui VERSION 1.0 QML_FILES src/Controls.qml NO_PLUGIN)
target_compile_options(mediaplayer PRIVATE -Wall -Wextra)
target_link_libraries(mediaplayer PRIVATE engine Qt6::GuiPrivate Qt6::Quick)
# The libraries that dev.sh leaves next to the program go before those of the system, also for each other.
set_target_properties(mediaplayer PROPERTIES BUILD_RPATH "$ORIGIN/../runtime" BUILD_RPATH_USE_ORIGIN ON)
target_link_options(mediaplayer PRIVATE -Wl,--disable-new-dtags)
