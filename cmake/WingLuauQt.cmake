include_guard(GLOBAL)

function(wing_configure_luau_bindings target)
    set(WINGLUAUQT_SOURCE_DIR "3rdparty/WingLuauQt" CACHE STRING
        "WingLuauQt source directory")
    set(WINGHEX_BINDINGS_GENERATION_CONFIG "codegen/generation.json" CACHE STRING
        "Binding generation configuration")
    set(WINGHEX_BINDINGS_OUTPUT_DIR "" CACHE STRING
        "Optional generated binding output override")
    get_filename_component(_wingluauqt "${WINGLUAUQT_SOURCE_DIR}" ABSOLUTE
                           BASE_DIR "${CMAKE_SOURCE_DIR}")
    include("${_wingluauqt}/cmake/WingLuauQt.cmake")

    set(_binding_output_arguments)
    if(WINGHEX_BINDINGS_OUTPUT_DIR)
        list(APPEND _binding_output_arguments
             OUTPUT_DIR "${WINGHEX_BINDINGS_OUTPUT_DIR}")
    endif()
    # With an explicit Linux SDK, query its Qt tools instead of the system
    # pkg-config database or .pc files containing non-relocated paths.
    set(_use_sdk_tools FALSE)
    if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Linux" AND NOT "$ENV{QT_ROOT_DIR}" STREQUAL "")
        set(_use_sdk_tools TRUE)
        set(_path "$ENV{PATH}")
        set(_pkg_config_path "$ENV{PKG_CONFIG_PATH}")
        set(_pkg_config_libdir "$ENV{PKG_CONFIG_LIBDIR}")
        set(ENV{PATH} "$ENV{QT_ROOT_DIR}/bin:$ENV{PATH}")
        set(ENV{PKG_CONFIG_PATH} "")
        set(ENV{PKG_CONFIG_LIBDIR} "/dev/null")
    endif()
    set(_scanner_includes)
    set(_clang_include_dirs)
    set(_mac_arm_host FALSE)
    if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Darwin" AND
       CMAKE_HOST_SYSTEM_PROCESSOR MATCHES "^(arm64|aarch64)$")
        set(_mac_arm_host TRUE)
    endif()
    if(WINGHEX_USE_SYSTEM_CLANG OR _mac_arm_host)
        find_program(_clang_cpp NAMES clang++ REQUIRED)
        execute_process(COMMAND "${_clang_cpp}" -print-resource-dir
                        OUTPUT_VARIABLE _clang_resources
                        OUTPUT_STRIP_TRAILING_WHITESPACE
                        COMMAND_ERROR_IS_FATAL ANY)
        if(_mac_arm_host)
            # Use Xcode's ARM intrinsics alongside libclang's own C headers.
            # Adding Xcode's full resource directory mixes two stdint.h chains.
            set(_intrinsics "${CMAKE_CURRENT_BINARY_DIR}/wingluauqt-arm-intrinsics")
            file(MAKE_DIRECTORY "${_intrinsics}")
            file(GLOB _arm_headers "${_clang_resources}/include/arm_*.h")
            foreach(_header IN LISTS _arm_headers)
                get_filename_component(_name "${_header}" NAME)
                file(CREATE_LINK "${_header}" "${_intrinsics}/${_name}" SYMBOLIC)
            endforeach()
            list(APPEND _clang_include_dirs "${_intrinsics}")
        elseif(CMAKE_HOST_SYSTEM_NAME STREQUAL "Linux")
            list(APPEND _scanner_includes "${_clang_resources}/include")
        else()
            if(CMAKE_HOST_SYSTEM_NAME STREQUAL "FreeBSD")
                # libc++ wrappers must come before Clang's built-in headers.
                foreach(_include IN LISTS CMAKE_CXX_IMPLICIT_INCLUDE_DIRECTORIES)
                    if(EXISTS "${_include}/cstddef")
                        list(APPEND _clang_include_dirs "${_include}")
                        break()
                    endif()
                endforeach()
            endif()
            list(APPEND _clang_include_dirs "${_clang_resources}/include")
        endif()
    endif()
    if(_clang_include_dirs)
        set(_cxx_include_path "$ENV{CPLUS_INCLUDE_PATH}")
        if(NOT _cxx_include_path STREQUAL "")
            list(APPEND _clang_include_dirs "${_cxx_include_path}")
        endif()
        list(JOIN _clang_include_dirs ":" _clang_include_path)
        set(ENV{CPLUS_INCLUDE_PATH} "${_clang_include_path}")
    endif()
    if(CMAKE_HOST_SYSTEM_NAME STREQUAL "FreeBSD")
        # OpenGL is provided by packages under the local prefix.
        find_path(_scanner_opengl_headers NAMES GL/gl.h REQUIRED)
        list(APPEND _scanner_includes "${_scanner_opengl_headers}")
    endif()
    if(_scanner_includes)
        set(_cpath "$ENV{CPATH}")
        if(NOT _cpath STREQUAL "")
            list(APPEND _scanner_includes "${_cpath}")
        endif()
        list(JOIN _scanner_includes ":" _scanner_include_path)
        set(ENV{CPATH} "${_scanner_include_path}")
    endif()
    if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Darwin")
        # Direct libclang scans also need the Xcode system headers.
        set(_sdkroot "$ENV{SDKROOT}")
        if(IS_DIRECTORY "${CMAKE_OSX_SYSROOT}")
            set(_macos_sdk "${CMAKE_OSX_SYSROOT}")
        else()
            execute_process(COMMAND xcrun --sdk macosx --show-sdk-path
                            OUTPUT_VARIABLE _macos_sdk
                            OUTPUT_STRIP_TRAILING_WHITESPACE
                            COMMAND_ERROR_IS_FATAL ANY)
        endif()
        set(ENV{SDKROOT} "${_macos_sdk}")
    endif()
    if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Windows")
        # The scanner launches bare tool names using CreateProcess, which
        # resolves native executables. Ignore shell-only command wrappers.
        set(_pathext "$ENV{PATHEXT}")
        set(ENV{PATHEXT} ".EXE")
        set(_python_utf8 "$ENV{PYTHONUTF8}")
        set(ENV{PYTHONUTF8} "1")
    endif()
    wingluauqt_integrate(
        TARGET "${target}"
        CONFIG "${WINGHEX_BINDINGS_GENERATION_CONFIG}"
        ${_binding_output_arguments})
    if(_use_sdk_tools)
        set(ENV{PATH} "${_path}")
        set(ENV{PKG_CONFIG_PATH} "${_pkg_config_path}")
        set(ENV{PKG_CONFIG_LIBDIR} "${_pkg_config_libdir}")
    endif()
    if(_scanner_includes)
        set(ENV{CPATH} "${_cpath}")
    endif()
    if(_clang_include_dirs)
        set(ENV{CPLUS_INCLUDE_PATH} "${_cxx_include_path}")
    endif()
    if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Darwin")
        set(ENV{SDKROOT} "${_sdkroot}")
    endif()
    if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Windows")
        set(ENV{PATHEXT} "${_pathext}")
        set(ENV{PYTHONUTF8} "${_python_utf8}")
    endif()

    if(CMAKE_CXX_COMPILER_ID MATCHES "^(Apple)?Clang$" AND NOT MSVC)
        # Some Qt enums, including QLocale::Language, exceed Clang's default
        # fold-expression nesting limit.
        target_compile_options(WingLuauBind PRIVATE -fbracket-depth=1024)
    endif()

    # Host-provided module types are deployed with the binding definitions.
    set_property(
        SOURCE src/luau/runtime/scriptmachine.cpp APPEND
        PROPERTY COMPILE_DEFINITIONS
                 WINGHEX_LUAU_DEFINITIONS_DIR="${WingLuauBind_DEFINITIONS_DIR}")

    set(WINGHEX_LUAULIB_DEPLOY_DIR "" CACHE PATH
        "System Luau module deployment directory (default: beside the executable)")
    get_target_property(_binding_output_dir WingLuauBind SOURCE_DIR)
    set(_symbol_catalog_dir "${_binding_output_dir}/generated/symbol-catalog")
    if(NOT EXISTS "${_symbol_catalog_dir}/WingLuauBind_symbols.json")
        message(FATAL_ERROR "WingLuauQt did not generate the host symbol catalog")
    endif()
    file(GLOB _symbol_catalog_files CONFIGURE_DEPENDS "${_symbol_catalog_dir}/*.json")
    qt_add_resources("${target}" winghex_luau_symbols
        PREFIX "/winghex/luau/symbols"
        BASE "${_symbol_catalog_dir}"
        FILES ${_symbol_catalog_files})
    wingluauqt_deploy_modules(
        TARGET "${target}"
        DEPLOY_TARGET WingHexSystemModules
        SOURCE_DIR luaulib
        GENERATOR tools/luaulib_codegen.py
        DEPLOY_DIR "${WINGHEX_LUAULIB_DEPLOY_DIR}"
        PATH_DEFINE WINGHEX_LUAULIB_DIR
        EXTRA_FILES src/luau/modules/hexdoc.luau
                    "${_binding_output_dir}/generated/hexdoc_api.luau")
endfunction()
