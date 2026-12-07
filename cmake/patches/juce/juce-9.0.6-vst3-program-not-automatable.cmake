# JUCE 9.0.6's VST3 Program parameter, made non-automatable: hba_add_juce runs this as JUCE's PATCH_COMMAND, with
# `cmake -P` in JUCE's source directory. Run again on a wrapper it already changed, it changes nothing.
set(wrapper "${CMAKE_CURRENT_SOURCE_DIR}/modules/juce_audio_plugin_client/juce_audio_plugin_client_VST3.cpp")
set(automatable "info.flags = Vst::ParameterInfo::kIsProgramChange | Vst::ParameterInfo::kCanAutomate;")
set(fixed "info.flags = Vst::ParameterInfo::kIsProgramChange;")
string(CONCAT remake "Find ProgramChangeParameter's flags in this JUCE's wrapper and make ${CMAKE_CURRENT_LIST_FILE} "
    "set them to kIsProgramChange alone (or drop it, and the check in hba_add_juce, if JUCE no longer marks the "
    "Program parameter automatable).")

if(NOT EXISTS "${wrapper}")
    message(FATAL_ERROR "No VST3 wrapper at ${wrapper}: run this in JUCE's source directory, as CPM's patch step "
        "does, or point it at the wrapper if this JUCE has moved it.")
endif()
# file(READ) drops each line's CR on every platform, so the text is LF from here.
file(READ "${wrapper}" text)

function(occurrences text line out)
    string(FIND "${text}" "${line}" first)
    string(FIND "${text}" "${line}" last REVERSE)
    if(first EQUAL -1)
        set(${out} 0 PARENT_SCOPE)
    elseif(first EQUAL last)
        set(${out} 1 PARENT_SCOPE)
    else()
        set(${out} "more than one" PARENT_SCOPE)
    endif()
endfunction()
occurrences("${text}" "${automatable}" before)
occurrences("${text}" "${fixed}" done)
if(before STREQUAL "0" AND done STREQUAL "1")
    return()
endif()
if(NOT before STREQUAL "1")
    message(FATAL_ERROR "${wrapper} has ${before} `${automatable}` where one was expected. ${remake}")
endif()
# The wrapper's own line endings, from its size: what file(READ) gave is one byte shorter per CRLF line.
file(SIZE "${wrapper}" bytes)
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
    message(FATAL_ERROR "${wrapper} has ${returns} CRLF line endings among ${lines} lines, and this writes it back "
        "with one kind: give ${CMAKE_CURRENT_LIST_FILE} the wrapper's mix, or patch it another way.")
endif()

string(REPLACE "${automatable}" "${fixed}" text "${text}")
# Written back with those endings on every platform: file(WRITE) writes in text mode (CRLF on Windows, LF elsewhere),
# while file(CONFIGURE) with NEWLINE_STYLE writes in binary mode the value of @text@ as it is, then the one line
# ending it names.
if(style STREQUAL "CRLF")
    string(REPLACE "\n" "\r\n" text "${text}")
    string(REGEX REPLACE "\r\n$" "" text "${text}")
else()
    string(REGEX REPLACE "\n$" "" text "${text}")
endif()
file(CONFIGURE OUTPUT "${wrapper}" CONTENT "@text@" @ONLY NEWLINE_STYLE ${style})
