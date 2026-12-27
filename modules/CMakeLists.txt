cmake_minimum_required(VERSION 3.25)

project(HbaModules LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

include("${PROJECT_SOURCE_DIR}/../cmake/CPM.cmake")
include("${PROJECT_SOURCE_DIR}/../cmake/StudioHelpers.cmake")
include("${PROJECT_SOURCE_DIR}/../cmake/StudioDependencies.cmake")

hba_enable_ccache()
hba_add_nlohmann_json()
hba_add_catch2()

add_subdirectory(dsp)
add_subdirectory(core)
add_subdirectory(plugin-host/core)

enable_testing()
list(APPEND CMAKE_MODULE_PATH "${Catch2_SOURCE_DIR}/extras")
include(Catch)

add_executable(hba_modules_tests
    dsp/tests/AdaaTests.cpp
    dsp/tests/AnalyticBankTests.cpp
    dsp/tests/BallisticTests.cpp
    dsp/tests/BandSpectrumTests.cpp
    dsp/tests/BarkMaskingTests.cpp
    dsp/tests/BitExactTests.cpp
    dsp/tests/CurveTests.cpp
    dsp/tests/DspModulesTests.cpp
    dsp/tests/DualResponseTests.cpp
    dsp/tests/ExtremaOlaTests.cpp
    dsp/tests/FilterTests.cpp
    dsp/tests/GainTests.cpp
    dsp/tests/GrainEngineTests.cpp
    dsp/tests/LastValueTests.cpp
    dsp/tests/LoopMathTests.cpp
    dsp/tests/MotionTests.cpp
    dsp/tests/NonlinearModTests.cpp
    dsp/tests/PartialEngineTests.cpp
    dsp/tests/ProbeTests.cpp
    dsp/tests/SampleReaderTests.cpp
    dsp/tests/ScatteringTests.cpp
    dsp/tests/SongLoopTests.cpp
    dsp/tests/SpectralEngineTests.cpp
    dsp/tests/TransportRunTests.cpp
    dsp/tests/TuningTests.cpp
    dsp/tests/VoiceTests.cpp
    dsp/tests/WdfTests.cpp
    core/tests/CorePrimitivesTests.cpp
    core/tests/DrumMapTests.cpp
    core/tests/HistoryTests.cpp
    core/tests/LaneParamsTests.cpp
    core/tests/MidiLearnTests.cpp
    core/tests/ModulationTests.cpp
    core/tests/MutateTests.cpp
    core/tests/ClickTests.cpp
    core/tests/ParamReferenceTests.cpp
    core/tests/PresetCodecTests.cpp
    core/tests/PresetJsonTests.cpp
    core/tests/PresetOrderTests.cpp
    core/tests/RenderClockTests.cpp
    core/tests/RenderQualityTests.cpp
    core/tests/SampleEngineParamsTests.cpp
    core/tests/ScalaTests.cpp
    core/tests/SweepTests.cpp
    core/tests/ValueTextTests.cpp
    plugin-host/tests/AudioFilesTests.cpp
    plugin-host/tests/CpuLoadTests.cpp
    plugin-host/tests/DryDelayTests.cpp
    plugin-host/tests/LatestRenderTests.cpp
    plugin-host/tests/PeakMeterTests.cpp
    plugin-host/tests/PlayedMidiTests.cpp
    plugin-host/tests/PresetFilesTests.cpp
    plugin-host/tests/PresetSaveTests.cpp
    plugin-host/tests/StereoBounceTests.cpp
    plugin-host/tests/TailMemoTests.cpp
    # The shared curve gestures (hba::ui::edit) need only hba_dsp, so they build here without Visage.
    visage-ui/src/movement_edit.cpp
    visage-ui/tests/CurveEditTests.cpp
    # So does the host preset menu's grouping (hba::ui::forEachPresetGroup).
    visage-ui/tests/PresetMenuTests.cpp
    # And the kit's Mutate (hba::kit::Model::mutate), which needs only the model, not a frame.
    visage-ui/src/kit/model.cpp
    visage-ui/tests/KitMutateTests.cpp
    # And the typed model every product's editor model derives from (hba::kit::TypedModel).
    visage-ui/tests/TypedModelTests.cpp
    # And a stage's Touch Play and HOLD (hba::kit::TouchAudition), all but the chips' frame.
    visage-ui/tests/TouchAuditionTests.cpp
    # And what a wheel event is worth to a control (hba::kit::WheelSteps).
    visage-ui/tests/WheelTests.cpp
    # And how a page is turned in leaves in a narrow window (hba::kit::planLeaves).
    visage-ui/tests/LeavesTests.cpp)
hba_build_for_host_only(hba_modules_tests)
target_include_directories(hba_modules_tests PRIVATE "${PROJECT_SOURCE_DIR}/visage-ui/include")
target_compile_definitions(hba_modules_tests PRIVATE HBA_PRODUCTS_DIR="${PROJECT_SOURCE_DIR}/../products")
find_package(Threads REQUIRED) # LatestRenderTests
target_link_libraries(hba_modules_tests PRIVATE hba_core_testing hba_host_core Catch2::Catch2WithMain Threads::Threads)
if(MSVC AND NOT CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "GNU")
    target_compile_options(hba_modules_tests PRIVATE /W4 /WX)
else()
    target_compile_options(hba_modules_tests PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror)
endif()
hba_require_nonblocking(hba_modules_tests)
catch_discover_tests(hba_modules_tests TEST_SPEC "~[benchmark]" DISCOVERY_MODE PRE_TEST)
# A wall-clock budget needs the machine to itself.
catch_discover_tests(hba_modules_tests TEST_SPEC "[benchmark]" DISCOVERY_MODE PRE_TEST PROPERTIES RUN_SERIAL TRUE)
