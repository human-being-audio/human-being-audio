include("${PROJECT_SOURCE_DIR}/../../cmake/StudioProduct.cmake")
hba_product(diptych)

juce_add_plugin(Diptych
    PRODUCT_NAME "${HBA_name}"
    DESCRIPTION "Dual filter: any two of the studio's filters, in series, parallel, left/right or mid/side, with a modulation matrix"
    COMPANY_NAME "${HBA_publisher}"
    COMPANY_WEBSITE "${HBA_website}"
    BUNDLE_ID "${HBA_bundle}"
    PLUGIN_MANUFACTURER_CODE "${HBA_manufacturerCode}"
    PLUGIN_CODE "${HBA_pluginCode}"
    FORMATS VST3 AU Standalone ${HBA_aax_format}
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    VST3_CATEGORIES Fx Filter
    AU_MAIN_TYPE kAudioUnitType_MusicEffect
    AAX_CATEGORY AAX_ePlugInCategory_EQ
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "Diptych Standalone processes live audio input."
    ICON_BIG "${PROJECT_SOURCE_DIR}/brand/icon/png/icon-1024.png"
    COPY_PLUGIN_AFTER_BUILD ${DP_INSTALL_PLUGIN})

set_property(TARGET Diptych PROPERTY HBA_CLAP_INFINITE_TAIL
    "Filter 1 Model=Ladder 24,Filter 1 Resonance=1,Filter 1 Cutoff=0")

file(GLOB DP_PRESET_FILES CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/presets/*.json")
juce_add_binary_data(DiptychPresets HEADER_NAME DiptychPresetsData.h NAMESPACE DiptychPresetsData SOURCES ${DP_PRESET_FILES})

# Compile plugin sources once into Diptych (JUCE's SharedCode static archive)
# so tests link directly instead of recompiling plugin & JUCE.
target_sources(Diptych PRIVATE
    src/PluginEditor.cpp
    src/PluginEditor.h
    src/PluginModel.cpp
    src/PluginModel.h
    src/PluginProcessor.cpp
    src/PluginProcessor.h
    src/Presets.cpp
    src/Presets.h
    src/RouteStore.h)
target_include_directories(Diptych PUBLIC src)
target_include_directories(Diptych SYSTEM INTERFACE "${JUCE_SOURCE_DIR}/modules")

target_compile_definitions(Diptych PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_MODAL_LOOPS_PERMITTED=0)

target_link_libraries(Diptych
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
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags)
