add_executable(sn-render render.cpp)
hba_build_for_host_only(sn-render)
target_link_libraries(sn-render PRIVATE sn_engine hba_core sn_warnings)
