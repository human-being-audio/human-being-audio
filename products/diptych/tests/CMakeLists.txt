add_test(NAME preset.canon COMMAND "${CMAKE_COMMAND}" "-DRENDER=$<TARGET_FILE:dp-render>"
    "-DFACTORY_PRESET=${PROJECT_SOURCE_DIR}/presets/init.json"
    -P "${PROJECT_SOURCE_DIR}/../../modules/core/tests/preset_canon.cmake")

add_executable(dp-core-tests core/CoreTests.cpp core/ParameterReferenceTests.cpp)
hba_build_for_host_only(dp-core-tests)
# Compare the six instrument names with Nitride's menu.
target_include_directories(dp-core-tests PRIVATE "${PROJECT_SOURCE_DIR}/../nitride/core/include")
target_link_libraries(dp-core-tests PRIVATE hba_core_testing dp_core Catch2::Catch2WithMain dp_warnings)
# The website's manual lists the reference; the test generates it from the table and compares.
target_compile_definitions(dp-core-tests PRIVATE DP_PRESET_DIR="${PROJECT_SOURCE_DIR}/presets"
    DP_PARAMETER_REFERENCE="${PROJECT_SOURCE_DIR}/docs/parameters.json")
catch_discover_tests(dp-core-tests DISCOVERY_MODE PRE_TEST)

# The shared filters' tests also run here: the modules job builds them only on Linux, so this is where they meet
# macOS, Windows and RealtimeSanitizer.
add_executable(dp-engine-tests
    engine/EngineTests.cpp
    engine/InstrumentTests.cpp
    engine/TruthTests.cpp
    "${PROJECT_SOURCE_DIR}/../../modules/dsp/tests/FilterTests.cpp")
hba_build_for_host_only(dp-engine-tests)
target_link_libraries(dp-engine-tests PRIVATE dp_engine_internal Catch2::Catch2WithMain dp_warnings)
if(HBA_RTSAN)
    hba_realtime_suite(dp-engine-tests "~[timing]")
else()
    catch_discover_tests(dp-engine-tests TEST_SPEC "~[timing]" DISCOVERY_MODE PRE_TEST)
    # A wall-clock budget needs the machine to itself.
    catch_discover_tests(dp-engine-tests TEST_SPEC "[timing]" DISCOVERY_MODE PRE_TEST PROPERTIES RUN_SERIAL TRUE)
endif()

if(DP_BUILD_PLUGIN)
    add_executable(dp-plugin-tests plugin/PluginTests.cpp plugin/MutateTests.cpp
                   "${PROJECT_SOURCE_DIR}/ui/tools/fake_model.cpp"
                   "${PROJECT_SOURCE_DIR}/../../modules/plugin-host/tests/TuningHostTests.cpp")
    target_include_directories(dp-plugin-tests PRIVATE "${PROJECT_SOURCE_DIR}/ui/tools")
    hba_build_for_host_only(dp-plugin-tests)
    if(APPLE)
        target_sources(dp-plugin-tests PRIVATE plugin/MacAboutTests.mm) # no file drop: Diptych imports no audio
    endif()
    target_link_libraries(dp-plugin-tests PRIVATE Diptych hba_plugin_host_testing Catch2::Catch2WithMain dp_warnings)
    target_compile_definitions(dp-plugin-tests PRIVATE DP_PRESET_DIR="${PROJECT_SOURCE_DIR}/presets")
    catch_discover_tests(dp-plugin-tests DISCOVERY_MODE PRE_TEST)
endif()

# The editor: its model held to the engine, and scripted sessions (clicks, drags, typing, carried sources) that each
# must end with no host gesture left open. Run one with shots to look at it:
#   build/dev/ui/dp-ui-snapshot --script tests/ui/scripts/stage.txt presets/init.json
if(TARGET dp_ui)
    # The kit's text measure and hover text need Visage, which the modules job does not build: their tests run here.
    add_executable(dp-ui-tests ui/UiTests.cpp ui/MacroGestureTests.cpp "${PROJECT_SOURCE_DIR}/ui/tools/fake_model.cpp"
        "${PROJECT_SOURCE_DIR}/../../modules/visage-ui/tests/DeckAwayTests.cpp"
        "${PROJECT_SOURCE_DIR}/../../modules/visage-ui/tests/DisplayScaleTests.cpp"
        "${PROJECT_SOURCE_DIR}/../../modules/visage-ui/tests/FallbackGlyphTests.cpp"
        "${PROJECT_SOURCE_DIR}/../../modules/visage-ui/tests/FingerTests.cpp"
        "${PROJECT_SOURCE_DIR}/../../modules/visage-ui/tests/MatrixTests.cpp"
        "${PROJECT_SOURCE_DIR}/../../modules/visage-ui/tests/MenuTests.cpp"
        "${PROJECT_SOURCE_DIR}/../../modules/visage-ui/tests/NarrowTests.cpp"
        "${PROJECT_SOURCE_DIR}/../../modules/visage-ui/tests/OpenGestureTests.cpp"
        "${PROJECT_SOURCE_DIR}/../../modules/visage-ui/tests/TipTests.cpp"
        "${PROJECT_SOURCE_DIR}/../../modules/visage-ui/tests/TopBarTests.cpp"
        "${PROJECT_SOURCE_DIR}/../../modules/visage-ui/tests/WheelControlTests.cpp")
    hba_build_for_host_only(dp-ui-tests)
    target_include_directories(dp-ui-tests PRIVATE "${PROJECT_SOURCE_DIR}/ui/src" "${PROJECT_SOURCE_DIR}/ui/tools")
    target_link_libraries(dp-ui-tests PRIVATE dp_ui dp_engine hba_core_testing Catch2::Catch2WithMain dp_warnings)
    catch_discover_tests(dp-ui-tests DISCOVERY_MODE PRE_TEST)

    file(GLOB DP_UI_SCRIPTS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/ui/scripts/*.txt")
    foreach(script IN LISTS DP_UI_SCRIPTS)
        get_filename_component(name "${script}" NAME_WE)
        add_test(NAME "ui.script.${name}"
            COMMAND dp-ui-snapshot --script "${script}" --no-shots "${PROJECT_SOURCE_DIR}/presets/init.json")
    endforeach()
endif()

if(DP_BUILD_PLUGIN AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_test(NAME diptych-editor-renders
        COMMAND /usr/bin/python3 "${PROJECT_SOURCE_DIR}/../../factory/release/standalone-linux.py"
                "$<TARGET_FILE:Diptych_Standalone>")
endif()
