# Stage Sound goes last on the main track, where no host puts an instrument: it passes the mix through and sends it to
# the Screen, so a take has the song's real sound. It has nothing to set and no app of its own.
include("${PROJECT_SOURCE_DIR}/../../cmake/StudioProduct.cmake")
hba_companion(stage StageSound)
juce_add_plugin(StageSound
    PRODUCT_NAME "${HBA_companion_name}"
    DESCRIPTION "Sends the song's sound to the Stage Screen and passes it through untouched"
    COMPANY_NAME "${HBA_publisher}"
    COMPANY_WEBSITE "${HBA_website}"
    BUNDLE_ID "${HBA_companion_bundle}"
    PLUGIN_MANUFACTURER_CODE "${HBA_manufacturerCode}"
    PLUGIN_CODE "${HBA_companion_pluginCode}"
    FORMATS VST3 AU ${HBA_aax_format}
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    VST3_CATEGORIES Fx Tools
    AU_MAIN_TYPE kAudioUnitType_Effect
    AAX_CATEGORY AAX_ePlugInCategory_Effect
    ICON_BIG "${PROJECT_SOURCE_DIR}/brand/icon/png/icon-1024.png"
    COPY_PLUGIN_AFTER_BUILD ${ST_INSTALL_PLUGIN})
target_sources(StageSound PRIVATE
    ../plugin/src/BlockSender.h
    ../plugin/src/ScreenLink.cpp
    ../plugin/src/ScreenLink.h
    src/SoundEntry.cpp
    src/SoundProcessor.cpp
    src/SoundProcessor.h)
target_include_directories(StageSound PUBLIC src ../plugin/src)
target_include_directories(StageSound SYSTEM INTERFACE "${JUCE_SOURCE_DIR}/modules")

target_compile_definitions(StageSound PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_MODAL_LOOPS_PERMITTED=0)

target_link_libraries(StageSound
    PRIVATE
        hba_plugin_host
        st_warnings
        juce::juce_audio_utils
    PUBLIC
        hba_plugin_host_headers
        st_core
        st_engine
        st_ui_brand
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags)
