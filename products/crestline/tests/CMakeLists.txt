add_executable(cr-core-tests core/CoreTests.cpp core/ParameterReferenceTests.cpp)
hba_build_for_host_only(cr-core-tests)
target_link_libraries(cr-core-tests PRIVATE cr_core Catch2::Catch2WithMain cr_warnings)
target_compile_definitions(cr-core-tests PRIVATE CR_PRESET_DIR="${PROJECT_SOURCE_DIR}/presets"
    CR_PARAMETER_REFERENCE="${PROJECT_SOURCE_DIR}/docs/parameters.json")
catch_discover_tests(cr-core-tests DISCOVERY_MODE PRE_TEST)

add_executable(cr-engine-tests
    engine/EngineTests.cpp
    engine/TruthTests.cpp
    "${PROJECT_SOURCE_DIR}/../../modules/dsp/tests/BarkMaskingTests.cpp")
hba_build_for_host_only(cr-engine-tests)
target_include_directories(cr-engine-tests PRIVATE "${PROJECT_SOURCE_DIR}/../../modules/studio-ui")
target_link_libraries(cr-engine-tests PRIVATE cr_engine_internal Catch2::Catch2WithMain cr_warnings)
if(HBA_RTSAN)
    hba_realtime_suite(cr-engine-tests "[engine]~[timing]")
else()
    catch_discover_tests(cr-engine-tests DISCOVERY_MODE PRE_TEST)
endif()

if(CR_BUILD_PLUGIN)
    add_executable(cr-plugin-tests plugin/PluginTests.cpp)
    hba_build_for_host_only(cr-plugin-tests)
    if(APPLE)
        target_sources(cr-plugin-tests PRIVATE plugin/MacAboutTests.mm)
    endif()
    target_link_libraries(cr-plugin-tests PRIVATE Crestline Catch2::Catch2WithMain cr_warnings)
    target_compile_definitions(cr-plugin-tests PRIVATE CR_PRESET_DIR="${PROJECT_SOURCE_DIR}/presets")
    catch_discover_tests(cr-plugin-tests DISCOVERY_MODE PRE_TEST)
endif()

if(TARGET cr_ui)
    add_executable(cr-ui-tests ui/UiTests.cpp "${PROJECT_SOURCE_DIR}/ui/tools/fake_model.cpp")
    hba_build_for_host_only(cr-ui-tests)
    target_include_directories(cr-ui-tests PRIVATE "${PROJECT_SOURCE_DIR}/ui/src" "${PROJECT_SOURCE_DIR}/ui/tools")
    target_link_libraries(cr-ui-tests PRIVATE cr_ui cr_engine Catch2::Catch2WithMain cr_warnings)
    catch_discover_tests(cr-ui-tests DISCOVERY_MODE PRE_TEST)

    file(GLOB CR_UI_SCRIPTS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/ui/scripts/*.txt")
    foreach(script IN LISTS CR_UI_SCRIPTS)
        get_filename_component(name "${script}" NAME_WE)
        add_test(NAME "ui.script.${name}"
            COMMAND cr-ui-snapshot --script "${script}" --no-shots "${PROJECT_SOURCE_DIR}/presets/init.json")
    endforeach()
endif()

if(CR_BUILD_PLUGIN AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_test(NAME crestline-editor-renders
        COMMAND /usr/bin/python3 "${PROJECT_SOURCE_DIR}/../../factory/release/standalone-linux.py"
                "$<TARGET_FILE:Crestline_Standalone>")
endif()
