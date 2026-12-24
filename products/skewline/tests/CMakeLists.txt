add_test(NAME preset.canon COMMAND "${CMAKE_COMMAND}" "-DRENDER=$<TARGET_FILE:sk-render>"
    "-DFACTORY_PRESET=${PROJECT_SOURCE_DIR}/presets/init.json"
    -P "${PROJECT_SOURCE_DIR}/../../modules/core/tests/preset_canon.cmake")

add_executable(sk-core-tests core/CoreTests.cpp core/ParameterReferenceTests.cpp)
hba_build_for_host_only(sk-core-tests)
target_link_libraries(sk-core-tests PRIVATE hba_core_testing sk_core Catch2::Catch2WithMain sk_warnings)
target_compile_definitions(sk-core-tests PRIVATE SK_PRESET_DIR="${PROJECT_SOURCE_DIR}/presets"
    SK_PARAMETER_REFERENCE="${PROJECT_SOURCE_DIR}/docs/parameters.json")
catch_discover_tests(sk-core-tests DISCOVERY_MODE PRE_TEST)

add_executable(sk-engine-tests engine/EngineTests.cpp engine/TruthTests.cpp)
target_link_libraries(sk-engine-tests PRIVATE sk_engine_internal hba_allocation_probe Catch2::Catch2WithMain sk_warnings)
if(HBA_RTSAN)
    hba_realtime_suite(sk-engine-tests "~[timing]")
else()
    catch_discover_tests(sk-engine-tests TEST_SPEC "~[timing]" DISCOVERY_MODE PRE_TEST)
    catch_discover_tests(sk-engine-tests TEST_SPEC "[timing]" DISCOVERY_MODE PRE_TEST PROPERTIES RUN_SERIAL TRUE)
endif()

if(SK_BUILD_PLUGIN)
    add_executable(sk-plugin-tests plugin/PluginTests.cpp)
    hba_build_for_host_only(sk-plugin-tests)
    target_link_libraries(sk-plugin-tests PRIVATE Skewline hba_plugin_host_testing Catch2::Catch2WithMain sk_warnings)
    target_compile_definitions(sk-plugin-tests PRIVATE SK_PRESET_DIR="${PROJECT_SOURCE_DIR}/presets")
    catch_discover_tests(sk-plugin-tests DISCOVERY_MODE PRE_TEST)
endif()

if(TARGET sk_ui)
    add_executable(sk-ui-tests ui/UiTests.cpp)
    hba_build_for_host_only(sk-ui-tests)
    target_include_directories(sk-ui-tests PRIVATE "${PROJECT_SOURCE_DIR}/ui/src" "${PROJECT_SOURCE_DIR}/ui/tools")
    target_link_libraries(sk-ui-tests PRIVATE sk_snapshot_model sk_ui sk_engine Catch2::Catch2WithMain sk_warnings)
    catch_discover_tests(sk-ui-tests DISCOVERY_MODE PRE_TEST)

    file(GLOB SK_UI_SCRIPTS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/ui/scripts/*.txt")
    foreach(script IN LISTS SK_UI_SCRIPTS)
        get_filename_component(name "${script}" NAME_WE)
        add_test(NAME "ui.script.${name}"
            COMMAND sk-ui-snapshot --script "${script}" --no-shots "${PROJECT_SOURCE_DIR}/presets/init.json")
    endforeach()
endif()

if(SK_BUILD_PLUGIN AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_test(NAME skewline-editor-renders
        COMMAND /usr/bin/python3 "${PROJECT_SOURCE_DIR}/../../factory/release/standalone-linux.py"
                "$<TARGET_FILE:Skewline_Standalone>")
endif()
