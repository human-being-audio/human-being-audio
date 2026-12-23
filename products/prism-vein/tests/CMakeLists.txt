add_executable(pv_core_tests CoreTests.cpp ParameterReferenceTests.cpp)
hba_build_for_host_only(pv_core_tests)
target_compile_features(pv_core_tests PRIVATE cxx_std_20)
target_link_libraries(pv_core_tests PRIVATE hba_core_testing pv_core Catch2::Catch2WithMain pv_warnings)
# The website's manual lists the reference; the test generates it from the table and compares.
target_compile_definitions(pv_core_tests PRIVATE PV_PRESET_DIR="${PROJECT_SOURCE_DIR}/presets"
    PV_PARAMETER_REFERENCE="${PROJECT_SOURCE_DIR}/docs/parameters.json")
catch_discover_tests(pv_core_tests DISCOVERY_MODE PRE_TEST)

add_executable(pv_brand_tests BrandTests.cpp)
hba_build_for_host_only(pv_brand_tests)
target_compile_features(pv_brand_tests PRIVATE cxx_std_20)
target_include_directories(pv_brand_tests PRIVATE "${PROJECT_SOURCE_DIR}/ui/src")
target_link_libraries(pv_brand_tests PRIVATE Catch2::Catch2WithMain pv_warnings)
target_compile_definitions(pv_brand_tests PRIVATE PV_BRAND_DIR="${PROJECT_SOURCE_DIR}/brand")
catch_discover_tests(pv_brand_tests DISCOVERY_MODE PRE_TEST)

# The truth tests ([truth]) measure the engine's own objects against what the editor's formulas (pv/resonator.h)
# draw.
add_executable(pv_engine_tests EngineTests.cpp TruthTests.cpp)
hba_build_for_host_only(pv_engine_tests)
target_compile_features(pv_engine_tests PRIVATE cxx_std_20)
target_link_libraries(pv_engine_tests PRIVATE hba_core_testing pv_engine pv_core Catch2::Catch2WithMain pv_warnings)
target_compile_definitions(pv_engine_tests PRIVATE PV_PRESET_DIR="${PROJECT_SOURCE_DIR}/presets")
if(HBA_RTSAN)
    hba_realtime_suite(pv_engine_tests "~[timing]") # a clock means nothing under its instrumentation
else()
    catch_discover_tests(pv_engine_tests TEST_SPEC "~[timing]" DISCOVERY_MODE PRE_TEST)
    # A wall-clock budget, so it runs alone: in parallel with other tests it measures the machine's load.
    catch_discover_tests(pv_engine_tests TEST_SPEC "[timing]" DISCOVERY_MODE PRE_TEST PROPERTIES RUN_SERIAL TRUE)
endif()

if(PV_BUILD_PLUGIN AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/plugin/CMakeLists.txt")
    add_subdirectory(plugin)
endif()

# Every scripted session in tests/ui/scripts drives the real editor off-screen (with the real engine playing in
# the harness's model) and fails on an `expect` that does not hold or a gesture left open. Run one with shots:
#   build/dev/ui/pv-ui-snapshot --script tests/ui/scripts/stage.txt
if(TARGET pv-ui-snapshot)
    file(GLOB PV_UI_SCRIPTS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/ui/scripts/*.txt")
    foreach(script IN LISTS PV_UI_SCRIPTS)
        get_filename_component(name "${script}" NAME_WE)
        add_test(NAME "ui.script.${name}" COMMAND pv-ui-snapshot --script "${script}" --no-shots presets/27-init.json
                 WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
    endforeach()
endif()

if(PV_BUILD_PLUGIN AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_test(NAME prism-vein-editor-renders
        COMMAND /usr/bin/python3 "${PROJECT_SOURCE_DIR}/../../factory/release/standalone-linux.py"
                "$<TARGET_FILE:PrismVein_Standalone>")
endif()
