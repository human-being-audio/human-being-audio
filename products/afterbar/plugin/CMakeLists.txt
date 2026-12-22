include("${PROJECT_SOURCE_DIR}/../../cmake/StudioProduct.cmake")
hba_product(afterbar)

juce_add_binary_data(AfterbarArt HEADER_NAME AfterbarArt.h NAMESPACE AfterbarArt
    SOURCES "${HBA_STUDIO_ROOT}/modules/visage-ui/fonts/Inter-Regular.ttf"
            "${HBA_STUDIO_ROOT}/modules/visage-ui/fonts/Inter-SemiBold.ttf"
            "${PROJECT_SOURCE_DIR}/brand/icon/afterbar-tile.svg")

juce_add_plugin(Afterbar
    PRODUCT_NAME "${HBA_name}"
    COMPANY_NAME "${HBA_publisher}"
    COMPANY_WEBSITE "${HBA_website}"
    BUNDLE_ID "${HBA_bundle}"
    PLUGIN_MANUFACTURER_CODE "${HBA_manufacturerCode}"
    PLUGIN_CODE "${HBA_pluginCode}"
    FORMATS VST3 AU Standalone ${HBA_aax_format}
    AU_MAIN_TYPE kAudioUnitType_MusicEffect
    AAX_CATEGORY AAX_ePlugInCategory_Effect
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT TRUE
    VST3_CATEGORIES Fx Tools
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "Afterbar records the input you choose, for phrases and instrument prints."
    ICON_BIG "${PROJECT_SOURCE_DIR}/brand/icon/png/icon-1024.png"
    COPY_PLUGIN_AFTER_BUILD ${AB_INSTALL_PLUGIN})
target_sources(Afterbar PRIVATE ${PROJECT_SOURCE_DIR}/Processor.cpp ${PROJECT_SOURCE_DIR}/Editor.cpp ${PROJECT_SOURCE_DIR}/Score.cpp ${PROJECT_SOURCE_DIR}/Response.cpp ${PROJECT_SOURCE_DIR}/Compose.cpp ${PROJECT_SOURCE_DIR}/Studio.cpp ${PROJECT_SOURCE_DIR}/Media.cpp)
if(APPLE)
    enable_language(OBJCXX)
    target_sources(Afterbar PRIVATE ${PROJECT_SOURCE_DIR}/Provider.mm)
    set_source_files_properties("${PROJECT_SOURCE_DIR}/Provider.mm" PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
    target_link_libraries(Afterbar PRIVATE "-framework Security")
else()
    find_package(CURL 7.84 REQUIRED)
    target_sources(Afterbar PRIVATE ${PROJECT_SOURCE_DIR}/NativeCredentials.cpp ${PROJECT_SOURCE_DIR}/Curl.cpp)
    target_link_libraries(Afterbar PRIVATE CURL::libcurl)
    if(WIN32)
        target_link_libraries(Afterbar PRIVATE Advapi32)
    elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        find_package(PkgConfig REQUIRED)
        pkg_check_modules(SECRET REQUIRED IMPORTED_TARGET libsecret-1)
        target_link_libraries(Afterbar PRIVATE PkgConfig::SECRET)
    endif()
endif()
target_include_directories(Afterbar PUBLIC "${PROJECT_SOURCE_DIR}" "${PROJECT_SOURCE_DIR}/engine"
                                         "${HBA_STUDIO_ROOT}/modules/plugin-host/core/include"
                                         "${HBA_STUDIO_ROOT}/modules/dsp/include" "${HBA_STUDIO_ROOT}/modules/plugin-host/include"
                                         "${HBA_STUDIO_ROOT}/modules/core/include")
target_include_directories(Afterbar PRIVATE "${HBA_STUDIO_ROOT}/modules/visage-ui/include")
target_include_directories(Afterbar SYSTEM INTERFACE "${JUCE_SOURCE_DIR}/modules")
target_compile_definitions(Afterbar PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0
                                           JUCE_MODAL_LOOPS_PERMITTED=$<BOOL:${AB_BUILD_TESTS}>)
target_link_libraries(Afterbar PRIVATE juce::juce_audio_utils PUBLIC AfterbarArt hba_studio_ui nlohmann_json::nlohmann_json
                                                 juce::juce_recommended_config_flags)
