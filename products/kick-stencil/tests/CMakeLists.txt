add_executable(dt_core_tests core/CoreTests.cpp core/ParameterReferenceTests.cpp)
# The website's manual lists the reference; the test generates it from the table and compares.
target_compile_definitions(dt_core_tests PRIVATE DT_PRESET_DIR="${PROJECT_SOURCE_DIR}/presets"
    DT_PARAMETER_REFERENCE="${PROJECT_SOURCE_DIR}/docs/parameters.json")
hba_build_for_host_only(dt_core_tests)
target_link_libraries(dt_core_tests PRIVATE dt_core hba_core_testing Catch2::Catch2WithMain dt_warnings)
catch_discover_tests(dt_core_tests DISCOVERY_MODE PRE_TEST)

add_executable(dt_engine_tests engine/EngineTests.cpp engine/HitTests.cpp engine/ImpactTests.cpp
    engine/ModulationTests.cpp engine/SubLinkTests.cpp engine/TruthTests.cpp engine/PrecisionTests.cpp
    engine/helpers.h)
target_compile_definitions(dt_engine_tests PRIVATE DT_PRESET_DIR="${PROJECT_SOURCE_DIR}/presets")
hba_build_for_host_only(dt_engine_tests)
target_link_libraries(dt_engine_tests PRIVATE dt_engine_internal dt_engine dt_core hba_core_testing Catch2::Catch2WithMain dt_warnings)
if(HBA_RTSAN)
    hba_realtime_suite(dt_engine_tests "~[timing]") # a clock means nothing under its instrumentation
else()
    catch_discover_tests(dt_engine_tests TEST_SPEC "~[timing]" DISCOVERY_MODE PRE_TEST)
    # A wall-clock budget, so it runs alone: in parallel with other tests it measures the machine's load.
    catch_discover_tests(dt_engine_tests TEST_SPEC "[timing]" DISCOVERY_MODE PRE_TEST PROPERTIES RUN_SERIAL TRUE)
endif()

if(DT_BUILD_PLUGIN)
    add_executable(dt_plugin_tests plugin/PluginTests.cpp plugin/MutateTests.cpp plugin/OfflineExportTests.cpp
                                   plugin/SessionTests.cpp plugin/AudioFileTests.cpp
                                   "${PROJECT_SOURCE_DIR}/../../modules/plugin-host/tests/HostTransportTests.cpp")
    hba_build_for_host_only(dt_plugin_tests)
    if(APPLE)
        target_sources(dt_plugin_tests PRIVATE "${PROJECT_SOURCE_DIR}/../../modules/plugin-host/tests/MacFileDropTests.mm")
    elseif(WIN32)
        target_sources(dt_plugin_tests PRIVATE "${PROJECT_SOURCE_DIR}/../../modules/plugin-host/tests/WindowsEditorSizeTests.cpp")
    endif()
    target_link_libraries(dt_plugin_tests PRIVATE KickStencil hba_plugin_host_testing Catch2::Catch2WithMain dt_warnings)
    catch_discover_tests(dt_plugin_tests DISCOVERY_MODE PRE_TEST)
endif()

# The editor's played values against the engine (ui/src/played.h), through the harness's model.
if(TARGET dt_ui)
    add_executable(dt_ui_tests ui/PlayedTests.cpp "${PROJECT_SOURCE_DIR}/ui/tools/fake_model.cpp")
    hba_build_for_host_only(dt_ui_tests)
    target_include_directories(dt_ui_tests PRIVATE "${PROJECT_SOURCE_DIR}/ui/src")
    target_compile_definitions(dt_ui_tests PRIVATE DT_PRESET_DIR="${PROJECT_SOURCE_DIR}/presets")
    target_link_libraries(dt_ui_tests PRIVATE dt_ui dt_engine Catch2::Catch2WithMain dt_warnings)
    catch_discover_tests(dt_ui_tests DISCOVERY_MODE PRE_TEST)
endif()

# Scripted editor sessions (clicks, drags, typing, carried sources, strikes): each must end with no host
# gesture left open and every `expect` holding. Run one with shots to look at it:
#   build/dev/ui/dt-ui-snapshot --script tests/ui/scripts/core.txt presets/01-neuro-core-52.json
if(TARGET dt-ui-snapshot)
    file(GLOB DT_UI_SCRIPTS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/ui/scripts/*.txt")
    foreach(script IN LISTS DT_UI_SCRIPTS)
        get_filename_component(name "${script}" NAME_WE)
        add_test(NAME "ui.script.${name}" COMMAND dt-ui-snapshot --script "${script}" --no-shots
                                                  "${PROJECT_SOURCE_DIR}/presets/01-neuro-core-52.json")
    endforeach()
endif()

if(DT_BUILD_PLUGIN AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_executable(dt_x11_drag_tests "${PROJECT_SOURCE_DIR}/../../modules/visage-ui/tests/X11FileDragTests.cpp")
    target_compile_definitions(dt_x11_drag_tests PRIVATE VISAGE_LINUX=1)
    target_link_libraries(dt_x11_drag_tests PRIVATE hba_studio_kit Catch2::Catch2WithMain dt_warnings)
    add_test(NAME kick-stencil-x11-file-drag COMMAND xvfb-run -a "$<TARGET_FILE:dt_x11_drag_tests>")

    add_test(NAME kick-stencil-editor-renders
        COMMAND /usr/bin/python3 "${PROJECT_SOURCE_DIR}/../../factory/release/standalone-linux.py"
                "$<TARGET_FILE:KickStencil_Standalone>")
endif()
