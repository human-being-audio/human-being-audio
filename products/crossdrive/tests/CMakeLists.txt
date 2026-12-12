add_test(NAME preset.canon COMMAND "${CMAKE_COMMAND}" "-DRENDER=$<TARGET_FILE:xd-render>"
    "-DFACTORY_PRESET=${PROJECT_SOURCE_DIR}/presets/init.json"
    -P "${PROJECT_SOURCE_DIR}/../../modules/core/tests/preset_canon.cmake")

add_executable(xd-core-tests core/CoreTests.cpp core/ParameterReferenceTests.cpp)
hba_build_for_host_only(xd-core-tests)
target_link_libraries(xd-core-tests PRIVATE hba_core_testing xd_core Catch2::Catch2WithMain xd_warnings)
# The website's manual lists the reference; the test generates it from the table and compares.
target_compile_definitions(xd-core-tests PRIVATE XD_PRESET_DIR="${PROJECT_SOURCE_DIR}/presets"
    XD_PARAMETER_REFERENCE="${PROJECT_SOURCE_DIR}/docs/parameters.json")
catch_discover_tests(xd-core-tests DISCOVERY_MODE PRE_TEST)

add_executable(xd-engine-tests engine/EngineTests.cpp engine/TruthTests.cpp)
target_link_libraries(xd-engine-tests PRIVATE xd_engine_internal Catch2::Catch2WithMain xd_warnings)
if(HBA_RTSAN)
    hba_realtime_suite(xd-engine-tests "[engine]~[timing]")
else()
    catch_discover_tests(xd-engine-tests TEST_SPEC "~[timing]" DISCOVERY_MODE PRE_TEST)
    # A wall-clock budget needs the machine to itself.
    catch_discover_tests(xd-engine-tests TEST_SPEC "[timing]" DISCOVERY_MODE PRE_TEST PROPERTIES RUN_SERIAL TRUE)
endif()

if(XD_BUILD_PLUGIN)
    add_executable(xd-plugin-tests plugin/PluginTests.cpp)
    hba_build_for_host_only(xd-plugin-tests)
    if(APPLE)
        target_sources(xd-plugin-tests PRIVATE plugin/MacAboutTests.mm) # no file drop: Crossdrive imports no audio
    endif()
    target_link_libraries(xd-plugin-tests PRIVATE Crossdrive hba_plugin_host_testing Catch2::Catch2WithMain xd_warnings)
    target_compile_definitions(xd-plugin-tests PRIVATE XD_PRESET_DIR="${PROJECT_SOURCE_DIR}/presets")
    catch_discover_tests(xd-plugin-tests DISCOVERY_MODE PRE_TEST)
endif()

# The editor: its model held to the engine, and scripted sessions (clicks, drags, typing, carried sources) that each
# must end with no host gesture left open. Run one with shots to look at it:
#   build/dev/ui/xd-ui-snapshot --script tests/ui/scripts/stage.txt presets/init.json
if(TARGET xd_ui)
    add_executable(xd-ui-tests ui/UiTests.cpp "${PROJECT_SOURCE_DIR}/ui/tools/fake_model.cpp")
    hba_build_for_host_only(xd-ui-tests)
    target_include_directories(xd-ui-tests PRIVATE "${PROJECT_SOURCE_DIR}/ui/src" "${PROJECT_SOURCE_DIR}/ui/tools")
    target_link_libraries(xd-ui-tests PRIVATE xd_ui xd_engine Catch2::Catch2WithMain xd_warnings)
    catch_discover_tests(xd-ui-tests DISCOVERY_MODE PRE_TEST)

    file(GLOB XD_UI_SCRIPTS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/ui/scripts/*.txt")
    foreach(script IN LISTS XD_UI_SCRIPTS)
        get_filename_component(name "${script}" NAME_WE)
        add_test(NAME "ui.script.${name}"
            COMMAND xd-ui-snapshot --script "${script}" --no-shots "${PROJECT_SOURCE_DIR}/presets/init.json")
    endforeach()
endif()

if(XD_BUILD_PLUGIN AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_test(NAME crossdrive-editor-renders
        COMMAND /usr/bin/python3 "${PROJECT_SOURCE_DIR}/../../factory/release/standalone-linux.py"
                "$<TARGET_FILE:Crossdrive_Standalone>")
endif()
