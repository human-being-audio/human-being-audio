include("${PROJECT_SOURCE_DIR}/../../cmake/StudioProduct.cmake")
hba_product(subprint)

juce_add_plugin(Subprint
    PRODUCT_NAME "${HBA_name}"
    DESCRIPTION "Non-destructive resampling Reese and bass sculpting synthesizer with live multi-generation Strata and phase-locked mono sub"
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
    COPY_PLUGIN_AFTER_BUILD ${LN_INSTALL_PLUGIN})

file(GLOB LN_PRESET_FILES CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/presets/*.json")
juce_add_binary_data(SubprintPresets HEADER_NAME SubprintPresetsData.h NAMESPACE SubprintPresetsData
    SOURCES ${LN_PRESET_FILES})

target_sources(Subprint PRIVATE
    src/Analysis.cpp
    src/Analysis.h
    src/Matrix.cpp
    src/Matrix.h
    src/PluginEditor.cpp
    src/PluginEditor.h
    src/PluginModel.cpp
    src/PluginModel.h
    src/PluginProcessor.cpp
    src/PluginProcessor.h
    src/Presets.cpp
    src/Presets.h
    src/PrintStore.cpp
    src/PrintStore.h
    src/Resampler.cpp
    src/Resampler.h)

target_include_directories(Subprint PUBLIC src)
target_include_directories(Subprint SYSTEM INTERFACE "${JUCE_SOURCE_DIR}/modules")

target_compile_definitions(Subprint PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_MODAL_LOOPS_PERMITTED=0)

target_link_libraries(Subprint
    PRIVATE
        hba_plugin_host
        ln_warnings
        SubprintPresets
        juce::juce_audio_formats
        juce::juce_audio_utils
    PUBLIC
        hba_plugin_host_headers
        ln_core
        ln_engine
        ln_ui
        ln_ui_brand
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags)
