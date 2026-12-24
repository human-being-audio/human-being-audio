include("${PROJECT_SOURCE_DIR}/../../cmake/StudioProduct.cmake")
hba_product(sendust)

juce_add_plugin(Sendust
    PRODUCT_NAME "${HBA_name}"
    DESCRIPTION "Physical Jiles-Atherton ferromagnetic WDF magnetic tape machine & 4-head dub echo matrix"
    COMPANY_NAME "${HBA_publisher}"
    COMPANY_WEBSITE "${HBA_website}"
    BUNDLE_ID "${HBA_bundle}"
    PLUGIN_MANUFACTURER_CODE "${HBA_manufacturerCode}"
    PLUGIN_CODE "${HBA_pluginCode}"
    FORMATS VST3 AU Standalone ${HBA_aax_format}
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    VST3_CATEGORIES Fx Delay
    AU_MAIN_TYPE kAudioUnitType_MusicEffect
    AAX_CATEGORY AAX_ePlugInCategory_Delay
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "Sendust Standalone processes live audio input."
    ICON_BIG "${PROJECT_SOURCE_DIR}/brand/icon/png/icon-1024.png"
    COPY_PLUGIN_AFTER_BUILD ${RM_INSTALL_PLUGIN})

set_property(TARGET Sendust PROPERTY HBA_CLAP_FINITE_TAIL "Feedback=0,Dub Resonance=0,Dub Cutoff=0,Loop HPF=1")
set_property(TARGET Sendust PROPERTY HBA_CLAP_INFINITE_TAIL Sound-on-Sound=1 "MIDI Door=Freeze"
    "Feedback=1,Dub Cutoff=1,Loop HPF=0")

file(GLOB RM_PRESET_FILES CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/presets/*.json")
juce_add_binary_data(SendustPresets HEADER_NAME SendustPresetsData.h NAMESPACE SendustPresetsData SOURCES ${RM_PRESET_FILES})

target_sources(Sendust PRIVATE
    src/PluginEditor.cpp
    src/PluginEditor.h
    src/PluginModel.cpp
    src/PluginModel.h
    src/PluginProcessor.cpp
    src/PluginProcessor.h
    src/Presets.cpp
    src/Presets.h
    src/RouteStore.h)
target_include_directories(Sendust PUBLIC src)
target_include_directories(Sendust SYSTEM INTERFACE "${JUCE_SOURCE_DIR}/modules")

target_compile_definitions(Sendust PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_MODAL_LOOPS_PERMITTED=0)

target_link_libraries(Sendust
    PRIVATE
        hba_plugin_host
        rm_warnings
        SendustPresets
        juce::juce_audio_utils
    PUBLIC
        hba_plugin_host_headers
        rm_core
        rm_engine
        rm_ui
        rm_ui_brand
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags)
