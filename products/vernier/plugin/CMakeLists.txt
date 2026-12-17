include("${PROJECT_SOURCE_DIR}/../../cmake/StudioProduct.cmake")
hba_product(vernier)

juce_add_plugin(Vernier
    PRODUCT_NAME "${HBA_name}"
    DESCRIPTION "Twelve-voice sampler synthesizer with a vintage converter and a morphing z-plane filter"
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
    COPY_PLUGIN_AFTER_BUILD ${VN_INSTALL_PLUGIN})

file(GLOB VN_PRESET_FILES CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/presets/*.json")
juce_add_binary_data(VernierPresets HEADER_NAME VernierPresetsData.h NAMESPACE VernierPresetsData
    SOURCES ${VN_PRESET_FILES})

target_sources(Vernier PRIVATE
    src/Bouncer.cpp
    src/Bouncer.h
    src/PluginEditor.cpp
    src/PluginEditor.h
    src/PluginModel.cpp
    src/PluginModel.h
    src/PluginProcessor.cpp
    src/PluginProcessor.h
    src/Presets.cpp
    src/PartialState.h
    src/SampleStore.cpp
    src/Presets.h
    src/RouteStore.h
    src/Telemetry.h)

target_include_directories(Vernier PUBLIC src)
target_include_directories(Vernier SYSTEM INTERFACE "${JUCE_SOURCE_DIR}/modules")

target_compile_definitions(Vernier PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_MODAL_LOOPS_PERMITTED=0)

target_link_libraries(Vernier
    PRIVATE
        hba_plugin_host
        vn_warnings
        VernierPresets
        juce::juce_audio_formats
        juce::juce_audio_utils
    PUBLIC
        hba_plugin_host_headers
        vn_core
        vn_engine
        vn_ui
        vn_ui_brand
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags)
