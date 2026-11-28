cmake_minimum_required(VERSION 3.20)
project(WingScriptProjectTests LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20 CACHE STRING "C++ standard")
set(CMAKE_AUTOMOC ON)
find_package(Qt6 6.9.0 REQUIRED COMPONENTS Core Gui Network Test)
if(NOT TARGET Qt6::CorePrivate)
    find_package(Qt6 6.9.0 REQUIRED COMPONENTS CorePrivate)
endif()
find_package(OpenSSL REQUIRED)
get_filename_component(HOST "../.." ABSOLUTE BASE_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
set(LUAU_BUILD_CLI OFF CACHE BOOL "" FORCE)
set(LUAU_BUILD_TESTS OFF CACHE BOOL "" FORCE)
add_subdirectory("${HOST}/3rdparty/luau" luau EXCLUDE_FROM_ALL)
add_executable(tst_scriptproject tst_scriptproject.cpp
    "${HOST}/src/luau/scriptbuild.cpp"
    "${HOST}/src/luau/plugin/scriptpluginpackage.cpp"
    "${HOST}/src/luau/runtime/scriptchunk.cpp"
    "${HOST}/src/luau/runtime/scriptfile.cpp"
    "${HOST}/src/luau/runtime/scriptrepository.cpp"
    "${HOST}/src/luau/luaumoduleresolver.cpp"
    "${HOST}/src/luau/wingluaurequire.cpp"
    "${HOST}/src/luau/luauconfigfiles.cpp"
    "${HOST}/src/class/file/fileutilities.cpp"
    "${HOST}/src/class/file/memoryfilesystem.cpp"
    "${HOST}/src/class/file/fileaccesscheck.cpp"
    "${HOST}/src/class/security/wingcert.cpp")
target_include_directories(tst_scriptproject PRIVATE "${HOST}/src" "${HOST}/3rdparty/luau/Analysis/include")
include("${HOST}/cmake/QMicroz.cmake")
target_link_libraries(tst_scriptproject PRIVATE Qt6::Core qmicroz Qt6::CorePrivate Qt6::Gui Qt6::Network Qt6::Test OpenSSL::SSL OpenSSL::Crypto Luau.Require Luau.Compiler Luau.Config Luau.VM)
enable_testing()
add_test(NAME scriptproject COMMAND tst_scriptproject)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(WINGHEX_BUILD_BINARY "" CACHE FILEPATH "Production application")
if(WINGHEX_BUILD_BINARY)
    add_test(NAME scriptproject_host COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/test_host.py" --binary "${WINGHEX_BUILD_BINARY}")
endif()

if(WINGHEX_BUILD_BINARY)
    add_test(NAME scriptproject_parallel COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/../scriptrepository/test_host.py" --binary "${WINGHEX_BUILD_BINARY}")
endif()

if(WINGHEX_BUILD_BINARY)
    get_filename_component(WINGHEX_HOST_BUILD "${WINGHEX_BUILD_BINARY}" DIRECTORY)
    set(WINGHEX_PROJECT_EDITOR_PROBE "${WINGHEX_HOST_BUILD}/WingProjectEditorProbe" CACHE FILEPATH "Project editor probe")
    set(WINGHEX_PROJECT_EXAMPLE_PROBE "${WINGHEX_HOST_BUILD}/WingLuauProjectProbe" CACHE FILEPATH "Multi-target example probe")
    if(EXISTS "${WINGHEX_PROJECT_EDITOR_PROBE}")
        add_test(NAME scriptproject_editor COMMAND "${WINGHEX_PROJECT_EDITOR_PROBE}")
        set_tests_properties(scriptproject_editor PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 45)
    endif()
    if(EXISTS "${WINGHEX_PROJECT_EXAMPLE_PROBE}")
        add_test(NAME scriptproject_examples COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/../scriptexamples/project.py" --host "${WINGHEX_BUILD_BINARY}" --probe "${WINGHEX_PROJECT_EXAMPLE_PROBE}")
    endif()
endif()
