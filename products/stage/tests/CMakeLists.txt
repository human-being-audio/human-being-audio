add_test(NAME preset.canon COMMAND "${CMAKE_COMMAND}" "-DRENDER=$<TARGET_FILE:st-render>"
    "-DFACTORY_PRESET=${PROJECT_SOURCE_DIR}/presets/init.json"
    -P "${PROJECT_SOURCE_DIR}/../../modules/core/tests/preset_canon.cmake")

add_executable(st-core-tests core/CoreTests.cpp core/ParameterReferenceTests.cpp)
hba_build_for_host_only(st-core-tests)
target_link_libraries(st-core-tests PRIVATE hba_core_testing st_core Catch2::Catch2WithMain st_warnings)
# The website's manual lists the reference; the test generates it from the table and compares.
target_compile_definitions(st-core-tests PRIVATE ST_PRESET_DIR="${PROJECT_SOURCE_DIR}/presets"
    ST_PARAMETER_REFERENCE="${PROJECT_SOURCE_DIR}/docs/parameters.json")
catch_discover_tests(st-core-tests DISCOVERY_MODE PRE_TEST)

add_executable(st-engine-tests engine/EarTests.cpp engine/EngineTests.cpp engine/WireTests.cpp)
hba_build_for_host_only(st-engine-tests)
target_link_libraries(st-engine-tests PRIVATE st_engine Catch2::Catch2WithMain st_warnings)
if(HBA_RTSAN)
    hba_realtime_suite(st-engine-tests)
else()
    catch_discover_tests(st-engine-tests DISCOVERY_MODE PRE_TEST)
endif()

if(ST_BUILD_PLUGIN)
    add_executable(st-plugin-tests plugin/PluginTests.cpp plugin/ScreenLinkTests.cpp)
    hba_build_for_host_only(st-plugin-tests)
    if(APPLE)
        target_sources(st-plugin-tests PRIVATE plugin/MacAboutTests.mm) # no file drop: Stage imports no audio
    endif()
    target_link_libraries(st-plugin-tests PRIVATE Stage hba_plugin_host_testing Catch2::Catch2WithMain st_warnings)
    target_compile_definitions(st-plugin-tests PRIVATE ST_PRESET_DIR="${PROJECT_SOURCE_DIR}/presets")
    catch_discover_tests(st-plugin-tests DISCOVERY_MODE PRE_TEST)

    # Stage Sound, the companion for the main track. A program links one plug-in: each defines JUCE's JucePlugin_ names.
    add_executable(st-sound-tests plugin/SoundTests.cpp)
    hba_build_for_host_only(st-sound-tests)
    target_link_libraries(st-sound-tests PRIVATE StageSound hba_plugin_host_testing Catch2::Catch2WithMain st_warnings)
    catch_discover_tests(st-sound-tests DISCOVERY_MODE PRE_TEST)

    # A stand-in DAW for the Screen's end-to-end test (app/tests/e2e.mjs) and for trying the Screen without a DAW.
    add_executable(stage-host tools/stage_host.cpp "${PROJECT_SOURCE_DIR}/sound/src/SoundProcessor.cpp")
    hba_build_for_host_only(stage-host)
    target_include_directories(stage-host PRIVATE "${PROJECT_SOURCE_DIR}/sound/src")
    target_link_libraries(stage-host PRIVATE Stage hba_plugin_host st_warnings)
    add_test(NAME stage-host COMMAND stage-host 1 120 256)
    set_tests_properties(stage-host PROPERTIES PASS_REGULAR_EXPRESSION "DONE dropped=0")
endif()

# The editor: its model held to the engine, and scripted sessions (clicks, drags, typing, carried sources) that each
# must end with no host gesture left open. Run one with shots to look at it:
#   build/dev/ui/st-ui-snapshot --script tests/ui/scripts/stage.txt presets/init.json
if(TARGET st_ui)
    add_executable(st-ui-tests ui/UiTests.cpp "${PROJECT_SOURCE_DIR}/ui/tools/fake_model.cpp")
    hba_build_for_host_only(st-ui-tests)
    target_include_directories(st-ui-tests PRIVATE "${PROJECT_SOURCE_DIR}/ui/src" "${PROJECT_SOURCE_DIR}/ui/tools")
    target_link_libraries(st-ui-tests PRIVATE st_ui st_engine Catch2::Catch2WithMain st_warnings)
    target_compile_definitions(st-ui-tests PRIVATE ST_PRESET_DIR="${PROJECT_SOURCE_DIR}/presets")
    catch_discover_tests(st-ui-tests DISCOVERY_MODE PRE_TEST)

    file(GLOB ST_UI_SCRIPTS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/ui/scripts/*.txt")
    foreach(script IN LISTS ST_UI_SCRIPTS)
        get_filename_component(name "${script}" NAME_WE)
        add_test(NAME "ui.script.${name}"
            COMMAND st-ui-snapshot --script "${script}" --no-shots "${PROJECT_SOURCE_DIR}/presets/init.json")
    endforeach()
endif()

if(ST_BUILD_PLUGIN AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_test(NAME stage-editor-renders
        COMMAND /usr/bin/python3 "${PROJECT_SOURCE_DIR}/../../factory/release/standalone-linux.py"
                "$<TARGET_FILE:Stage_Standalone>")
endif()
