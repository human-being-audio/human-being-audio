add_executable(sn_core_tests core/CoreTests.cpp core/ParameterReferenceTests.cpp)
hba_build_for_host_only(sn_core_tests)
target_link_libraries(sn_core_tests PRIVATE sn_core hba_core_testing Catch2::Catch2WithMain sn_warnings)
target_compile_definitions(sn_core_tests PRIVATE SN_PARAMETER_REFERENCE="${PROJECT_SOURCE_DIR}/docs/parameters.json")
catch_discover_tests(sn_core_tests DISCOVERY_MODE PRE_TEST)

add_executable(sn_engine_tests engine/TruthTests.cpp engine/SequenceTests.cpp engine/ArpeggiatorTests.cpp)
target_compile_definitions(sn_engine_tests PRIVATE SN_PRESET_DIR="${PROJECT_SOURCE_DIR}/presets")
hba_build_for_host_only(sn_engine_tests)
target_link_libraries(sn_engine_tests PRIVATE sn_engine hba_core_testing Catch2::Catch2WithMain sn_warnings)
if(HBA_RTSAN)
    hba_realtime_suite(sn_engine_tests "~[benchmark]")
else()
    catch_discover_tests(sn_engine_tests TEST_SPEC "~[benchmark]" DISCOVERY_MODE PRE_TEST)
    # A wall-clock budget needs the machine to itself.
    catch_discover_tests(sn_engine_tests TEST_SPEC "[benchmark]" DISCOVERY_MODE PRE_TEST PROPERTIES RUN_SERIAL TRUE)
endif()

if(SN_BUILD_PLUGIN)
    add_executable(sn_plugin_tests plugin/PluginTests.cpp plugin/MutateTests.cpp plugin/AuditionTests.cpp
        "${PROJECT_SOURCE_DIR}/../../modules/plugin-host/tests/DirectoryTests.cpp")
    hba_build_for_host_only(sn_plugin_tests)
    target_link_libraries(sn_plugin_tests PRIVATE Strand hba_plugin_host_testing Catch2::Catch2WithMain sn_warnings)
    target_compile_definitions(sn_plugin_tests PRIVATE SN_PRESET_DIR="${PROJECT_SOURCE_DIR}/presets")
    catch_discover_tests(sn_plugin_tests DISCOVERY_MODE PRE_TEST)
endif()

if(TARGET sn_ui)
    file(GLOB SN_UI_SCRIPTS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/ui/scripts/*.txt")
    foreach(script IN LISTS SN_UI_SCRIPTS)
        get_filename_component(name "${script}" NAME_WE)
        add_test(NAME "ui.script.${name}"
            COMMAND sn-ui-snapshot --script "${script}" --no-shots "${PROJECT_SOURCE_DIR}/presets/00-init.json")
    endforeach()
endif()

if(SN_BUILD_PLUGIN AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_test(NAME strand-editor-renders
        COMMAND /usr/bin/python3 "${PROJECT_SOURCE_DIR}/../../factory/release/standalone-linux.py"
                "$<TARGET_FILE:Strand_Standalone>")
endif()
