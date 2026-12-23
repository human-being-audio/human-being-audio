add_executable(vn-render render.cpp)
hba_build_for_host_only(vn-render)
target_link_libraries(vn-render PRIVATE vn_engine hba_core vn_warnings)
