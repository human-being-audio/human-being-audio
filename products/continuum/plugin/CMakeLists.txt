include("${PROJECT_SOURCE_DIR}/../../cmake/StudioProduct.cmake")
hba_product(continuum)

juce_add_plugin(Continuum
    PRODUCT_NAME "${HBA_name}"
    DESCRIPTION "Reassigned Optimal Transport, Concatenative Convolution & Giant-FFT Time-Sculpture FX"
    COMPANY_NAME "${HBA_publisher}"
    COMPANY_WEBSITE "${HBA_website}"
    BUNDLE_ID "${HBA_bundle}"
    PLUGIN_MANUFACTURER_CODE "${HBA_manufacturerCode}"
    PLUGIN_CODE "${HBA_pluginCode}"
    FORMATS VST3 AU Standalone
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    VST3_CATEGORIES Fx Spectral
    AU_MAIN_TYPE kAudioUnitType_MusicEffect
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "Continuum Standalone processes live audio input."
    ICON_BIG "${PROJECT_SOURCE_DIR}/brand/icon/png/icon-1024.png"
    COPY_PLUGIN_AFTER_BUILD ${CN_INSTALL_PLUGIN})

file(GLOB CN_PRESET_FILES CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/presets/*.json")
juce_add_binary_data(ContinuumPresets HEADER_NAME ContinuumPresetsData.h NAMESPACE ContinuumPresetsData SOURCES ${CN_PRESET_FILES})

target_sources(Continuum PRIVATE
    src/Exporter.cpp
    src/Exporter.h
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
    src/Presets.h
    src/SculptStore.cpp
    src/SculptStore.h)

target_include_directories(Continuum PUBLIC src)
target_include_directories(Continuum SYSTEM INTERFACE "${JUCE_SOURCE_DIR}/modules")

target_compile_definitions(Continuum PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_MODAL_LOOPS_PERMITTED=0)

target_link_libraries(Continuum
    PRIVATE
        hba_plugin_host
        cn_warnings
        ContinuumPresets
        juce::juce_audio_utils
    PUBLIC
        hba_studio_ui
        hba_plugin_host_headers
        cn_core
        cn_engine
        cn_ui
        cn_ui_brand
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags)
