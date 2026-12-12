cmake_minimum_required(VERSION 3.25)
project(StudioPerformance VERSION 1.0.0 LANGUAGES C CXX)

if(NOT APPLE)
    message(FATAL_ERROR "The performance probe uses macOS process memory counters and Mach deadlines.")
endif()
enable_language(OBJC OBJCXX)

set(studio "${CMAKE_CURRENT_SOURCE_DIR}/../..")
include("${studio}/cmake/CPM.cmake")
include("${studio}/cmake/StudioDependencies.cmake")
hba_add_juce()

juce_add_console_app(vst3-probe PRODUCT_NAME "HBA performance probe")
target_sources(vst3-probe PRIVATE probe.cpp)
target_compile_features(vst3-probe PRIVATE cxx_std_20)
target_include_directories(vst3-probe PRIVATE "${studio}/modules/core/include" "${studio}/modules/dsp/include")
target_compile_definitions(vst3-probe PRIVATE JUCE_PLUGINHOST_VST3=1 JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0
                                              JUCE_MODAL_LOOPS_PERMITTED=1)
target_link_libraries(vst3-probe PRIVATE juce::juce_audio_processors_headless juce::juce_recommended_config_flags)
# Keep the host's JUCE singletons private when a bundle loads its own copy of JUCE.
target_link_options(vst3-probe PRIVATE "LINKER:-exported_symbol,_main")

include(CTest)
if(BUILD_TESTING)
    add_test(NAME empty-host COMMAND vst3-probe - mix 48000 64 1 1)
    set_tests_properties(empty-host PROPERTIES PASS_REGULAR_EXPRESSION "output_fnv64" TIMEOUT 30)
endif()
