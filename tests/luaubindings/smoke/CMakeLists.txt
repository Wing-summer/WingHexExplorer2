# Copyright (c) 2026, wingsummer
# SPDX-License-Identifier: BSD-3-Clause
# See 3rdparty/WingLuauQt/LICENSE for license information.

cmake_minimum_required(VERSION 3.24)
project(WingHexRegistrationSmoke LANGUAGES CXX)
set(CMAKE_AUTOMOC ON)
get_filename_component(HOST_SOURCE_DIR "../../.." ABSOLUTE BASE_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
set(HOST_BUILD_DIR "${HOST_SOURCE_DIR}/build/Debug" CACHE PATH "Existing host build; no dependencies are downloaded")
set(BINDINGS_DIR "${HOST_BUILD_DIR}/generated/WingLuauBind")
find_package(Qt6 6.9.0 REQUIRED COMPONENTS Core Gui Widgets UiTools OpenGLWidgets Network Svg Xml)
find_package(Threads REQUIRED)
find_library(WING_BINDINGS WingLuauBind PATHS "${HOST_BUILD_DIR}/luau-bindings" REQUIRED NO_DEFAULT_PATH)
find_library(WING_PLUGIN WingPlugin PATHS "${HOST_BUILD_DIR}/WingPlugin" REQUIRED NO_DEFAULT_PATH)
foreach(component IN ITEMS Require Config Compiler Ast Bytecode VM Common Analysis)
  find_library(LUAU_${component} NAMES Luau.${component} PATHS "${HOST_BUILD_DIR}/luau" REQUIRED NO_DEFAULT_PATH)
  list(APPEND _luau_libraries "${LUAU_${component}}")
endforeach()
add_executable(WingHexRegistrationSmoke ../registration.cpp
  "${HOST_SOURCE_DIR}/3rdparty/WingLuauQt/support/execute_luau.cpp"
  "${HOST_SOURCE_DIR}/src/dialog/framelessmainwindow.cpp")
target_compile_features(WingHexRegistrationSmoke PRIVATE cxx_std_17)
target_compile_definitions(WingHexRegistrationSmoke PRIVATE WING_CFFI_REPORT="${BINDINGS_DIR}/lua_c_api_report.json")
target_include_directories(WingHexRegistrationSmoke PRIVATE
  "${BINDINGS_DIR}/include" "${BINDINGS_DIR}/generated"
  "${HOST_SOURCE_DIR}/3rdparty/WingLuauQt/include"
  "${HOST_SOURCE_DIR}/src" "${HOST_SOURCE_DIR}"
  "${HOST_SOURCE_DIR}/3rdparty/LuaBridge3/Source")
foreach(component IN ITEMS Require Config Compiler Ast Bytecode VM Common Analysis)
  target_include_directories(WingHexRegistrationSmoke PRIVATE
    "${HOST_SOURCE_DIR}/3rdparty/luau/${component}/include")
endforeach()
target_link_libraries(WingHexRegistrationSmoke PRIVATE "${WING_BINDINGS}"
  ${_luau_libraries} "${WING_PLUGIN}" Qt6::Core Qt6::Gui Qt6::Widgets
  Qt6::UiTools Qt6::OpenGLWidgets Qt6::Network Threads::Threads ${CMAKE_DL_LIBS})
find_library(CFFI_LIBRARY cffi PATHS "${HOST_BUILD_DIR}/3rdparty/cffi-luau" REQUIRED NO_DEFAULT_PATH)
load_cache("${HOST_BUILD_DIR}" READ_WITH_PREFIX HOST_
  WINGHEX_SYSTEM_FFI_LIBRARY CFFI_USE_SYSTEM_LIBFFI LIBFFI_LIBRARY pkgcfg_lib_LIBFFI_ffi)
if(HOST_WINGHEX_SYSTEM_FFI_LIBRARY)
  set(FFI_LIBRARY "${HOST_WINGHEX_SYSTEM_FFI_LIBRARY}")
elseif(HOST_CFFI_USE_SYSTEM_LIBFFI AND NOT HOST_CFFI_USE_SYSTEM_LIBFFI STREQUAL "AUTO")
  if(HOST_pkgcfg_lib_LIBFFI_ffi)
    set(FFI_LIBRARY "${HOST_pkgcfg_lib_LIBFFI_ffi}")
  elseif(HOST_LIBFFI_LIBRARY)
    set(FFI_LIBRARY "${HOST_LIBFFI_LIBRARY}")
  else()
    find_library(FFI_LIBRARY NAMES ffi libffi REQUIRED)
  endif()
else()
  find_library(FFI_LIBRARY ffi PATHS "${HOST_BUILD_DIR}/_deps/libffi-build" REQUIRED NO_DEFAULT_PATH)
endif()
target_link_libraries(WingHexRegistrationSmoke PRIVATE "${CFFI_LIBRARY}" "${FFI_LIBRARY}")
add_library(WingCffiProbeLibrary SHARED "${HOST_SOURCE_DIR}/3rdparty/cffi-luau/tests/testlib.cc")
set_target_properties(WingCffiProbeLibrary PROPERTIES AUTOMOC OFF)
target_compile_definitions(WingHexRegistrationSmoke PRIVATE WING_CFFI_TESTLIB="$<TARGET_FILE:WingCffiProbeLibrary>")
add_dependencies(WingHexRegistrationSmoke WingCffiProbeLibrary)
enable_testing()
add_test(NAME registration COMMAND WingHexRegistrationSmoke)
set_tests_properties(registration PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# Override one archive registration function with freshly generated code while
# keeping the remaining SDK/library objects. No application/dependency rebuild.
set(SDK_PROBE_CLASS "" CACHE STRING "Optional single SDK class generated from current framework sources")
if(SDK_PROBE_CLASS)
  if(NOT SDK_PROBE_CLASS MATCHES "^Q[A-Za-z0-9_]+$")
    message(FATAL_ERROR "SDK_PROBE_CLASS must name one Qt class")
  endif()
  if(NOT Python3_EXECUTABLE AND EXISTS "${HOST_BUILD_DIR}/.wingluauqt-venv/bin/python")
    set(Python3_EXECUTABLE "${HOST_BUILD_DIR}/.wingluauqt-venv/bin/python")
  endif()
  find_package(Python3 3.12 REQUIRED COMPONENTS Interpreter)
  set(_framework "${HOST_SOURCE_DIR}/3rdparty/WingLuauQt")
  file(GLOB _generator_inputs CONFIGURE_DEPENDS "${_framework}/python/qtluau_codegen/*.py")
  set(_probe "${CMAKE_CURRENT_BINARY_DIR}/generated/sdk_${SDK_PROBE_CLASS}.cpp")
  add_custom_command(OUTPUT "${_probe}"
    COMMAND "${CMAKE_COMMAND}" -E env "PYTHONPATH=${_framework}/python"
      "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/generate_sdk_probe.py"
      --class-name "${SDK_PROBE_CLASS}" --output "${CMAKE_CURRENT_BINARY_DIR}/generated"
    DEPENDS ${_generator_inputs} "${HOST_SOURCE_DIR}/codegen/bindings.json" "${_framework}/config/framework-bindings.json"
      "${CMAKE_CURRENT_SOURCE_DIR}/generate_sdk_probe.py"
    VERBATIM)
  target_sources(WingHexRegistrationSmoke PRIVATE "${_probe}")
  target_include_directories(WingHexRegistrationSmoke BEFORE PRIVATE "${_framework}/include")
endif()

# Socket integration uses the same real generated archive and existing dependencies.
add_executable(WingHexNetworkSmoke ../network.cpp
        "${HOST_SOURCE_DIR}/3rdparty/WingLuauQt/support/execute_luau.cpp")
get_target_property(_network_includes WingHexRegistrationSmoke INCLUDE_DIRECTORIES)
get_target_property(_network_libraries WingHexRegistrationSmoke LINK_LIBRARIES)
target_include_directories(WingHexNetworkSmoke PRIVATE ${_network_includes})
target_link_libraries(WingHexNetworkSmoke PRIVATE ${_network_libraries})
target_compile_features(WingHexNetworkSmoke PRIVATE cxx_std_17)
target_compile_definitions(WingHexNetworkSmoke PRIVATE
  WING_NETWORK_FIXTURES="${HOST_SOURCE_DIR}/tests/luaubindings/fixtures/network")
add_test(NAME network COMMAND WingHexNetworkSmoke)
set_tests_properties(network PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 45)

add_executable(WingHexNumberSmoke ../numbers.cpp
  "${HOST_SOURCE_DIR}/src/luau/scriptbindingengine.cpp"
  "${HOST_SOURCE_DIR}/src/luau/luauformatter.cpp"
)
target_include_directories(WingHexNumberSmoke PRIVATE ${_network_includes})
target_link_libraries(WingHexNumberSmoke PRIVATE ${_network_libraries})
target_compile_features(WingHexNumberSmoke PRIVATE cxx_std_17)
add_test(NAME numbers COMMAND WingHexNumberSmoke)
set_tests_properties(numbers PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

add_executable(WingHexInteger64Smoke ../numbers_runtime.cpp
  "${HOST_SOURCE_DIR}/3rdparty/WingLuauQt/support/integer64.cpp")
target_include_directories(WingHexInteger64Smoke PRIVATE
  "${HOST_SOURCE_DIR}/3rdparty/WingLuauQt/include" ${_network_includes})
target_link_libraries(WingHexInteger64Smoke PRIVATE ${_luau_libraries} Qt6::Core)
target_compile_features(WingHexInteger64Smoke PRIVATE cxx_std_17)
target_compile_definitions(WingHexInteger64Smoke PRIVATE
  WING_NUMBER_SCRIPT="${HOST_SOURCE_DIR}/tests/luaubindings/numbers.luau")
add_test(NAME integers64 COMMAND WingHexInteger64Smoke)

# Share the production resolver, project/bundle support and generated binding
# adapters across the standalone probes.
if(NOT TARGET Qt6::CorePrivate)
    find_package(Qt6 6.9.0 REQUIRED COMPONENTS CorePrivate)
endif()
find_package(OpenSSL REQUIRED)
add_library(WingScriptSmokeSupport STATIC
    "${HOST_SOURCE_DIR}/src/dialog/framelessdialogbase.cpp"
    "${HOST_SOURCE_DIR}/src/dialog/colorpickerdialog.cpp"
    "${HOST_SOURCE_DIR}/src/control/qcolorpicker_slider.cpp"
    "${HOST_SOURCE_DIR}/src/class/settings/thememanager.cpp"
    "${HOST_SOURCE_DIR}/src/class/settings/themeiconstyle.cpp"
    "${HOST_SOURCE_DIR}/src/class/settings/themestylesheet.cpp"
    "${HOST_SOURCE_DIR}/src/luau/runtime/scriptfilesystem.cpp"
    "${HOST_SOURCE_DIR}/src/luau/wingluaurequire.cpp"
    "${HOST_SOURCE_DIR}/src/luau/luaumoduleresolver.cpp"
    "${HOST_SOURCE_DIR}/src/luau/runtime/scriptchunk.cpp"
    "${HOST_SOURCE_DIR}/src/luau/runtime/scriptfile.cpp"
    "${HOST_SOURCE_DIR}/src/class/file/fileutilities.cpp"
    "${HOST_SOURCE_DIR}/src/luau/luauconfigfiles.cpp"
    "${HOST_SOURCE_DIR}/src/luau/runtime/scriptrepository.cpp"
    "${HOST_SOURCE_DIR}/src/luau/plugin/scriptpluginpackage.cpp"
    "${HOST_SOURCE_DIR}/src/luau/scriptbuild.cpp"
    "${HOST_SOURCE_DIR}/src/class/file/memoryfilesystem.cpp"
    "${HOST_SOURCE_DIR}/src/class/file/fileaccesscheck.cpp"
    "${HOST_SOURCE_DIR}/src/class/security/wingcert.cpp"
    "${HOST_SOURCE_DIR}/src/luau/plugin/pluginiodevice.cpp"
    "${HOST_SOURCE_DIR}/src/luau/plugin/pluginpaintcontext.cpp"
)
set_target_properties(WingScriptSmokeSupport PROPERTIES AUTOUIC ON)
target_include_directories(WingScriptSmokeSupport PRIVATE ${_network_includes})
target_compile_features(WingScriptSmokeSupport PUBLIC cxx_std_17)
include("${HOST_SOURCE_DIR}/cmake/QMicroz.cmake")
target_link_libraries(WingScriptSmokeSupport PUBLIC
    Qt6::Core qmicroz Qt6::CorePrivate Qt6::Gui Qt6::Network Qt6::Widgets Qt6::Svg Qt6::Xml
    OpenSSL::SSL OpenSSL::Crypto ${_luau_libraries})
foreach(probe IN ITEMS WingHexRegistrationSmoke WingHexNetworkSmoke WingHexNumberSmoke)
    target_link_libraries(${probe} PRIVATE WingScriptSmokeSupport)
endforeach()
