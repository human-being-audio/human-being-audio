include("${PROJECT_SOURCE_DIR}/../../cmake/StudioProduct.cmake")
hba_product(crossdrive)

juce_add_plugin(Crossdrive
    PRODUCT_NAME "${HBA_name}"
    DESCRIPTION "Three-band distortion with independent control over each interaction"
    COMPANY_NAME "${HBA_publisher}"
    COMPANY_WEBSITE "${HBA_website}"
    BUNDLE_ID "${HBA_bundle}"
    PLUGIN_MANUFACTURER_CODE "${HBA_manufacturerCode}"
    PLUGIN_CODE "${HBA_pluginCode}"
    FORMATS VST3 AU Standalone ${HBA_aax_format}
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    VST3_CATEGORIES Fx Distortion
    AU_MAIN_TYPE kAudioUnitType_MusicEffect
    AAX_CATEGORY AAX_ePlugInCategory_Harmonic
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "Crossdrive Standalone processes live audio input."
    ICON_BIG "${PROJECT_SOURCE_DIR}/brand/icon/png/icon-1024.png"
    COPY_PLUGIN_AFTER_BUILD ${XD_INSTALL_PLUGIN})

file(GLOB XD_PRESET_FILES CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/presets/*.json")
juce_add_binary_data(CrossdrivePresets HEADER_NAME CrossdrivePresetsData.h NAMESPACE CrossdrivePresetsData SOURCES ${XD_PRESET_FILES})

# Compile plugin sources once into Crossdrive (JUCE's SharedCode static archive)
# so tests link directly instead of recompiling plugin & JUCE.
target_sources(Crossdrive PRIVATE
    src/PluginEditor.cpp
    src/PluginEditor.h
    src/PluginModel.cpp
    src/PluginModel.h
    src/PluginProcessor.cpp
    src/PluginProcessor.h
    src/Presets.cpp
    src/Presets.h
    src/RouteStore.h)
target_include_directories(Crossdrive PUBLIC src)
target_include_directories(Crossdrive SYSTEM INTERFACE "${JUCE_SOURCE_DIR}/modules")

target_compile_definitions(Crossdrive PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_MODAL_LOOPS_PERMITTED=0)

target_link_libraries(Crossdrive
    PRIVATE
        hba_plugin_host
        xd_warnings
        CrossdrivePresets
        juce::juce_audio_utils
    PUBLIC
        hba_plugin_host_headers
        xd_core
        xd_engine
        xd_ui
        xd_ui_brand
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags)
