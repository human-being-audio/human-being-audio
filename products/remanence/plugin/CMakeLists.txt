include("${PROJECT_SOURCE_DIR}/../../cmake/StudioProduct.cmake")
hba_product(remanence)

juce_add_plugin(Remanence
    PRODUCT_NAME "${HBA_name}"
    DESCRIPTION "Physical Jiles-Atherton ferromagnetic WDF magnetic tape machine & 4-head dub echo matrix"
    COMPANY_NAME "${HBA_publisher}"
    COMPANY_WEBSITE "${HBA_website}"
    BUNDLE_ID "${HBA_bundle}"
    PLUGIN_MANUFACTURER_CODE "${HBA_manufacturerCode}"
    PLUGIN_CODE "${HBA_pluginCode}"
    FORMATS VST3 AU Standalone
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    VST3_CATEGORIES Fx Delay
    AU_MAIN_TYPE kAudioUnitType_MusicEffect
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "Remanence Standalone processes live audio input."
    ICON_BIG "${PROJECT_SOURCE_DIR}/brand/icon/png/icon-1024.png"
    COPY_PLUGIN_AFTER_BUILD ${RM_INSTALL_PLUGIN})

file(GLOB RM_PRESET_FILES CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/presets/*.json")
juce_add_binary_data(RemanencePresets HEADER_NAME RemanencePresetsData.h NAMESPACE RemanencePresetsData SOURCES ${RM_PRESET_FILES})

target_sources(Remanence PRIVATE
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
target_include_directories(Remanence PUBLIC src)
target_include_directories(Remanence SYSTEM INTERFACE "${JUCE_SOURCE_DIR}/modules")

target_compile_definitions(Remanence PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_MODAL_LOOPS_PERMITTED=0)

target_link_libraries(Remanence
    PRIVATE
        hba_plugin_host
        rm_warnings
        RemanencePresets
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        hba_studio_ui
        hba_plugin_host_headers
        rm_core
        rm_engine
        rm_ui
        rm_ui_brand
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags)
