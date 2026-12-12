include("${PROJECT_SOURCE_DIR}/../../cmake/StudioProduct.cmake")
hba_product(datum)

juce_add_plugin(Datum
    PRODUCT_NAME "${HBA_name}"
    DESCRIPTION "Phase-locked neurofunk kick synthesizer with four sample-free pure-DSP cores, analytical pitch and amp splines, phase-native sculpting, and live Sub-Link sidechain alignment"
    COMPANY_NAME "${HBA_publisher}"
    COMPANY_WEBSITE "${HBA_website}"
    BUNDLE_ID "${HBA_bundle}"
    PLUGIN_MANUFACTURER_CODE "${HBA_manufacturerCode}"
    PLUGIN_CODE "${HBA_pluginCode}"
    FORMATS VST3 AU Standalone ${HBA_aax_format}
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    VST3_CATEGORIES Instrument Synth Drum
    AU_MAIN_TYPE kAudioUnitType_MusicDevice
    AAX_CATEGORY AAX_ePlugInCategory_SWGenerators
    ICON_BIG "${PROJECT_SOURCE_DIR}/brand/icon/png/icon-1024.png"
    COPY_PLUGIN_AFTER_BUILD ${DT_INSTALL_PLUGIN})

file(GLOB DT_PRESET_FILES CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/presets/*.json")
juce_add_binary_data(DatumPresets HEADER_NAME DatumPresetsData.h NAMESPACE DatumPresetsData
    SOURCES ${DT_PRESET_FILES})

target_sources(Datum PRIVATE
    src/ClickStore.cpp
    src/ClickStore.h
    src/PluginEditor.cpp
    src/PluginEditor.h
    src/PluginModel.cpp
    src/PluginModel.h
    src/PluginProcessor.cpp
    src/PluginProcessor.h
    src/Presets.cpp
    src/Presets.h
    src/Resampler.cpp
    src/Resampler.h
    src/StateStore.cpp
    src/StateStore.h
    src/Telemetry.h)

target_include_directories(Datum PUBLIC src)
target_include_directories(Datum SYSTEM INTERFACE "${JUCE_SOURCE_DIR}/modules")

target_compile_definitions(Datum PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_MODAL_LOOPS_PERMITTED=0)

target_link_libraries(Datum
    PRIVATE
        hba_plugin_host
        dt_warnings
        DatumPresets
        juce::juce_audio_formats
        juce::juce_audio_utils
    PUBLIC
        hba_plugin_host_headers
        dt_core
        dt_engine
        dt_ui
        dt_ui_brand
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags)
