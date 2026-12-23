add_executable(rc-core-tests core/CoreTests.cpp core/ParameterReferenceTests.cpp)
hba_build_for_host_only(rc-core-tests)
target_link_libraries(rc-core-tests PRIVATE rc_core hba_core_testing Catch2::Catch2WithMain rc_warnings)
target_compile_definitions(rc-core-tests PRIVATE RC_PRESET_DIR="${PROJECT_SOURCE_DIR}/presets"
    RC_PARAMETER_REFERENCE="${PROJECT_SOURCE_DIR}/docs/parameters.json")
catch_discover_tests(rc-core-tests DISCOVERY_MODE PRE_TEST)

add_executable(rc-engine-tests
    engine/EngineTests.cpp
    engine/TruthTests.cpp
    "${PROJECT_SOURCE_DIR}/../../modules/dsp/tests/BallisticTests.cpp")
hba_build_for_host_only(rc-engine-tests)
target_link_libraries(rc-engine-tests PRIVATE rc_engine_internal Catch2::Catch2WithMain rc_warnings)
if(HBA_RTSAN)
    hba_realtime_suite(rc-engine-tests)
else()
    catch_discover_tests(rc-engine-tests DISCOVERY_MODE PRE_TEST)
endif()

if(RC_BUILD_PLUGIN)
    add_executable(rc-plugin-tests plugin/PluginTests.cpp plugin/AudioFileTests.cpp plugin/MutateTests.cpp
        "${PROJECT_SOURCE_DIR}/../../modules/plugin-host/tests/AudioFileLoaderTests.cpp"
        "${PROJECT_SOURCE_DIR}/../../modules/plugin-host/tests/JuceMenuTests.cpp"
        "${PROJECT_SOURCE_DIR}/../../modules/plugin-host/tests/KitMenuTests.cpp"
        "${PROJECT_SOURCE_DIR}/../../modules/plugin-host/tests/StudioDialogTests.cpp")
    hba_build_for_host_only(rc-plugin-tests)
    if(APPLE)
        target_sources(rc-plugin-tests PRIVATE plugin/MacAboutTests.mm)
    elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        target_sources(rc-plugin-tests PRIVATE
            "${PROJECT_SOURCE_DIR}/../../modules/plugin-host/tests/EditorWindowTests.cpp")
    endif()
    target_link_libraries(rc-plugin-tests PRIVATE Hitglide hba_plugin_host_testing Catch2::Catch2WithMain rc_warnings)
    target_compile_definitions(rc-plugin-tests PRIVATE RC_PRESET_DIR="${PROJECT_SOURCE_DIR}/presets")
    catch_discover_tests(rc-plugin-tests DISCOVERY_MODE PRE_TEST)
endif()

if(TARGET rc_ui)
    add_executable(rc-ui-tests ui/UiTests.cpp "${PROJECT_SOURCE_DIR}/ui/tools/fake_model.cpp")
    hba_build_for_host_only(rc-ui-tests)
    target_include_directories(rc-ui-tests PRIVATE "${PROJECT_SOURCE_DIR}/ui/src" "${PROJECT_SOURCE_DIR}/ui/tools")
    target_link_libraries(rc-ui-tests PRIVATE rc_ui rc_engine Catch2::Catch2WithMain rc_warnings)
    catch_discover_tests(rc-ui-tests DISCOVERY_MODE PRE_TEST)

    file(GLOB RC_UI_SCRIPTS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/ui/scripts/*.txt")
    foreach(script IN LISTS RC_UI_SCRIPTS)
        get_filename_component(name "${script}" NAME_WE)
        set(user "")
        if(name STREQUAL "library")
            set(user --user-presets "${CMAKE_CURRENT_BINARY_DIR}/harness-user-presets")
        endif()
        add_test(NAME "ui.script.${name}"
            COMMAND rc-ui-snapshot --script "${script}" --no-shots ${user} "${PROJECT_SOURCE_DIR}/presets/init.json")
    endforeach()
endif()

if(RC_BUILD_PLUGIN AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_test(NAME hitglide-editor-renders
        COMMAND /usr/bin/python3 "${PROJECT_SOURCE_DIR}/../../factory/release/standalone-linux.py"
                "$<TARGET_FILE:Hitglide_Standalone>")
endif()
