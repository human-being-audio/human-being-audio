add_executable(ab_engine_tests Realtime.cpp)
hba_build_for_host_only(ab_engine_tests)
target_include_directories(ab_engine_tests PRIVATE "${PROJECT_SOURCE_DIR}" "${PROJECT_SOURCE_DIR}/engine")
target_link_libraries(ab_engine_tests PRIVATE hba_core hba_dsp Catch2::Catch2WithMain ab_warnings)
hba_require_nonblocking(ab_engine_tests)
if(HBA_RTSAN)
    hba_realtime_suite(ab_engine_tests)
else()
    catch_discover_tests(ab_engine_tests DISCOVERY_MODE PRE_TEST)
endif()

if(AB_BUILD_PLUGIN)
    add_executable(afterbar-tests
        Tests.cpp
        CaptureTests.cpp
        ScoreTests.cpp
        ProviderTests.cpp
        ProjectTests.cpp
        EditorTests.cpp
        ComposerTests.cpp
        ClipTests.cpp
        SheetTests.cpp
        StudioTests.cpp
        ContextTests.cpp
        Shots.cpp
        AboutTests.cpp
        "${HBA_STUDIO_ROOT}/modules/plugin-host/tests/AboutTests.cpp"
        AccountTests.cpp
        KitInputTests.cpp
        KitTests.cpp
        LineageTests.cpp
        WordsTests.cpp
        ../studies/Trials.cpp
        ../studies/Listening.cpp
        ../studies/Phrases.cpp)
    hba_test_input(afterbar-tests AB_README README.md)
    target_include_directories(afterbar-tests PRIVATE "${HBA_STUDIO_ROOT}/modules/plugin-host/testing/include")
    # The retired-names case reads the sources and the manual, where a message only an event shows is written.
    target_compile_definitions(afterbar-tests PRIVATE AB_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
    hba_build_for_host_only(afterbar-tests)
    target_link_libraries(afterbar-tests PRIVATE Afterbar hba_core_testing Catch2::Catch2WithMain ab_warnings)
    hba_add_recall_tests(afterbar-tests)
    catch_discover_tests(afterbar-tests DISCOVERY_MODE PRE_TEST)
endif()
