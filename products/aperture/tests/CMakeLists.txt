add_test(NAME preset.canon COMMAND "${CMAKE_COMMAND}" "-DRENDER=$<TARGET_FILE:ap-render>"
    "-DFACTORY_PRESET=${PROJECT_SOURCE_DIR}/presets/init.json"
    -P "${PROJECT_SOURCE_DIR}/../../modules/core/tests/preset_canon.cmake")

add_executable(ap-core-tests core/CoreTests.cpp core/ParameterReferenceTests.cpp)
hba_build_for_host_only(ap-core-tests)
target_link_libraries(ap-core-tests PRIVATE ap_core Catch2::Catch2WithMain ap_warnings)
target_compile_definitions(ap-core-tests PRIVATE AP_PRESET_DIR="${PROJECT_SOURCE_DIR}/presets"
    AP_PARAMETER_REFERENCE="${PROJECT_SOURCE_DIR}/docs/parameters.json")
catch_discover_tests(ap-core-tests DISCOVERY_MODE PRE_TEST)

add_executable(ap-engine-tests
    engine/EngineTests.cpp
    engine/TruthTests.cpp)
hba_build_for_host_only(ap-engine-tests)
target_include_directories(ap-engine-tests PRIVATE "${PROJECT_SOURCE_DIR}/../../modules/studio-ui")
target_link_libraries(ap-engine-tests PRIVATE ap_engine_internal Catch2::Catch2WithMain ap_warnings)
if(HBA_RTSAN)
    hba_realtime_suite(ap-engine-tests "[engine]~[timing]")
else()
    catch_discover_tests(ap-engine-tests DISCOVERY_MODE PRE_TEST)
endif()

if(AP_BUILD_PLUGIN)
    # The studio's preset bank needs JUCE and a product's identity, not this product: it is tested here once.
    add_executable(ap-plugin-tests plugin/PluginTests.cpp
        "${PROJECT_SOURCE_DIR}/../../modules/plugin-host/tests/PresetBankTests.cpp")
    hba_build_for_host_only(ap-plugin-tests)
    if(APPLE)
        target_sources(ap-plugin-tests PRIVATE plugin/MacAboutTests.mm)
    endif()
    target_link_libraries(ap-plugin-tests PRIVATE Aperture Catch2::Catch2WithMain ap_warnings)
    target_compile_definitions(ap-plugin-tests PRIVATE AP_PRESET_DIR="${PROJECT_SOURCE_DIR}/presets")
    catch_discover_tests(ap-plugin-tests DISCOVERY_MODE PRE_TEST)
endif()

if(TARGET ap_ui)
    add_executable(ap-ui-tests ui/UiTests.cpp "${PROJECT_SOURCE_DIR}/ui/tools/fake_model.cpp")
    hba_build_for_host_only(ap-ui-tests)
    target_include_directories(ap-ui-tests PRIVATE "${PROJECT_SOURCE_DIR}/ui/src" "${PROJECT_SOURCE_DIR}/ui/tools")
    target_link_libraries(ap-ui-tests PRIVATE ap_ui ap_engine Catch2::Catch2WithMain ap_warnings)
    catch_discover_tests(ap-ui-tests DISCOVERY_MODE PRE_TEST)

    file(GLOB AP_UI_SCRIPTS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/ui/scripts/*.txt")
    foreach(script IN LISTS AP_UI_SCRIPTS)
        get_filename_component(name "${script}" NAME_WE)
        add_test(NAME "ui.script.${name}"
            COMMAND ap-ui-snapshot --script "${script}" --no-shots "${PROJECT_SOURCE_DIR}/presets/init.json")
    endforeach()
endif()

if(AP_BUILD_PLUGIN AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_test(NAME aperture-editor-renders
        COMMAND /usr/bin/python3 "${PROJECT_SOURCE_DIR}/../../factory/release/standalone-linux.py"
                "$<TARGET_FILE:Aperture_Standalone>")
endif()
