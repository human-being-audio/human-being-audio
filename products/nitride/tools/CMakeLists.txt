add_executable(hl-render render.cpp)
hba_build_for_host_only(hl-render)
target_link_libraries(hl-render PRIVATE hl_engine hba_core hl_warnings)
