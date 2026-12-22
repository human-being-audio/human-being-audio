include("${PROJECT_SOURCE_DIR}/../../cmake/StudioProduct.cmake")
hba_product(hba-2x9)

juce_add_plugin(HBA2X9
    PRODUCT_NAME "${HBA_name}"
    DESCRIPTION "Dual-filter saw-stack, bandlimited wavetable, and inter-filter ADAA2 saturation polyphonic synthesizer"
    COMPANY_NAME "${HBA_publisher}"
    COMPANY_WEBSITE "${HBA_website}"
    BUNDLE_ID "${HBA_bundle}"
    PLUGIN_MANUFACTURER_CODE "${HBA_manufacturerCode}"
    PLUGIN_CODE "${HBA_pluginCode}"
    FORMATS VST3 AU Standalone ${HBA_aax_format}
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    VST3_CATEGORIES Instrument Synth
    AU_MAIN_TYPE kAudioUnitType_MusicDevice
    AAX_CATEGORY AAX_ePlugInCategory_SWGenerators
    ICON_BIG "${PROJECT_SOURCE_DIR}/brand/icon/png/icon-1024.png"
    COPY_PLUGIN_AFTER_BUILD ${VL_INSTALL_PLUGIN})

file(GLOB VL_PRESET_FILES CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/presets/*.json")
juce_add_binary_data(HBA2X9Presets HEADER_NAME HBA2X9PresetsData.h NAMESPACE HBA2X9PresetsData
    SOURCES ${VL_PRESET_FILES})

target_sources(HBA2X9 PRIVATE
    src/PluginEditor.cpp
    src/PluginEditor.h
    src/PluginModel.cpp
    src/PluginModel.h
    src/PluginProcessor.cpp
    src/PluginProcessor.h
    src/Presets.cpp
    src/Presets.h
    src/Telemetry.h)

target_include_directories(HBA2X9 PUBLIC src)
target_include_directories(HBA2X9 SYSTEM INTERFACE "${JUCE_SOURCE_DIR}/modules")

target_compile_definitions(HBA2X9 PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_MODAL_LOOPS_PERMITTED=0)

target_link_libraries(HBA2X9
    PRIVATE
        hba_plugin_host
        vl_warnings
        HBA2X9Presets
        juce::juce_audio_formats
        juce::juce_audio_utils
    PUBLIC
        hba_plugin_host_headers
        vl_core
        vl_engine
        vl_ui
        vl_ui_brand
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags)
