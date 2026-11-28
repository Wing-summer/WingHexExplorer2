cmake_minimum_required(VERSION 3.20)
project(WingLuauPluginsTests LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17 CACHE STRING "C++ standard")
set(CMAKE_AUTOMOC ON)
find_package(Qt6 6.9.0 REQUIRED COMPONENTS Core Gui Network Test)
if(NOT TARGET Qt6::CorePrivate)
    find_package(Qt6 6.9.0 REQUIRED COMPONENTS CorePrivate)
endif()
get_filename_component(HOST "../.." ABSOLUTE BASE_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
set(LUAU_BUILD_CLI OFF CACHE BOOL "" FORCE)
set(LUAU_BUILD_TESTS OFF CACHE BOOL "" FORCE)
add_subdirectory("${HOST}/3rdparty/luau" "${CMAKE_CURRENT_BINARY_DIR}/luau")
add_executable(tst_luauplugins tst_luauplugins.cpp
  "${HOST}/src/luau/plugin/scriptpluginpackage.cpp"
  "${HOST}/src/class/file/memoryfilesystem.cpp"
  "${HOST}/src/luau/plugin/pluginiodevice.cpp"
  "${HOST}/src/luau/plugin/pluginpaintcontext.cpp"
  "${HOST}/src/luau/runtime/scriptchunk.cpp"
    "${HOST}/src/luau/runtime/scriptfile.cpp"
    "${HOST}/src/class/file/fileutilities.cpp"
  "${HOST}/src/luau/runtime/scriptrepository.cpp"
    "${HOST}/src/luau/luauconfigfiles.cpp"
  "${HOST}/src/luau/scriptbuild.cpp"
  "${HOST}/src/luau/wingluaurequire.cpp"
    "${HOST}/src/luau/luaumoduleresolver.cpp")
target_include_directories(tst_luauplugins PRIVATE "${HOST}/src" "${HOST}/3rdparty/luau/Analysis/include")
include("${HOST}/cmake/QMicroz.cmake")
target_link_libraries(tst_luauplugins PRIVATE Qt6::Core qmicroz Qt6::CorePrivate Qt6::Gui Qt6::Test Luau.Compiler Luau.VM Luau.Require Luau.Config)
enable_testing()
add_test(NAME luauplugins COMMAND tst_luauplugins)

# Bundle metadata is shared by script repository discovery.
find_package(OpenSSL REQUIRED)
get_filename_component(WING_BUNDLE_ROOT "../.." ABSOLUTE BASE_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
target_sources(tst_luauplugins PRIVATE
    "${WING_BUNDLE_ROOT}/src/class/security/wingcert.cpp"
    "${WING_BUNDLE_ROOT}/src/class/file/fileaccesscheck.cpp")
target_link_libraries(tst_luauplugins PRIVATE Qt6::Gui Qt6::CorePrivate Qt6::Network OpenSSL::SSL OpenSSL::Crypto)

find_package(Python3 COMPONENTS Interpreter REQUIRED)
set(WINGHEX_BUILD_BINARY "" CACHE FILEPATH "Production application")
if(WINGHEX_BUILD_BINARY)
    add_test(NAME luau_build_cli COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/../scriptproject/test_host.py" --binary "${WINGHEX_BUILD_BINARY}")
endif()

if(WINGHEX_BUILD_BINARY)
    get_filename_component(WINGHEX_HOST_BUILD "${WINGHEX_BUILD_BINARY}" DIRECTORY)
    set(WINGHEX_DEVELOPMENT_PROBE "${WINGHEX_HOST_BUILD}/WingDevelopmentPluginProbe" CACHE FILEPATH "Current-host plugin debugging probe")
    if(EXISTS "${WINGHEX_DEVELOPMENT_PROBE}")
        add_test(NAME luauplugins_development COMMAND "${WINGHEX_DEVELOPMENT_PROBE}")
        set_tests_properties(luauplugins_development PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 45)
    endif()
endif()
