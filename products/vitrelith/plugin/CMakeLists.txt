include("${PROJECT_SOURCE_DIR}/../../cmake/StudioProduct.cmake")
hba_product(vitrelith)

juce_add_plugin(Vitrelith
    PRODUCT_NAME "${HBA_name}"
    DESCRIPTION "Physical-modeling, VPM, and formant-exciter polyphonic synthesizer"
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
    COPY_PLUGIN_AFTER_BUILD ${VT_INSTALL_PLUGIN})

file(GLOB VT_PRESET_FILES CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/presets/*.json")
juce_add_binary_data(VitrelithPresets HEADER_NAME VitrelithPresetsData.h NAMESPACE VitrelithPresetsData
    SOURCES ${VT_PRESET_FILES})

target_sources(Vitrelith PRIVATE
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

target_include_directories(Vitrelith PUBLIC src)
target_include_directories(Vitrelith SYSTEM INTERFACE "${JUCE_SOURCE_DIR}/modules")

target_compile_definitions(Vitrelith PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_MODAL_LOOPS_PERMITTED=0)

target_link_libraries(Vitrelith
    PRIVATE
        hba_plugin_host
        vt_warnings
        VitrelithPresets
        juce::juce_audio_formats
        juce::juce_audio_utils
    PUBLIC
        hba_plugin_host_headers
        vt_core
        vt_engine
        vt_ui
        vt_ui_brand
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags)
