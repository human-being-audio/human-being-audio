add_executable(ts_core_tests core/CoreTests.cpp core/ParameterReferenceTests.cpp)
hba_build_for_host_only(ts_core_tests)
target_link_libraries(ts_core_tests PRIVATE ts_core hba_core_testing Catch2::Catch2WithMain ts_warnings)
target_compile_definitions(ts_core_tests PRIVATE TS_PRESET_DIR="${PROJECT_SOURCE_DIR}/presets"
    TS_PARAMETER_REFERENCE="${PROJECT_SOURCE_DIR}/docs/parameters.json")
catch_discover_tests(ts_core_tests DISCOVERY_MODE PRE_TEST)

add_executable(ts_engine_tests engine/TruthTests.cpp engine/VelocityTests.cpp)
target_include_directories(ts_engine_tests PRIVATE "${PROJECT_SOURCE_DIR}/engine/src")
hba_build_for_host_only(ts_engine_tests)
target_link_libraries(ts_engine_tests PRIVATE ts_engine hba_allocation_probe Catch2::Catch2WithMain ts_warnings)
target_compile_definitions(ts_engine_tests PRIVATE TS_PRESET_DIR="${PROJECT_SOURCE_DIR}/presets")
if(HBA_RTSAN)
    hba_realtime_suite(ts_engine_tests)
else()
    catch_discover_tests(ts_engine_tests TEST_SPEC "~[level]" DISCOVERY_MODE PRE_TEST)
    catch_discover_tests(ts_engine_tests TEST_SPEC "[level]" DISCOVERY_MODE PRE_TEST PROPERTIES PROCESSORS 4)
endif()

if(TS_BUILD_PLUGIN)
    add_executable(ts_plugin_tests plugin/PluginTests.cpp plugin/ImportTests.cpp plugin/MutateTests.cpp)
    hba_build_for_host_only(ts_plugin_tests)
    target_link_libraries(ts_plugin_tests PRIVATE HBAG96 hba_plugin_host_testing Catch2::Catch2WithMain ts_warnings)
    target_compile_definitions(ts_plugin_tests PRIVATE TS_PRESET_DIR="${PROJECT_SOURCE_DIR}/presets")
    catch_discover_tests(ts_plugin_tests DISCOVERY_MODE PRE_TEST)
endif()

if(TARGET ts_ui)
    file(GLOB TS_UI_SCRIPTS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/ui/scripts/*.txt")
    foreach(script IN LISTS TS_UI_SCRIPTS)
        get_filename_component(name "${script}" NAME_WE)
        add_test(NAME "ui.script.${name}"
            COMMAND ts-ui-snapshot --script "${script}" --no-shots "${PROJECT_SOURCE_DIR}/presets/00-init.json")
    endforeach()
endif()

if(TS_BUILD_PLUGIN AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_test(NAME hba-g96-editor-renders
        COMMAND /usr/bin/python3 "${PROJECT_SOURCE_DIR}/../../factory/release/standalone-linux.py"
                "$<TARGET_FILE:HBAG96_Standalone>")
endif()
