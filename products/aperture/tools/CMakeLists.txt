add_executable(ap-render render.cpp test_signal.h)
hba_build_for_host_only(ap-render)
target_link_libraries(ap-render PRIVATE ap_engine ap_warnings)
