add_executable(hx_core_tests core/CoreTests.cpp core/ParameterReferenceTests.cpp)
hba_build_for_host_only(hx_core_tests)
target_link_libraries(hx_core_tests PRIVATE hx_core hba_core_testing Catch2::Catch2WithMain hx_warnings)
target_compile_definitions(hx_core_tests PRIVATE HX_PARAMETER_REFERENCE="${PROJECT_SOURCE_DIR}/docs/parameters.json")
catch_discover_tests(hx_core_tests DISCOVERY_MODE PRE_TEST)

add_executable(hx_engine_tests engine/TruthTests.cpp engine/VelocityTests.cpp engine/SequenceTests.cpp engine/ArpeggiatorTests.cpp)
target_compile_definitions(hx_engine_tests PRIVATE HX_PRESET_DIR="${PROJECT_SOURCE_DIR}/presets")
hba_build_for_host_only(hx_engine_tests)
target_link_libraries(hx_engine_tests PRIVATE hx_engine hba_core_testing Catch2::Catch2WithMain hx_warnings)
if(HBA_RTSAN)
    hba_realtime_suite(hx_engine_tests "~[benchmark]")
else()
    catch_discover_tests(hx_engine_tests TEST_SPEC "~[benchmark]" DISCOVERY_MODE PRE_TEST)
    # A wall-clock budget needs the machine to itself.
    catch_discover_tests(hx_engine_tests TEST_SPEC "[benchmark]" DISCOVERY_MODE PRE_TEST PROPERTIES RUN_SERIAL TRUE)
endif()

if(HX_BUILD_PLUGIN)
    add_executable(hx_plugin_tests plugin/PluginTests.cpp plugin/MutateTests.cpp plugin/AuditionTests.cpp
        "${PROJECT_SOURCE_DIR}/../../modules/plugin-host/tests/DirectoryTests.cpp")
    hba_build_for_host_only(hx_plugin_tests)
    target_link_libraries(hx_plugin_tests PRIVATE HBA3X12 hba_plugin_host_testing Catch2::Catch2WithMain hx_warnings)
    target_compile_definitions(hx_plugin_tests PRIVATE HX_PRESET_DIR="${PROJECT_SOURCE_DIR}/presets")
    catch_discover_tests(hx_plugin_tests DISCOVERY_MODE PRE_TEST)
endif()

if(TARGET hx_ui)
    file(GLOB HX_UI_SCRIPTS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/ui/scripts/*.txt")
    foreach(script IN LISTS HX_UI_SCRIPTS)
        get_filename_component(name "${script}" NAME_WE)
        add_test(NAME "ui.script.${name}"
            COMMAND hx-ui-snapshot --script "${script}" --no-shots "${PROJECT_SOURCE_DIR}/presets/00-init.json")
    endforeach()
endif()

if(HX_BUILD_PLUGIN AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_test(NAME hba-3x12-editor-renders
        COMMAND /usr/bin/python3 "${PROJECT_SOURCE_DIR}/../../factory/release/standalone-linux.py"
                "$<TARGET_FILE:HBA3X12_Standalone>")
endif()
