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
    wingluauqt_integrate(
        TARGET "${target}"
        CONFIG "${WINGHEX_BINDINGS_GENERATION_CONFIG}"
        ${_binding_output_arguments})

    # Host-provided module types are deployed with the binding definitions.
    set_property(
        SOURCE src/luau/runtime/scriptmachine.cpp APPEND
        PROPERTY COMPILE_DEFINITIONS
                 WINGHEX_LUAU_DEFINITIONS_DIR="${WingLuauBind_DEFINITIONS_DIR}")

    set(WINGHEX_LUAULIB_DEPLOY_DIR "" CACHE PATH
        "System Luau module deployment directory (default: beside the executable)")
    get_target_property(_binding_output_dir WingLuauBind SOURCE_DIR)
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
