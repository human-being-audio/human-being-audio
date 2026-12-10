add_executable(sb_core_tests core/CoreTests.cpp core/ParameterReferenceTests.cpp)
hba_build_for_host_only(sb_core_tests)
target_link_libraries(sb_core_tests PRIVATE hba_core_testing sb_core Catch2::Catch2WithMain sb_warnings)
# The website's manual lists the reference; the test generates it from the table and compares.
target_compile_definitions(sb_core_tests PRIVATE SB_PRESET_DIR="${PROJECT_SOURCE_DIR}/presets"
    SB_PARAMETER_REFERENCE="${PROJECT_SOURCE_DIR}/docs/parameters.json")
catch_discover_tests(sb_core_tests DISCOVERY_MODE PRE_TEST)

add_executable(sb_engine_tests engine/AnatomyTests.cpp engine/EngineTests.cpp engine/ModulationTests.cpp
                               engine/PrecisionTests.cpp engine/TruthTests.cpp)
target_compile_definitions(sb_engine_tests PRIVATE SB_PRESET_DIR="${PROJECT_SOURCE_DIR}/presets")
hba_build_for_host_only(sb_engine_tests)
target_link_libraries(sb_engine_tests PRIVATE sb_engine Catch2::Catch2WithMain sb_warnings)
if(HBA_RTSAN)
    hba_realtime_suite(sb_engine_tests "[engine]~[timing]") # a clock means nothing under its instrumentation
else()
    catch_discover_tests(sb_engine_tests TEST_SPEC "~[timing]" DISCOVERY_MODE PRE_TEST)
    # A wall-clock budget, so it runs alone: in parallel with other tests it measures the machine's load.
    catch_discover_tests(sb_engine_tests TEST_SPEC "[timing]" DISCOVERY_MODE PRE_TEST PROPERTIES RUN_SERIAL TRUE)
endif()

if(SB_BUILD_PLUGIN)
    add_executable(sb_plugin_tests plugin/PluginTests.cpp plugin/MutateTests.cpp)
    hba_build_for_host_only(sb_plugin_tests)
    target_link_libraries(sb_plugin_tests PRIVATE StrikeBody hba_plugin_host_testing Catch2::Catch2WithMain sb_warnings)
    target_compile_definitions(sb_plugin_tests PRIVATE
        SB_RECALL_FIXTURE="${PROJECT_SOURCE_DIR}/../../factory/release/fixtures/strike-body.vststate")
    catch_discover_tests(sb_plugin_tests DISCOVERY_MODE PRE_TEST)
endif()

# The editor's played values against the engine (ui/src/played.h), through the harness's model.
if(TARGET sb_ui)
    add_executable(sb_ui_tests ui/PlayedTests.cpp "${PROJECT_SOURCE_DIR}/ui/tools/fake_model.cpp")
    hba_build_for_host_only(sb_ui_tests)
    target_include_directories(sb_ui_tests PRIVATE "${PROJECT_SOURCE_DIR}/ui/src")
    target_compile_definitions(sb_ui_tests PRIVATE SB_PRESET_DIR="${PROJECT_SOURCE_DIR}/presets")
    target_link_libraries(sb_ui_tests PRIVATE sb_ui sb_engine Catch2::Catch2WithMain sb_warnings)
    catch_discover_tests(sb_ui_tests DISCOVERY_MODE PRE_TEST)
endif()

# Scripted editor sessions (clicks, drags, typing, Alt-drags, carried sources, strikes): each must end
# with no host gesture left open. Run one with shots to look at it:
#   build/dev/ui/sb-ui-snapshot --script tests/ui/scripts/stage.txt "presets/01 Neuro Crack 185Hz.json"
if(TARGET sb-ui-snapshot)
    file(GLOB SB_UI_SCRIPTS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/ui/scripts/*.txt")
    foreach(script IN LISTS SB_UI_SCRIPTS)
        get_filename_component(name "${script}" NAME_WE)
        add_test(NAME "ui.script.${name}" COMMAND sb-ui-snapshot --script "${script}" --no-shots
                                                  "${PROJECT_SOURCE_DIR}/presets/01 Neuro Crack 185Hz.json")
    endforeach()
endif()

if(SB_BUILD_PLUGIN AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_test(NAME strike-body-editor-renders
        COMMAND /usr/bin/python3 "${PROJECT_SOURCE_DIR}/../../factory/release/standalone-linux.py"
                "$<TARGET_FILE:StrikeBody_Standalone>")
endif()
