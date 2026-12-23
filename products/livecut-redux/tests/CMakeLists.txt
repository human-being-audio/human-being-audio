if(LC_BUILD_PLUGIN)
    add_executable(LivecutTests
        engine/AllocationCounter.cpp
        plugin/PluginTests.cpp
        plugin/PresetMenuTests.cpp
        CaptureTests.cpp
        FractureProcessorTests.cpp
        HostSyncTests.cpp
        ImpactProcessorTests.cpp
        Livecut2Tests.cpp
        PluginProcessorTests.cpp
        RecutProcessorTests.cpp
        ResonanceProcessorTests.cpp
        SpectralTests.cpp
        TimingTests.cpp)
    hba_build_for_host_only(LivecutTests)
    target_include_directories(LivecutTests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_compile_definitions(LivecutTests PRIVATE LC_LEGACY_FIXTURE_DIR="${PROJECT_SOURCE_DIR}/tests/fixtures/2.0.4")
    target_link_libraries(LivecutTests
        PRIVATE
            Livecut
            hba_plugin_host_testing
            lc_warnings
            Catch2::Catch2WithMain
            juce::juce_recommended_config_flags)

    catch_discover_tests(LivecutTests DISCOVERY_MODE PRE_TEST)
endif()

add_executable(LivecutEngineTests
    engine/AttackCandidatesTests.cpp
    engine/TransformPlaybackTests.cpp
    engine/RecutSelectionTests.cpp
    engine/BlockSizeInvarianceTests.cpp
    engine/PerformTests.cpp
    engine/PerformanceReaderTests.cpp
    engine/StudioTests.cpp
    engine/TransformSpanTests.cpp
    engine/AllocationCounter.cpp
    engine/AudioHistoryTests.cpp
    engine/SwingGridTests.cpp
    engine/DelayTimelineTests.cpp
    engine/DrumHitsTests.cpp
    engine/FeelGridTests.cpp
    engine/GrooveTests.cpp
    engine/OnsetDetectorTests.cpp
    engine/BounceTests.cpp
    engine/PadGateTests.cpp
    engine/PhrasePadsTests.cpp
    engine/CutProc11Tests.cpp
    engine/CutterTests.cpp
    engine/EffectsTests.cpp
    engine/ImpactEffectsTests.cpp
    engine/FrequencyEffectsTests.cpp
    engine/ImpactIntegrationTests.cpp
    engine/FractureIntegrationTests.cpp
    engine/ResonatorTests.cpp
    engine/RouteRackTests.cpp
    engine/ResonanceIntegrationTests.cpp
    engine/FractureTests.cpp
    engine/LivePlayerTests.cpp
    engine/LoopsTests.cpp
    engine/PhraseSeedTests.cpp
    engine/RandomTests.cpp
    engine/SQPusherTests.cpp
    engine/StretchTests.cpp
    engine/StraightTests.cpp
    engine/RushTests.cpp
    engine/TapeTests.cpp
    engine/WarpCutTests.cpp
    engine/EngineSettingsTests.cpp
    engine/ImpactPictureTests.cpp
    engine/TruthTests.cpp
    core/PresetTests.cpp
    core/LegacyTests.cpp
    core/FactoryMacroTests.cpp
    core/ParameterReferenceTests.cpp)
target_include_directories(LivecutEngineTests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
# The website's manual lists the reference; the test generates it from the table and compares.
target_compile_definitions(LivecutEngineTests PRIVATE LC_FACTORY_PRESET_DIR="${PROJECT_SOURCE_DIR}/presets"
    LC_LEGACY_FIXTURE_DIR="${PROJECT_SOURCE_DIR}/tests/fixtures/2.0.4"
    LC_PARAMETER_REFERENCE="${PROJECT_SOURCE_DIR}/docs/parameters.json")
hba_build_for_host_only(LivecutEngineTests)
target_link_libraries(LivecutEngineTests
    PRIVATE
        LivecutEngine
        hba_core_testing
        lc_warnings
        Catch2::Catch2WithMain)

if(HBA_RTSAN)
    hba_realtime_suite(LivecutEngineTests "~[core]~[presets]")
else()
    catch_discover_tests(LivecutEngineTests DISCOVERY_MODE PRE_TEST)
endif()

# The editor's truth: what the stage draws ahead is what the plug-in then cuts (the harness, the real plug-in).
if(LC_BUILD_PLUGIN)
    add_executable(LivecutUiTests ui/UiTruthTests.cpp "${PROJECT_SOURCE_DIR}/ui/tools/harness.cpp"
        "${PROJECT_SOURCE_DIR}/../../factory/showcase/showcase_sources.cpp")
    hba_build_for_host_only(LivecutUiTests)
    target_include_directories(LivecutUiTests PRIVATE "${PROJECT_SOURCE_DIR}/ui/src" "${PROJECT_SOURCE_DIR}/ui/tools"
        "${PROJECT_SOURCE_DIR}/../../factory/showcase")
    target_compile_definitions(LivecutUiTests PRIVATE LC_FACTORY_PRESETS="${PROJECT_SOURCE_DIR}/presets")
    target_link_libraries(LivecutUiTests PRIVATE Livecut lc_ui lc_warnings Catch2::Catch2WithMain
        juce::juce_recommended_config_flags)
    set_source_files_properties("${PROJECT_SOURCE_DIR}/../../factory/showcase/showcase_sources.cpp"
        TARGET_DIRECTORY LivecutUiTests PROPERTIES COMPILE_OPTIONS "-w")
    catch_discover_tests(LivecutUiTests DISCOVERY_MODE PRE_TEST)

    # The editor's scripted sessions (tests/ui/scripts), run on the Break 172 Chopper preset with the real plug-in.
    file(GLOB LC_UI_SCRIPTS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/ui/scripts/*.txt")
    foreach(script IN LISTS LC_UI_SCRIPTS)
        get_filename_component(name "${script}" NAME_WE)
        add_test(NAME "ui.script.${name}" COMMAND lc-ui-snapshot --script "${script}" --no-shots
            "${PROJECT_SOURCE_DIR}/presets/jungle-break-chopper.json")
    endforeach()
endif()

if(LC_BUILD_PLUGIN AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_test(NAME livecut-editor-renders
        COMMAND /usr/bin/python3 "${PROJECT_SOURCE_DIR}/../../factory/release/standalone-linux.py"
                "$<TARGET_FILE:Livecut_Standalone>")
endif()
