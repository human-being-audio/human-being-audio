add_executable(vr_core_tests core/CoreTests.cpp core/ParameterReferenceTests.cpp)
hba_build_for_host_only(vr_core_tests)
target_link_libraries(vr_core_tests PRIVATE vr_core hba_core_testing Catch2::Catch2WithMain vr_warnings)
target_compile_definitions(vr_core_tests PRIVATE VR_PARAMETER_REFERENCE="${PROJECT_SOURCE_DIR}/docs/parameters.json")
catch_discover_tests(vr_core_tests DISCOVERY_MODE PRE_TEST)

add_executable(vr_engine_tests engine/TruthTests.cpp)
hba_build_for_host_only(vr_engine_tests)
target_include_directories(vr_engine_tests PRIVATE "${PROJECT_SOURCE_DIR}/engine/src")
target_link_libraries(vr_engine_tests PRIVATE vr_engine hba_core_testing Catch2::Catch2WithMain vr_warnings)
if(HBA_RTSAN)
    hba_realtime_suite(vr_engine_tests "~[benchmark]")
else()
    catch_discover_tests(vr_engine_tests TEST_SPEC "~[benchmark]" DISCOVERY_MODE PRE_TEST)
    catch_discover_tests(vr_engine_tests TEST_SPEC "[benchmark]" DISCOVERY_MODE PRE_TEST PROPERTIES RUN_SERIAL TRUE)
endif()

if(VR_BUILD_PLUGIN)
    add_executable(vr_plugin_tests plugin/PluginTests.cpp plugin/MutateTests.cpp)
    hba_build_for_host_only(vr_plugin_tests)
    target_link_libraries(vr_plugin_tests PRIVATE Varactor hba_plugin_host_testing Catch2::Catch2WithMain vr_warnings)
    target_compile_definitions(vr_plugin_tests PRIVATE VR_PRESET_DIR="${PROJECT_SOURCE_DIR}/presets")
    catch_discover_tests(vr_plugin_tests DISCOVERY_MODE PRE_TEST)
endif()

if(TARGET vr_ui)
    file(GLOB VR_UI_SCRIPTS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/ui/scripts/*.txt")
    foreach(script IN LISTS VR_UI_SCRIPTS)
        get_filename_component(name "${script}" NAME_WE)
        add_test(NAME "ui.script.${name}"
            COMMAND vr-ui-snapshot --script "${script}" --no-shots "${PROJECT_SOURCE_DIR}/presets/00-init.json")
    endforeach()
endif()

if(VR_BUILD_PLUGIN AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_test(NAME varactor-editor-renders
        COMMAND /usr/bin/python3 "${PROJECT_SOURCE_DIR}/../../factory/release/standalone-linux.py"
                "$<TARGET_FILE:Varactor_Standalone>")
endif()
