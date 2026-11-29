include_guard(GLOBAL)

function(wing_add_qwindowkit)
    option(QWINDOWKIT_BUILD_STATIC "Build static libraries" TRUE)
    option(QWINDOWKIT_INSTALL "Install library" OFF)
    add_subdirectory("${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../3rdparty/qwindowkit"
                     3rdparty/qwindowkit)
endfunction()

wing_add_qwindowkit()
