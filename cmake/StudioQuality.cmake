# Included once per top-level product.
get_filename_component(hba_product_slug "${CMAKE_SOURCE_DIR}" NAME)
set(hba_quality_script "${CMAKE_CURRENT_LIST_DIR}/../factory/quality/native.py")

# Resolve developer-only tools on demand. Normal configure, build and release need none of them.
add_custom_target(studio-lint
    COMMAND "${CMAKE_COMMAND}" "-DPRODUCT=${hba_product_slug}" "-DBUILD_DIR=${CMAKE_BINARY_DIR}"
        "-DSCRIPT=${hba_quality_script}" -P "${CMAKE_CURRENT_LIST_DIR}/RunTidy.cmake"
    USES_TERMINAL VERBATIM)

if(HBA_RTSAN)
    # Catch2 has nothing to watch, and the header would cost its hundred sources a third more to compile. The library's
    # own unrolling pragmas can't hold where its loops are inlined first.
    set(watched "$<AND:$<COMPILE_LANGUAGE:CXX>,$<NOT:$<STREQUAL:$<TARGET_PROPERTY:NAME>,Catch2>>>")
    add_compile_options("$<${watched}:SHELL:-include \"${CMAKE_CURRENT_LIST_DIR}/realtime/library_inline.h\">"
        "$<${watched}:-Wno-pass-failed>")
    unset(watched)
endif()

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
    set(realtime "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/realtime")
    target_sources(${target} PRIVATE "${realtime}/nested_watch.cpp" "${realtime}/WatchTests.cpp")
    target_link_options(${target} PRIVATE
        "LINKER:--wrap=__rtsan_realtime_enter,--wrap=__rtsan_realtime_exit")
    catch_discover_tests(${target} ${spec} DISCOVERY_MODE PRE_TEST PROPERTIES LABELS realtime)
    add_custom_target(realtime-engine DEPENDS ${target})
endfunction()
