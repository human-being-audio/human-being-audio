add_executable(ts-render render.cpp)
hba_build_for_host_only(ts-render)
target_link_libraries(ts-render PRIVATE ts_engine hba_core ts_warnings)
