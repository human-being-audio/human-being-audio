add_executable(co-render render.cpp test_signal.h)
hba_build_for_host_only(co-render)
target_link_libraries(co-render PRIVATE co_engine co_warnings)
