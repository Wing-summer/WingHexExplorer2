cmake_minimum_required(VERSION 3.20)
project(WingHexI18nTests LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTORCC ON)

find_package(
    Qt6 6.9.0 REQUIRED
    COMPONENTS Core
               Gui
               Widgets
               UiTools
               LinguistTools
)
# Exercise the production loader with only the persisted setting substituted.
add_executable(
    language_probe language_probe.cpp
                   ../../src/class/settings/languagemanager.cpp
                   ../../src/class/file/fileutilities.cpp builtin.qrc
)
target_include_directories(
    language_probe PRIVATE stubs ../../src ../../src/class/settings
)
target_compile_definitions(
    language_probe PRIVATE LANG_PAK_NAME="winghex_tr.pak"
)
include("${CMAKE_CURRENT_SOURCE_DIR}/../../cmake/QMicroz.cmake")
target_link_libraries(
    language_probe
    PRIVATE qmicroz
            Qt6::Core
            Qt6::Gui
            Qt6::Widgets
)

# Inspect source UI forms independently of the full application.
add_executable(ui_probe ui_probe.cpp)
target_link_libraries(ui_probe PRIVATE Qt6::Widgets Qt6::UiTools)

# Let the runner use tools from the same Qt installation as the probes.
file(
    GENERATE
    OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/qt-tools.json"
    CONTENT
        "{\"lrelease\":\"$<TARGET_FILE:Qt6::lrelease>\",\"rcc\":\"$<TARGET_FILE:Qt6::rcc>\"}"
)
