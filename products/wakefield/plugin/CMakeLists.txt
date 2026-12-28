include("${PROJECT_SOURCE_DIR}/../../cmake/StudioProduct.cmake")
hba_product(wakefield)

juce_add_plugin(Wakefield
    PRODUCT_NAME "${HBA_name}"
    DESCRIPTION "GPU-compute 2D nonlinear wavefield, Mach-wake automation and moving-clamp acoustic continuum"
    COMPANY_NAME "${HBA_publisher}"
    COMPANY_WEBSITE "${HBA_website}"
    BUNDLE_ID "${HBA_bundle}"
    PLUGIN_MANUFACTURER_CODE "${HBA_manufacturerCode}"
    PLUGIN_CODE "${HBA_pluginCode}"
    FORMATS VST3 AU Standalone ${HBA_aax_format}
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    VST3_CATEGORIES Fx Spatial
    AU_MAIN_TYPE kAudioUnitType_MusicEffect
    AAX_CATEGORY AAX_ePlugInCategory_Reverb
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "Wakefield Standalone processes live audio input."
    ICON_BIG "${PROJECT_SOURCE_DIR}/brand/icon/png/icon-1024.png"
    COPY_PLUGIN_AFTER_BUILD ${WK_INSTALL_PLUGIN})

set_property(TARGET Wakefield PROPERTY HBA_CLAP_INFINITE_TAIL Freeze=1)

file(GLOB WK_PRESET_FILES CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/presets/*.json")
juce_add_binary_data(WakefieldPresets HEADER_NAME WakefieldPresetsData.h NAMESPACE WakefieldPresetsData SOURCES ${WK_PRESET_FILES})

target_sources(Wakefield PRIVATE
    src/PluginEditor.cpp
    src/PluginEditor.h
    src/PluginModel.cpp
    src/PluginModel.h
    src/PluginProcessor.cpp
    src/PluginProcessor.h
    src/Presets.cpp
    src/Presets.h
    src/RouteStore.h)
target_include_directories(Wakefield PUBLIC src)
target_include_directories(Wakefield SYSTEM INTERFACE "${JUCE_SOURCE_DIR}/modules")

target_compile_definitions(Wakefield PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_MODAL_LOOPS_PERMITTED=0)

target_link_libraries(Wakefield
    PRIVATE
        hba_plugin_host
        wk_warnings
        WakefieldPresets
        juce::juce_audio_utils
    PUBLIC
        hba_plugin_host_headers
        wk_core
        wk_engine
        wk_gpu_compute
        wk_ui
        wk_ui_brand
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags)
