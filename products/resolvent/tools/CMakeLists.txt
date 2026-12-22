add_executable(cn-render render.cpp)
hba_build_for_host_only(cn-render)
target_link_libraries(cn-render PRIVATE cn_engine cn_core hba_core cn_warnings)
