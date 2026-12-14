include("${PROJECT_SOURCE_DIR}/../../cmake/StudioProduct.cmake")
hba_product(tract-form)

juce_add_plugin(TractForm
    PRODUCT_NAME "${HBA_name}"
    DESCRIPTION "Voiced formant and spectral noise synthesizer"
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
    COPY_PLUGIN_AFTER_BUILD ${TF_INSTALL_PLUGIN})

file(GLOB TF_PRESET_FILES CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/presets/*.json")
juce_add_binary_data(TractFormPresets HEADER_NAME TractFormPresetsData.h NAMESPACE TractFormPresetsData
    SOURCES ${TF_PRESET_FILES})

target_sources(TractForm PRIVATE
    src/Bouncer.cpp
    src/Bouncer.h
    src/PluginEditor.cpp
    src/PluginEditor.h
    src/PluginModel.cpp
    src/PluginModel.h
    src/PluginProcessor.cpp
    src/PluginProcessor.h
    src/Presets.cpp
    src/Presets.h
    src/RouteStore.h
    src/Telemetry.h)

target_include_directories(TractForm PUBLIC src)
target_include_directories(TractForm SYSTEM INTERFACE "${JUCE_SOURCE_DIR}/modules")

target_compile_definitions(TractForm PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    # The 4.0 and 4.1.0 prototypes had a separate class. Their parameter IDs and session format are unchanged.
    "JUCE_VST3_COMPATIBLE_CLASSES=VST3Interface::jucePluginId(0x48626D75,0x54726634)"
    JUCE_MODAL_LOOPS_PERMITTED=0)

target_link_libraries(TractForm
    PRIVATE
        hba_plugin_host
        tf_warnings
        TractFormPresets
        juce::juce_audio_formats
        juce::juce_audio_utils
    PUBLIC
        hba_plugin_host_headers
        tf_core
        tf_engine
        tf_ui
        tf_ui_brand
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags)
