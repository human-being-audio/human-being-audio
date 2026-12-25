# Use Catch's line-based test IDs. LLVM 22 rejects its default __COUNTER__ extension in strict C++20.
add_compile_definitions(CATCH_CONFIG_NO_COUNTER)

add_executable(kd_core_tests core/FeaturesTests.cpp core/KitSelectorTests.cpp
    core/LayoutTests.cpp core/OneShotGateTests.cpp core/ModelTests.cpp core/SearchTests.cpp)
target_compile_definitions(kd_core_tests PRIVATE KD_MODEL_PATH="${PROJECT_SOURCE_DIR}/models/Kindred.kdm")
hba_build_for_host_only(kd_core_tests)
target_link_libraries(kd_core_tests PRIVATE kd_core Catch2::Catch2WithMain kd_warnings)
catch_discover_tests(kd_core_tests DISCOVERY_MODE PRE_TEST)
target_sources(kd_core_tests PRIVATE core/PatternTests.cpp core/PresetTests.cpp)
target_sources(kd_core_tests PRIVATE core/ParamsTests.cpp core/ParameterReferenceTests.cpp)
target_compile_definitions(kd_core_tests PRIVATE KD_PARAMETER_REFERENCE="${PROJECT_SOURCE_DIR}/docs/parameters.json"
    KD_PRESETS="${PROJECT_SOURCE_DIR}/presets")
target_link_libraries(kd_core_tests PRIVATE hba_core_testing)
# The shared macro writes its three tests on one line, which line-based names cannot tell apart: this file names them
# as every other product's tests do.
set_source_files_properties(core/ParameterReferenceTests.cpp PROPERTIES COMPILE_OPTIONS -UCATCH_CONFIG_NO_COUNTER)

add_executable(kd_engine_tests engine/PlayerTests.cpp engine/SamplerTests.cpp)
hba_build_for_host_only(kd_engine_tests)
target_link_libraries(kd_engine_tests PRIVATE kd_engine hba_allocation_probe Catch2::Catch2WithMain kd_warnings)
# The cell's prepared clip, so a test can spoil the frames a move gave up once nothing may read them.
target_include_directories(kd_engine_tests PRIVATE "${PROJECT_SOURCE_DIR}/engine/src")
hba_test_input(kd_engine_tests KD_README README.md)
if(HBA_RTSAN)
    hba_realtime_suite(kd_engine_tests "~[benchmark]")
else()
    catch_discover_tests(kd_engine_tests TEST_SPEC "~[benchmark]" DISCOVERY_MODE PRE_TEST)
    # A wall-clock budget needs the machine to itself.
    catch_discover_tests(kd_engine_tests TEST_SPEC "[benchmark]" DISCOVERY_MODE PRE_TEST PROPERTIES RUN_SERIAL TRUE)
endif()

if(KD_BUILD_PLUGIN)
    add_executable(kd_plugin_tests Tests.cpp LibraryTests.cpp)
    hba_build_for_host_only(kd_plugin_tests)
    target_link_libraries(kd_plugin_tests PRIVATE Kindred hba_allocation_probe hba_plugin_host_testing Catch2::Catch2WithMain kd_warnings)
    catch_discover_tests(kd_plugin_tests TEST_SPEC "~[timing]~[files]" DISCOVERY_MODE PRE_TEST)
    catch_discover_tests(kd_plugin_tests TEST_SPEC "[timing]" DISCOVERY_MODE PRE_TEST PROPERTIES RUN_SERIAL TRUE)
    # A count of the export folder, which every test that prints writes to.
    catch_discover_tests(kd_plugin_tests TEST_SPEC "[files]" DISCOVERY_MODE PRE_TEST PROPERTIES RUN_SERIAL TRUE)
endif()

if(KD_BUILD_PLUGIN)
    add_executable(kd-evaluate ../tools/Evaluate.cpp)
    hba_build_for_host_only(kd-evaluate)
    target_link_libraries(kd-evaluate PRIVATE Kindred kd_warnings nlohmann_json::nlohmann_json)
endif()

if(KD_BUILD_PLUGIN AND APPLE)
    foreach(target IN ITEMS Kindred_Standalone Kindred_VST3 Kindred_AU Kindred_CLAP)
        add_test(NAME "${target} signature" COMMAND codesign --verify --deep --strict "$<TARGET_BUNDLE_DIR:${target}>")
        if(KD_STUDIO_KIT)
            add_test(NAME "${target} studio sounds" COMMAND "${CMAKE_COMMAND}"
                "-Dbundle=$<TARGET_BUNDLE_DIR:${target}>" "-Dstudio=${KD_STUDIO_KIT}" -P "${CMAKE_CURRENT_LIST_DIR}/Studio.cmake")
        endif()
    endforeach()
endif()

if(KD_BUILD_PLUGIN)
    add_executable(kd-index ../tools/Index.cpp)
    hba_build_for_host_only(kd-index)
    target_link_libraries(kd-index PRIVATE Kindred kd_warnings nlohmann_json::nlohmann_json)
endif()

# The kit editor's scripted sessions: each script in ui/scripts is a test that drives the editor off screen.
if(KD_BUILD_PLUGIN)
    file(GLOB kd_ui_scripts CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/ui/scripts/*.txt")
    foreach(script IN LISTS kd_ui_scripts)
        get_filename_component(name "${script}" NAME_WE)
        add_test(NAME "ui.script.${name}" COMMAND ${KD_UI_HARNESS} --script "${script}" --no-shots)
    endforeach()
endif()

# The studio kit's sample-engine pictures: their tests need Visage, which the modules job does not build.
if(TARGET kd_ui)
    add_executable(kd-ui-tests "${PROJECT_SOURCE_DIR}/../../modules/visage-ui/tests/SampleEngineTests.cpp")
    hba_build_for_host_only(kd-ui-tests)
    target_link_libraries(kd-ui-tests PRIVATE hba_studio_kit Catch2::Catch2WithMain kd_warnings)
    catch_discover_tests(kd-ui-tests DISCOVERY_MODE PRE_TEST)
endif()
