add_executable(aps_core_tests core/CoreTests.cpp core/ParameterReferenceTests.cpp)
hba_build_for_host_only(aps_core_tests)
target_link_libraries(aps_core_tests PRIVATE aps_core hba_core_testing Catch2::Catch2WithMain aps_warnings)
target_compile_definitions(aps_core_tests PRIVATE APS_PARAMETER_REFERENCE="${PROJECT_SOURCE_DIR}/docs/parameters.json"
                                                  APS_PRESET_DIR="${PROJECT_SOURCE_DIR}/presets")
catch_discover_tests(aps_core_tests DISCOVERY_MODE PRE_TEST)

add_executable(aps_engine_tests engine/TruthTests.cpp)
hba_build_for_host_only(aps_engine_tests)
target_link_libraries(aps_engine_tests PRIVATE aps_engine hba_core_testing Catch2::Catch2WithMain aps_warnings)
if(HBA_RTSAN)
    hba_realtime_suite(aps_engine_tests "~[benchmark]")
else()
    catch_discover_tests(aps_engine_tests TEST_SPEC "~[benchmark]" DISCOVERY_MODE PRE_TEST)
    catch_discover_tests(aps_engine_tests TEST_SPEC "[benchmark]" DISCOVERY_MODE PRE_TEST PROPERTIES RUN_SERIAL TRUE)
endif()

if(APS_BUILD_PLUGIN)
    add_executable(aps_plugin_tests plugin/PluginTests.cpp plugin/MutateTests.cpp)
    hba_build_for_host_only(aps_plugin_tests)
    target_link_libraries(aps_plugin_tests PRIVATE Apside hba_plugin_host_testing Catch2::Catch2WithMain aps_warnings)
    target_compile_definitions(aps_plugin_tests PRIVATE APS_PRESET_DIR="${PROJECT_SOURCE_DIR}/presets")
    catch_discover_tests(aps_plugin_tests DISCOVERY_MODE PRE_TEST)
endif()

if(TARGET aps_ui)
    file(GLOB APS_UI_SCRIPTS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/ui/scripts/*.txt")
    foreach(script IN LISTS APS_UI_SCRIPTS)
        get_filename_component(name "${script}" NAME_WE)
        add_test(NAME "ui.script.${name}"
            COMMAND aps-ui-snapshot --script "${script}" --no-shots "${PROJECT_SOURCE_DIR}/presets/00-init.json")
    endforeach()
endif()

if(APS_BUILD_PLUGIN AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_test(NAME apside-editor-renders
        COMMAND /usr/bin/python3 "${PROJECT_SOURCE_DIR}/../../factory/release/standalone-linux.py"
                "$<TARGET_FILE:Apside_Standalone>")
endif()
