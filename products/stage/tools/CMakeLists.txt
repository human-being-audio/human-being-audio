add_executable(st-render render.cpp)
hba_build_for_host_only(st-render)
target_link_libraries(st-render PRIVATE st_engine hba_core st_warnings)
