add_executable(ct_core_tests core/CoreTests.cpp core/ParameterReferenceTests.cpp)
hba_build_for_host_only(ct_core_tests)
target_link_libraries(ct_core_tests PRIVATE ct_core hba_core_testing Catch2::Catch2WithMain ct_warnings)
target_compile_definitions(ct_core_tests PRIVATE CT_PARAMETER_REFERENCE="${PROJECT_SOURCE_DIR}/docs/parameters.json")
catch_discover_tests(ct_core_tests DISCOVERY_MODE PRE_TEST)

add_executable(ct_engine_tests engine/TruthTests.cpp)
hba_build_for_host_only(ct_engine_tests)
target_link_libraries(ct_engine_tests PRIVATE ct_engine Catch2::Catch2WithMain ct_warnings)
if(HBA_RTSAN)
    hba_realtime_suite(ct_engine_tests "~[benchmark]")
else()
    catch_discover_tests(ct_engine_tests TEST_SPEC "~[benchmark]" DISCOVERY_MODE PRE_TEST)
    # A wall-clock budget needs the machine to itself.
    catch_discover_tests(ct_engine_tests TEST_SPEC "[benchmark]" DISCOVERY_MODE PRE_TEST PROPERTIES RUN_SERIAL TRUE)
endif()

if(CT_BUILD_PLUGIN)
    add_executable(ct_plugin_tests plugin/PluginTests.cpp plugin/MutateTests.cpp)
    hba_build_for_host_only(ct_plugin_tests)
    target_link_libraries(ct_plugin_tests PRIVATE Catenary hba_plugin_host_testing Catch2::Catch2WithMain ct_warnings)
    target_compile_definitions(ct_plugin_tests PRIVATE CT_PRESET_DIR="${PROJECT_SOURCE_DIR}/presets")
    catch_discover_tests(ct_plugin_tests DISCOVERY_MODE PRE_TEST)
endif()

if(TARGET ct_ui)
    file(GLOB CT_UI_SCRIPTS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/ui/scripts/*.txt")
    foreach(script IN LISTS CT_UI_SCRIPTS)
        get_filename_component(name "${script}" NAME_WE)
        add_test(NAME "ui.script.${name}"
            COMMAND ct-ui-snapshot --script "${script}" --no-shots "${PROJECT_SOURCE_DIR}/presets/00-init.json")
    endforeach()
endif()

if(CT_BUILD_PLUGIN AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_test(NAME catenary-editor-renders
        COMMAND /usr/bin/python3 "${PROJECT_SOURCE_DIR}/../../factory/release/standalone-linux.py"
                "$<TARGET_FILE:Catenary_Standalone>")
endif()
