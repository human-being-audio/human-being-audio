add_test(NAME preset.canon COMMAND "${CMAKE_COMMAND}" "-DRENDER=$<TARGET_FILE:wk-render>"
    "-DFACTORY_PRESET=${PROJECT_SOURCE_DIR}/presets/init.json"
    -P "${PROJECT_SOURCE_DIR}/../../modules/core/tests/preset_canon.cmake")

add_executable(wk-core-tests core/CoreTests.cpp core/ParameterReferenceTests.cpp)
hba_build_for_host_only(wk-core-tests)
target_link_libraries(wk-core-tests PRIVATE hba_core_testing wk_core Catch2::Catch2WithMain wk_warnings)
target_compile_definitions(wk-core-tests PRIVATE WK_PRESET_DIR="${PROJECT_SOURCE_DIR}/presets"
    WK_PARAMETER_REFERENCE="${PROJECT_SOURCE_DIR}/docs/parameters.json")
catch_discover_tests(wk-core-tests DISCOVERY_MODE PRE_TEST)

add_executable(wk-engine-tests engine/EngineTests.cpp engine/TruthTests.cpp)
target_link_libraries(wk-engine-tests PRIVATE wk_engine hba_allocation_probe Catch2::Catch2WithMain wk_warnings)
if(HBA_RTSAN)
    hba_realtime_suite(wk-engine-tests "~[timing]")
else()
    target_link_libraries(wk-engine-tests PRIVATE wk_gpu_compute)
    target_compile_definitions(wk-engine-tests PRIVATE WK_TEST_GPU_COMPUTE=1)
    catch_discover_tests(wk-engine-tests TEST_SPEC "~[timing]" DISCOVERY_MODE PRE_TEST)
    catch_discover_tests(wk-engine-tests TEST_SPEC "[timing]" DISCOVERY_MODE PRE_TEST PROPERTIES RUN_SERIAL TRUE)
endif()

if(WK_BUILD_PLUGIN)
    add_executable(wk-plugin-tests plugin/PluginTests.cpp)
    hba_build_for_host_only(wk-plugin-tests)
    target_link_libraries(wk-plugin-tests PRIVATE Wakefield hba_plugin_host_testing Catch2::Catch2WithMain wk_warnings)
    target_compile_definitions(wk-plugin-tests PRIVATE WK_PRESET_DIR="${PROJECT_SOURCE_DIR}/presets")
    catch_discover_tests(wk-plugin-tests DISCOVERY_MODE PRE_TEST)
endif()

if(TARGET wk_ui)
    add_executable(wk-ui-tests ui/UiTests.cpp)
    hba_build_for_host_only(wk-ui-tests)
    target_include_directories(wk-ui-tests PRIVATE "${PROJECT_SOURCE_DIR}/ui/src" "${PROJECT_SOURCE_DIR}/ui/tools")
    target_link_libraries(wk-ui-tests PRIVATE wk_snapshot_model wk_ui wk_engine Catch2::Catch2WithMain wk_warnings)
    catch_discover_tests(wk-ui-tests DISCOVERY_MODE PRE_TEST)

    file(GLOB WK_UI_SCRIPTS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/ui/scripts/*.txt")
    foreach(script IN LISTS WK_UI_SCRIPTS)
        get_filename_component(name "${script}" NAME_WE)
        add_test(NAME "ui.script.${name}"
            COMMAND wk-ui-snapshot --script "${script}" --no-shots "${PROJECT_SOURCE_DIR}/presets/init.json")
    endforeach()
endif()

if(WK_BUILD_PLUGIN AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_test(NAME wakefield-editor-renders
        COMMAND /usr/bin/python3 "${PROJECT_SOURCE_DIR}/../../factory/release/standalone-linux.py"
                "$<TARGET_FILE:Wakefield_Standalone>")
endif()
