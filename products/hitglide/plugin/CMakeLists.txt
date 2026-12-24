include("${PROJECT_SOURCE_DIR}/../../cmake/StudioProduct.cmake")
hba_product(hitglide)

juce_add_plugin(Hitglide
    PRODUCT_NAME "${HBA_name}"
    DESCRIPTION "Closed-loop ballistic rhythm-to-pitch continuum instrument and break-to-tone FX"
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
    AAX_CATEGORY AAX_ePlugInCategory_Effect
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "Hitglide Standalone processes live audio input."
    ICON_BIG "${PROJECT_SOURCE_DIR}/brand/icon/png/icon-1024.png"
    COPY_PLUGIN_AFTER_BUILD ${RC_INSTALL_PLUGIN})

set_property(TARGET Hitglide PROPERTY HBA_CLAP_FINITE_TAIL "Trigger=Perform")
set_property(TARGET Hitglide PROPERTY HBA_CLAP_INFINITE_TAIL "Trigger=Auto Bar" "Fire Phrase=1"
    "Latch Phrase=1")

file(GLOB RC_PRESET_FILES CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/presets/*.json")
juce_add_binary_data(HitglidePresets HEADER_NAME HitglidePresetsData.h NAMESPACE HitglidePresetsData SOURCES ${RC_PRESET_FILES})

target_sources(Hitglide PRIVATE
    src/Bouncer.cpp
    src/Bouncer.h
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
target_include_directories(Hitglide PUBLIC src)
target_include_directories(Hitglide SYSTEM INTERFACE "${JUCE_SOURCE_DIR}/modules")

target_compile_definitions(Hitglide PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_MODAL_LOOPS_PERMITTED=0)

target_link_libraries(Hitglide
    PRIVATE
        hba_plugin_host
        rc_warnings
        HitglidePresets
        juce::juce_audio_utils
    PUBLIC
        hba_plugin_host_headers
        rc_core
        rc_engine
        rc_ui
        rc_ui_brand
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags)
