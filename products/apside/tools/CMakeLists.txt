add_executable(aps-render render.cpp)
hba_build_for_host_only(aps-render)
target_link_libraries(aps-render PRIVATE aps_engine hba_core aps_warnings)
