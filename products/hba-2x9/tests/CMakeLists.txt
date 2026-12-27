add_executable(vl_core_tests core/CoreTests.cpp core/ParameterReferenceTests.cpp)
hba_build_for_host_only(vl_core_tests)
target_link_libraries(vl_core_tests PRIVATE vl_core hba_core_testing Catch2::Catch2WithMain vl_warnings)
# The website's manual lists this file; the test generates it from the table and compares.
target_compile_definitions(vl_core_tests PRIVATE VL_PARAMETER_REFERENCE="${PROJECT_SOURCE_DIR}/docs/parameters.json")
catch_discover_tests(vl_core_tests DISCOVERY_MODE PRE_TEST)

add_executable(vl_engine_tests engine/EngineTests.cpp)
hba_build_for_host_only(vl_engine_tests)
hba_held_laws_tests(vl_engine_tests vl engine/HeldLawsPlayer.cpp)
target_link_libraries(vl_engine_tests PRIVATE vl_engine_internal hba_core_testing Catch2::Catch2WithMain vl_warnings)
target_compile_definitions(vl_engine_tests PRIVATE VL_PRESETS_DIR="${PROJECT_SOURCE_DIR}/presets")
if(HBA_RTSAN)
    hba_realtime_suite(vl_engine_tests "~[benchmark]")
else()
    catch_discover_tests(vl_engine_tests TEST_SPEC "~[benchmark]" DISCOVERY_MODE PRE_TEST)
    catch_discover_tests(vl_engine_tests TEST_SPEC "[benchmark]" DISCOVERY_MODE PRE_TEST PROPERTIES RUN_SERIAL TRUE)
endif()

if(VL_BUILD_PLUGIN)
    add_executable(vl_plugin_tests plugin/PluginTests.cpp plugin/ImportTests.cpp plugin/MutateTests.cpp)
    hba_build_for_host_only(vl_plugin_tests)
    target_link_libraries(vl_plugin_tests PRIVATE HBA2X9 hba_plugin_host_testing Catch2::Catch2WithMain vl_warnings)
    catch_discover_tests(vl_plugin_tests DISCOVERY_MODE PRE_TEST)

    # Scripted editor sessions (clicks, drags, typing, Alt- and right-clicks, sound): each must hold its
    # `expect` checks and end with no host gesture left open. Run one with shots to look at it (the
    # screenshot-only sessions, which check nothing, are in ui/sessions and run by hand):
    #   build/dev/ui/vl-ui-snapshot --script tests/ui/scripts/mc.txt presets/01-asym-reese-monolith.json
    file(GLOB VL_UI_SCRIPTS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/ui/scripts/*.txt")
    foreach(script IN LISTS VL_UI_SCRIPTS)
        get_filename_component(name "${script}" NAME_WE)
        add_test(NAME "ui.script.${name}"
                 COMMAND vl-ui-snapshot --script "${script}" --no-shots
                         "${PROJECT_SOURCE_DIR}/presets/01-asym-reese-monolith.json")
    endforeach()
endif()
