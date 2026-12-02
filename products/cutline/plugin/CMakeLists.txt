include("${PROJECT_SOURCE_DIR}/../../cmake/StudioProduct.cmake")
hba_product(cutline)

juce_add_plugin(Cutline
    PRODUCT_NAME "${HBA_name}"
    DESCRIPTION "A drum sequencer whose grid is what plays, with a PLAY pad and a MIDI slicer"
    COMPANY_NAME "${HBA_publisher}"
    COMPANY_WEBSITE "${HBA_website}"
    BUNDLE_ID "${HBA_bundle}"
    PLUGIN_MANUFACTURER_CODE "${HBA_manufacturerCode}"
    PLUGIN_CODE "${HBA_pluginCode}"
    FORMATS VST3 AU Standalone
    IS_SYNTH TRUE
    IS_MIDI_EFFECT FALSE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT TRUE
    VST3_CATEGORIES Instrument Generator
    AU_MAIN_TYPE kAudioUnitType_MIDIProcessor
    ICON_BIG "${PROJECT_SOURCE_DIR}/brand/icon/png/icon-1024.png"
    COPY_PLUGIN_AFTER_BUILD ${CL_INSTALL_PLUGIN})

file(GLOB CL_PRESET_FILES CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/presets/*.json")
juce_add_binary_data(CutlinePresets HEADER_NAME CutlinePresetsData.h NAMESPACE CutlinePresetsData SOURCES ${CL_PRESET_FILES})
file(GLOB CL_LIBRARY_FILES CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/patterns/*.json" "${PROJECT_SOURCE_DIR}/fills/*.json")
juce_add_binary_data(CutlineLibrary HEADER_NAME CutlineLibraryData.h NAMESPACE CutlineLibraryData SOURCES ${CL_LIBRARY_FILES})

# Compile plugin sources once into Cutline (JUCE's SharedCode static archive)
# so tests link directly instead of recompiling plugin & JUCE.
target_sources(Cutline PRIVATE
    src/Library.cpp
    src/Library.h
    src/Matrix.cpp
    src/Matrix.h
    src/MidiExporter.cpp
    src/MidiExporter.h
    src/Parameters.cpp
    src/Parameters.h
    src/PatternStore.cpp
    src/PatternStore.h
    src/PluginEditor.cpp
    src/PluginEditor.h
    src/PluginModel.cpp
    src/PluginModel.h
    src/PluginProcessor.cpp
    src/PluginProcessor.h
    src/Presets.cpp
    src/Presets.h
    src/Telemetry.h)
target_include_directories(Cutline PUBLIC src)
target_include_directories(Cutline SYSTEM INTERFACE "${JUCE_SOURCE_DIR}/modules")

target_compile_definitions(Cutline PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_MODAL_LOOPS_PERMITTED=$<BOOL:${CL_BUILD_TESTS}>)

target_link_libraries(Cutline
    PRIVATE
        hba_plugin_host
        cl_warnings
        CutlinePresets
        CutlineLibrary
        juce::juce_audio_utils
    PUBLIC
        hba_studio_ui
        hba_plugin_host_headers
        cl_core
        cl_engine
        cl_ui
        cl_ui_brand
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags)
