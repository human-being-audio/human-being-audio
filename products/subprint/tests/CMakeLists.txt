add_executable(ln_core_tests core/CoreTests.cpp core/ParameterReferenceTests.cpp)
hba_build_for_host_only(ln_core_tests)
target_link_libraries(ln_core_tests PRIVATE hba_core_testing ln_core Catch2::Catch2WithMain ln_warnings)
# The website's manual lists this file; the test generates it from the table and compares.
target_compile_definitions(ln_core_tests PRIVATE LN_PARAMETER_REFERENCE="${PROJECT_SOURCE_DIR}/docs/parameters.json")
catch_discover_tests(ln_core_tests DISCOVERY_MODE PRE_TEST)

add_executable(ln_engine_tests engine/EngineTests.cpp engine/PictureTruthTests.cpp)
hba_build_for_host_only(ln_engine_tests)
target_link_libraries(ln_engine_tests PRIVATE ln_engine ln_core Catch2::Catch2WithMain ln_warnings)
if(HBA_RTSAN)
    hba_realtime_suite(ln_engine_tests)
else()
    catch_discover_tests(ln_engine_tests DISCOVERY_MODE PRE_TEST)
endif()

add_test(NAME subprint-preset-macros
         COMMAND python3 "${PROJECT_SOURCE_DIR}/tools/assign_macros.py" --check)

if(LN_BUILD_PLUGIN)
    add_executable(ln_plugin_tests plugin/PluginTests.cpp plugin/PrintTests.cpp plugin/MutateTests.cpp
                                   plugin/AudioFileTests.cpp)
    hba_build_for_host_only(ln_plugin_tests)
    if(APPLE)
        target_sources(ln_plugin_tests PRIVATE "${PROJECT_SOURCE_DIR}/../../modules/plugin-host/tests/MacFileDropTests.mm")
    endif()
    target_link_libraries(ln_plugin_tests PRIVATE Subprint hba_plugin_host_testing Catch2::Catch2WithMain ln_warnings)
    catch_discover_tests(ln_plugin_tests DISCOVERY_MODE PRE_TEST)

    # Scripted editor sessions (clicks, drags, typing, Alt-drags, carried sources, Strata, XY worlds):
    # each must end with no host gesture left open.
    file(GLOB LN_UI_SCRIPTS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/ui/scripts/*.txt")
    foreach(script IN LISTS LN_UI_SCRIPTS)
        get_filename_component(name "${script}" NAME_WE)
        add_test(NAME "ui.script.${name}"
                 COMMAND ln-ui-snapshot --script "${script}" --no-shots
                         "${PROJECT_SOURCE_DIR}/presets/01-strata-obsidian-crown.json")
    endforeach()
endif()

if(LN_BUILD_PLUGIN AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_test(NAME subprint-editor-renders
        COMMAND /usr/bin/python3 "${PROJECT_SOURCE_DIR}/../../factory/release/standalone-linux.py"
                "$<TARGET_FILE:Subprint_Standalone>")
endif()
