include("${PROJECT_SOURCE_DIR}/../../cmake/StudioProduct.cmake")
hba_product(lumenverb)

juce_add_plugin(Lumenverb
    PRODUCT_NAME "${HBA_name}"
    DESCRIPTION "Playable non-exponential Dark Velvet Noise & 8x8 Kronecker nonlinear shimmer reverb"
    COMPANY_NAME "${HBA_publisher}"
    COMPANY_WEBSITE "${HBA_website}"
    BUNDLE_ID "${HBA_bundle}"
    PLUGIN_MANUFACTURER_CODE "${HBA_manufacturerCode}"
    PLUGIN_CODE "${HBA_pluginCode}"
    FORMATS VST3 AU Standalone ${HBA_aax_format}
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    VST3_CATEGORIES Fx Reverb
    AU_MAIN_TYPE kAudioUnitType_MusicEffect
    AAX_CATEGORY AAX_ePlugInCategory_Reverb
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "Lumenverb Standalone processes live audio input."
    ICON_BIG "${PROJECT_SOURCE_DIR}/brand/icon/png/icon-1024.png"
    COPY_PLUGIN_AFTER_BUILD ${AP_INSTALL_PLUGIN})
set_property(TARGET Lumenverb PROPERTY HBA_CLAP_INFINITE_TAIL Freeze=1)

file(GLOB AP_PRESET_FILES CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/presets/*.json")
juce_add_binary_data(LumenverbPresets HEADER_NAME LumenverbPresetsData.h NAMESPACE LumenverbPresetsData SOURCES ${AP_PRESET_FILES})

target_sources(Lumenverb PRIVATE
    src/PluginEditor.cpp
    src/PluginEditor.h
    src/PluginModel.cpp
    src/PluginModel.h
    src/PluginProcessor.cpp
    src/PluginProcessor.h
    src/Presets.cpp
    src/Presets.h
    src/RouteStore.h)
target_include_directories(Lumenverb PUBLIC src)
target_include_directories(Lumenverb SYSTEM INTERFACE "${JUCE_SOURCE_DIR}/modules")

target_compile_definitions(Lumenverb PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_MODAL_LOOPS_PERMITTED=0)

target_link_libraries(Lumenverb
    PRIVATE
        hba_plugin_host
        ap_warnings
        LumenverbPresets
        juce::juce_audio_utils
    PUBLIC
        hba_plugin_host_headers
        ap_core
        ap_engine
        ap_ui
        ap_ui_brand
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags)
