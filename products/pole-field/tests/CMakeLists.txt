add_executable(pf-core-tests core/CoreTests.cpp core/LegacyTests.cpp core/ParameterReferenceTests.cpp)
hba_build_for_host_only(pf-core-tests)
target_link_libraries(pf-core-tests PRIVATE hba_core_testing pf_core Catch2::Catch2WithMain pf_warnings)
# The website's manual lists the reference; the test generates it from the table and compares.
target_compile_definitions(pf-core-tests PRIVATE PF_PRESET_DIR="${PROJECT_SOURCE_DIR}/presets"
                                                 PF_LEGACY_FIXTURE_DIR="${PROJECT_SOURCE_DIR}/tests/fixtures/1.1.3"
                                                 PF_PARAMETER_REFERENCE="${PROJECT_SOURCE_DIR}/docs/parameters.json")
catch_discover_tests(pf-core-tests DISCOVERY_MODE PRE_TEST)

# The shared DSP tests also run here: the modules job builds them only on Linux, so this is where they meet macOS,
# Windows and RealtimeSanitizer (their [engine] cases join the realtime suite).
add_executable(pf-engine-tests
    engine/ControlTests.cpp
    engine/EngineTests.cpp
    engine/TruthTests.cpp
    "${PROJECT_SOURCE_DIR}/../../modules/dsp/tests/GainTests.cpp"
    "${PROJECT_SOURCE_DIR}/../../modules/dsp/tests/AdaaTests.cpp"
    "${PROJECT_SOURCE_DIR}/../../modules/dsp/tests/CurveTests.cpp"
    "${PROJECT_SOURCE_DIR}/../../modules/dsp/tests/DspModulesTests.cpp")
hba_build_for_host_only(pf-engine-tests)
target_link_libraries(pf-engine-tests PRIVATE pf_engine_internal Catch2::Catch2WithMain pf_warnings)
target_compile_definitions(pf-engine-tests PRIVATE PF_PRESET_DIR="${PROJECT_SOURCE_DIR}/presets")
if(HBA_RTSAN)
    hba_realtime_suite(pf-engine-tests "[engine]~[timing]")
else()
    catch_discover_tests(pf-engine-tests DISCOVERY_MODE PRE_TEST)
endif()

if(PF_BUILD_PLUGIN)
    add_executable(pf-plugin-tests plugin/PluginTests.cpp)
    hba_build_for_host_only(pf-plugin-tests)
    if(APPLE)
        target_sources(pf-plugin-tests PRIVATE plugin/MacAboutTests.mm
            "${PROJECT_SOURCE_DIR}/../../modules/plugin-host/tests/MacFileDropTests.mm")
    endif()
    target_link_libraries(pf-plugin-tests PRIVATE PoleField hba_plugin_host_testing Catch2::Catch2WithMain pf_warnings)
    target_compile_definitions(pf-plugin-tests PRIVATE PF_LEGACY_FIXTURE_DIR="${PROJECT_SOURCE_DIR}/tests/fixtures/1.1.3")
    catch_discover_tests(pf-plugin-tests DISCOVERY_MODE PRE_TEST)
endif()

# The editor: its model held to the engine, and scripted sessions (clicks, drags, typing, carried sources) that each
# must end with no host gesture left open. Run one with shots to look at it:
#   build/dev/ui/pf-ui-snapshot --script tests/ui/scripts/stage.txt presets/neuro-chew.json
if(TARGET pf_ui)
    add_executable(pf-ui-tests ui/UiTests.cpp "${PROJECT_SOURCE_DIR}/ui/tools/fake_model.cpp")
    hba_build_for_host_only(pf-ui-tests)
    target_include_directories(pf-ui-tests PRIVATE "${PROJECT_SOURCE_DIR}/ui/src" "${PROJECT_SOURCE_DIR}/ui/tools")
    target_link_libraries(pf-ui-tests PRIVATE pf_ui pf_engine Catch2::Catch2WithMain pf_warnings)
    catch_discover_tests(pf-ui-tests DISCOVERY_MODE PRE_TEST)

    file(GLOB PF_UI_SCRIPTS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/ui/scripts/*.txt")
    foreach(script IN LISTS PF_UI_SCRIPTS)
        get_filename_component(name "${script}" NAME_WE)
        add_test(NAME "ui.script.${name}"
            COMMAND pf-ui-snapshot --script "${script}" --no-shots "${PROJECT_SOURCE_DIR}/presets/neuro-chew.json")
    endforeach()
endif()

if(PF_BUILD_PLUGIN AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_test(NAME pole-editor-renders
        COMMAND /usr/bin/python3 "${PROJECT_SOURCE_DIR}/../../factory/release/standalone-linux.py"
                "$<TARGET_FILE:PoleField_Standalone>")
endif()
