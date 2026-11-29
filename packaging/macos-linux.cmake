# Copyright (C) 2026 WingSummer
# SPDX-License-Identifier: AGPL-3.0-only

set(CMAKE_SYSTEM_NAME Darwin)
set(CMAKE_OSX_DEPLOYMENT_TARGET 14.4 CACHE STRING "Minimum macOS version")
list(APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES WINGHEX_DARWIN_RUNTIME)

if(NOT IS_DIRECTORY "${CMAKE_OSX_SYSROOT}")
    message(FATAL_ERROR "Set CMAKE_OSX_SYSROOT to a local macOS SDK directory")
endif()
if(NOT CMAKE_OSX_ARCHITECTURES MATCHES "^(arm64|x86_64)$")
    message(FATAL_ERROR "Build arm64 and x86_64 separately, then merge the Mach-O files")
endif()

foreach(_language IN ITEMS C CXX OBJC OBJCXX ASM)
    if(_language MATCHES "^(CXX|OBJCXX)$")
        find_program(CMAKE_${_language}_COMPILER NAMES clang++ REQUIRED)
    else()
        find_program(CMAKE_${_language}_COMPILER NAMES clang REQUIRED)
    endif()
    set(CMAKE_${_language}_COMPILER_TARGET "${CMAKE_OSX_ARCHITECTURES}-apple-darwin")
endforeach()

find_program(CMAKE_AR NAMES llvm-ar REQUIRED)
find_program(CMAKE_RANLIB NAMES llvm-ranlib REQUIRED)
find_program(CMAKE_INSTALL_NAME_TOOL NAMES llvm-install-name-tool REQUIRED)
find_program(CMAKE_STRIP NAMES llvm-strip REQUIRED)

foreach(_kind IN ITEMS EXE SHARED MODULE)
    set(CMAKE_${_kind}_LINKER_FLAGS_INIT "-fuse-ld=lld -Wl,-headerpad_max_install_names")
    if(WINGHEX_DARWIN_RUNTIME)
        string(APPEND CMAKE_${_kind}_LINKER_FLAGS_INIT " \"${WINGHEX_DARWIN_RUNTIME}\"")
    endif()
endforeach()

set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
