add_executable(rm-render render.cpp test_signal.h)
hba_build_for_host_only(rm-render)
target_link_libraries(rm-render PRIVATE rm_engine rm_warnings)
