add_executable(bn_core_tests core/CoreTests.cpp core/ParameterReferenceTests.cpp)
hba_build_for_host_only(bn_core_tests)
target_link_libraries(bn_core_tests PRIVATE bn_core hba_core_testing Catch2::Catch2WithMain bn_warnings)
# The website's manual lists this file; the test generates it from the table and compares.
target_compile_definitions(bn_core_tests PRIVATE BN_PARAMETER_REFERENCE="${PROJECT_SOURCE_DIR}/docs/parameters.json")
catch_discover_tests(bn_core_tests DISCOVERY_MODE PRE_TEST)

add_executable(bn_engine_tests engine/EngineTests.cpp engine/PictureTruthTests.cpp)
hba_build_for_host_only(bn_engine_tests)
target_link_libraries(bn_engine_tests PRIVATE bn_engine bn_core hba_core_testing Catch2::Catch2WithMain bn_warnings)
target_compile_definitions(bn_engine_tests PRIVATE BN_PRESETS_DIR="${PROJECT_SOURCE_DIR}/presets")
if(HBA_RTSAN)
    hba_realtime_suite(bn_engine_tests)
else()
    catch_discover_tests(bn_engine_tests DISCOVERY_MODE PRE_TEST)
endif()

if(BN_BUILD_PLUGIN)
    add_executable(bn_plugin_tests plugin/PluginTests.cpp plugin/MutateTests.cpp)
    hba_build_for_host_only(bn_plugin_tests)
    target_link_libraries(bn_plugin_tests PRIVATE Backplane hba_plugin_host_testing Catch2::Catch2WithMain bn_warnings)
    catch_discover_tests(bn_plugin_tests DISCOVERY_MODE PRE_TEST)

    file(GLOB BN_UI_SCRIPTS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/ui/scripts/*.txt")
    foreach(script IN LISTS BN_UI_SCRIPTS)
        get_filename_component(name "${script}" NAME_WE)
        add_test(NAME "ui.script.${name}"
                 COMMAND bn-ui-snapshot --script "${script}" --no-shots
                         "${PROJECT_SOURCE_DIR}/presets/01-stn-surgical-sculpt.json")
    endforeach()
endif()

if(BN_BUILD_PLUGIN AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_test(NAME backplane-editor-renders
        COMMAND /usr/bin/python3 "${PROJECT_SOURCE_DIR}/../../factory/release/standalone-linux.py"
                "$<TARGET_FILE:Backplane_Standalone>")
endif()
