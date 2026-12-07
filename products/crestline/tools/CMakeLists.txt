add_executable(cr-render render.cpp test_signal.h)
hba_build_for_host_only(cr-render)
target_link_libraries(cr-render PRIVATE cr_engine cr_warnings)
