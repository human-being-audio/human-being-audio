add_executable(rm-core-tests core/CoreTests.cpp core/ParameterReferenceTests.cpp)
hba_build_for_host_only(rm-core-tests)
target_link_libraries(rm-core-tests PRIVATE rm_core hba_core_testing Catch2::Catch2WithMain rm_warnings)
target_compile_definitions(rm-core-tests PRIVATE RM_PRESET_DIR="${PROJECT_SOURCE_DIR}/presets"
    RM_PARAMETER_REFERENCE="${PROJECT_SOURCE_DIR}/docs/parameters.json")
catch_discover_tests(rm-core-tests DISCOVERY_MODE PRE_TEST)

add_executable(rm-engine-tests
    engine/EngineTests.cpp
    engine/TruthTests.cpp
    engine/SpaceTests.cpp
    engine/DubLoopTests.cpp)
hba_build_for_host_only(rm-engine-tests)
target_link_libraries(rm-engine-tests PRIVATE rm_engine_internal hba_core_testing Catch2::Catch2WithMain rm_warnings)
target_compile_definitions(rm-engine-tests PRIVATE RM_PRESET_DIR="${PROJECT_SOURCE_DIR}/presets")
if(HBA_RTSAN)
    hba_realtime_suite(rm-engine-tests "~[timing]")
else()
    catch_discover_tests(rm-engine-tests DISCOVERY_MODE PRE_TEST)
endif()

if(RM_BUILD_PLUGIN)
    add_executable(rm-plugin-tests plugin/PluginTests.cpp plugin/MutateTests.cpp)
    hba_build_for_host_only(rm-plugin-tests)
    if(APPLE)
        target_sources(rm-plugin-tests PRIVATE plugin/MacAboutTests.mm)
    endif()
    target_link_libraries(rm-plugin-tests PRIVATE Remanence hba_plugin_host_testing Catch2::Catch2WithMain rm_warnings)
    target_compile_definitions(rm-plugin-tests PRIVATE RM_PRESET_DIR="${PROJECT_SOURCE_DIR}/presets")
    catch_discover_tests(rm-plugin-tests DISCOVERY_MODE PRE_TEST)
endif()

if(TARGET rm_ui)
    add_executable(rm-ui-tests ui/UiTests.cpp "${PROJECT_SOURCE_DIR}/ui/tools/fake_model.cpp")
    hba_build_for_host_only(rm-ui-tests)
    target_include_directories(rm-ui-tests PRIVATE "${PROJECT_SOURCE_DIR}/ui/src" "${PROJECT_SOURCE_DIR}/ui/tools")
    target_link_libraries(rm-ui-tests PRIVATE rm_ui rm_engine Catch2::Catch2WithMain rm_warnings)
    catch_discover_tests(rm-ui-tests DISCOVERY_MODE PRE_TEST)

    file(GLOB RM_UI_SCRIPTS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/ui/scripts/*.txt")
    foreach(script IN LISTS RM_UI_SCRIPTS)
        get_filename_component(name "${script}" NAME_WE)
        # The library's session acts on a player's preset folder made afresh in the build tree.
        set(user "")
        if(name STREQUAL "library")
            set(user --user-presets "${CMAKE_CURRENT_BINARY_DIR}/harness-user-presets")
        endif()
        add_test(NAME "ui.script.${name}"
            COMMAND rm-ui-snapshot --script "${script}" --no-shots ${user} "${PROJECT_SOURCE_DIR}/presets/init.json")
    endforeach()
endif()

if(RM_BUILD_PLUGIN AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_test(NAME remanence-editor-renders
        COMMAND /usr/bin/python3 "${PROJECT_SOURCE_DIR}/../../factory/release/standalone-linux.py"
                "$<TARGET_FILE:Remanence_Standalone>")
endif()
