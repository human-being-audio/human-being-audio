cmake_minimum_required(VERSION 3.25)

set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "Minimum macOS version")

project(Livecut VERSION 2.2.0 LANGUAGES C CXX)

include("${PROJECT_SOURCE_DIR}/../../cmake/StudioProject.cmake")
hba_product_setup(LC)
add_subdirectory(core)

add_library(LivecutEngine STATIC
    src/engine/Accent.h
    src/engine/WetHold.h
    src/engine/AudioHistory.h
    src/engine/SwingGrid.h
    src/engine/DelayTimeline.h
    src/engine/OnsetDetector.h
    src/engine/TransformSpan.h
    src/engine/BlockModulation.cpp
    src/engine/Bounce.cpp
    src/engine/CutProc11.cpp
    src/engine/Cutter.cpp
    src/engine/Effects.cpp
    src/engine/EngineSettings.cpp
    src/engine/EngineTelemetry.cpp
    src/engine/Forecast.cpp
    src/engine/ImpactEffects.cpp
    src/engine/FrequencyEffects.cpp
    src/engine/Resonator.cpp
    src/engine/RouteRack.cpp
    src/engine/Fracture.cpp
    src/engine/LivePlayer.cpp
    src/engine/ModulationRuntime.cpp
    src/engine/Loops.cpp
    src/engine/PadGate.cpp
    src/engine/PadPrograms.cpp
    src/engine/PhraseSeed.cpp
    src/engine/PhrasePlanner.cpp
    src/engine/Random.cpp
    src/engine/Rush.cpp
    src/engine/SQPusher.cpp
    src/engine/WarpCut.cpp)
target_include_directories(LivecutEngine PUBLIC src)
target_compile_features(LivecutEngine PUBLIC cxx_std_20)
target_link_libraries(LivecutEngine PUBLIC hba_dsp lc_core PRIVATE lc_warnings)
hba_require_nonblocking(LivecutEngine)

if(LC_BUILD_PLUGIN)
    hba_add_plugin_modules()
    # The About page's logotype and mark (brand/build.py).
    add_embedded_resources(lc_ui_brand "lc_brand.h" "lc::ui::brand"
        "${PROJECT_SOURCE_DIR}/brand/logo/livecut-redux-logotype-on-dark.svg;${PROJECT_SOURCE_DIR}/brand/icon/livecut-redux-tile.svg")
    add_subdirectory(ui)

    # The FFT adapter and worker are shared by plugin and processor tests.
    add_library(LivecutSpectral STATIC
        src/spectral/SpectralStage.h
        src/spectral/SpectralStage.cpp
        src/spectral/SpectralKernel.h
        src/spectral/SpectralKernel.cpp
        src/spectral/JuceFft.cpp)
    target_include_directories(LivecutSpectral PUBLIC src)
    target_compile_features(LivecutSpectral PUBLIC cxx_std_20)
    target_link_libraries(LivecutSpectral PUBLIC hba_dsp PRIVATE juce::juce_dsp
        juce::juce_recommended_config_flags juce::juce_recommended_warning_flags lc_warnings)

    include("${PROJECT_SOURCE_DIR}/../../cmake/StudioProduct.cmake")
    hba_product(livecut-redux)

    juce_add_plugin(Livecut
        PRODUCT_NAME "${HBA_name}"
        DESCRIPTION "Live breakbeat slicer"
        COMPANY_NAME "${HBA_publisher}"
        COMPANY_WEBSITE "${HBA_website}"
        BUNDLE_ID "${HBA_bundle}"
        ICON_BIG "${PROJECT_SOURCE_DIR}/brand/icon/png/icon-1024.png"
        PLUGIN_MANUFACTURER_CODE "${HBA_manufacturerCode}"
        PLUGIN_CODE "${HBA_pluginCode}"
        FORMATS VST3 AU Standalone
        IS_SYNTH FALSE
        NEEDS_MIDI_INPUT TRUE
        NEEDS_MIDI_OUTPUT FALSE
        VST3_CATEGORIES Fx
        AU_MAIN_TYPE kAudioUnitType_MusicEffect
        MICROPHONE_PERMISSION_ENABLED TRUE
        MICROPHONE_PERMISSION_TEXT "Livecut Redux cuts the audio coming into your Mac."
        COPY_PLUGIN_AFTER_BUILD ${LC_INSTALL_PLUGIN})

    target_compile_definitions(Livecut
        PUBLIC
            JUCE_WEB_BROWSER=0
            JUCE_USE_CURL=0
            JUCE_VST3_CAN_REPLACE_VST2=0)

    file(GLOB LIVECUT_PRESET_FILES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/presets/*.json")
    juce_add_binary_data(LivecutPresets
        HEADER_NAME LivecutPresetsData.h
        NAMESPACE LivecutPresetsData
        SOURCES ${LIVECUT_PRESET_FILES})

    # Compile plugin sources once into Livecut (JUCE's SharedCode static archive)
    # so tests link directly instead of recompiling plugin & JUCE.
    target_sources(Livecut
        PRIVATE
            src/AuditionPlayer.cpp
            src/AuditionPlayer.h
            src/CaptureService.cpp
            src/CaptureService.h
            src/DisplayState.h
            src/HostSync.cpp
            src/HostSync.h
            src/OfflineRender.cpp
            src/OfflineRender.h
            src/OutputMixer.h
            src/Parameters.cpp
            src/Parameters.h
            src/PhraseCapture.cpp
            src/PhraseCapture.h
            src/PluginEditor.cpp
            src/PluginEditor.h
            src/PluginModel.cpp
            src/PluginModel.h
            src/PluginProcessor.cpp
            src/PluginProcessor.h
            src/Presets.cpp
            src/Presets.h
            src/RollingBarCapture.cpp
            src/RollingBarCapture.h
            src/RouteStore.h
            src/StreamResources.h)
    target_include_directories(Livecut PUBLIC src)
    target_include_directories(Livecut SYSTEM INTERFACE "${JUCE_SOURCE_DIR}/modules")
    # JUCE modules are INTERFACE libraries that add their sources to every target linking them. Keep them PRIVATE so
    # they compile into the shared code once, not again into the tests and each format wrapper.
    # Not juce_recommended_warning_flags: the studio's own (lc_warnings) are what the kit headers are held to.
    target_link_libraries(Livecut
        PRIVATE
            hba_plugin_host
            lc_warnings
            LivecutPresets
            juce::juce_audio_utils
        PUBLIC
            hba_core
            hba_studio_ui
            hba_plugin_host_headers
            lc_core
            lc_ui
            lc_ui_brand
            LivecutEngine
            LivecutSpectral
            juce::juce_recommended_config_flags
            juce::juce_recommended_lto_flags)

    # JUCE's module sources compile into these targets too, so Clang's effect analysis
    # (verified by hba_require_nonblocking above) is enabled per file, on Livecut's own sources only.
    set_source_files_properties(
        src/AuditionPlayer.cpp src/CaptureService.cpp src/HostSync.cpp src/OfflineRender.cpp src/Parameters.cpp
        src/PhraseCapture.cpp src/PluginEditor.cpp src/PluginModel.cpp src/PluginProcessor.cpp src/Presets.cpp
        src/RollingBarCapture.cpp src/spectral/SpectralStage.cpp src/spectral/SpectralKernel.cpp
        src/spectral/JuceFft.cpp
        PROPERTIES COMPILE_OPTIONS "-Wfunction-effects;-Werror=function-effects")

    # lc-render: a preset through the real processor, off line.
    add_executable(lc-render tools/render.cpp "${PROJECT_SOURCE_DIR}/../../factory/showcase/showcase_sources.cpp")
    hba_build_for_host_only(lc-render)
    target_include_directories(lc-render PRIVATE "${PROJECT_SOURCE_DIR}/../../factory/showcase")
    target_link_libraries(lc-render PRIVATE Livecut lc_warnings juce::juce_recommended_config_flags)
    # The showcase's break is shared with other products' clips; it is held to their warnings, not lc_warnings.
    set_source_files_properties("${PROJECT_SOURCE_DIR}/../../factory/showcase/showcase_sources.cpp"
        TARGET_DIRECTORY lc-render PROPERTIES COMPILE_OPTIONS "-w")

    # lc-ui-snapshot: the editor off screen with the real plug-in cutting a break behind it (shots and scripted
    # sessions; the scripts in tests/ui/scripts run as tests).
    add_executable(lc-ui-snapshot ui/tools/snapshot.cpp ui/tools/harness.cpp ui/tools/harness.h
        "${PROJECT_SOURCE_DIR}/../../factory/showcase/showcase_sources.cpp")
    hba_build_for_host_only(lc-ui-snapshot)
    target_include_directories(lc-ui-snapshot PRIVATE ui/tools "${PROJECT_SOURCE_DIR}/../../factory/showcase")
    target_link_libraries(lc-ui-snapshot PRIVATE Livecut lc_ui lc_warnings juce::juce_recommended_config_flags)
endif()

if(LC_BUILD_TESTS)
    hba_enable_catch2_tests()

    if(LC_BUILD_PLUGIN)
        add_executable(LivecutTests
            tests/engine/AllocationCounter.cpp
            tests/plugin/PluginTests.cpp
            tests/CaptureTests.cpp
            tests/FractureProcessorTests.cpp
            tests/HostSyncTests.cpp
            tests/ImpactProcessorTests.cpp
            tests/Livecut2Tests.cpp
            tests/PluginProcessorTests.cpp
            tests/RecutProcessorTests.cpp
            tests/ResonanceProcessorTests.cpp
            tests/SpectralTests.cpp
            tests/TimingTests.cpp
            "${HBA_STUDIO_ROOT}/modules/plugin-host/tests/ProgramListTests.cpp"
            "${HBA_STUDIO_ROOT}/modules/plugin-host/tests/AboutTests.cpp"
            "${HBA_STUDIO_ROOT}/modules/plugin-host/tests/MidiLearnTests.cpp"
            "${HBA_STUDIO_ROOT}/modules/plugin-host/tests/HostFormatTests.cpp")
        hba_build_for_host_only(LivecutTests)
        target_include_directories(LivecutTests PRIVATE tests)
        target_compile_definitions(LivecutTests PRIVATE LC_LEGACY_FIXTURE_DIR="${PROJECT_SOURCE_DIR}/tests/fixtures/2.0.4")
        target_link_libraries(LivecutTests
            PRIVATE
                Livecut
                lc_warnings
                Catch2::Catch2WithMain
                juce::juce_recommended_config_flags)

        catch_discover_tests(LivecutTests DISCOVERY_MODE PRE_TEST)
        cmake_language(DEFER CALL hba_add_sealed_plugin_tests)
    endif()

    add_executable(LivecutEngineTests
        tests/engine/AttackCandidatesTests.cpp
        tests/engine/TransformPlaybackTests.cpp
        tests/engine/RecutSelectionTests.cpp
        tests/engine/BlockSizeInvarianceTests.cpp
        tests/engine/PerformTests.cpp
        tests/engine/StudioTests.cpp
        tests/engine/TransformSpanTests.cpp
        tests/engine/AllocationCounter.cpp
        tests/engine/AudioHistoryTests.cpp
        tests/engine/SwingGridTests.cpp
        tests/engine/DelayTimelineTests.cpp
        tests/engine/OnsetDetectorTests.cpp
        tests/engine/BounceTests.cpp
        tests/engine/PadProgramsTests.cpp
        tests/engine/PadGateTests.cpp
        tests/engine/CutProc11Tests.cpp
        tests/engine/CutterTests.cpp
        tests/engine/EffectsTests.cpp
        tests/engine/ImpactEffectsTests.cpp
        tests/engine/FrequencyEffectsTests.cpp
        tests/engine/ImpactIntegrationTests.cpp
        tests/engine/FractureIntegrationTests.cpp
        tests/engine/ResonatorTests.cpp
        tests/engine/RouteRackTests.cpp
        tests/engine/ResonanceIntegrationTests.cpp
        tests/engine/FractureTests.cpp
        tests/engine/LivePlayerTests.cpp
        tests/engine/LoopsTests.cpp
        tests/engine/PhraseSeedTests.cpp
        tests/engine/RandomTests.cpp
        tests/engine/SQPusherTests.cpp
        tests/engine/StraightTests.cpp
        tests/engine/RushTests.cpp
        tests/engine/TapeTests.cpp
        tests/engine/WarpCutTests.cpp
        tests/engine/EngineSettingsTests.cpp
        tests/engine/ImpactPictureTests.cpp
        tests/engine/TruthTests.cpp
        tests/core/PresetTests.cpp
        tests/core/LegacyTests.cpp
        tests/core/FactoryMacroTests.cpp
        tests/core/ParameterReferenceTests.cpp)
    target_include_directories(LivecutEngineTests PRIVATE tests)
    # The website's manual lists the reference; the test generates it from the table and compares.
    target_compile_definitions(LivecutEngineTests PRIVATE LC_FACTORY_PRESET_DIR="${PROJECT_SOURCE_DIR}/presets"
        LC_LEGACY_FIXTURE_DIR="${PROJECT_SOURCE_DIR}/tests/fixtures/2.0.4"
        LC_PARAMETER_REFERENCE="${PROJECT_SOURCE_DIR}/docs/parameters.json")
    hba_build_for_host_only(LivecutEngineTests)
    target_link_libraries(LivecutEngineTests
        PRIVATE
            LivecutEngine
            lc_warnings
            Catch2::Catch2WithMain)

    if(HBA_RTSAN)
        # Every engine test but the preset and factory-bank checks (tests/core), so a new tag can't be left out; a
        # clock means nothing under its instrumentation.
        hba_realtime_suite(LivecutEngineTests "~[core]~[presets]~[timing]")
    else()
        catch_discover_tests(LivecutEngineTests DISCOVERY_MODE PRE_TEST)
    endif()

    # The editor's truth: what the stage draws ahead is what the plug-in then cuts (the harness, the real plug-in).
    if(LC_BUILD_PLUGIN)
        add_executable(LivecutUiTests tests/ui/UiTruthTests.cpp ui/tools/harness.cpp
            "${PROJECT_SOURCE_DIR}/../../factory/showcase/showcase_sources.cpp")
        hba_build_for_host_only(LivecutUiTests)
        target_include_directories(LivecutUiTests PRIVATE ui/src ui/tools "${PROJECT_SOURCE_DIR}/../../factory/showcase")
        target_compile_definitions(LivecutUiTests PRIVATE LC_FACTORY_PRESETS="${CMAKE_CURRENT_SOURCE_DIR}/presets")
        target_link_libraries(LivecutUiTests PRIVATE Livecut lc_ui lc_warnings Catch2::Catch2WithMain
            juce::juce_recommended_config_flags)
        catch_discover_tests(LivecutUiTests DISCOVERY_MODE PRE_TEST)
    endif()

    # The editor's scripted sessions (tests/ui/scripts), run on the Break 172 Chopper preset with the real plug-in.
    if(LC_BUILD_PLUGIN)
        file(GLOB LC_UI_SCRIPTS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/tests/ui/scripts/*.txt")
        foreach(script IN LISTS LC_UI_SCRIPTS)
            get_filename_component(name "${script}" NAME_WE)
            add_test(NAME "ui.script.${name}" COMMAND lc-ui-snapshot --script "${script}" --no-shots
                "${CMAKE_CURRENT_SOURCE_DIR}/presets/jungle-break-chopper.json")
        endforeach()
    endif()

    if(LC_BUILD_PLUGIN AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
        add_test(NAME livecut-editor-renders
            COMMAND /usr/bin/python3 "${PROJECT_SOURCE_DIR}/../../factory/release/standalone-linux.py"
                    "$<TARGET_FILE:Livecut_Standalone>")
    endif()
endif()
