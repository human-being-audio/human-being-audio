include("${PROJECT_SOURCE_DIR}/../../cmake/StudioProduct.cmake")
hba_product(apside)

juce_add_plugin(Apside
    PRODUCT_NAME "${HBA_name}"
    DESCRIPTION "4D limit-cycle & neural Jawari curved-bridge polyphonic synthesizer"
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
    COPY_PLUGIN_AFTER_BUILD ${APS_INSTALL_PLUGIN})

file(GLOB APS_PRESET_FILES CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/presets/*.json")
juce_add_binary_data(ApsidePresets HEADER_NAME ApsidePresetsData.h NAMESPACE ApsidePresetsData
    SOURCES ${APS_PRESET_FILES})

target_sources(Apside PRIVATE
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

target_include_directories(Apside PUBLIC src)
target_include_directories(Apside SYSTEM INTERFACE "${JUCE_SOURCE_DIR}/modules")

target_compile_definitions(Apside PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_MODAL_LOOPS_PERMITTED=0)

target_link_libraries(Apside
    PRIVATE
        hba_plugin_host
        aps_warnings
        ApsidePresets
        juce::juce_audio_formats
        juce::juce_audio_utils
    PUBLIC
        hba_plugin_host_headers
        aps_core
        aps_engine
        aps_ui
        aps_ui_brand
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags)
