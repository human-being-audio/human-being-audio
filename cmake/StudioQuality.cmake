# Included once per top-level product.
get_filename_component(hba_product_slug "${CMAKE_SOURCE_DIR}" NAME)
set(hba_quality_script "${CMAKE_CURRENT_LIST_DIR}/../factory/quality/native.py")

# Resolve developer-only tools on demand. Normal configure, build and release need none of them.
add_custom_target(studio-lint
    COMMAND "${CMAKE_COMMAND}" "-DPRODUCT=${hba_product_slug}" "-DBUILD_DIR=${CMAKE_BINARY_DIR}"
        "-DSCRIPT=${hba_quality_script}" -P "${CMAKE_CURRENT_LIST_DIR}/RunTidy.cmake"
    USES_TERMINAL VERBATIM)

# The tests RealtimeSanitizer runs: every test of the target but those the optional exclusions name
# (`hba_realtime_suite(target "~[timing]")`). A tag it must have would skip a test tagged only by its feature, and
# Catch's "*" would run the hidden ones. HBA_RTSAN tells hba/core/test/sweep.h to sample their sweeps: the sanitizer
# reports by the code a test reaches, so one tempo of a hundred finds what all of them would.
function(hba_realtime_suite target)
    target_compile_definitions(${target} PRIVATE HBA_RTSAN)
    set(spec)
    if(ARGC GREATER 1)
        set(spec TEST_SPEC "${ARGV1}")
    endif()
    catch_discover_tests(${target} ${spec} DISCOVERY_MODE PRE_TEST PROPERTIES LABELS realtime)
    add_custom_target(realtime-engine DEPENDS ${target})
endfunction()
