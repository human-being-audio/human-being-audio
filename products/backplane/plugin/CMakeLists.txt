include("${PROJECT_SOURCE_DIR}/../../cmake/StudioProduct.cmake")
hba_product(backplane)

juce_add_plugin(Backplane
    PRODUCT_NAME "${HBA_name}"
    DESCRIPTION "Phase-Coherent 3-Way STN + Multiband Modular FX Workstation & Drawable LUT-ADAA2 Lab"
    COMPANY_NAME "${HBA_publisher}"
    COMPANY_WEBSITE "${HBA_website}"
    BUNDLE_ID "${HBA_bundle}"
    PLUGIN_MANUFACTURER_CODE "${HBA_manufacturerCode}"
    PLUGIN_CODE "${HBA_pluginCode}"
    FORMATS VST3 AU Standalone ${HBA_aax_format}
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    VST3_CATEGORIES Fx Distortion
    AU_MAIN_TYPE kAudioUnitType_MusicEffect
    AAX_CATEGORY AAX_ePlugInCategory_Harmonic
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "Backplane Standalone processes live audio input."
    ICON_BIG "${PROJECT_SOURCE_DIR}/brand/icon/png/icon-1024.png"
    COPY_PLUGIN_AFTER_BUILD ${BN_INSTALL_PLUGIN})

set_property(TARGET Backplane PROPERTY HBA_CLAP_TAIL_STATE_TEST bn_plugin_tests)
set_property(TARGET Backplane PROPERTY HBA_CLAP_INFINITE_TAIL Audition=1 "Bus Feedback=1")

file(GLOB BN_PRESET_FILES CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/presets/*.json")
juce_add_binary_data(BackplanePresets HEADER_NAME BackplanePresetsData.h NAMESPACE BackplanePresetsData SOURCES ${BN_PRESET_FILES})

target_sources(Backplane PRIVATE
    src/Exporter.cpp
    src/Exporter.h
    src/Logotype.h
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

target_include_directories(Backplane PUBLIC src)
target_include_directories(Backplane SYSTEM INTERFACE "${JUCE_SOURCE_DIR}/modules")

target_compile_definitions(Backplane PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_MODAL_LOOPS_PERMITTED=0)

target_link_libraries(Backplane
    PRIVATE
        hba_plugin_host
        bn_warnings
        BackplanePresets
        juce::juce_audio_utils
    PUBLIC
        hba_plugin_host_headers
        bn_core
        bn_engine
        bn_ui
        bn_ui_brand
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags)
