# The CLAP wrapper reads a host's typed value as UTF-8: hba_add_clap_juce_extensions runs this as the wrapper's
# PATCH_COMMAND, with `cmake -P` in its source directory. The wrapper hands the host's text to juce::String as ASCII,
# so a value whose text is not ASCII ("4×", "90°") never reads back, and clap-validator's
# param-conversions test fails. Run again on a wrapper it already changed, it changes nothing.
set(wrapper "${CMAKE_CURRENT_SOURCE_DIR}/src/wrapper/clap-juce-wrapper.cpp")
set(ascii "pbi.processorParam->getValueForText(display)")
set(fixed "pbi.processorParam->getValueForText(juce::String::fromUTF8(display))")

if(NOT EXISTS "${wrapper}")
    message(FATAL_ERROR "No CLAP wrapper at ${wrapper}: run this in clap-juce-extensions' source directory, as CPM's "
        "patch step does, or point it at the wrapper if this version has moved it.")
endif()
file(READ "${wrapper}" text)
string(FIND "${text}" "${fixed}" done)
if(NOT done EQUAL -1)
    return()
endif()
string(FIND "${text}" "${ascii}" first)
string(FIND "${text}" "${ascii}" last REVERSE)
if(first EQUAL -1 OR NOT first EQUAL last)
    message(FATAL_ERROR "${wrapper} does not have one `${ascii}`. Find where paramsTextToValue turns the host's text "
        "into a juce::String and make ${CMAKE_CURRENT_LIST_FILE} read it with juce::String::fromUTF8, or drop this "
        "patch if the wrapper now does.")
endif()
string(REPLACE "${ascii}" "${fixed}" text "${text}")
# The archive's sources are LF on every platform; file(WRITE) would write CRLF on Windows.
string(REGEX REPLACE "\n$" "" text "${text}")
file(CONFIGURE OUTPUT "${wrapper}" CONTENT "@text@" @ONLY NEWLINE_STYLE LF)
