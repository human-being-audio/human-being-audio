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
# studio/Product.h from modules/studio-ui/Product.h.in, and defines the hba_studio_ui target. Call it
# after JUCE is available (it uses juce_add_binary_data). Each product configures on its own, so this
# also works when an IDE opens a single product.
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
    configure_file("${root}/modules/studio-ui/Product.h.in" "studio/Product.h" @ONLY)
    juce_add_binary_data(hba_studio_art HEADER_NAME HbaStudioArt.h NAMESPACE HbaStudioArt
        SOURCES "${root}/design/studio/mark.png")
    add_library(hba_studio_ui INTERFACE)
    target_link_libraries(hba_studio_ui INTERFACE hba_studio_art)
    target_include_directories(hba_studio_ui INTERFACE "${root}/modules/studio-ui" "${CMAKE_CURRENT_BINARY_DIR}")
    cmake_language(DEFER CALL hba_note_plugin "${HBA_name}")
    if(APPLE AND NOT CMAKE_GENERATOR STREQUAL "Xcode")
        cmake_language(DEFER CALL hba_seal_plugins)
    endif()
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
# signs its own bundles. hba_product_tests verifies each bundle it lists.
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
endfunction()

# hba_companion(<slug> <target>) reads a second plug-in the product's installers hold, studio.json's
# products.<slug>.companions.<target>, into HBA_companion_name, HBA_companion_bundle and HBA_companion_pluginCode.
# The installers hold a companion's VST3 and Audio Unit, so build it with FORMATS VST3 AU.
function(hba_companion slug target)
    file(READ "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../studio.json" studio)
    foreach(key name bundle pluginCode)
        string(JSON value GET "${studio}" products "${slug}" companions "${target}" ${key})
        set(HBA_companion_${key} "${value}" PARENT_SCOPE)
    endforeach()
endfunction()
