include("${PROJECT_SOURCE_DIR}/../../cmake/StudioProduct.cmake")
hba_product(crestline)

juce_add_plugin(Crestline
    PRODUCT_NAME "${HBA_name}"
    DESCRIPTION "Dispersive chirp peak reduction, phase-coherent OTT, and 24-band Bark perceptual clipping"
    COMPANY_NAME "${HBA_publisher}"
    COMPANY_WEBSITE "${HBA_website}"
    BUNDLE_ID "${HBA_bundle}"
    PLUGIN_MANUFACTURER_CODE "${HBA_manufacturerCode}"
    PLUGIN_CODE "${HBA_pluginCode}"
    FORMATS VST3 AU Standalone
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    VST3_CATEGORIES Fx Dynamics
    AU_MAIN_TYPE kAudioUnitType_MusicEffect
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "Crestline Standalone processes live audio input."
    ICON_BIG "${PROJECT_SOURCE_DIR}/brand/icon/png/icon-1024.png"
    COPY_PLUGIN_AFTER_BUILD ${CR_INSTALL_PLUGIN})

file(GLOB CR_PRESET_FILES CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/presets/*.json")
juce_add_binary_data(CrestlinePresets HEADER_NAME CrestlinePresetsData.h NAMESPACE CrestlinePresetsData SOURCES ${CR_PRESET_FILES})

target_sources(Crestline PRIVATE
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
target_include_directories(Crestline PUBLIC src)
target_include_directories(Crestline SYSTEM INTERFACE "${JUCE_SOURCE_DIR}/modules")

target_compile_definitions(Crestline PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_MODAL_LOOPS_PERMITTED=0)

target_link_libraries(Crestline
    PRIVATE
        hba_plugin_host
        cr_warnings
        CrestlinePresets
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        hba_studio_ui
        hba_plugin_host_headers
        cr_core
        cr_engine
        cr_ui
        cr_ui_brand
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags)
