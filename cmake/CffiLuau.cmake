include_guard(GLOBAL)

function(wing_add_cffi_luau)
    # cffi-luau adds the Luau subdirectory itself.
    set(LUAU_WERROR OFF)
    set(LUAU_STATIC_CRT OFF)
    set(LUAU_BUILD_SHARED OFF)

    set(CFFI_BUILD_TESTS OFF)
    set(CFFI_USE_SYSTEM_LIBFFI OFF)
    set(CFFI_LIBFFI_GIT_REPOSITORY
        "https://github.com/Wing-summer/ffi"
        CACHE INTERNAL "Git URL of the CMake-buildable libffi fork to fetch"
              FORCE)
    add_subdirectory("${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../3rdparty/cffi-luau"
                     3rdparty/cffi-luau)
    target_compile_definitions(libffi PRIVATE NO_JAVA_RAW_API)
endfunction()

wing_add_cffi_luau()
