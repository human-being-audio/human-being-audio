add_executable(pf-render render.cpp test_signal.h)
hba_build_for_host_only(pf-render)
target_link_libraries(pf-render PRIVATE pf_engine hba_core pf_warnings)
