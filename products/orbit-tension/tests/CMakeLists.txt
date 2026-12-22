add_test(NAME preset.canon COMMAND "${CMAKE_COMMAND}" "-DRENDER=$<TARGET_FILE:co-render>"
    "-DFACTORY_PRESET=${PROJECT_SOURCE_DIR}/presets/init.json"
    -P "${PROJECT_SOURCE_DIR}/../../modules/core/tests/preset_canon.cmake")

add_executable(co-core-tests core/CoreTests.cpp core/ParameterReferenceTests.cpp)
hba_build_for_host_only(co-core-tests)
target_link_libraries(co-core-tests PRIVATE co_core hba_core_testing Catch2::Catch2WithMain co_warnings)
target_compile_definitions(co-core-tests PRIVATE CO_PRESET_DIR="${PROJECT_SOURCE_DIR}/presets"
    CO_PARAMETER_REFERENCE="${PROJECT_SOURCE_DIR}/docs/parameters.json")
catch_discover_tests(co-core-tests DISCOVERY_MODE PRE_TEST)

add_executable(co-engine-tests
    engine/EngineTests.cpp
    engine/TruthTests.cpp
    "${PROJECT_SOURCE_DIR}/../../modules/dsp/tests/NonlinearModTests.cpp")
hba_build_for_host_only(co-engine-tests)
target_link_libraries(co-engine-tests PRIVATE co_engine_internal hba_core_testing Catch2::Catch2WithMain co_warnings)
target_compile_definitions(co-engine-tests PRIVATE CO_PRESET_DIR="${PROJECT_SOURCE_DIR}/presets")
target_include_directories(co-engine-tests PRIVATE "${PROJECT_SOURCE_DIR}/tools")
if(HBA_RTSAN)
    hba_realtime_suite(co-engine-tests)
else()
    catch_discover_tests(co-engine-tests DISCOVERY_MODE PRE_TEST)
endif()

if(CO_BUILD_PLUGIN)
    add_executable(co-plugin-tests plugin/PluginTests.cpp)
    hba_build_for_host_only(co-plugin-tests)
    if(APPLE)
        target_sources(co-plugin-tests PRIVATE plugin/MacAboutTests.mm)
    endif()
    target_link_libraries(co-plugin-tests PRIVATE OrbitTension hba_plugin_host_testing Catch2::Catch2WithMain co_warnings)
    target_compile_definitions(co-plugin-tests PRIVATE CO_PRESET_DIR="${PROJECT_SOURCE_DIR}/presets")
    catch_discover_tests(co-plugin-tests DISCOVERY_MODE PRE_TEST)
endif()

if(TARGET co_ui)
    add_executable(co-ui-tests ui/UiTests.cpp "${PROJECT_SOURCE_DIR}/ui/tools/fake_model.cpp")
    hba_build_for_host_only(co-ui-tests)
    target_include_directories(co-ui-tests PRIVATE "${PROJECT_SOURCE_DIR}/ui/src" "${PROJECT_SOURCE_DIR}/ui/tools")
    target_link_libraries(co-ui-tests PRIVATE co_ui co_engine Catch2::Catch2WithMain co_warnings)
    catch_discover_tests(co-ui-tests DISCOVERY_MODE PRE_TEST)

    file(GLOB CO_UI_SCRIPTS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/ui/scripts/*.txt")
    foreach(script IN LISTS CO_UI_SCRIPTS)
        get_filename_component(name "${script}" NAME_WE)
        add_test(NAME "ui.script.${name}"
            COMMAND co-ui-snapshot --script "${script}" --no-shots "${PROJECT_SOURCE_DIR}/presets/init.json")
    endforeach()
endif()

if(CO_BUILD_PLUGIN AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_test(NAME orbit-tension-editor-renders
        COMMAND /usr/bin/python3 "${PROJECT_SOURCE_DIR}/../../factory/release/standalone-linux.py"
                "$<TARGET_FILE:OrbitTension_Standalone>")
endif()
