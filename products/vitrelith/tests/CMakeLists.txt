add_executable(vt_core_tests core/CoreTests.cpp core/ParameterReferenceTests.cpp)
hba_build_for_host_only(vt_core_tests)
target_link_libraries(vt_core_tests PRIVATE vt_core hba_core_testing Catch2::Catch2WithMain vt_warnings)
target_compile_definitions(vt_core_tests PRIVATE VT_PARAMETER_REFERENCE="${PROJECT_SOURCE_DIR}/docs/parameters.json")
catch_discover_tests(vt_core_tests DISCOVERY_MODE PRE_TEST)

add_executable(vt_engine_tests engine/TruthTests.cpp)
hba_build_for_host_only(vt_engine_tests)
hba_held_laws_tests(vt_engine_tests vt engine/HeldLawsPlayer.cpp)
target_link_libraries(vt_engine_tests PRIVATE vt_engine hba_core_testing Catch2::Catch2WithMain vt_warnings)
if(HBA_RTSAN)
    hba_realtime_suite(vt_engine_tests "~[benchmark]")
else()
    catch_discover_tests(vt_engine_tests TEST_SPEC "~[benchmark]" DISCOVERY_MODE PRE_TEST)
    # A wall-clock budget needs the machine to itself.
    catch_discover_tests(vt_engine_tests TEST_SPEC "[benchmark]" DISCOVERY_MODE PRE_TEST PROPERTIES RUN_SERIAL TRUE)
endif()

if(VT_BUILD_PLUGIN)
    add_executable(vt_plugin_tests plugin/PluginTests.cpp plugin/MutateTests.cpp)
    hba_build_for_host_only(vt_plugin_tests)
    target_link_libraries(vt_plugin_tests PRIVATE Vitrelith hba_plugin_host_testing Catch2::Catch2WithMain vt_warnings)
    target_compile_definitions(vt_plugin_tests PRIVATE VT_PRESET_DIR="${PROJECT_SOURCE_DIR}/presets")
    catch_discover_tests(vt_plugin_tests DISCOVERY_MODE PRE_TEST)
endif()

if(TARGET vt_ui)
    file(GLOB VT_UI_SCRIPTS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/ui/scripts/*.txt")
    foreach(script IN LISTS VT_UI_SCRIPTS)
        get_filename_component(name "${script}" NAME_WE)
        add_test(NAME "ui.script.${name}"
            COMMAND vt-ui-snapshot --script "${script}" --no-shots "${PROJECT_SOURCE_DIR}/presets/00-init.json")
    endforeach()
endif()

if(VT_BUILD_PLUGIN AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_test(NAME vitrelith-editor-renders
        COMMAND /usr/bin/python3 "${PROJECT_SOURCE_DIR}/../../factory/release/standalone-linux.py"
                "$<TARGET_FILE:Vitrelith_Standalone>")
endif()
