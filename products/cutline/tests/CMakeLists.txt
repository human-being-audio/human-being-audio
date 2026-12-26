add_executable(cl-core-tests core/CoreTests.cpp core/GrooveTests.cpp core/GrooveJsonTests.cpp core/PresetTests.cpp core/FactoryPresetTests.cpp core/VaryTests.cpp core/ParameterReferenceTests.cpp)
hba_build_for_host_only(cl-core-tests)
target_link_libraries(cl-core-tests PRIVATE cl_core hba_core_testing Catch2::Catch2WithMain cl_warnings)
# The website's manual lists the reference; the test generates it from the table and compares.
target_compile_definitions(cl-core-tests PRIVATE
    CL_PATTERNS_DIR="${PROJECT_SOURCE_DIR}/patterns"
    CL_PRESETS_DIR="${PROJECT_SOURCE_DIR}/presets"
    CL_PARAMETER_REFERENCE="${PROJECT_SOURCE_DIR}/docs/parameters.json")
catch_discover_tests(cl-core-tests DISCOVERY_MODE PRE_TEST)

add_executable(cl-engine-tests
    engine/EngineTests.cpp
    engine/PadTests.cpp
    engine/PlayTests.cpp
    engine/SlicerTests.cpp
    engine/SmfTests.cpp
    engine/ResolveTests.cpp
    engine/HitsTests.cpp
    engine/KitTests.cpp
    engine/ModulationTests.cpp
    engine/PatternLintTests.cpp
    engine/TransportTests.cpp)
hba_build_for_host_only(cl-engine-tests)
target_link_libraries(cl-engine-tests PRIVATE cl_engine_internal hba_core_testing Catch2::Catch2WithMain cl_warnings)
target_compile_definitions(cl-engine-tests PRIVATE
    CL_PATTERNS_DIR="${PROJECT_SOURCE_DIR}/patterns"
    CL_PRESETS_DIR="${PROJECT_SOURCE_DIR}/presets"
    CL_FILLS_DIR="${PROJECT_SOURCE_DIR}/fills")
if(HBA_RTSAN)
    hba_realtime_suite(cl-engine-tests)
else()
    catch_discover_tests(cl-engine-tests DISCOVERY_MODE PRE_TEST)
endif()

if(CL_BUILD_PLUGIN)
    add_executable(cl-plugin-tests plugin/PluginTests.cpp plugin/MutateTests.cpp)
    hba_build_for_host_only(cl-plugin-tests)
    if(APPLE)
        target_sources(cl-plugin-tests PRIVATE plugin/MacAboutTests.mm)
    endif()
    target_link_libraries(cl-plugin-tests PRIVATE Cutline hba_plugin_host_testing Catch2::Catch2WithMain cl_warnings)
    catch_discover_tests(cl-plugin-tests DISCOVERY_MODE PRE_TEST)

    add_executable(cl-ui-tests ui/GridEditTests.cpp ui/UiTruthTests.cpp
        "${PROJECT_SOURCE_DIR}/../../modules/visage-ui/tests/DragOutTests.cpp")
    hba_build_for_host_only(cl-ui-tests)
    target_include_directories(cl-ui-tests PRIVATE ${PROJECT_SOURCE_DIR}/ui/src)
    target_link_libraries(cl-ui-tests PRIVATE cl_ui_harness Catch2::Catch2WithMain cl_warnings)
    target_compile_definitions(cl-ui-tests PRIVATE CL_PRESETS_DIR="${PROJECT_SOURCE_DIR}/presets")
    catch_discover_tests(cl-ui-tests DISCOVERY_MODE PRE_TEST)

    # Every scripted session in tests/ui/scripts drives the real editor off-screen (with the real engine playing in
    # the harness's model) and fails on an `expect` that does not hold or a gesture left open. Run one with shots:
    #   build/dev/ui/cl-ui-snapshot --script tests/ui/scripts/grid.txt presets/jungle-break.json
    if(TARGET cl-ui-snapshot)
        file(GLOB CL_UI_SCRIPTS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/ui/scripts/*.txt")
        foreach(script IN LISTS CL_UI_SCRIPTS)
            get_filename_component(name "${script}" NAME_WE)
            add_test(NAME "ui.script.${name}" COMMAND cl-ui-snapshot --script "${script}" --no-shots
                                                       "${PROJECT_SOURCE_DIR}/presets/jungle-break.json"
                     WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
        endforeach()
        # A script path that does not open fails the run rather than running nothing.
        add_test(NAME ui.script.unreadable
                 COMMAND cl-ui-snapshot --script "${CMAKE_CURRENT_SOURCE_DIR}/ui/scripts/missing.txt" --no-shots)
        set_tests_properties(ui.script.unreadable PROPERTIES WILL_FAIL TRUE)
    endif()
endif()

if(CL_BUILD_PLUGIN AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_test(NAME cutline-editor-renders
        COMMAND /usr/bin/python3 "${PROJECT_SOURCE_DIR}/../../factory/release/standalone-linux.py"
                "$<TARGET_FILE:Cutline_Standalone>")
endif()
