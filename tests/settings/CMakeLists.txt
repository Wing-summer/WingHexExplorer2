cmake_minimum_required(VERSION 3.20)
project(SettingsKeyTests LANGUAGES CXX)
set(CMAKE_CXX_STANDARD
    17
    CACHE STRING "C++ standard"
)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
find_package(Qt6 6.6.2 REQUIRED COMPONENTS Widgets Test)
add_executable(settings_key_tests tst_settings.cpp)
target_include_directories(settings_key_tests PRIVATE ../../src)
target_link_libraries(settings_key_tests PRIVATE Qt6::Widgets Qt6::Test)
target_compile_definitions(
    settings_key_tests PRIVATE QT_RESTRICTED_CAST_FROM_ASCII
                               QT_NO_CAST_TO_ASCII
)
enable_testing()
add_test(NAME settings_key_tests COMMAND settings_key_tests)

add_executable(payload_settings_tests tst_payloadsettings.cpp
    ../../src/class/settings/settingmanager.cpp
    ../../src/class/settings/thememanager.h)
target_include_directories(payload_settings_tests PRIVATE ../../src ../../3rdparty ../..)
target_link_libraries(payload_settings_tests PRIVATE Qt6::Widgets Qt6::Test)
target_compile_definitions(payload_settings_tests PRIVATE
    APP_ORG="WingHexPieceTests" APP_NAME="PayloadSettings")
add_test(NAME payload_settings_tests COMMAND payload_settings_tests)
set_tests_properties(payload_settings_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
