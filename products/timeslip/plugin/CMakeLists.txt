include("${PROJECT_SOURCE_DIR}/../../cmake/StudioProduct.cmake")
hba_product(timeslip)

juce_add_plugin(Timeslip
    PRODUCT_NAME "${HBA_name}"
    DESCRIPTION "Multiband elastic and tape time-shaper, coupled fader gate, stereo time-slip and 12-slot live performance instrument"
    COMPANY_NAME "${HBA_publisher}"
    COMPANY_WEBSITE "${HBA_website}"
    BUNDLE_ID "${HBA_bundle}"
    PLUGIN_MANUFACTURER_CODE "${HBA_manufacturerCode}"
    PLUGIN_CODE "${HBA_pluginCode}"
    FORMATS VST3 AU Standalone ${HBA_aax_format}
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    VST3_CATEGORIES Fx Modulation
    AU_MAIN_TYPE kAudioUnitType_MusicEffect
    AAX_CATEGORY AAX_ePlugInCategory_Modulation
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "Timeslip Standalone processes live audio input."
    ICON_BIG "${PROJECT_SOURCE_DIR}/brand/icon/png/icon-1024.png"
    COPY_PLUGIN_AFTER_BUILD ${TL_INSTALL_PLUGIN})

set_property(TARGET Timeslip PROPERTY HBA_CLAP_INFINITE_TAIL
    "Filter On=1,Filter Model=Ladder 24,Resonance=1")

file(GLOB TL_PRESET_FILES CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/presets/*.json")
juce_add_binary_data(TimeslipPresets HEADER_NAME TimeslipPresetsData.h NAMESPACE TimeslipPresetsData SOURCES ${TL_PRESET_FILES})

target_sources(Timeslip PRIVATE
    src/PluginEditor.cpp
    src/PluginEditor.h
    src/PluginModel.cpp
    src/PluginModel.h
    src/PluginProcessor.cpp
    src/PluginProcessor.h
    src/Presets.cpp
    src/Presets.h
    src/RouteStore.h
    src/SlotStore.h)
target_include_directories(Timeslip PUBLIC src)
target_include_directories(Timeslip SYSTEM INTERFACE "${JUCE_SOURCE_DIR}/modules")

target_compile_definitions(Timeslip PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_MODAL_LOOPS_PERMITTED=0)

target_link_libraries(Timeslip
    PRIVATE
        hba_plugin_host
        tl_warnings
        TimeslipPresets
        juce::juce_audio_utils
    PUBLIC
        hba_plugin_host_headers
        tl_core
        tl_engine
        tl_ui
        tl_ui_brand
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags)
