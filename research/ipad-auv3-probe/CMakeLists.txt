# Diptych as an iOS AUv3 in its container app, with its own editor: the product's processor, model and editor on the
# studio kit, drawn by Visage through the studio's iOS backend (cmake/patches/ios). README.md has the commands and
# what was measured. Nothing under products/ changes.
cmake_minimum_required(VERSION 3.25)

if(NOT CMAKE_SYSTEM_NAME STREQUAL "iOS" OR NOT CMAKE_GENERATOR STREQUAL "Xcode")
    message(FATAL_ERROR "Configure with -G Xcode -DCMAKE_SYSTEM_NAME=iOS: JUCE builds an AUv3 only under Xcode.")
endif()

project(DiptychProbe VERSION 0.0.1 LANGUAGES C CXX)

include("${PROJECT_SOURCE_DIR}/../../cmake/StudioProject.cmake")
hba_product_setup(DP)
hba_add_plugin_modules()

set(diptych "${HBA_STUDIO_ROOT}/products/diptych")
# The product's directories find its presets and brand art from PROJECT_SOURCE_DIR, so each is added as the product
# itself would add it.
function(add_diptych directory)
    set(PROJECT_SOURCE_DIR "${diptych}")
    add_subdirectory("${diptych}/${directory}" "diptych-${directory}")
endfunction()
add_diptych(core)
add_diptych(engine)
add_diptych(ui)
# The off-screen harness is a tool for the Mac that builds.
set_target_properties(dp-ui-snapshot PROPERTIES EXCLUDE_FROM_ALL TRUE)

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

# The product's plug-in sources, as products/diptych/plugin lists them.
target_sources(DiptychProbe PRIVATE
    "${diptych}/plugin/src/PluginEditor.cpp"
    "${diptych}/plugin/src/PluginModel.cpp"
    "${diptych}/plugin/src/PluginProcessor.cpp"
    "${diptych}/plugin/src/Presets.cpp")
target_include_directories(DiptychProbe PUBLIC "${diptych}/plugin/src")
target_compile_definitions(DiptychProbe PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_MODAL_LOOPS_PERMITTED=0)
target_link_libraries(DiptychProbe
    PRIVATE
        hba_plugin_host
        dp_warnings
        DiptychPresets
        juce::juce_audio_utils
    PUBLIC
        hba_plugin_host_headers
        dp_core
        dp_engine
        dp_ui
        dp_ui_brand
        juce::juce_recommended_config_flags)
