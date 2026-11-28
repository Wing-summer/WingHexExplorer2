cmake_minimum_required(VERSION 3.20)
project(ScriptRepositoryTests LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17 CACHE STRING "C++ standard")
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
find_package(Qt6 6.9.0 REQUIRED COMPONENTS Core Test)
get_filename_component(HOST "../.." ABSOLUTE)
set(LUAU_BUILD_CLI OFF CACHE BOOL "" FORCE)
set(LUAU_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(LUAU_BUILD_WEB OFF CACHE BOOL "" FORCE)
add_subdirectory("${HOST}/3rdparty/luau" luau EXCLUDE_FROM_ALL)
add_executable(tst_scriptrepository tst_scriptrepository.cpp modulequery.cpp
    "${HOST}/src/luau/runtime/scriptrepository.cpp"
    "${HOST}/src/luau/luauconfigfiles.cpp"
    "${HOST}/src/luau/runtime/scriptchunk.cpp"
    "${HOST}/src/luau/runtime/scriptfile.cpp"
    "${HOST}/src/class/file/fileutilities.cpp"
    "${HOST}/src/luau/wingluaurequire.cpp"
    "${HOST}/src/luau/luaumoduleresolver.cpp")
target_include_directories(tst_scriptrepository PRIVATE "${HOST}/src" "${HOST}/3rdparty/luau/Analysis/include")
target_link_libraries(tst_scriptrepository PRIVATE Qt6::Core Qt6::Test
    Luau.Require Luau.Compiler Luau.VM Luau.Config)
enable_testing()
add_test(NAME scriptrepository COMMAND tst_scriptrepository)

set(WINGHEX_HOST_BINARY "" CACHE FILEPATH "Production WingHexExplorer2 binary")
if(WINGHEX_HOST_BINARY)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    add_test(NAME scriptrepository_host COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/test_host.py" --binary "${WINGHEX_HOST_BINARY}")
endif()

# Bundle metadata is shared by script repository discovery.
find_package(Qt6 6.9.0 REQUIRED COMPONENTS Gui Network)
if(NOT TARGET Qt6::CorePrivate)
    find_package(Qt6 6.9.0 REQUIRED COMPONENTS CorePrivate)
endif()
find_package(OpenSSL REQUIRED)
get_filename_component(WING_BUNDLE_ROOT "../.." ABSOLUTE BASE_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
target_sources(tst_scriptrepository PRIVATE
    "${WING_BUNDLE_ROOT}/src/luau/plugin/scriptpluginpackage.cpp"
    "${WING_BUNDLE_ROOT}/src/luau/scriptbuild.cpp"
    "${WING_BUNDLE_ROOT}/src/class/security/wingcert.cpp"
    "${WING_BUNDLE_ROOT}/src/class/file/fileaccesscheck.cpp"
    "${WING_BUNDLE_ROOT}/src/class/file/memoryfilesystem.cpp")
include("${WING_BUNDLE_ROOT}/cmake/QMicroz.cmake")
target_link_libraries(tst_scriptrepository PRIVATE Qt6::Gui qmicroz Qt6::CorePrivate Qt6::Network OpenSSL::SSL OpenSSL::Crypto)
