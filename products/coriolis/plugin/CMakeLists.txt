include("${PROJECT_SOURCE_DIR}/../../cmake/StudioProduct.cmake")
hba_product(coriolis)

juce_add_plugin(Coriolis
    PRODUCT_NAME "${HBA_name}"
    DESCRIPTION "4-node cross-feedback modulation, nonlinear resonance & live morphing space FX"
    COMPANY_NAME "${HBA_publisher}"
    COMPANY_WEBSITE "${HBA_website}"
    BUNDLE_ID "${HBA_bundle}"
    PLUGIN_MANUFACTURER_CODE "${HBA_manufacturerCode}"
    PLUGIN_CODE "${HBA_pluginCode}"
    FORMATS VST3 AU Standalone
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    VST3_CATEGORIES Fx Modulation Spatial
    AU_MAIN_TYPE kAudioUnitType_MusicEffect
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "Coriolis Standalone processes live audio input."
    ICON_BIG "${PROJECT_SOURCE_DIR}/brand/icon/png/icon-1024.png"
    COPY_PLUGIN_AFTER_BUILD ${CO_INSTALL_PLUGIN})

file(GLOB CO_PRESET_FILES CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/presets/*.json")
juce_add_binary_data(CoriolisPresets HEADER_NAME CoriolisPresetsData.h NAMESPACE CoriolisPresetsData SOURCES ${CO_PRESET_FILES})

target_sources(Coriolis PRIVATE
    src/Analysis.cpp
    src/Analysis.h
    src/Parameters.cpp
    src/Parameters.h
    src/PluginEditor.cpp
    src/PluginEditor.h
    src/PluginModel.cpp
    src/PluginModel.h
    src/PluginProcessor.cpp
    src/PluginProcessor.h
    src/Presets.cpp
    src/Presets.h
    src/RouteStore.h)
target_include_directories(Coriolis PUBLIC src)
target_include_directories(Coriolis SYSTEM INTERFACE "${JUCE_SOURCE_DIR}/modules")

target_compile_definitions(Coriolis PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_MODAL_LOOPS_PERMITTED=0)

target_link_libraries(Coriolis
    PRIVATE
        hba_plugin_host
        co_warnings
        CoriolisPresets
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        hba_studio_ui
        hba_plugin_host_headers
        co_core
        co_engine
        co_ui
        co_ui_brand
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags)
