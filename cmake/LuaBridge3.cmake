include_guard(GLOBAL)

function(wing_add_luabridge3)
    set(LUABRIDGE_TESTING OFF)
    set(LUABRIDGE_COVERAGE OFF)
    set(LUABRIDGE_BENCHMARKS OFF)
    add_subdirectory("${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../3rdparty/LuaBridge3"
                     3rdparty/LuaBridge3)
    target_compile_definitions(
        LuaBridge INTERFACE LUABRIDGE_STRICT_STACK_CONVERSIONS=1
                            LUABRIDGE_RAISE_UNREGISTERED_CLASS_USAGE=1)
endfunction()

wing_add_luabridge3()
