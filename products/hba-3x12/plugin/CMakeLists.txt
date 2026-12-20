include("${PROJECT_SOURCE_DIR}/../../cmake/StudioProduct.cmake")
hba_product(hba-3x12)

juce_add_plugin(HBA3X12
    PRODUCT_NAME "${HBA_name}"
    DESCRIPTION "Additive synthesizer with bar-synchronised harmonic beating"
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
    COPY_PLUGIN_AFTER_BUILD ${HX_INSTALL_PLUGIN})

file(GLOB HX_PRESET_FILES CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/presets/*.json")
juce_add_binary_data(HBA3X12Presets HEADER_NAME HBA3X12PresetsData.h NAMESPACE HBA3X12PresetsData
    SOURCES ${HX_PRESET_FILES})

target_sources(HBA3X12 PRIVATE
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

target_include_directories(HBA3X12 PUBLIC src)
target_include_directories(HBA3X12 SYSTEM INTERFACE "${JUCE_SOURCE_DIR}/modules")

target_compile_definitions(HBA3X12 PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_MODAL_LOOPS_PERMITTED=0)

target_link_libraries(HBA3X12
    PRIVATE
        hba_plugin_host
        hx_warnings
        HBA3X12Presets
        juce::juce_audio_formats
        juce::juce_audio_utils
    PUBLIC
        hba_plugin_host_headers
        hx_core
        hx_engine
        hx_ui
        hx_ui_brand
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags)
