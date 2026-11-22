include_guard(GLOBAL)

function(wing_add_qmicroz)
    set(BUILD_SHARED_LIBS OFF)
    set(BUILD_TESTS OFF)
    set(INSTALL_FILES OFF)
    add_subdirectory("${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../3rdparty/qmicroz"
                     qmicroz EXCLUDE_FROM_ALL)
endfunction()

wing_add_qmicroz()
