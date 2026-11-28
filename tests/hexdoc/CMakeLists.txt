# Copyright (C) 2026 WingSummer
# SPDX-License-Identifier: AGPL-3.0-or-later
cmake_minimum_required(VERSION 3.20)
project(HexdocTests LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17 CACHE STRING "C++ standard for the runtime fixture")
set(CMAKE_CXX_STANDARD_REQUIRED ON)
find_package(Qt6 6.9.0 REQUIRED COMPONENTS Core)
get_filename_component(WING_ROOT "../.." ABSOLUTE)
set(HEX_BINDINGS "${WING_ROOT}/build/generated/WingLuauBind" CACHE PATH "Generated hexdoc bindings")
set(LUAU_BUILD_CLI OFF CACHE BOOL "" FORCE)
set(LUAU_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(LUAU_BUILD_WEB OFF CACHE BOOL "" FORCE)
set(LUAU_WERROR OFF CACHE BOOL "" FORCE)
add_subdirectory("${WING_ROOT}/3rdparty/luau" luau EXCLUDE_FROM_ALL)
add_executable(hexdoc_runtime runtime.cpp "${WING_ROOT}/src/luau/wingluaurequire.cpp"
    "${WING_ROOT}/src/luau/luaumoduleresolver.cpp" "${WING_ROOT}/src/luau/runtime/scriptrepository.cpp"
    "${WING_ROOT}/src/luau/luauconfigfiles.cpp"
    "${WING_ROOT}/src/class/file/fileutilities.cpp"
    "${WING_ROOT}/src/luau/runtime/scriptfile.cpp"
    "${WING_ROOT}/src/luau/runtime/scriptchunk.cpp")
target_include_directories(hexdoc_runtime PRIVATE "${WING_ROOT}/src" "${WING_ROOT}/3rdparty" "${WING_ROOT}/3rdparty/luau/Analysis/include")
target_link_libraries(hexdoc_runtime PRIVATE Qt6::Core Luau.Require Luau.Compiler Luau.VM)
target_compile_definitions(hexdoc_runtime PRIVATE WING_SOURCE="${WING_ROOT}" HEX_BINDINGS="${HEX_BINDINGS}")
enable_testing()
add_test(NAME hexdoc_runtime COMMAND hexdoc_runtime)

# Bundle metadata is shared by script repository discovery.
find_package(Qt6 6.9.0 REQUIRED COMPONENTS Gui Network)
if(NOT TARGET Qt6::CorePrivate)
    find_package(Qt6 6.9.0 REQUIRED COMPONENTS CorePrivate)
endif()
find_package(OpenSSL REQUIRED)
get_filename_component(WING_BUNDLE_ROOT "../.." ABSOLUTE BASE_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
target_sources(hexdoc_runtime PRIVATE
    "${WING_BUNDLE_ROOT}/src/luau/plugin/scriptpluginpackage.cpp"
    "${WING_BUNDLE_ROOT}/src/luau/scriptbuild.cpp"
    "${WING_BUNDLE_ROOT}/src/class/security/wingcert.cpp"
    "${WING_BUNDLE_ROOT}/src/class/file/fileaccesscheck.cpp"
    "${WING_BUNDLE_ROOT}/src/class/file/memoryfilesystem.cpp")
include("${WING_BUNDLE_ROOT}/cmake/QMicroz.cmake")
target_link_libraries(hexdoc_runtime PRIVATE Qt6::Gui qmicroz Qt6::CorePrivate Qt6::Network OpenSSL::SSL OpenSSL::Crypto)
