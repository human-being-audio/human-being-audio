include("${PROJECT_SOURCE_DIR}/../../cmake/StudioProduct.cmake")
hba_product(stage)

juce_add_plugin(Stage
    PRODUCT_NAME "${HBA_name}"
    DESCRIPTION "Plays visuals from a track: its notes, its sound and eight scene controls, sent to the Stage Screen"
    COMPANY_NAME "${HBA_publisher}"
    COMPANY_WEBSITE "${HBA_website}"
    BUNDLE_ID "${HBA_bundle}"
    PLUGIN_MANUFACTURER_CODE "${HBA_manufacturerCode}"
    PLUGIN_CODE "${HBA_pluginCode}"
    FORMATS VST3 AU Standalone ${HBA_aax_format}
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    VST3_CATEGORIES Instrument Tools
    AU_MAIN_TYPE kAudioUnitType_MusicDevice
    AAX_CATEGORY AAX_ePlugInCategory_SWGenerators
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "Stage Standalone listens to live audio input to move visuals."
    ICON_BIG "${PROJECT_SOURCE_DIR}/brand/icon/png/icon-1024.png"
    COPY_PLUGIN_AFTER_BUILD ${ST_INSTALL_PLUGIN})

file(GLOB ST_PRESET_FILES CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/presets/*.json")
juce_add_binary_data(StagePresets HEADER_NAME StagePresetsData.h NAMESPACE StagePresetsData SOURCES ${ST_PRESET_FILES})

# Compile plugin sources once into Stage (JUCE's SharedCode static archive)
# so tests link directly instead of recompiling plugin & JUCE.
target_sources(Stage PRIVATE
    src/BlockSender.h
    src/PluginEditor.cpp
    src/PluginEditor.h
    src/PluginEntry.cpp
    src/PluginModel.cpp
    src/PluginModel.h
    src/PluginProcessor.cpp
    src/PluginProcessor.h
    src/Presets.cpp
    src/Presets.h
    src/RouteStore.h
    src/ScreenLink.cpp
    src/ScreenLink.h)

target_include_directories(Stage PUBLIC src)
target_include_directories(Stage SYSTEM INTERFACE "${JUCE_SOURCE_DIR}/modules")

target_compile_definitions(Stage PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_MODAL_LOOPS_PERMITTED=0)

target_link_libraries(Stage
    PRIVATE
        hba_plugin_host
        st_warnings
        StagePresets
        juce::juce_audio_utils
    PUBLIC
        hba_plugin_host_headers
        st_core
        st_engine
        st_ui
        st_ui_brand
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags)
