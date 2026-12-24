include("${PROJECT_SOURCE_DIR}/../../cmake/StudioProduct.cmake")
hba_product(resolvent)

juce_add_plugin(Resolvent
    PRODUCT_NAME "${HBA_name}"
    DESCRIPTION "Phase-locked partial mover: every partial glides into the harmony you choose, echoes that resolve"
    COMPANY_NAME "${HBA_publisher}"
    COMPANY_WEBSITE "${HBA_website}"
    BUNDLE_ID "${HBA_bundle}"
    PLUGIN_MANUFACTURER_CODE "${HBA_manufacturerCode}"
    PLUGIN_CODE "${HBA_pluginCode}"
    FORMATS VST3 AU Standalone ${HBA_aax_format}
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    VST3_CATEGORIES Fx "Pitch Shift"
    AU_MAIN_TYPE kAudioUnitType_MusicEffect
    AAX_CATEGORY AAX_ePlugInCategory_PitchShift
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "Resolvent Standalone processes live audio input."
    ICON_BIG "${PROJECT_SOURCE_DIR}/brand/icon/png/icon-1024.png"
    COPY_PLUGIN_AFTER_BUILD ${CN_INSTALL_PLUGIN})

set_property(TARGET Resolvent PROPERTY HBA_CLAP_INFINITE_TAIL Hold=1 Audition=1)

file(GLOB CN_PRESET_FILES CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/presets/*.json")
juce_add_binary_data(ResolventPresets HEADER_NAME ResolventPresetsData.h NAMESPACE ResolventPresetsData SOURCES ${CN_PRESET_FILES})

target_sources(Resolvent PRIVATE
    src/PluginEditor.cpp
    src/PluginEditor.h
    src/PluginModel.cpp
    src/PluginModel.h
    src/PluginProcessor.cpp
    src/PluginProcessor.h
    src/Presets.cpp
    src/Presets.h
    src/RouteStore.h)
target_include_directories(Resolvent PUBLIC src)
target_include_directories(Resolvent SYSTEM INTERFACE "${JUCE_SOURCE_DIR}/modules")

target_compile_definitions(Resolvent PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_MODAL_LOOPS_PERMITTED=0)

target_link_libraries(Resolvent
    PRIVATE
        hba_plugin_host
        cn_warnings
        ResolventPresets
        juce::juce_audio_utils
    PUBLIC
        hba_plugin_host_headers
        cn_core
        cn_engine
        cn_ui
        cn_ui_brand
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags)
