add_executable(vn_core_tests core/CoreTests.cpp core/ParameterReferenceTests.cpp)
hba_build_for_host_only(vn_core_tests)
target_link_libraries(vn_core_tests PRIVATE vn_core hba_core_testing Catch2::Catch2WithMain vn_warnings)
target_compile_definitions(vn_core_tests PRIVATE VN_PARAMETER_REFERENCE="${PROJECT_SOURCE_DIR}/docs/parameters.json")
catch_discover_tests(vn_core_tests DISCOVERY_MODE PRE_TEST)

add_executable(vn_engine_tests engine/TruthTests.cpp engine/TimeTests.cpp engine/SampleEngineTests.cpp)
hba_build_for_host_only(vn_engine_tests)
target_link_libraries(vn_engine_tests PRIVATE vn_engine hba_allocation_probe Catch2::Catch2WithMain vn_warnings)
if(HBA_RTSAN)
    hba_realtime_suite(vn_engine_tests "~[benchmark]")
else()
    catch_discover_tests(vn_engine_tests TEST_SPEC "~[benchmark]" DISCOVERY_MODE PRE_TEST)
    add_executable(vn-measure EXCLUDE_FROM_ALL engine/Measure.cpp)
    hba_build_for_host_only(vn-measure)
    target_link_libraries(vn-measure PRIVATE vn_engine hba_allocation_probe vn_warnings)
    # A wall-clock budget needs the machine to itself.
    catch_discover_tests(vn_engine_tests TEST_SPEC "[benchmark]" DISCOVERY_MODE PRE_TEST PROPERTIES RUN_SERIAL TRUE)
endif()

if(VN_BUILD_PLUGIN)
    add_executable(vn_plugin_tests plugin/PluginTests.cpp plugin/MutateTests.cpp)
    hba_build_for_host_only(vn_plugin_tests)
    target_link_libraries(vn_plugin_tests PRIVATE Kymogram hba_plugin_host_testing Catch2::Catch2WithMain vn_warnings)
    target_compile_definitions(vn_plugin_tests PRIVATE VN_PRESET_DIR="${PROJECT_SOURCE_DIR}/presets")
    catch_discover_tests(vn_plugin_tests DISCOVERY_MODE PRE_TEST)
endif()

if(TARGET vn_ui)
    add_executable(vn_ui_tests ui/EnginePictureTests.cpp)
    hba_build_for_host_only(vn_ui_tests)
    target_include_directories(vn_ui_tests PRIVATE ../ui/src ../ui/tools)
    target_link_libraries(vn_ui_tests PRIVATE vn_ui Catch2::Catch2WithMain vn_warnings)
    catch_discover_tests(vn_ui_tests DISCOVERY_MODE PRE_TEST)

    file(GLOB VN_UI_SCRIPTS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/ui/scripts/*.txt")
    foreach(script IN LISTS VN_UI_SCRIPTS)
        get_filename_component(name "${script}" NAME_WE)
        add_test(NAME "ui.script.${name}"
            COMMAND vn-ui-snapshot --script "${script}" --no-shots "${PROJECT_SOURCE_DIR}/presets/00-init.json")
    endforeach()
endif()

if(VN_BUILD_PLUGIN AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_test(NAME kymogram-editor-renders
        COMMAND /usr/bin/python3 "${PROJECT_SOURCE_DIR}/../../factory/release/standalone-linux.py"
                "$<TARGET_FILE:Kymogram_Standalone>")
endif()
