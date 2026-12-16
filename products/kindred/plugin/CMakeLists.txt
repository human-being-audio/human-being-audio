include("${PROJECT_SOURCE_DIR}/../../cmake/StudioProduct.cmake")
hba_product(kindred)

juce_add_binary_data(KindredData HEADER_NAME KindredData.h NAMESPACE KindredData
    SOURCES "${PROJECT_SOURCE_DIR}/models/Kindred.kdm"
            "${PROJECT_SOURCE_DIR}/brand/logo/kindred-logotype-on-dark.svg"
            "${PROJECT_SOURCE_DIR}/brand/icon/kindred-tile.svg"
            "${HBA_STUDIO_ROOT}/modules/visage-ui/fonts/Inter-Regular.ttf"
            "${HBA_STUDIO_ROOT}/modules/visage-ui/fonts/Inter-Medium.ttf"
            "${HBA_STUDIO_ROOT}/modules/visage-ui/fonts/Inter-SemiBold.ttf")

juce_add_plugin(Kindred
    PRODUCT_NAME "${HBA_name}"
    DESCRIPTION "Sample map and nearby sound browser"
    COMPANY_NAME "${HBA_publisher}"
    COMPANY_WEBSITE "${HBA_website}"
    BUNDLE_ID "${HBA_bundle}"
    PLUGIN_MANUFACTURER_CODE "${HBA_manufacturerCode}"
    PLUGIN_CODE "${HBA_pluginCode}"
    FORMATS VST3 AU Standalone ${HBA_aax_format}
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    VST3_CATEGORIES Instrument Sampler
    AU_MAIN_TYPE kAudioUnitType_MusicDevice
    AAX_CATEGORY AAX_ePlugInCategory_SWGenerators
    ICON_BIG "${PROJECT_SOURCE_DIR}/brand/icon/png/icon-1024.png"
    COPY_PLUGIN_AFTER_BUILD ${KD_INSTALL_PLUGIN})

target_sources(Kindred PRIVATE Processor.cpp Library.cpp Maps.cpp Browser.cpp ../ui/MapsPanel.cpp ../ui/Header.cpp ../ui/Guide.cpp ../ui/Stage.cpp ../ui/Field.cpp ../ui/Plot.cpp ../ui/Rail.cpp ../ui/Design.cpp ../ui/Symbols.cpp ../ui/Editor.cpp ../ui/KitPage.cpp ../ui/PadEdit.cpp)
target_sources(Kindred PRIVATE Favourites.cpp Listing.cpp ../ui/Legend.cpp ../ui/SoundList.cpp ../ui/SoundMenu.cpp
    ../ui/Card.cpp)
target_include_directories(Kindred PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}" "${PROJECT_SOURCE_DIR}/ui"
    "${HBA_STUDIO_ROOT}/modules/visage-ui/include" "${HBA_STUDIO_ROOT}/modules/plugin-host/core/include" "${HBA_STUDIO_ROOT}/modules/plugin-host/include")
target_include_directories(Kindred SYSTEM INTERFACE "${JUCE_SOURCE_DIR}/modules")
target_compile_definitions(Kindred PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_MODAL_LOOPS_PERMITTED=$<BOOL:${KD_BUILD_TESTS}>)
target_link_libraries(Kindred PRIVATE juce::juce_audio_utils juce::juce_cryptography
    PUBLIC KindredData hba_studio_ui kd_engine kd_core juce::juce_recommended_config_flags)
target_sources(Kindred PRIVATE KitFile.cpp "${HBA_STUDIO_ROOT}/modules/plugin-host/src/system_trash.cpp")
if(WIN32)
    target_link_libraries(Kindred PRIVATE ole32 shell32) # system_trash.cpp
endif()

# Local study builds may use the reviewed one-shots. Attach them to bundle targets before signing.
set(KD_STUDIO_KIT "" CACHE PATH "Kindred Studio sample directory")
function(kd_kit_resources)
    file(GLOB_RECURSE recordings CONFIGURE_DEPENDS "${KD_STUDIO_KIT}/*.wav")
    foreach(target IN ITEMS Kindred_Standalone Kindred_VST3 Kindred_AU Kindred_CLAP)
        juce_add_bundle_resources_directory(${target} "${KD_STUDIO_KIT}")
        # A change to bundle contents also has to rerun the POST_BUILD signature step.
        set_property(TARGET ${target} APPEND PROPERTY LINK_DEPENDS "${CMAKE_CURRENT_FUNCTION_LIST_FILE}" ${recordings})
    endforeach()
endfunction()
if(KD_STUDIO_KIT)
    get_filename_component(kit_name "${KD_STUDIO_KIT}" NAME)
    if(NOT APPLE OR NOT kit_name STREQUAL "Kindred Studio" OR NOT IS_DIRECTORY "${KD_STUDIO_KIT}")
        message(FATAL_ERROR "The local study requires the Kindred Studio folder and a macOS bundle build")
    endif()
    # The studio helpers declare CLAP after all other formats.
    cmake_language(DEFER CALL kd_kit_resources)
endif()
if(APPLE AND NOT CMAKE_GENERATOR STREQUAL "Xcode")
    add_custom_command(TARGET Kindred_Standalone POST_BUILD
        COMMAND "${CMAKE_COMMAND}" "-Dsrc=$<TARGET_BUNDLE_DIR:Kindred_Standalone>"
            -P "${JUCE_CMAKE_UTILS_DIR}/checkBundleSigning.cmake" VERBATIM)
endif()
