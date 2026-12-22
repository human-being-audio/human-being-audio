add_executable(rc-render render.cpp test_signal.h)
hba_build_for_host_only(rc-render)
target_link_libraries(rc-render PRIVATE rc_engine rc_warnings)
