add_executable(cn_core_tests core/CoreTests.cpp core/ParameterReferenceTests.cpp)
hba_build_for_host_only(cn_core_tests)
target_link_libraries(cn_core_tests PRIVATE cn_core hba_core_testing Catch2::Catch2WithMain cn_warnings)
# The website's manual lists this file; the test generates it from the table and compares.
target_compile_definitions(cn_core_tests PRIVATE CN_PARAMETER_REFERENCE="${PROJECT_SOURCE_DIR}/docs/parameters.json"
                                              CN_PRESETS_DIR="${PROJECT_SOURCE_DIR}/presets")
catch_discover_tests(cn_core_tests DISCOVERY_MODE PRE_TEST)

add_executable(cn_engine_tests engine/EngineTests.cpp)
hba_build_for_host_only(cn_engine_tests)
target_link_libraries(cn_engine_tests PRIVATE cn_engine cn_core Catch2::Catch2WithMain cn_warnings)
if(HBA_RTSAN)
    hba_realtime_suite(cn_engine_tests "[engine]")
else()
    catch_discover_tests(cn_engine_tests DISCOVERY_MODE PRE_TEST)
endif()

if(CN_BUILD_PLUGIN)
    add_executable(cn_plugin_tests plugin/PluginTests.cpp)
    hba_build_for_host_only(cn_plugin_tests)
    target_link_libraries(cn_plugin_tests PRIVATE Continuum hba_plugin_host_testing Catch2::Catch2WithMain cn_warnings)
    target_compile_definitions(
        cn_plugin_tests PRIVATE CN_PRESETS_DIR="${PROJECT_SOURCE_DIR}/presets"
                                CN_RECALL_FIXTURES="${PROJECT_SOURCE_DIR}/../../factory/release/fixtures")
    catch_discover_tests(cn_plugin_tests DISCOVERY_MODE PRE_TEST)

endif()

if(TARGET cn_ui)
    # The pictures against the engine: what each page draws is what the engine plays.
    add_executable(cn_ui_tests ui/UiTests.cpp "${PROJECT_SOURCE_DIR}/ui/tools/fake_model.cpp")
    hba_build_for_host_only(cn_ui_tests)
    target_include_directories(cn_ui_tests PRIVATE "${PROJECT_SOURCE_DIR}/ui/src" "${PROJECT_SOURCE_DIR}/ui/tools")
    target_link_libraries(cn_ui_tests PRIVATE cn_ui cn_engine hba_host_core Catch2::Catch2WithMain cn_warnings)
    catch_discover_tests(cn_ui_tests DISCOVERY_MODE PRE_TEST)

    file(GLOB CN_UI_SCRIPTS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/ui/scripts/*.txt")
    foreach(script IN LISTS CN_UI_SCRIPTS)
        get_filename_component(name "${script}" NAME_WE)
        add_test(NAME "ui.script.${name}"
                 COMMAND cn-ui-snapshot --script "${script}" --no-shots "${PROJECT_SOURCE_DIR}/presets/init.json")
    endforeach()
endif()

if(CN_BUILD_PLUGIN AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_test(NAME continuum-editor-renders
        COMMAND /usr/bin/python3 "${PROJECT_SOURCE_DIR}/../../factory/release/standalone-linux.py"
                "$<TARGET_FILE:Continuum_Standalone>")
endif()
