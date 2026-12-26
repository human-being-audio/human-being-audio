# hba_product_programs(<presets folder>) reads the factory presets that programs.txt lists, one file name a line in
# program order, into HBA_programs (their names, as C++ string literals), HBA_program_count and HBA_preset_version
# (the newest "version" or "schemaVersion", or numeric "format", among them; 0 for none). A product without the file has no programs.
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
            foreach(key version schemaVersion format)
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

# hba_product(<slug>) reads the product's identity from studio.json into HBA_* variables, compiles it from
# cmake/Product.cpp.in, and defines the hba_studio_ui target: that identity (studio/Product.h, in cmake/include) and
# the studio mark the About page draws (HbaStudioArt.h). Call it after JUCE is available (it uses
# juce_add_binary_data). Each product configures on its own, so this also works when an IDE opens a single product.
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
    configure_file("${CMAKE_CURRENT_FUNCTION_LIST_DIR}/Product.cpp.in" "studio/Product.cpp" @ONLY)
    add_library(hba_product_identity STATIC "${CMAKE_CURRENT_BINARY_DIR}/studio/Product.cpp")
    target_include_directories(hba_product_identity PUBLIC "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/include")
    # Every plug-in defines these names with its own values. Exported, a Linux host that loads plug-ins with
    # RTLD_GLOBAL would give the second one the first one's.
    set_target_properties(hba_product_identity PROPERTIES CXX_VISIBILITY_PRESET hidden)
    juce_add_binary_data(hba_studio_art HEADER_NAME HbaStudioArt.h NAMESPACE HbaStudioArt
        SOURCES "${root}/design/studio/mark.png")
    add_library(hba_studio_ui INTERFACE)
    target_link_libraries(hba_studio_ui INTERFACE hba_studio_art hba_product_identity)
    set_property(DIRECTORY "${PROJECT_SOURCE_DIR}" PROPERTY HBA_PLUGIN_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
    set_property(DIRECTORY "${PROJECT_SOURCE_DIR}" PROPERTY HBA_PLUGIN_NAME "${HBA_name}")
    # A deferred call reads its arguments when it runs, in the directory's scope, where this function's slug is gone.
    set(HBA_manual "${HBA_website}/plugins/${slug}/manual" PARENT_SCOPE)
    # No iOS host loads a CLAP.
    if(NOT CMAKE_SYSTEM_NAME STREQUAL "iOS")
        cmake_language(DEFER CALL hba_clap_plugins "${HBA_manual}" "${HBA_website}/support")
    endif()
    # Every plug-in lists ${HBA_aax_format} last in its FORMATS: AAX when HBA_AAX is on, which CI leaves off. The AAX is
    # unsigned, which Pro Tools Developer loads; Pro Tools loads it only once PACE's tools have signed it, on the Mac
    # that holds the iLok.
    option(HBA_AAX "Build each plug-in as an unsigned AAX too (macOS, and Windows on x64)" OFF)
    if(HBA_AAX)
        set(HBA_aax_format AAX PARENT_SCOPE)
        set(HBA_aax_slug "${slug}" PARENT_SCOPE)
        cmake_language(DEFER CALL hba_aax_plugins)
    else()
        set(HBA_aax_format "" PARENT_SCOPE)
    endif()
    if(APPLE AND NOT CMAKE_GENERATOR STREQUAL "Xcode")
        cmake_language(DEFER CALL hba_seal_plugins)
    endif()
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        cmake_language(DEFER CALL hba_standalone_devices JUCE_JACK=1)
    elseif(CMAKE_SYSTEM_NAME STREQUAL "Windows")
        string(JSON asio_product GET "${studio}" platforms windows asioProduct)
        if(slug STREQUAL asio_product)
            if(NOT HBA_license STREQUAL "GPL-3.0-or-later")
                message(FATAL_ERROR "${slug}: the ASIO SDK notice requires GPL-3.0-or-later. Review "
                    "platforms.windows.asioProduct and the ASIO notice before changing the product licence.")
            endif()
            cmake_language(DEFER CALL hba_standalone_devices JUCE_ASIO=1)
        else()
            cmake_language(DEFER CALL hba_standalone_devices JUCE_ASIO=0)
        endif()
    endif()
endfunction()

# The audio devices an app plays through beside the system's own (ALSA on Linux, WASAPI and DirectSound on Windows),
# which JUCE lists after those, so the system's stay the default. JUCE compiles its device code into the plug-in's
# shared code, which every format links.
# JACK (Linux): JUCE builds it against the headers alone and opens libjack.so.0 with dlopen when the app lists its
# devices, listing none where it is missing, so an app on a machine without JACK starts on ALSA (studio.json's
# platforms.linux.optionalLibraries, which linux_runtime.py check holds to).
# Steinberg's open-source ASIO SDK option is GPLv3. The notice names the one Windows app that uses it.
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
        get_property(resolution TARGET ${target} PROPERTY HBA_CLAP_EVENT_RESOLUTION)
        set(events "")
        if(resolution)
            set(events CLAP_PROCESS_EVENTS_RESOLUTION_SAMPLES ${resolution})
        endif()
        clap_juce_extensions_plugin(TARGET ${target} CLAP_ID "${bundle}" CLAP_FEATURES ${features}
            CLAP_MANUAL_URL "${manual}" CLAP_SUPPORT_URL "${support}" ${events} ${copy})
        target_include_directories(${target}_CLAP PRIVATE "${HBA_STUDIO_ROOT}/modules/plugin-host/include")
        set_property(DIRECTORY APPEND PROPERTY HBA_CLAP_PLUGINS ${target})
        set_property(DIRECTORY "${PROJECT_SOURCE_DIR}" APPEND PROPERTY HBA_CLAP_TARGETS ${target})
    endforeach()
endfunction()

# Every AAX hba_product's directory builds reports the manufacturer code Avid registered for the studio, studio.json's
# aaxManufacturerCode, Livecut Redux's too, whose VST3 and Audio Unit keep the code its sessions were saved under. JUCE
# gives the AAX the plug-in's PLUGIN_MANUFACTURER_CODE and has no option for another, so the definition is replaced on
# the plug-in's shared code, among its own definitions and among those it passes to its wrappers, as JUCE passes its own
# on too. Only the AAX wrapper reads it, and each AAX compiles a check of the code it got. hba_aax builds every AAX the
# product has. JUCE drops AAX from FORMATS where it cannot build one, so a build that makes none says so here.
function(hba_aax_plugins)
    file(READ "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../studio.json" studio)
    string(JSON code GET "${studio}" aaxManufacturerCode)
    if(NOT code MATCHES "^[ -~][ -~][ -~][ -~]$")
        message(FATAL_ERROR "studio.json's aaxManufacturerCode is \"${code}\": give it the four characters Avid "
            "registered for the studio.")
    endif()
    string(HEX "${code}" hex)
    set(juce "JucePlugin_AAXManufacturerCode=JucePlugin_ManufacturerCode")
    get_property(targets DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
    foreach(target IN LISTS targets)
        if(NOT TARGET ${target}_AAX)
            continue()
        endif()
        foreach(property COMPILE_DEFINITIONS INTERFACE_COMPILE_DEFINITIONS)
            get_target_property(definitions ${target} ${property})
            string(FIND "${definitions}" "${juce}" at)
            if(at EQUAL -1)
                message(FATAL_ERROR "${target}'s ${property} has no ${juce}, which JUCE 9.0.7 adds: find how this "
                    "JUCE sets the AAX manufacturer code and make hba_aax_plugins (cmake/StudioProduct.cmake) give "
                    "it studio.json's aaxManufacturerCode.")
            endif()
            string(REPLACE "${juce}" "JucePlugin_AAXManufacturerCode=0x${hex}" definitions "${definitions}")
            set_property(TARGET ${target} PROPERTY ${property} "${definitions}")
        endforeach()
        string(CONCAT check "static_assert(JucePlugin_AAXManufacturerCode == 0x${hex}, \"${target}'s AAX reports "
            "another manufacturer code than studio.json's aaxManufacturerCode: make hba_aax_plugins "
            "(cmake/StudioProduct.cmake) replace every definition of it that JUCE gives the AAX wrapper.\");\n")
        # AAX_Properties.h advises against multi-mono for a plug-in that relies on MIDI input, as every studio plug-in
        # does: Pro Tools may leave all but one mono instance without it. An instrument has no audio for AudioSuite to
        # render; JUCE registers it there unless JucePlugin_AAXDisableAudioSuite is set, which has no CMake option.
        set_property(TARGET ${target} PROPERTY JUCE_DISABLE_AAX_MULTI_MONO TRUE)
        string(APPEND check "static_assert(JucePlugin_AAXDisableMultiMono, \"${target}'s AAX offers multi-mono: "
            "hba_aax_plugins (cmake/StudioProduct.cmake) turns it off for every plug-in.\");\n")
        get_target_property(synth ${target} JUCE_IS_SYNTH)
        if(synth)
            target_compile_definitions(${target}_AAX PRIVATE JucePlugin_AAXDisableAudioSuite=1)
            string(APPEND check "static_assert(JucePlugin_AAXDisableAudioSuite, \"${target} is an instrument and "
                "its AAX registers for AudioSuite: hba_aax_plugins (cmake/StudioProduct.cmake) turns it off.\");\n")
        endif()
        file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/${target}_AAXChecks.cpp" CONTENT "${check}" @ONLY)
        target_sources(${target}_AAX PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/${target}_AAXChecks.cpp")
        find_package(Python3 3.9 REQUIRED COMPONENTS Interpreter)
        set(root "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/..")
        set(pages "${root}/factory/release/aax_pages.py")
        set_property(TARGET ${target}_AAX APPEND PROPERTY LINK_DEPENDS
            "${pages}" "${root}/studio.json" "${root}/products/${HBA_aax_slug}/docs/parameters.json")
        add_custom_command(TARGET ${target}_AAX POST_BUILD
            COMMAND "${Python3_EXECUTABLE}" "${pages}" "${HBA_aax_slug}"
                "$<TARGET_FILE_DIR:${target}_AAX>/../Resources/HBA.xml" "$<$<BOOL:${synth}>:--synth>"
            COMMAND_EXPAND_LISTS VERBATIM)
        if(NOT TARGET hba_aax)
            add_custom_target(hba_aax)
        endif()
        add_dependencies(hba_aax ${target}_AAX)
    endforeach()
    if(NOT TARGET hba_aax)
        message(NOTICE "HBA_AAX is on, but JUCE builds AAX only on macOS and on Windows on x64: this "
            "${CMAKE_SYSTEM_NAME} ${CMAKE_SYSTEM_PROCESSOR} build of ${HBA_name} makes none.")
    endif()
endfunction()

# JUCE signs a VST3 ad hoc before it writes moduleinfo.json into the bundle, and never seals an Audio Unit's bundle, so
# a first build leaves plug-ins whose signature does not verify, and Live will not list them. hba_product defers this
# to the end of the plug-ins' directory, so the step follows every POST_BUILD step JUCE adds, its copy into
# ~/Library/Audio/Plug-Ins included (JUCE signs before it copies). It signs ad hoc only a bundle that does not verify, so
# a valid signature is never replaced; release signs staged copies with the Developer ID after the build, and Xcode
# signs its own bundles. hba_add_sealed_plugin_tests verifies each listed bundle. A CLAP is sealed the same way, and copied into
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

# hba_companion(<slug> <target>) reads a second plug-in a product builds beside its own, studio.json's
# products.<slug>.companions.<target>, into HBA_companion_name, HBA_companion_bundle and HBA_companion_pluginCode. Call
# it in a folder of the companion's own, after hba_product has run in the product's: the release tools read one plug-in
# a folder. Build it with FORMATS VST3 AU: this adds the CLAP and the seal hba_product gives the product's plug-in, and
# ${HBA_aax_format} stays empty, as an AAX's control pages come from the product's own parameters. A companion draws its
# editor without Visage, whose classes would register twice in a host that loads both (hba_add_sealed_plugin_tests).
function(hba_companion slug target)
    file(READ "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../studio.json" studio)
    foreach(key name bundle pluginCode)
        string(JSON value GET "${studio}" products "${slug}" companions "${target}" ${key})
        set(HBA_companion_${key} "${value}" PARENT_SCOPE)
    endforeach()
    foreach(key publisher website manufacturerCode)
        if(key STREQUAL "manufacturerCode")
            string(JSON value GET "${studio}" products "${slug}" ${key})
        else()
            string(JSON value GET "${studio}" ${key})
        endif()
        set(HBA_${key} "${value}" PARENT_SCOPE)
    endforeach()
    set_property(DIRECTORY "${PROJECT_SOURCE_DIR}" APPEND PROPERTY HBA_COMPANIONS ${target})
    string(JSON website GET "${studio}" website)
    # A deferred call reads its arguments when it runs, in the directory's scope, where this function's are gone.
    set(HBA_companion_manual "${website}/plugins/${slug}/manual" PARENT_SCOPE)
    set(HBA_companion_support "${website}/support" PARENT_SCOPE)
    cmake_language(DEFER CALL hba_clap_plugins "${HBA_companion_manual}" "${HBA_companion_support}")
    if(APPLE AND NOT CMAKE_GENERATOR STREQUAL "Xcode")
        cmake_language(DEFER CALL hba_seal_plugins)
    endif()
endfunction()
