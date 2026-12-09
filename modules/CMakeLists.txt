cmake_minimum_required(VERSION 3.25)

project(HbaModules LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include("${PROJECT_SOURCE_DIR}/../cmake/CPM.cmake")
include("${PROJECT_SOURCE_DIR}/../cmake/StudioHelpers.cmake")
include("${PROJECT_SOURCE_DIR}/../cmake/StudioDependencies.cmake")

hba_enable_ccache()
hba_add_nlohmann_json()
hba_add_catch2()

add_subdirectory(dsp)
add_subdirectory(core)

enable_testing()
list(APPEND CMAKE_MODULE_PATH "${Catch2_SOURCE_DIR}/extras")
include(Catch)

add_executable(hba_modules_tests
    dsp/tests/AdaaTests.cpp
    dsp/tests/BallisticTests.cpp
    dsp/tests/BarkMaskingTests.cpp
    dsp/tests/CurveTests.cpp
    dsp/tests/DspModulesTests.cpp
    dsp/tests/ExtremaOlaTests.cpp
    dsp/tests/FilterTests.cpp
    dsp/tests/GainTests.cpp
    dsp/tests/MotionTests.cpp
    dsp/tests/NonlinearModTests.cpp
    dsp/tests/ProbeTests.cpp
    dsp/tests/ScatteringTests.cpp
    dsp/tests/VoiceTests.cpp
    dsp/tests/WdfTests.cpp
    core/tests/CorePrimitivesTests.cpp
    core/tests/MidiLearnTests.cpp
    core/tests/ModulationTests.cpp
    core/tests/MutateTests.cpp
    core/tests/ParamReferenceTests.cpp
    core/tests/PresetJsonTests.cpp
    core/tests/RenderQualityTests.cpp
    core/tests/ValueTextTests.cpp
    studio-ui/tests/HistoryTests.cpp
    # hba::host::LatestRender needs no JUCE, so it is tested here.
    plugin-host/tests/LatestRenderTests.cpp
    # So is the save conversation every product's editor runs (hba/host/preset_save.h).
    plugin-host/tests/PresetSaveTests.cpp
    # And the files of the player's presets: categories, rename, import, export, trash (hba/host/preset_files.h).
    plugin-host/tests/PresetFilesTests.cpp
    # And the CPU figure every product measures (hba/host/cpu_load.h).
    plugin-host/tests/CpuLoadTests.cpp
    plugin-host/tests/PeakMeterTests.cpp
    # The shared curve gestures (hba::ui::edit) need only hba_dsp, so they build here without Visage.
    visage-ui/src/movement_edit.cpp
    visage-ui/tests/CurveEditTests.cpp
    # So does the kit's Mutate (hba::kit::Model::mutate), which needs only the model, not a frame.
    visage-ui/src/kit/model.cpp
    visage-ui/tests/KitMutateTests.cpp)
hba_build_for_host_only(hba_modules_tests)
target_include_directories(hba_modules_tests PRIVATE
    "${PROJECT_SOURCE_DIR}/studio-ui"
    "${PROJECT_SOURCE_DIR}/visage-ui/include"
    "${PROJECT_SOURCE_DIR}/plugin-host/include")
find_package(Threads REQUIRED) # LatestRenderTests
target_link_libraries(hba_modules_tests PRIVATE hba_core_testing hba_core hba_dsp Catch2::Catch2WithMain Threads::Threads)
if(MSVC)
    target_compile_options(hba_modules_tests PRIVATE /W4 /WX)
else()
    target_compile_options(hba_modules_tests PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror)
endif()
hba_require_nonblocking(hba_modules_tests)
catch_discover_tests(hba_modules_tests DISCOVERY_MODE PRE_TEST)
