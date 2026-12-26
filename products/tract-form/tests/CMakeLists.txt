add_executable(tf_core_tests core/CoreTests.cpp core/ParameterReferenceTests.cpp)
hba_build_for_host_only(tf_core_tests)
target_link_libraries(tf_core_tests PRIVATE tf_core hba_core_testing Catch2::Catch2WithMain tf_warnings)
target_compile_definitions(tf_core_tests PRIVATE TF_PARAMETER_REFERENCE="${PROJECT_SOURCE_DIR}/docs/parameters.json")
catch_discover_tests(tf_core_tests DISCOVERY_MODE PRE_TEST)

add_executable(tf_engine_tests engine/TruthTests.cpp engine/VelocityTests.cpp engine/SequenceTests.cpp engine/OperatorTests.cpp engine/CaptureTests.cpp engine/PatternTests.cpp
    engine/DryAuditionTests.cpp)
target_compile_definitions(tf_engine_tests PRIVATE TF_PRESET_DIR="${PROJECT_SOURCE_DIR}/presets"
    TF_DRY_AUDITION_DIR="${PROJECT_BINARY_DIR}/dry-audition")
hba_build_for_host_only(tf_engine_tests)
target_link_libraries(tf_engine_tests PRIVATE tf_offline hba_core_testing Catch2::Catch2WithMain tf_warnings)
if(HBA_RTSAN)
    hba_realtime_suite(tf_engine_tests "~[benchmark]")
else()
    catch_discover_tests(tf_engine_tests TEST_SPEC "~[benchmark]" DISCOVERY_MODE PRE_TEST)
    # A wall-clock budget needs the machine to itself.
    catch_discover_tests(tf_engine_tests TEST_SPEC "[benchmark]" DISCOVERY_MODE PRE_TEST PROPERTIES RUN_SERIAL TRUE)
endif()

if(TF_BUILD_PLUGIN)
    add_executable(tf_plugin_tests plugin/PluginTests.cpp plugin/MutateTests.cpp plugin/AuditionTests.cpp
        "${PROJECT_SOURCE_DIR}/../../modules/plugin-host/tests/DirectoryTests.cpp")
    hba_build_for_host_only(tf_plugin_tests)
    target_link_libraries(tf_plugin_tests PRIVATE TractForm hba_plugin_host_testing Catch2::Catch2WithMain tf_warnings)
    target_compile_definitions(tf_plugin_tests PRIVATE TF_PRESET_DIR="${PROJECT_SOURCE_DIR}/presets")
    catch_discover_tests(tf_plugin_tests DISCOVERY_MODE PRE_TEST)
endif()

if(TARGET tf_ui)
    file(GLOB TF_UI_SCRIPTS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/ui/scripts/*.txt")
    foreach(script IN LISTS TF_UI_SCRIPTS)
        get_filename_component(name "${script}" NAME_WE)
        add_test(NAME "ui.script.${name}"
            COMMAND tf-ui-snapshot --script "${script}" --no-shots "${PROJECT_SOURCE_DIR}/presets/00-mouthprint.json")
    endforeach()
endif()

if(TF_BUILD_PLUGIN AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_test(NAME tract-form-editor-renders
        COMMAND /usr/bin/python3 "${PROJECT_SOURCE_DIR}/../../factory/release/standalone-linux.py"
                "$<TARGET_FILE:TractForm_Standalone>")
endif()
