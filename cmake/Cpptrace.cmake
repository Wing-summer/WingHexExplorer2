include_guard(GLOBAL)

function(wing_add_cpptrace)
    # WingHex uses cpptrace through its headers. Skip the unused module
    # interface and its standard library module builds.
    set(CPPTRACE_DISABLE_CXX_20_MODULES ON)
    add_subdirectory("${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../3rdparty/cpptrace"
                     3rdparty/cpptrace)
    set_property(TARGET cpptrace-lib PROPERTY CXX_SCAN_FOR_MODULES OFF)
endfunction()

if(CMAKE_SYSTEM_NAME STREQUAL "FreeBSD")
    find_library(WINGHEX_STACKTRACE_LIBRARY NAMES execinfo REQUIRED)
else()
    wing_add_cpptrace()
    set(WINGHEX_STACKTRACE_LIBRARY cpptrace::cpptrace)
endif()
