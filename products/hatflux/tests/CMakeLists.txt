add_executable(ss_core_tests core/CoreTests.cpp core/ParameterReferenceTests.cpp)
hba_build_for_host_only(ss_core_tests)
target_link_libraries(ss_core_tests PRIVATE ss_core hba_core_testing Catch2::Catch2WithMain ss_warnings)
target_compile_definitions(ss_core_tests PRIVATE SS_PARAMETER_REFERENCE="${PROJECT_SOURCE_DIR}/docs/parameters.json")
catch_discover_tests(ss_core_tests DISCOVERY_MODE PRE_TEST)

add_executable(ss_engine_tests engine/TruthTests.cpp)
hba_build_for_host_only(ss_engine_tests)
target_link_libraries(ss_engine_tests PRIVATE ss_engine Catch2::Catch2WithMain ss_warnings)
if(HBA_RTSAN)
    hba_realtime_suite(ss_engine_tests "~[benchmark]")
else()
    catch_discover_tests(ss_engine_tests TEST_SPEC "~[benchmark]" DISCOVERY_MODE PRE_TEST)
    catch_discover_tests(ss_engine_tests TEST_SPEC "[benchmark]" DISCOVERY_MODE PRE_TEST PROPERTIES RUN_SERIAL TRUE)
endif()

if(SS_BUILD_PLUGIN)
    add_executable(ss_plugin_tests plugin/PluginTests.cpp plugin/MutateTests.cpp)
    hba_build_for_host_only(ss_plugin_tests)
    target_link_libraries(ss_plugin_tests PRIVATE Hatflux hba_plugin_host_testing Catch2::Catch2WithMain ss_warnings)
    target_compile_definitions(ss_plugin_tests PRIVATE SS_PRESET_DIR="${PROJECT_SOURCE_DIR}/presets")
    catch_discover_tests(ss_plugin_tests DISCOVERY_MODE PRE_TEST)
endif()

if(TARGET ss_ui)
    file(GLOB SS_UI_SCRIPTS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/ui/scripts/*.txt")
    foreach(script IN LISTS SS_UI_SCRIPTS)
        get_filename_component(name "${script}" NAME_WE)
        add_test(NAME "ui.script.${name}"
            COMMAND ss-ui-snapshot --script "${script}" --no-shots "${PROJECT_SOURCE_DIR}/presets/00-init.json")
    endforeach()
endif()

if(SS_BUILD_PLUGIN AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_test(NAME hatflux-editor-renders
        COMMAND /usr/bin/python3 "${PROJECT_SOURCE_DIR}/../../factory/release/standalone-linux.py"
                "$<TARGET_FILE:Hatflux_Standalone>")
endif()
