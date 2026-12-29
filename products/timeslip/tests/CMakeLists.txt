add_test(NAME preset.canon COMMAND "${CMAKE_COMMAND}" "-DRENDER=$<TARGET_FILE:tl-render>"
    "-DFACTORY_PRESET=${PROJECT_SOURCE_DIR}/presets/init.json"
    -P "${PROJECT_SOURCE_DIR}/../../modules/core/tests/preset_canon.cmake")

add_executable(tl-core-tests core/CoreTests.cpp core/ParameterReferenceTests.cpp core/ShapeBankTests.cpp)
hba_build_for_host_only(tl-core-tests)
target_link_libraries(tl-core-tests PRIVATE hba_core_testing tl_core Catch2::Catch2WithMain tl_warnings)
target_compile_definitions(tl-core-tests PRIVATE TL_PRESET_DIR="${PROJECT_SOURCE_DIR}/presets"
    TL_PARAMETER_REFERENCE="${PROJECT_SOURCE_DIR}/docs/parameters.json")
catch_discover_tests(tl-core-tests DISCOVERY_MODE PRE_TEST)

add_executable(tl-engine-tests engine/EngineTests.cpp engine/TruthTests.cpp engine/FidelityTests.cpp engine/PitchTests.cpp engine/TapePitchTests.cpp engine/TraceTests.cpp)
target_link_libraries(tl-engine-tests PRIVATE tl_engine_internal hba_allocation_probe Catch2::Catch2WithMain tl_warnings)
if(HBA_RTSAN)
    hba_realtime_suite(tl-engine-tests "~[timing]")
else()
    catch_discover_tests(tl-engine-tests TEST_SPEC "~[timing]" DISCOVERY_MODE PRE_TEST)
    catch_discover_tests(tl-engine-tests TEST_SPEC "[timing]" DISCOVERY_MODE PRE_TEST PROPERTIES RUN_SERIAL TRUE)
endif()

if(TL_BUILD_PLUGIN)
    add_executable(tl-plugin-tests plugin/PluginTests.cpp)
    hba_build_for_host_only(tl-plugin-tests)
    target_link_libraries(tl-plugin-tests PRIVATE Timeslip hba_plugin_host_testing Catch2::Catch2WithMain tl_warnings)
    target_compile_definitions(tl-plugin-tests PRIVATE TL_PRESET_DIR="${PROJECT_SOURCE_DIR}/presets")
    catch_discover_tests(tl-plugin-tests DISCOVERY_MODE PRE_TEST)
endif()

if(TARGET tl_ui)
    add_executable(tl-ui-tests ui/UiTests.cpp)
    hba_build_for_host_only(tl-ui-tests)
    target_include_directories(tl-ui-tests PRIVATE "${PROJECT_SOURCE_DIR}/ui/src" "${PROJECT_SOURCE_DIR}/ui/tools")
    target_link_libraries(tl-ui-tests PRIVATE tl_snapshot_model tl_ui tl_engine Catch2::Catch2WithMain tl_warnings)
    catch_discover_tests(tl-ui-tests DISCOVERY_MODE PRE_TEST)

    file(GLOB TL_UI_SCRIPTS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/ui/scripts/*.txt")
    foreach(script IN LISTS TL_UI_SCRIPTS)
        get_filename_component(name "${script}" NAME_WE)
        add_test(NAME "ui.script.${name}"
            COMMAND tl-ui-snapshot --script "${script}" --no-shots "${PROJECT_SOURCE_DIR}/presets/init.json")
    endforeach()
endif()

if(TL_BUILD_PLUGIN AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_test(NAME timeslip-editor-renders
        COMMAND /usr/bin/python3 "${PROJECT_SOURCE_DIR}/../../factory/release/standalone-linux.py"
                "$<TARGET_FILE:Timeslip_Standalone>")
endif()
