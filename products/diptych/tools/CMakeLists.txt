add_executable(dp-render render.cpp test_signal.h)
hba_build_for_host_only(dp-render)
target_link_libraries(dp-render PRIVATE dp_engine hba_core dp_warnings)
