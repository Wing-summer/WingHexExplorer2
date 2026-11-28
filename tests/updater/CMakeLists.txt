cmake_minimum_required(VERSION 3.20)

project(WingUpdaterTests LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Qt6 6.9.0 REQUIRED COMPONENTS Core Gui Network Test)

add_executable(
    wingupdater_tests
    tst_wingupdater.cpp
    ../../src/class/application/wingupdater.cpp
    ../../src/class/application/wingupdater.h)

target_include_directories(
    wingupdater_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../../src")
target_compile_definitions(wingupdater_tests PRIVATE WINGHEX_VERSION=\"1.0.0\")
target_link_libraries(wingupdater_tests PRIVATE Qt6::Core Qt6::Gui Qt6::Network
                                                Qt6::Test)

enable_testing()
add_test(NAME wingupdater_tests COMMAND wingupdater_tests)
