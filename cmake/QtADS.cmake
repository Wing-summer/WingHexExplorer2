include_guard(GLOBAL)

function(wing_add_qtads)
    option(BUILD_STATIC "Build the static library" TRUE)
    add_subdirectory(
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../3rdparty/Qt-Advanced-Docking-System"
        3rdparty/Qt-Advanced-Docking-System)
endfunction()

wing_add_qtads()
