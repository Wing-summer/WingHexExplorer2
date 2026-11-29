include_guard(GLOBAL)

include(CheckCSourceCompiles)
include(CMakePushCheckState)

set(CFFI_USE_SYSTEM_LIBFFI AUTO CACHE STRING
    "Select platform libffi (AUTO, ON or OFF)")
set_property(CACHE CFFI_USE_SYSTEM_LIBFFI PROPERTY STRINGS AUTO ON OFF)

function(wing_find_platform_libffi library headers)
    unset(_winghex_ffi_library CACHE)
    unset(_winghex_ffi_headers CACHE)
    if(WIN32 AND NOT "$ENV{WINGHEX_LIBFFI_ROOT}" STREQUAL "")
        set(_ffi_root "$ENV{WINGHEX_LIBFFI_ROOT}")
        find_library(_winghex_ffi_library NAMES ffi libffi
                     PATHS "${_ffi_root}/lib" NO_DEFAULT_PATH)
        find_path(_winghex_ffi_headers NAMES ffi.h
                  PATHS "${_ffi_root}/include" NO_DEFAULT_PATH)
    elseif(APPLE)
        set(_sdk "${CMAKE_OSX_SYSROOT}")
        if(NOT IS_DIRECTORY "${_sdk}")
            if(NOT _sdk)
                set(_sdk macosx)
            endif()
            execute_process(COMMAND xcrun --sdk "${_sdk}" --show-sdk-path
                            OUTPUT_VARIABLE _sdk
                            OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
        endif()
        if(IS_DIRECTORY "${_sdk}")
            find_library(_winghex_ffi_library NAMES ffi
                         PATHS "${_sdk}/usr/lib" NO_DEFAULT_PATH)
            find_path(_winghex_ffi_headers NAMES ffi.h
                      PATHS "${_sdk}/usr/include" PATH_SUFFIXES ffi
                      NO_DEFAULT_PATH)
        endif()
    endif()
    if(NOT _winghex_ffi_library OR NOT _winghex_ffi_headers)
        unset(_winghex_ffi_library CACHE)
        unset(_winghex_ffi_headers CACHE)
        find_library(_winghex_ffi_library NAMES ffi libffi)
        find_path(_winghex_ffi_headers NAMES ffi.h PATH_SUFFIXES ffi)
    endif()

    set(${library} "${_winghex_ffi_library}" PARENT_SCOPE)
    set(${headers} "${_winghex_ffi_headers}" PARENT_SCOPE)
endfunction()

function(wing_add_cffi_luau)
    # cffi-luau adds the Luau subdirectory itself.
    set(LUAU_WERROR OFF)
    set(LUAU_STATIC_CRT OFF)
    set(LUAU_BUILD_SHARED OFF)

    set(CFFI_BUILD_TESTS OFF)
    if(CFFI_USE_SYSTEM_LIBFFI STREQUAL "AUTO")
        if(NOT LIBFFI_LIBRARY OR NOT LIBFFI_INCLUDE_DIR)
            wing_find_platform_libffi(LIBFFI_LIBRARY LIBFFI_INCLUDE_DIR)
        endif()
        set(CFFI_USE_SYSTEM_LIBFFI OFF)
        if(LIBFFI_LIBRARY AND LIBFFI_INCLUDE_DIR)
            # Validate the headers and link against every requested architecture.
            cmake_push_check_state(RESET)
            set(CMAKE_REQUIRED_INCLUDES "${LIBFFI_INCLUDE_DIR}")
            set(CMAKE_REQUIRED_LIBRARIES "${LIBFFI_LIBRARY}")
            set(_try_compile_target_type "${CMAKE_TRY_COMPILE_TARGET_TYPE}")
            set(CMAKE_TRY_COMPILE_TARGET_TYPE EXECUTABLE)
            unset(_winghex_ffi_usable CACHE)
            check_c_source_compiles([=[
                #include <ffi.h>
                int main(void) {
                    ffi_cif cif;
                    return ffi_prep_cif(&cif, FFI_DEFAULT_ABI, 0, &ffi_type_void, 0);
                }
            ]=] _winghex_ffi_usable)
            set(CMAKE_TRY_COMPILE_TARGET_TYPE "${_try_compile_target_type}")
            cmake_pop_check_state()
            if(_winghex_ffi_usable)
                set(CFFI_USE_SYSTEM_LIBFFI ON)
            endif()
        endif()
        if(CFFI_USE_SYSTEM_LIBFFI)
            message(STATUS "Using platform libffi: ${LIBFFI_LIBRARY}")
        else()
            message(STATUS "Using bundled libffi")
        endif()
    endif()
    if(CFFI_USE_SYSTEM_LIBFFI AND LIBFFI_LIBRARY AND LIBFFI_INCLUDE_DIR)
        # Honor an explicit target library even when pkg-config sees a host one.
        set(CMAKE_DISABLE_FIND_PACKAGE_PkgConfig TRUE)
        set(PkgConfig_FOUND FALSE)
        set(WINGHEX_SYSTEM_FFI_LIBRARY "${LIBFFI_LIBRARY}" CACHE INTERNAL
            "System libffi used by the host build")
    else()
        unset(WINGHEX_SYSTEM_FFI_LIBRARY CACHE)
    endif()
    set(CFFI_LIBFFI_GIT_REPOSITORY
        "https://github.com/Wing-summer/ffi"
        CACHE INTERNAL "Git URL of the CMake-buildable libffi fork to fetch"
              FORCE)
    add_subdirectory("${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../3rdparty/cffi-luau"
                     3rdparty/cffi-luau)
    if(TARGET libffi)
        target_compile_definitions(libffi PRIVATE NO_JAVA_RAW_API)
    endif()
endfunction()

wing_add_cffi_luau()
