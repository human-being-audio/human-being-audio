add_executable(so_core_tests core/CoreTests.cpp core/ImageTests.cpp core/ParameterReferenceTests.cpp)
hba_build_for_host_only(so_core_tests)
target_link_libraries(so_core_tests PRIVATE so_core hba_core_testing Catch2::Catch2WithMain so_warnings)
target_compile_definitions(so_core_tests PRIVATE SO_PARAMETER_REFERENCE="${PROJECT_SOURCE_DIR}/docs/parameters.json")
catch_discover_tests(so_core_tests DISCOVERY_MODE PRE_TEST)

add_executable(so_engine_tests engine/TruthTests.cpp)
target_compile_definitions(so_engine_tests PRIVATE SO_PRESET_DIR="${PROJECT_SOURCE_DIR}/presets")
hba_build_for_host_only(so_engine_tests)
target_link_libraries(so_engine_tests PRIVATE so_engine hba_core_testing Catch2::Catch2WithMain so_warnings)
if(HBA_RTSAN)
    hba_realtime_suite(so_engine_tests "~[benchmark]")
else()
    catch_discover_tests(so_engine_tests TEST_SPEC "~[benchmark]" DISCOVERY_MODE PRE_TEST)
    # A wall-clock budget needs the machine to itself.
    catch_discover_tests(so_engine_tests TEST_SPEC "[benchmark]" DISCOVERY_MODE PRE_TEST PROPERTIES RUN_SERIAL TRUE)
endif()

if(SO_BUILD_PLUGIN)
    add_executable(so_plugin_tests plugin/PluginTests.cpp plugin/ImageLoaderTests.cpp plugin/MutateTests.cpp plugin/AuditionTests.cpp)
    hba_build_for_host_only(so_plugin_tests)
    target_link_libraries(so_plugin_tests PRIVATE Isotidal hba_plugin_host_testing Catch2::Catch2WithMain so_warnings)
    target_compile_definitions(so_plugin_tests PRIVATE SO_PRESET_DIR="${PROJECT_SOURCE_DIR}/presets")
    catch_discover_tests(so_plugin_tests DISCOVERY_MODE PRE_TEST)
endif()

if(TARGET so_ui)
    file(GLOB SO_UI_SCRIPTS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/ui/scripts/*.txt")
    foreach(script IN LISTS SO_UI_SCRIPTS)
        get_filename_component(name "${script}" NAME_WE)
        add_test(NAME "ui.script.${name}"
            COMMAND so-ui-snapshot --script "${script}" --no-shots "${PROJECT_SOURCE_DIR}/presets/00-tidal-glass.json")
    endforeach()
endif()

if(SO_BUILD_PLUGIN AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_test(NAME isotidal-editor-renders
        COMMAND /usr/bin/python3 "${PROJECT_SOURCE_DIR}/../../factory/release/standalone-linux.py"
                "$<TARGET_FILE:Isotidal_Standalone>")
endif()
