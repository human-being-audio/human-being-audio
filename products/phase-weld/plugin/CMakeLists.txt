include("${PROJECT_SOURCE_DIR}/../../cmake/StudioProduct.cmake")
hba_product(phase-weld)

juce_add_plugin(PhaseWeld
    PRODUCT_NAME "${HBA_name}"
    DESCRIPTION "Cross-Track Acoustic Force-Field: 24-Band Bark Spectral Parting, 0-Degree Kick-Sub Phase Lock, and Sympathetic Magnet"
    COMPANY_NAME "${HBA_publisher}"
    COMPANY_WEBSITE "${HBA_website}"
    BUNDLE_ID "${HBA_bundle}"
    PLUGIN_MANUFACTURER_CODE "${HBA_manufacturerCode}"
    PLUGIN_CODE "${HBA_pluginCode}"
    FORMATS VST3 AU Standalone ${HBA_aax_format}
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    VST3_CATEGORIES Fx Dynamics
    AU_MAIN_TYPE kAudioUnitType_MusicEffect
    AAX_CATEGORY AAX_ePlugInCategory_Dynamics AAX_ePlugInCategory_SoundField
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "Phase Weld Standalone processes live audio input."
    ICON_BIG "${PROJECT_SOURCE_DIR}/brand/icon/png/icon-1024.png"
    COPY_PLUGIN_AFTER_BUILD ${CD_INSTALL_PLUGIN})

set_property(TARGET PhaseWeld PROPERTY HBA_CLAP_INFINITE_TAIL Audition=1 "Trigger=Peer 1,Monitor Key=1")

file(GLOB CD_PRESET_FILES CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/presets/*.json")
juce_add_binary_data(PhaseWeldPresets HEADER_NAME PhaseWeldPresetsData.h NAMESPACE PhaseWeldPresetsData SOURCES ${CD_PRESET_FILES})

target_sources(PhaseWeld PRIVATE
    src/Exporter.cpp
    src/Exporter.h
    src/Matrix.cpp
    src/Matrix.h
    src/PluginEditor.cpp
    src/PluginEditor.h
    src/PluginModel.cpp
    src/PluginModel.h
    src/PluginProcessor.cpp
    src/PluginProcessor.h
    src/Presets.cpp
    src/Presets.h)

target_include_directories(PhaseWeld PUBLIC src)
target_include_directories(PhaseWeld SYSTEM INTERFACE "${JUCE_SOURCE_DIR}/modules")

target_compile_definitions(PhaseWeld PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_MODAL_LOOPS_PERMITTED=0)

target_link_libraries(PhaseWeld
    PRIVATE
        hba_plugin_host
        cd_warnings
        PhaseWeldPresets
        juce::juce_audio_utils
    PUBLIC
        hba_plugin_host_headers
        cd_core
        cd_engine
        cd_ui
        cd_ui_brand
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags)
