include("${PROJECT_SOURCE_DIR}/../../cmake/StudioProduct.cmake")
hba_product(hatflux)

juce_add_plugin(Hatflux
    PRODUCT_NAME "${HBA_name}"
    DESCRIPTION "Physical and analog hi-hat, cymbal, granular shaker and polymetric micro-groove top-loop synth"
    COMPANY_NAME "${HBA_publisher}"
    COMPANY_WEBSITE "${HBA_website}"
    BUNDLE_ID "${HBA_bundle}"
    PLUGIN_MANUFACTURER_CODE "${HBA_manufacturerCode}"
    PLUGIN_CODE "${HBA_pluginCode}"
    FORMATS VST3 AU Standalone ${HBA_aax_format}
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    VST3_CATEGORIES Instrument Drum
    AU_MAIN_TYPE kAudioUnitType_MusicDevice
    AAX_CATEGORY AAX_ePlugInCategory_SWGenerators
    ICON_BIG "${PROJECT_SOURCE_DIR}/brand/icon/png/icon-1024.png"
    COPY_PLUGIN_AFTER_BUILD ${SS_INSTALL_PLUGIN})

set_property(TARGET Hatflux PROPERTY HBA_CLAP_INFINITE_TAIL "Groove Mode=Latch")

file(GLOB SS_PRESET_FILES CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/presets/*.json")
juce_add_binary_data(HatfluxPresets HEADER_NAME HatfluxPresetsData.h NAMESPACE HatfluxPresetsData
    SOURCES ${SS_PRESET_FILES})

target_sources(Hatflux PRIVATE
    src/Bouncer.cpp
    src/Bouncer.h
    src/GrooveStore.h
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

target_include_directories(Hatflux PUBLIC src)
target_include_directories(Hatflux SYSTEM INTERFACE "${JUCE_SOURCE_DIR}/modules")

target_compile_definitions(Hatflux PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_MODAL_LOOPS_PERMITTED=0)

target_link_libraries(Hatflux
    PRIVATE
        hba_plugin_host
        ss_warnings
        HatfluxPresets
        juce::juce_audio_formats
        juce::juce_audio_utils
    PUBLIC
        hba_plugin_host_headers
        ss_core
        ss_engine
        ss_ui
        ss_ui_brand
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags)
