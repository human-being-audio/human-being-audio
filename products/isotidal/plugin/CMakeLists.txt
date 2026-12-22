include("${PROJECT_SOURCE_DIR}/../../cmake/StudioProduct.cmake")
hba_product(isotidal)

juce_add_plugin(Isotidal
    PRODUCT_NAME "${HBA_name}"
    DESCRIPTION "Spectral fluid synthesizer with audio and image resynthesis"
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
    COPY_PLUGIN_AFTER_BUILD ${SO_INSTALL_PLUGIN})

# Let the wrapper deliver events at their sample offsets within a host buffer.
set_property(TARGET Isotidal PROPERTY HBA_CLAP_EVENT_RESOLUTION 1)

file(GLOB SO_PRESET_FILES CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/presets/*.json")
juce_add_binary_data(IsotidalPresets HEADER_NAME IsotidalPresetsData.h NAMESPACE IsotidalPresetsData
    SOURCES ${SO_PRESET_FILES})

target_sources(Isotidal PRIVATE
    src/ImageLoader.cpp
    src/ImageLoader.h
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

target_include_directories(Isotidal PUBLIC src)
target_include_directories(Isotidal SYSTEM INTERFACE "${JUCE_SOURCE_DIR}/modules")

target_compile_definitions(Isotidal PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_MODAL_LOOPS_PERMITTED=0)

target_link_libraries(Isotidal
    PRIVATE
        hba_plugin_host
        so_warnings
        IsotidalPresets
        juce::juce_audio_formats
        juce::juce_audio_utils
    PUBLIC
        hba_plugin_host_headers
        so_core
        so_engine
        so_ui
        so_ui_brand
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags)
