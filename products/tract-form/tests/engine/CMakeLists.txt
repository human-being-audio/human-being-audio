add_executable(tf_engine_tests
    "${PROJECT_SOURCE_DIR}/../../modules/dsp/tests/GainTests.cpp"
    "${PROJECT_SOURCE_DIR}/../../modules/dsp/tests/AdaaTests.cpp"
    "${PROJECT_SOURCE_DIR}/../../modules/dsp/tests/CurveTests.cpp"
    helpers.h
    helpers.cpp
    DspTests.cpp
    EngineTests.cpp
    BenchmarkTests.cpp
    HarmonicTests.cpp
    ModulationTests.cpp
    MotionTimingTests.cpp
    PictureTruthTests.cpp
    LevelTests.cpp
    PresetTests.cpp)
hba_build_for_host_only(tf_engine_tests)
target_link_libraries(tf_engine_tests PRIVATE tf_engine_internal tf_engine tf_core tf_analysis Catch2::Catch2WithMain
                      tf_warnings)
target_compile_definitions(tf_engine_tests PRIVATE TF_PRESETS_DIR="${PROJECT_SOURCE_DIR}/presets")
if(HBA_RTSAN)
    hba_realtime_suite(tf_engine_tests "[engine]~[benchmark]")
else()
    catch_discover_tests(tf_engine_tests TEST_SPEC "~[benchmark]" DISCOVERY_MODE PRE_TEST)
    catch_discover_tests(tf_engine_tests TEST_SPEC "[benchmark]" DISCOVERY_MODE PRE_TEST PROPERTIES RUN_SERIAL TRUE)
endif()
