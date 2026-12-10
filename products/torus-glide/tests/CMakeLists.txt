add_executable(tg_core_tests
    core/CoreTests.cpp
    core/ParameterReferenceTests.cpp)
hba_build_for_host_only(tg_core_tests)
target_link_libraries(tg_core_tests PRIVATE hba_core_testing tg_core Catch2::Catch2WithMain tg_warnings)
# The website's manual lists the reference; the test generates it from the table and compares.
target_compile_definitions(tg_core_tests PRIVATE TG_PRESET_DIR="${PROJECT_SOURCE_DIR}/presets"
    TG_PARAMETER_REFERENCE="${PROJECT_SOURCE_DIR}/docs/parameters.json")
catch_discover_tests(tg_core_tests DISCOVERY_MODE PRE_TEST)

# The truth tests ([truth]) render the engine and measure what the editor's formulas (tg/manifold.h) claim.
add_executable(tg_engine_tests
    engine/EngineTests.cpp
    engine/TruthTests.cpp)
hba_build_for_host_only(tg_engine_tests)
target_link_libraries(tg_engine_tests PRIVATE tg_engine Catch2::Catch2WithMain tg_warnings)
target_compile_definitions(tg_engine_tests PRIVATE TG_PRESET_DIR="${PROJECT_SOURCE_DIR}/presets")
if(HBA_RTSAN)
    hba_realtime_suite(tg_engine_tests "[engine]~[timing]") # a clock means nothing under its instrumentation
else()
    catch_discover_tests(tg_engine_tests DISCOVERY_MODE PRE_TEST)
endif()

if(TG_BUILD_PLUGIN)
    add_executable(tg_plugin_tests
        plugin/PluginTests.cpp plugin/MutateTests.cpp)
    if(WIN32)
        add_subdirectory("${PROJECT_SOURCE_DIR}/../../modules/plugin-host/tests/windows"
                         "${CMAKE_CURRENT_BINARY_DIR}/windows-editor")
    endif()
    hba_build_for_host_only(tg_plugin_tests)
    target_link_libraries(tg_plugin_tests PRIVATE TorusGlide hba_plugin_host_testing Catch2::Catch2WithMain tg_warnings)
    target_compile_definitions(tg_plugin_tests PRIVATE
        TG_RECALL_FIXTURE="${PROJECT_SOURCE_DIR}/../../factory/release/fixtures/torus-glide.vststate")
    catch_discover_tests(tg_plugin_tests DISCOVERY_MODE PRE_TEST)
endif()

if(TG_BUILD_PLUGIN AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_test(NAME torus-glide-editor-renders
        COMMAND /usr/bin/python3 "${PROJECT_SOURCE_DIR}/../../factory/release/standalone-linux.py"
                "$<TARGET_FILE:TorusGlide_Standalone>")
endif()

# The editor: its pictures held to the engine, and scripted sessions (clicks, drags, typing, carried sources) that
# each must end with no host gesture left open. Run one with shots to look at it:
#   build/dev/ui/tg-ui-snapshot --script tests/ui/scripts/stage.txt
if(TARGET tg_ui)
    add_executable(tg_ui_tests ui/UiTruthTests.cpp "${PROJECT_SOURCE_DIR}/ui/tools/fake_model.cpp")
    hba_build_for_host_only(tg_ui_tests)
    target_include_directories(tg_ui_tests PRIVATE "${PROJECT_SOURCE_DIR}/ui/src" "${PROJECT_SOURCE_DIR}/ui/tools")
    target_link_libraries(tg_ui_tests PRIVATE tg_ui tg_engine Catch2::Catch2WithMain tg_warnings)
    catch_discover_tests(tg_ui_tests DISCOVERY_MODE PRE_TEST)

    if(TARGET TorusGlide)
        add_executable(tg_ui_model_tests ui/ModelTests.cpp)
        hba_build_for_host_only(tg_ui_model_tests)
        target_include_directories(tg_ui_model_tests PRIVATE "${PROJECT_SOURCE_DIR}/ui/src")
        target_link_libraries(tg_ui_model_tests PRIVATE TorusGlide tg_ui Catch2::Catch2WithMain tg_warnings)
        catch_discover_tests(tg_ui_model_tests DISCOVERY_MODE PRE_TEST)
    endif()

    file(GLOB TG_UI_SCRIPTS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/ui/scripts/*.txt")
    foreach(script IN LISTS TG_UI_SCRIPTS)
        get_filename_component(name "${script}" NAME_WE)
        add_test(NAME "ui.script.${name}" COMMAND tg-ui-snapshot --script "${script}" --no-shots)
    endforeach()
endif()
