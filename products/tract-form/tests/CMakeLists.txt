add_executable(tf_core_tests
    core/CurveTests.cpp
    core/ParameterReferenceTests.cpp
    core/ParamsTests.cpp
    core/PresetTests.cpp)
hba_build_for_host_only(tf_core_tests)
target_link_libraries(tf_core_tests PRIVATE hba_core_testing tf_core Catch2::Catch2WithMain tf_warnings)
# The website's manual lists this file; the test generates it from the table and compares.
target_compile_definitions(tf_core_tests PRIVATE TF_PARAMETER_REFERENCE="${PROJECT_SOURCE_DIR}/docs/parameters.json")
catch_discover_tests(tf_core_tests DISCOVERY_MODE PRE_TEST)

add_subdirectory(engine)

if(TF_BUILD_PLUGIN)
    add_executable(tf_plugin_tests plugin/PluginTests.cpp plugin/MutateTests.cpp)
    hba_build_for_host_only(tf_plugin_tests)
    if(APPLE)
        target_sources(tf_plugin_tests PRIVATE plugin/MacAboutTests.mm)
    elseif(UNIX)
        target_sources(tf_plugin_tests PRIVATE plugin/LinuxWindowErrors.cpp)
        target_link_libraries(tf_plugin_tests PRIVATE ${CMAKE_DL_LIBS})
    endif()
    target_link_libraries(tf_plugin_tests PRIVATE TractForm hba_plugin_host_testing hba_core_testing Catch2::Catch2WithMain tf_warnings)
    catch_discover_tests(tf_plugin_tests DISCOVERY_MODE PRE_TEST)

    # The interface's model, which needs no window. It is internal to tf_ui; the harness's model stands in for the
    # plugin's. (The shared curve gestures are tested in the modules build: modules/visage-ui/tests/CurveEditTests.cpp.)
    add_executable(tf_ui_tests ui/ReachTests.cpp)
    hba_build_for_host_only(tf_ui_tests)
    target_include_directories(tf_ui_tests PRIVATE ${PROJECT_SOURCE_DIR}/ui/src)
    target_link_libraries(tf_ui_tests PRIVATE tf_ui_harness Catch2::Catch2WithMain tf_warnings)
    catch_discover_tests(tf_ui_tests DISCOVERY_MODE PRE_TEST)

    # Scripted editor sessions (clicks, drags, typing, Alt-drags, carried sources, sound): each must end
    # with no host gesture left open. Run one with shots to look at it:
    #   build/dev/ui/tf-ui-snapshot --script tests/ui/scripts/stage.txt presets/chrome-rasp.json
    file(GLOB TF_UI_SCRIPTS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/ui/scripts/*.txt")
    foreach(script IN LISTS TF_UI_SCRIPTS)
        get_filename_component(name "${script}" NAME_WE)
        add_test(NAME "ui.script.${name}"
                 COMMAND tf-ui-snapshot --script "${script}" --no-shots "${PROJECT_SOURCE_DIR}/presets/chrome-rasp.json")
    endforeach()
endif()

if(TF_BUILD_PLUGIN AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_test(NAME tract-editor-renders
        COMMAND /usr/bin/python3 "${PROJECT_SOURCE_DIR}/../../factory/release/standalone-linux.py"
                "$<TARGET_FILE:TractForm_Standalone>")
endif()
