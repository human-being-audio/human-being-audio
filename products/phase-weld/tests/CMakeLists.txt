add_executable(cd_core_tests core/CoreTests.cpp core/ParameterReferenceTests.cpp)
hba_build_for_host_only(cd_core_tests)
target_link_libraries(cd_core_tests PRIVATE cd_core hba_core_testing Catch2::Catch2WithMain cd_warnings)
# The website's manual lists this file; the test generates it from the table and compares.
target_compile_definitions(cd_core_tests PRIVATE
    CD_PRESETS_DIR="${PROJECT_SOURCE_DIR}/presets"
    CD_PARAMETER_REFERENCE="${PROJECT_SOURCE_DIR}/docs/parameters.json")
catch_discover_tests(cd_core_tests DISCOVERY_MODE PRE_TEST)

add_executable(cd_engine_tests engine/EngineTests.cpp engine/PictureTruthTests.cpp)
hba_build_for_host_only(cd_engine_tests)
target_link_libraries(cd_engine_tests PRIVATE cd_engine cd_core hba_core_testing Catch2::Catch2WithMain cd_warnings)
target_compile_definitions(cd_engine_tests PRIVATE CD_PRESETS_DIR="${PROJECT_SOURCE_DIR}/presets")
if(HBA_RTSAN)
    hba_realtime_suite(cd_engine_tests)
else()
    catch_discover_tests(cd_engine_tests DISCOVERY_MODE PRE_TEST)
endif()

if(CD_BUILD_PLUGIN)
    add_executable(cd_plugin_tests plugin/PluginTests.cpp plugin/MutateTests.cpp)
    hba_build_for_host_only(cd_plugin_tests)
    if(APPLE)
        target_sources(cd_plugin_tests PRIVATE plugin/MacAboutTests.mm)
    endif()
    target_link_libraries(cd_plugin_tests PRIVATE PhaseWeld hba_plugin_host_testing cd_ui_brand Catch2::Catch2WithMain cd_warnings)
    catch_discover_tests(cd_plugin_tests DISCOVERY_MODE PRE_TEST)

    file(GLOB CD_UI_SCRIPTS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/ui/scripts/*.txt")
    foreach(script IN LISTS CD_UI_SCRIPTS)
        get_filename_component(name "${script}" NAME_WE)
        add_test(NAME "ui.script.${name}"
                 COMMAND cd-ui-snapshot --script "${script}" --no-shots
                         "${PROJECT_SOURCE_DIR}/presets/01-stereo-parting-halo.json")
    endforeach()
endif()

if(CD_BUILD_PLUGIN AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_test(NAME phase-weld-editor-renders
        COMMAND /usr/bin/python3 "${PROJECT_SOURCE_DIR}/../../factory/release/standalone-linux.py"
                "$<TARGET_FILE:PhaseWeld_Standalone>")
endif()
