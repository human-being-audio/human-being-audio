# The CLAP wrapper plays a block as JUCE's VST3 and AU wrappers do, and tells a host an infinite tail:
# hba_add_clap_juce_extensions runs this as a PATCH_COMMAND, with `cmake -P` in the wrapper's source directory.
#
# - It holds the processor's callback lock around the suspended check and processBlock. suspendProcessing() sets its
#   flag under that lock, so a product that suspends to rebuild its engine on the message thread (a Quality change)
#   knows no block is still playing the old one. Without the lock a block can run on the engine being rebuilt.
# - CLAP reads a tail of INT32_MAX or more as infinite, and the wrapper rounds seconds with roundToIntAccurate, which
#   gives 0 for +inf: a Freeze or a held note told the host it had no tail at all.
#
# Run again on a wrapper it already changed, it changes nothing.
set(wrapper "${CMAKE_CURRENT_SOURCE_DIR}/src/wrapper/clap-juce-wrapper.cpp")
if(NOT EXISTS "${wrapper}")
    message(FATAL_ERROR "No CLAP wrapper at ${wrapper}: run this in clap-juce-extensions' source directory, as CPM's "
        "patch step does, or point it at the wrapper if this version has moved it.")
endif()
file(READ "${wrapper}" text)

set(locked "const juce::ScopedLock callbackLock(processor->getCallbackLock());")
string(FIND "${text}" "${locked}" done)
if(done EQUAL -1)
    set(suspended "if (processor->isSuspended())")
    string(REGEX MATCHALL "\n( *)if \\(processor->isSuspended\\(\\)\\)" checks "${text}")
    list(LENGTH checks count)
    if(NOT count EQUAL 2)
        message(FATAL_ERROR "${wrapper} has ${count} `${suspended}`, not the two (double and float) blocks this "
            "patch locks. Find where process() calls processBlock and hold processor->getCallbackLock() around the "
            "suspended check there, or drop this part of ${CMAKE_CURRENT_LIST_FILE} if the wrapper now locks.")
    endif()
    string(REGEX REPLACE "\n( *)if \\(processor->isSuspended\\(\\)\\)" "\n\\1${locked}\n\\1${suspended}" text
        "${text}")
endif()

set(infinite "return (uint32_t)INT32_MAX;")
string(FIND "${text}" "${infinite}" done)
if(done EQUAL -1)
    set(rounded "return uint32_t\\([ \n]*juce::roundToIntAccurate\\(\\(double\\)sampleRate\\(\\) \\* processor->getTailLengthSeconds\\(\\)\\)\\)")
    # Without its `;`, which would split the match in two as a CMake list. The wrapper's own `;` ends the last line.
    string(REGEX MATCHALL "${rounded}" found "${text}")
    list(LENGTH found count)
    if(NOT count EQUAL 1)
        message(FATAL_ERROR "${wrapper}'s tailGet no longer rounds `sampleRate() * getTailLengthSeconds()` in one "
            "return. Make it answer INT32_MAX for a tail that is infinite or does not fit, as CLAP's tail.h asks, "
            "or drop this part of ${CMAKE_CURRENT_LIST_FILE} if the wrapper now does.")
    endif()
    set(tail "const double tailSamples = (double)sampleRate() * processor->getTailLengthSeconds();
        if (!(tailSamples > 0.0))
            return 0;
        if (tailSamples >= (double)INT32_MAX)
            ${infinite}
        return (uint32_t)juce::roundToIntAccurate(tailSamples)")
    string(REGEX REPLACE "${rounded}" "${tail}" text "${text}")
endif()

# The archive's sources are LF on every platform; file(WRITE) would write CRLF on Windows.
string(REGEX REPLACE "\n$" "" text "${text}")
file(CONFIGURE OUTPUT "${wrapper}" CONTENT "@text@" @ONLY NEWLINE_STYLE LF)
