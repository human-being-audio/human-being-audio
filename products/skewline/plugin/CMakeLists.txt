include("${PROJECT_SOURCE_DIR}/../../cmake/StudioProduct.cmake")
hba_product(skewline)

juce_add_plugin(Skewline
    PRODUCT_NAME "${HBA_name}"
    DESCRIPTION "Giant-FFT group-delay manipulation and phase-scaling effect"
    COMPANY_NAME "${HBA_publisher}"
    COMPANY_WEBSITE "${HBA_website}"
    BUNDLE_ID "${HBA_bundle}"
    PLUGIN_MANUFACTURER_CODE "${HBA_manufacturerCode}"
    PLUGIN_CODE "${HBA_pluginCode}"
    FORMATS VST3 AU Standalone ${HBA_aax_format}
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    VST3_CATEGORIES Fx Spectral
    AU_MAIN_TYPE kAudioUnitType_MusicEffect
    AAX_CATEGORY AAX_ePlugInCategory_Harmonic
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "Skewline Standalone processes live audio input."
    ICON_BIG "${PROJECT_SOURCE_DIR}/brand/icon/png/icon-1024.png"
    COPY_PLUGIN_AFTER_BUILD ${SK_INSTALL_PLUGIN})

set_property(TARGET Skewline PROPERTY HBA_CLAP_INFINITE_TAIL Freeze=1)

file(GLOB SK_PRESET_FILES CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/presets/*.json")
juce_add_binary_data(SkewlinePresets HEADER_NAME SkewlinePresetsData.h NAMESPACE SkewlinePresetsData SOURCES ${SK_PRESET_FILES})

target_sources(Skewline PRIVATE
    src/PluginEditor.cpp
    src/PluginEditor.h
    src/PluginModel.cpp
    src/PluginModel.h
    src/PluginProcessor.cpp
    src/PluginProcessor.h
    src/Presets.cpp
    src/Presets.h
    src/RouteStore.h)
target_include_directories(Skewline PUBLIC src)
target_include_directories(Skewline SYSTEM INTERFACE "${JUCE_SOURCE_DIR}/modules")

target_compile_definitions(Skewline PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_MODAL_LOOPS_PERMITTED=0)

target_link_libraries(Skewline
    PRIVATE
        hba_plugin_host
        sk_warnings
        SkewlinePresets
        juce::juce_audio_utils
    PUBLIC
        hba_plugin_host_headers
        sk_core
        sk_engine
        sk_ui
        sk_ui_brand
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags)
