include("${PROJECT_SOURCE_DIR}/../../cmake/StudioProduct.cmake")
hba_product(recoil)

juce_add_plugin(Recoil
    PRODUCT_NAME "${HBA_name}"
    DESCRIPTION "Closed-loop ballistic rhythm-to-pitch continuum instrument and break-to-tone FX"
    COMPANY_NAME "${HBA_publisher}"
    COMPANY_WEBSITE "${HBA_website}"
    BUNDLE_ID "${HBA_bundle}"
    PLUGIN_MANUFACTURER_CODE "${HBA_manufacturerCode}"
    PLUGIN_CODE "${HBA_pluginCode}"
    FORMATS VST3 AU Standalone
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    VST3_CATEGORIES Fx Modulation
    AU_MAIN_TYPE kAudioUnitType_MusicEffect
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "Recoil Standalone processes live audio input."
    ICON_BIG "${PROJECT_SOURCE_DIR}/brand/icon/png/icon-1024.png"
    COPY_PLUGIN_AFTER_BUILD ${RC_INSTALL_PLUGIN})

file(GLOB RC_PRESET_FILES CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/presets/*.json")
juce_add_binary_data(RecoilPresets HEADER_NAME RecoilPresetsData.h NAMESPACE RecoilPresetsData SOURCES ${RC_PRESET_FILES})

target_sources(Recoil PRIVATE
    src/Analysis.cpp
    src/Analysis.h
    src/Bouncer.cpp
    src/Bouncer.h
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
    src/RouteStore.h
    src/SampleStore.cpp
    src/SampleStore.h)
target_include_directories(Recoil PUBLIC src)
target_include_directories(Recoil SYSTEM INTERFACE "${JUCE_SOURCE_DIR}/modules")

target_compile_definitions(Recoil PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_MODAL_LOOPS_PERMITTED=0)

target_link_libraries(Recoil
    PRIVATE
        hba_plugin_host
        rc_warnings
        RecoilPresets
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        hba_studio_ui
        hba_plugin_host_headers
        rc_core
        rc_engine
        rc_ui
        rc_ui_brand
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags)
