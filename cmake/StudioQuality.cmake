# Included once per top-level product.
get_filename_component(hba_product_slug "${CMAKE_SOURCE_DIR}" NAME)
set(hba_quality_script "${CMAKE_CURRENT_LIST_DIR}/../factory/quality/native.py")

# Resolve developer-only tools on demand. Normal configure, build and release need none of them.
add_custom_target(studio-lint
    COMMAND "${CMAKE_COMMAND}" "-DPRODUCT=${hba_product_slug}" "-DBUILD_DIR=${CMAKE_BINARY_DIR}"
        "-DSCRIPT=${hba_quality_script}" -P "${CMAKE_CURRENT_LIST_DIR}/RunTidy.cmake"
    USES_TERMINAL VERBATIM)

function(hba_realtime_suite target)
    set(spec)
    if(ARGC GREATER 1)
        get_filename_component(product "${PROJECT_SOURCE_DIR}" NAME)
        set(allowed "~[timing]" "~[benchmark]")
        if(product STREQUAL "livecut-redux" AND target STREQUAL "LivecutEngineTests")
            set(allowed "~[core]~[presets]")
        endif()
        if(NOT ARGC EQUAL 2 OR NOT ARGV1 IN_LIST allowed)
            message(FATAL_ERROR "${target}: remove '${ARGN}' from hba_realtime_suite. Only exclude a clock tag "
                "discovered RUN_SERIAL by this target, or LivecutEngineTests' core and preset checks.")
        endif()
        set(spec TEST_SPEC "${ARGV1}")
    endif()
    target_compile_definitions(${target} PRIVATE HBA_RTSAN)
    catch_discover_tests(${target} ${spec} DISCOVERY_MODE PRE_TEST PROPERTIES LABELS realtime)
    add_custom_target(realtime-engine DEPENDS ${target})
endfunction()
