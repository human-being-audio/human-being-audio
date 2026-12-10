# hba_product_programs(<presets folder>) reads the factory presets that programs.txt lists, one file name a line in
# program order, into HBA_programs (their names, as C++ string literals), HBA_program_count and HBA_preset_version
# (the newest "version", or numeric "format", among them; 0 for none). A product without the file has no programs.
function(hba_product_programs folder)
    set(names "")
    set(count 0)
    set(newest 0)
    set(list "${folder}/programs.txt")
    if(EXISTS "${list}")
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${list}")
        file(STRINGS "${list}" lines ENCODING UTF-8)
        foreach(line IN LISTS lines)
            string(STRIP "${line}" line)
            if(line STREQUAL "")
                continue()
            endif()
            set(preset "${folder}/${line}")
            if(NOT EXISTS "${preset}")
                message(FATAL_ERROR "${list} names ${line}, which is not in ${folder}: list every factory preset "
                                    "there by its file name, and keep each line where it is.")
            endif()
            set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${preset}")
            file(READ "${preset}" text)
            string(JSON name GET "${text}" name)
            string(REPLACE "\\" "\\\\" name "${name}")
            string(REPLACE "\"" "\\\"" name "${name}")
            string(APPEND names "    \"${name}\",\n")
            math(EXPR count "${count} + 1")
            foreach(key version format)
                string(JSON type ERROR_VARIABLE absent TYPE "${text}" ${key})
                if(NOT absent AND type STREQUAL "NUMBER")
                    string(JSON value GET "${text}" ${key})
                    if(value GREATER newest)
                        set(newest "${value}")
                    endif()
                    break()
                endif()
            endforeach()
        endforeach()
    endif()
    set(HBA_programs "${names}" PARENT_SCOPE)
    set(HBA_program_count "${count}" PARENT_SCOPE)
    set(HBA_preset_version "${newest}" PARENT_SCOPE)
endfunction()

# hba_product(<slug>) reads the product's identity from studio.json into HBA_* variables, generates
# studio/Product.h from cmake/Product.h.in, and defines the hba_studio_ui target: that header and the studio mark the
# About page draws (HbaStudioArt.h). Call it after JUCE is available (it uses juce_add_binary_data). Each product
# configures on its own, so this also works when an IDE opens a single product.
function(hba_product slug)
    set(root "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/..")
    set(catalog "${root}/studio.json")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${catalog}")
    file(READ "${catalog}" studio)
    foreach(key publisher website repository)
        string(JSON HBA_${key} GET "${studio}" ${key})
        set(HBA_${key} "${HBA_${key}}" PARENT_SCOPE)
    endforeach()
    foreach(key name bundle manufacturerCode pluginCode license)
        string(JSON HBA_${key} GET "${studio}" products "${slug}" ${key})
        set(HBA_${key} "${HBA_${key}}" PARENT_SCOPE)
    endforeach()
    hba_product_programs("${root}/products/${slug}/presets")
    configure_file("${CMAKE_CURRENT_FUNCTION_LIST_DIR}/Product.h.in" "studio/Product.h" @ONLY)
    juce_add_binary_data(hba_studio_art HEADER_NAME HbaStudioArt.h NAMESPACE HbaStudioArt
        SOURCES "${root}/design/studio/mark.png")
    add_library(hba_studio_ui INTERFACE)
    target_link_libraries(hba_studio_ui INTERFACE hba_studio_art)
    target_include_directories(hba_studio_ui INTERFACE "${CMAKE_CURRENT_BINARY_DIR}")
    cmake_language(DEFER CALL hba_note_plugin "${HBA_name}")
    # A deferred call reads its arguments when it runs, in the directory's scope, where this function's slug is gone.
    set(HBA_manual "${HBA_website}/plugins/${slug}/manual" PARENT_SCOPE)
    cmake_language(DEFER CALL hba_clap_plugins "${HBA_manual}" "${HBA_website}/support")
    if(APPLE AND NOT CMAKE_GENERATOR STREQUAL "Xcode")
        cmake_language(DEFER CALL hba_seal_plugins)
    endif()
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        cmake_language(DEFER CALL hba_standalone_devices JUCE_JACK=1)
    elseif(CMAKE_SYSTEM_NAME STREQUAL "Windows")
        cmake_language(DEFER CALL hba_standalone_devices JUCE_ASIO=1)
    endif()
endfunction()

# The audio devices an app plays through beside the system's own (ALSA on Linux, WASAPI and DirectSound on Windows),
# which JUCE lists after those, so the system's stay the default. JUCE compiles its device code into the plug-in's
# shared code, which every format links.
# JACK (Linux): JUCE builds it against the headers alone and opens libjack.so.0 with dlopen when the app lists its
# devices, listing none where it is missing, so an app on a machine without JACK starts on ALSA (studio.json's
# platforms.linux.optionalLibraries, which linux_runtime.py check holds to).
# ASIO (Windows): JUCE vendors the ASIO SDK's headers, which Steinberg licenses under GPLv3 as one of two options, in
# its pinned archive, and lists the ASIO drivers the registry names; with none installed it lists no ASIO devices.
function(hba_standalone_devices definition)
    get_property(targets DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
    foreach(target IN LISTS targets)
        if(TARGET ${target}_Standalone)
            target_compile_definitions(${target} PRIVATE ${definition})
        endif()
    endforeach()
endfunction()

# Every plug-in hba_product's directory builds, as a CLAP beside its VST3: JUCE builds no CLAP, so clap-juce-extensions
# wraps the plug-in's shared code. The CLAP id is the plug-in's bundle id and its features say what the plug-in already
# declares, so a host files the CLAP where it files the VST3 and the Audio Unit: the main category from the Audio Unit
# type, the rest from the VST3 categories CLAP has a name for, and stereo, which every studio plug-in's main output is
# (HostFormatTests.cpp checks it).
function(hba_clap_plugins manual support)
    set(features_of_vst3 "Analyzer=analyzer" "Delay=delay" "Distortion=distortion" "Drum=drum" "EQ=equalizer"
        "Filter=filter" "Mastering=mastering" "Pitch Shift=pitch-shifter" "Restoration=restoration" "Reverb=reverb"
        "Sampler=sampler" "Synth=synthesizer" "Tools=utility")
    if(NOT manual MATCHES "^https://[^/]+/plugins/[a-z0-9-]+/manual$")
        message(FATAL_ERROR "The CLAP's manual URL is \"${manual}\", not the product's page: hba_product "
            "(cmake/StudioProduct.cmake) must pass hba_clap_plugins a variable its directory still holds.")
    endif()
    get_property(targets DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
    foreach(target IN LISTS targets)
        get_target_property(formats ${target} JUCE_ACTIVE_PLUGIN_TARGETS)
        if(NOT formats)
            continue()
        endif()
        get_target_property(au_type ${target} JUCE_AU_MAIN_TYPE)
        if(au_type STREQUAL "kAudioUnitType_MusicDevice")
            set(features instrument)
        elseif(au_type STREQUAL "kAudioUnitType_MIDIProcessor")
            set(features note-effect)
        elseif(au_type MATCHES "^kAudioUnitType_(Music)?Effect$")
            set(features audio-effect)
        else()
            message(FATAL_ERROR "${target}'s AU_MAIN_TYPE ${au_type} has no CLAP category in hba_clap_plugins "
                "(cmake/StudioProduct.cmake): give it the one plugin-features.h names for it.")
        endif()
        get_target_property(categories ${target} JUCE_VST3_CATEGORIES)
        foreach(pair IN LISTS features_of_vst3)
            string(REPLACE "=" ";" pair "${pair}")
            list(GET pair 0 category)
            list(GET pair 1 feature)
            if(category IN_LIST categories)
                list(APPEND features ${feature})
            endif()
        endforeach()
        list(APPEND features stereo)
        get_target_property(bundle ${target} JUCE_BUNDLE_ID)
        set(copy "")
        if(APPLE AND NOT CMAKE_GENERATOR STREQUAL "Xcode")
            # hba_seal_plugins copies it into the plug-in folder once it has sealed the bundle.
            set(copy DO_COPY FALSE)
        endif()
        clap_juce_extensions_plugin(TARGET ${target} CLAP_ID "${bundle}" CLAP_FEATURES ${features}
            CLAP_MANUAL_URL "${manual}" CLAP_SUPPORT_URL "${support}" ${copy})
        set_property(DIRECTORY APPEND PROPERTY HBA_CLAP_PLUGINS ${target})
    endforeach()
endfunction()

# The product's own plug-in, not a companion: its shared code, which hba_product_tests builds the program-list test
# (modules/plugin-host/tests/ProgramListTests.cpp) against.
function(hba_note_plugin name)
    get_property(targets DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
    foreach(target IN LISTS targets)
        get_target_property(formats ${target} JUCE_ACTIVE_PLUGIN_TARGETS)
        get_target_property(product ${target} JUCE_PRODUCT_NAME)
        if(formats AND "${product}" STREQUAL "${name}")
            set_property(DIRECTORY "${PROJECT_SOURCE_DIR}" PROPERTY HBA_PLUGIN ${target})
        endif()
    endforeach()
endfunction()

# JUCE signs a VST3 ad hoc before it writes moduleinfo.json into the bundle, and never seals an Audio Unit's bundle, so
# a first build leaves plug-ins whose signature does not verify, and Live will not list them. hba_product defers this
# to the end of the plug-ins' directory, so the step follows every POST_BUILD step JUCE adds, its copy into
# ~/Library/Audio/Plug-Ins included (JUCE signs before it copies). It signs ad hoc only a bundle that does not verify, so
# a valid signature is never replaced; release signs staged copies with the Developer ID after the build, and Xcode
# signs its own bundles. hba_product_tests verifies each bundle it lists. A CLAP is sealed the same way, and copied into
# ~/Library/Audio/Plug-Ins/CLAP only after that (clap-juce-extensions would copy it unsealed).
function(hba_seal_plugins)
    get_property(targets DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
    foreach(target IN LISTS targets)
        get_target_property(kind ${target} JUCE_TARGET_KIND_STRING)
        if(kind STREQUAL "VST3" OR kind STREQUAL "AU")
            add_custom_command(TARGET ${target} POST_BUILD
                COMMAND "${CMAKE_COMMAND}" "-Dsrc=$<TARGET_BUNDLE_DIR:${target}>"
                    -P "${JUCE_CMAKE_UTILS_DIR}/checkBundleSigning.cmake"
                VERBATIM)
            set_property(DIRECTORY "${PROJECT_SOURCE_DIR}" APPEND PROPERTY HBA_SEALED_PLUGINS ${target})
        endif()
    endforeach()
    get_property(plugins DIRECTORY PROPERTY HBA_CLAP_PLUGINS)
    foreach(plugin IN LISTS plugins)
        set(clap ${plugin}_CLAP)
        add_custom_command(TARGET ${clap} POST_BUILD
            COMMAND "${CMAKE_COMMAND}" "-Dsrc=$<TARGET_BUNDLE_DIR:${clap}>"
                -P "${JUCE_CMAKE_UTILS_DIR}/checkBundleSigning.cmake"
            VERBATIM)
        set_property(DIRECTORY "${PROJECT_SOURCE_DIR}" APPEND PROPERTY HBA_SEALED_PLUGINS ${clap})
        get_target_property(copy ${plugin} JUCE_COPY_PLUGIN_AFTER_BUILD)
        if(copy)
            set(installed "$ENV{HOME}/Library/Audio/Plug-Ins/CLAP/$<TARGET_BUNDLE_DIR_NAME:${clap}>")
            # Replaced whole, as JUCE replaces its own bundles: a file left from an older build would break the seal.
            add_custom_command(TARGET ${clap} POST_BUILD
                COMMAND "${CMAKE_COMMAND}" -E rm -rf "${installed}"
                COMMAND "${CMAKE_COMMAND}" -E copy_directory "$<TARGET_BUNDLE_DIR:${clap}>" "${installed}"
                VERBATIM)
        endif()
    endforeach()
endfunction()

# hba_companion(<slug> <target>) reads a second plug-in the product's installers hold, studio.json's
# products.<slug>.companions.<target>, into HBA_companion_name, HBA_companion_bundle and HBA_companion_pluginCode.
# The installers hold a companion's VST3, Audio Unit and CLAP, so build it with FORMATS VST3 AU (hba_clap_plugins makes
# the CLAP).
function(hba_companion slug target)
    file(READ "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../studio.json" studio)
    foreach(key name bundle pluginCode)
        string(JSON value GET "${studio}" products "${slug}" companions "${target}" ${key})
        set(HBA_companion_${key} "${value}" PARENT_SCOPE)
    endforeach()
endfunction()
