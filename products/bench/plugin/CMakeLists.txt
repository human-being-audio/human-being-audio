include("${PROJECT_SOURCE_DIR}/../../cmake/StudioProduct.cmake")
hba_product(bench)

juce_add_plugin(Bench
    PRODUCT_NAME "${HBA_name}"
    DESCRIPTION "Phase-Coherent 3-Way STN + Multiband Modular FX Workstation & Drawable LUT-ADAA2 Lab"
    COMPANY_NAME "${HBA_publisher}"
    COMPANY_WEBSITE "${HBA_website}"
    BUNDLE_ID "${HBA_bundle}"
    PLUGIN_MANUFACTURER_CODE "${HBA_manufacturerCode}"
    PLUGIN_CODE "${HBA_pluginCode}"
    FORMATS VST3 AU Standalone
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    VST3_CATEGORIES Fx Distortion
    AU_MAIN_TYPE kAudioUnitType_MusicEffect
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "Bench Standalone processes live audio input."
    ICON_BIG "${PROJECT_SOURCE_DIR}/brand/icon/png/icon-1024.png"
    COPY_PLUGIN_AFTER_BUILD ${BN_INSTALL_PLUGIN})

file(GLOB BN_PRESET_FILES CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/presets/*.json")
juce_add_binary_data(BenchPresets HEADER_NAME BenchPresetsData.h NAMESPACE BenchPresetsData SOURCES ${BN_PRESET_FILES})

target_sources(Bench PRIVATE
    src/Exporter.cpp
    src/Exporter.h
    src/Logotype.h
    src/Matrix.cpp
    src/Matrix.h
    src/Parameters.cpp
    src/Parameters.h
    src/PluginEditor.cpp
    src/PluginEditor.h
    src/PluginModel.cpp
    src/PluginModel.h
    src/PluginProcessor.cpp
    src/PluginProcessor.h
    src/Presets.cpp
    src/Presets.h)

target_include_directories(Bench PUBLIC src)
target_include_directories(Bench SYSTEM INTERFACE "${JUCE_SOURCE_DIR}/modules")

target_compile_definitions(Bench PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_MODAL_LOOPS_PERMITTED=0)

target_link_libraries(Bench
    PRIVATE
        hba_plugin_host
        bn_warnings
        BenchPresets
        juce::juce_audio_utils
    PUBLIC
        hba_studio_ui
        hba_plugin_host_headers
        bn_core
        bn_engine
        bn_ui
        bn_ui_brand
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags)
