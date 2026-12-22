add_executable(vl-render vl_render.cpp)
hba_build_for_host_only(vl-render)
target_link_libraries(vl-render PRIVATE vl_engine vl_core hba_core vl_warnings)
