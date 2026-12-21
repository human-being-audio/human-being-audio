# JUCE 9.0.7's wrappers as the studio ships them: hba_add_juce runs this as JUCE's PATCH_COMMAND, with `cmake -P` in
# JUCE's source directory. Run again on wrappers it already changed, it changes nothing.
# - VST3: the Program parameter non-automatable, so Ableton Live, which counts automatable parameters, keeps the
#   device panel of a product already at 64. A program change loads a whole preset, never something to automate.
# - AUv3: a host's reset resets the processor, as JUCE's AU wrapper does, so a reset on transport stop silences held
#   notes and tails. It takes the callback lock the AUv3 render holds.

# Replaces `before` with `after` once in the file, keeping its line endings. `remake` says what to do when this JUCE no
# longer has `before`.
function(replace_once file before after remake)
    if(NOT EXISTS "${file}")
        message(FATAL_ERROR "No wrapper at ${file}: run this in JUCE's source directory, as CPM's patch step does, or "
            "point it at the wrapper if this JUCE has moved it.")
    endif()
    # file(READ) drops each line's CR on every platform, so the text is LF from here.
    file(READ "${file}" text)
    string(FIND "${text}" "${after}" done)
    if(NOT done EQUAL -1)
        return()
    endif()
    string(FIND "${text}" "${before}" first)
    string(FIND "${text}" "${before}" last REVERSE)
    if(first EQUAL -1 OR NOT first EQUAL last)
        message(FATAL_ERROR "${file} does not have one `${before}`. ${remake}")
    endif()
    # The file's own line endings, from its size: what file(READ) gave is one byte shorter per CRLF line.
    file(SIZE "${file}" bytes)
    string(LENGTH "${text}" length)
    string(REPLACE "\n" "" joined "${text}")
    string(LENGTH "${joined}" joined_length)
    math(EXPR lines "${length} - ${joined_length}")
    math(EXPR returns "${bytes} - ${length}")
    if(lines GREATER 0 AND returns EQUAL lines)
        set(style CRLF)
    elseif(returns EQUAL 0)
        set(style LF)
    else()
        message(FATAL_ERROR "${file} has ${returns} CRLF line endings among ${lines} lines, and this writes it back "
            "with one kind: give ${CMAKE_CURRENT_LIST_FILE} the file's mix, or patch it another way.")
    endif()

    string(REPLACE "${before}" "${after}" text "${text}")
    # Written back with those endings on every platform: file(WRITE) writes in text mode (CRLF on Windows, LF
    # elsewhere), while file(CONFIGURE) with NEWLINE_STYLE writes in binary mode the value of @text@ as it is, then the
    # one line ending it names.
    if(style STREQUAL "CRLF")
        string(REPLACE "\n" "\r\n" text "${text}")
        string(REGEX REPLACE "\r\n$" "" text "${text}")
    else()
        string(REGEX REPLACE "\n$" "" text "${text}")
    endif()
    file(CONFIGURE OUTPUT "${file}" CONTENT "@text@" @ONLY NEWLINE_STYLE ${style})
endfunction()

set(client "${CMAKE_CURRENT_SOURCE_DIR}/modules/juce_audio_plugin_client")
replace_once("${client}/juce_audio_plugin_client_VST3.cpp"
    "info.flags = Vst::ParameterInfo::kIsProgramChange | Vst::ParameterInfo::kCanAutomate;"
    "info.flags = Vst::ParameterInfo::kIsProgramChange;"
    "Find ProgramChangeParameter's flags in this JUCE's wrapper and set them to kIsProgramChange alone here (or drop "
    "this, and the check in hba_add_juce, if JUCE no longer marks the Program parameter automatable).")
replace_once("${client}/juce_audio_plugin_client_AUv3.mm"
    "    void reset()\n    {\n        midiMessages.clear();\n"
    "    void reset()\n    {\n        midiMessages.clear();\n        {\n            const ScopedLock sl (getAudioProcessor().getCallbackLock());\n            getAudioProcessor().reset();\n        }\n"
    "Find JuceAudioUnitv3's reset in this JUCE's wrapper and make it call the processor's reset under its callback "
    "lock here (or drop this, and the check in hba_add_juce, if JUCE now does).")

# AAX requires consecutive context fields. Reserve absent MIDI nodes just like JUCE's unused meter and sidechain.
foreach(direction IN ITEMS In Out)
    set(name "JucePlugin_Name")
    if(direction STREQUAL "Out")
        string(APPEND name " \" Out\"")
    endif()
    set(node "check (desc.AddMIDINode (JUCEAlgorithmIDs::midiNode${direction}, AAX_eMIDINodeType_Local${direction}put,\n                                     ${name}, 0xffff));")
    replace_once("${client}/juce_audio_plugin_client_AAX.cpp"
        "${node}"
        "${node}\n        else\n            check (desc.AddPrivateData (JUCEAlgorithmIDs::midiNode${direction}, sizeof (uintptr_t)));"
        "Check how the AAX wrapper reserves the context field when MIDI ${direction} is disabled.")
endforeach()
