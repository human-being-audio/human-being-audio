# Diptych's engine and processor as an iOS AUv3 in its container app, with a placeholder view: how far the studio's
# build gets on iPadOS today. README.md has the commands and what was measured. Nothing under products/ changes.
cmake_minimum_required(VERSION 3.25)

if(NOT CMAKE_SYSTEM_NAME STREQUAL "iOS" OR NOT CMAKE_GENERATOR STREQUAL "Xcode")
    message(FATAL_ERROR "Configure with -G Xcode -DCMAKE_SYSTEM_NAME=iOS: JUCE builds an AUv3 only under Xcode.")
endif()

project(DiptychProbe VERSION 0.0.1 LANGUAGES C CXX)

include("${PROJECT_SOURCE_DIR}/../../cmake/StudioProject.cmake")
# The studio's own setup, unchanged: language standard, warnings, ccache, nlohmann_json, hba_dsp, hba_core.
hba_product_setup(DP)

set(diptych "${HBA_STUDIO_ROOT}/products/diptych")
add_subdirectory("${diptych}/core" diptych-core)
add_subdirectory("${diptych}/engine" diptych-engine)
add_subdirectory("${HBA_STUDIO_ROOT}/modules/plugin-host/core" studio-host-core)

# JUCE alone. hba_add_plugin_modules would add Visage, which has no iOS backend, and the studio kit built on it.
hba_add_juce()

# hba_product defers hba_clap_plugins on every platform, and it wraps each plug-in target as a CLAP. iOS has no CLAP,
# so the probe answers that one call with nothing: the first change cmake/StudioProduct.cmake needs.
function(clap_juce_extensions_plugin)
endfunction()

include("${HBA_STUDIO_ROOT}/cmake/StudioProduct.cmake")
hba_product(diptych)

# The probe's own bundle ID, so no simulator or device ever holds it as the product. The four-character codes are
# the product's: they are what a host finds the Audio Unit by.
juce_add_plugin(DiptychProbe
    PRODUCT_NAME "${HBA_name}"
    COMPANY_NAME "${HBA_publisher}"
    COMPANY_WEBSITE "${HBA_website}"
    BUNDLE_ID "${HBA_bundle}.probe"
    PLUGIN_MANUFACTURER_CODE "${HBA_manufacturerCode}"
    PLUGIN_CODE "${HBA_pluginCode}"
    FORMATS Standalone AUv3
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    AU_MAIN_TYPE kAudioUnitType_MusicEffect
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "Diptych processes live audio input."
    BACKGROUND_AUDIO_ENABLED TRUE
    REQUIRES_FULL_SCREEN FALSE
    ICON_BIG "${diptych}/brand/icon/png/icon-1024.png")

file(GLOB presets CONFIGURE_DEPENDS "${diptych}/presets/*.json")
juce_add_binary_data(DiptychPresets HEADER_NAME DiptychPresetsData.h NAMESPACE DiptychPresetsData SOURCES ${presets})

# The product's processor, byte for byte, compiled beside the probe's PluginEditor.h: a quoted include is looked up
# next to the file that names it first, so createEditor() makes the placeholder and the product keeps its own.
set(staged "${PROJECT_BINARY_DIR}/staged")
configure_file("${diptych}/plugin/src/PluginProcessor.cpp" "${staged}/PluginProcessor.cpp" COPYONLY)
configure_file("${PROJECT_SOURCE_DIR}/src/PluginEditor.h" "${staged}/PluginEditor.h" COPYONLY)

target_sources(DiptychProbe PRIVATE
    "${staged}/PluginProcessor.cpp"
    "${diptych}/plugin/src/Presets.cpp"
    "${HBA_STUDIO_ROOT}/modules/plugin-host/src/midi_expression.cpp"
    "${HBA_STUDIO_ROOT}/modules/plugin-host/src/system_trash.cpp")
# hba_plugin_host_headers links the studio kit, so its include paths are given here without it.
target_include_directories(DiptychProbe PRIVATE
    "${diptych}/plugin/src"
    "${diptych}/ui/include"
    "${HBA_STUDIO_ROOT}/modules/plugin-host/include"
    "${HBA_STUDIO_ROOT}/modules/visage-ui/include")
target_compile_features(DiptychProbe PRIVATE cxx_std_20)
target_compile_definitions(DiptychProbe PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_MODAL_LOOPS_PERMITTED=0)
target_link_libraries(DiptychProbe
    PRIVATE
        DiptychPresets
        hba_host_core
        hba_studio_ui
        juce::juce_audio_utils
    PUBLIC
        dp_core
        dp_engine
        juce::juce_recommended_config_flags)
