add_executable(vt-render render.cpp)
hba_build_for_host_only(vt-render)
target_link_libraries(vt-render PRIVATE vt_engine hba_core vt_warnings)
