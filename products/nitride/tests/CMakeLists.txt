add_executable(hl_core_tests core/CoreTests.cpp core/ParameterReferenceTests.cpp)
hba_build_for_host_only(hl_core_tests)
target_link_libraries(hl_core_tests PRIVATE hl_core hba_core_testing Catch2::Catch2WithMain hl_warnings)
target_compile_definitions(hl_core_tests PRIVATE HL_PARAMETER_REFERENCE="${PROJECT_SOURCE_DIR}/docs/parameters.json")
catch_discover_tests(hl_core_tests DISCOVERY_MODE PRE_TEST)

add_executable(hl_engine_tests engine/TruthTests.cpp engine/VelocityTests.cpp)
hba_build_for_host_only(hl_engine_tests)
target_link_libraries(hl_engine_tests PRIVATE hl_engine hba_core_testing Catch2::Catch2WithMain hl_warnings)
if(HBA_RTSAN)
    hba_realtime_suite(hl_engine_tests "~[benchmark]")
else()
    catch_discover_tests(hl_engine_tests TEST_SPEC "~[benchmark]" DISCOVERY_MODE PRE_TEST)
    # A wall-clock budget needs the machine to itself.
    catch_discover_tests(hl_engine_tests TEST_SPEC "[benchmark]" DISCOVERY_MODE PRE_TEST PROPERTIES RUN_SERIAL TRUE)
endif()

if(HL_BUILD_PLUGIN)
    add_executable(hl_plugin_tests plugin/PluginTests.cpp plugin/MutateTests.cpp)
    hba_build_for_host_only(hl_plugin_tests)
    target_link_libraries(hl_plugin_tests PRIVATE Nitride hba_plugin_host_testing Catch2::Catch2WithMain hl_warnings)
    target_compile_definitions(hl_plugin_tests PRIVATE HL_PRESET_DIR="${PROJECT_SOURCE_DIR}/presets")
    catch_discover_tests(hl_plugin_tests DISCOVERY_MODE PRE_TEST)
endif()

if(TARGET hl_ui)
    add_executable(hl_ui_tests ui/StageTests.cpp)
    hba_build_for_host_only(hl_ui_tests)
    target_include_directories(hl_ui_tests PRIVATE "${PROJECT_SOURCE_DIR}/ui/tools")
    target_link_libraries(hl_ui_tests PRIVATE hl_ui Catch2::Catch2WithMain hl_warnings)
    catch_discover_tests(hl_ui_tests DISCOVERY_MODE PRE_TEST)

    file(GLOB HL_UI_SCRIPTS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/ui/scripts/*.txt")
    foreach(script IN LISTS HL_UI_SCRIPTS)
        get_filename_component(name "${script}" NAME_WE)
        add_test(NAME "ui.script.${name}"
            COMMAND hl-ui-snapshot --script "${script}" --no-shots "${PROJECT_SOURCE_DIR}/presets/00-init.json")
    endforeach()
endif()

if(HL_BUILD_PLUGIN AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_test(NAME nitride-editor-renders
        COMMAND /usr/bin/python3 "${PROJECT_SOURCE_DIR}/../../factory/release/standalone-linux.py"
                "$<TARGET_FILE:Nitride_Standalone>")
endif()
