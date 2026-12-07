# JUCE's project() includes this first (hba_add_juce sets CMAKE_PROJECT_JUCE_INCLUDE_BEFORE), with the JUCE about to be
# built as CMAKE_CURRENT_SOURCE_DIR and its build directory as CMAKE_CURRENT_BINARY_DIR. JUCE configures builds of its
# own in this build tree, each with a cache naming the JUCE sources it was made from: juceaide in <JUCE's build
# directory>/tools (extras/Build/juceaide) and each plug-in's VST3 manifest helper in vst3_helpers/<target>
# (_juce_add_vst3_manifest_helper_target). CMake refuses such a cache once JUCE's directory has another name, as it does
# whenever its cache key changes, so one made from another JUCE is dropped here and JUCE makes it again.
function(hba_drop_juce_helper_build build source)
    if(NOT EXISTS "${build}/CMakeCache.txt")
        return()
    endif()
    file(STRINGS "${build}/CMakeCache.txt" made_from REGEX "^CMAKE_HOME_DIRECTORY:INTERNAL=" LIMIT_COUNT 1)
    string(REPLACE "CMAKE_HOME_DIRECTORY:INTERNAL=" "" made_from "${made_from}")
    if(NOT made_from STREQUAL "")
        file(REAL_PATH "${made_from}" made_from)
        file(REAL_PATH "${source}" source)
        if(CMAKE_HOST_WIN32) # the same directory may be spelled in another case
            string(TOLOWER "${made_from}" made_from)
            string(TOLOWER "${source}" source)
        endif()
        if(made_from STREQUAL source)
            return()
        endif()
    endif()
    cmake_path(IS_PREFIX CMAKE_BINARY_DIR "${build}" NORMALIZE inside)
    if(NOT inside)
        message(FATAL_ERROR "${build} was configured from ${made_from}, and this build's JUCE is ${source}: delete "
            "${build} and configure again.")
    endif()
    message(STATUS "Dropping ${build}: it was configured from ${made_from}, not this build's JUCE")
    file(REMOVE_RECURSE "${build}")
endfunction()

hba_drop_juce_helper_build("${CMAKE_CURRENT_BINARY_DIR}/tools" "${CMAKE_CURRENT_SOURCE_DIR}")
file(GLOB juce_vst3_helper_builds LIST_DIRECTORIES true "${CMAKE_BINARY_DIR}/vst3_helpers/*")
foreach(build IN LISTS juce_vst3_helper_builds)
    hba_drop_juce_helper_build("${build}" "${CMAKE_CURRENT_SOURCE_DIR}/extras/Build/CMake/juce_vst3_helper")
endforeach()
