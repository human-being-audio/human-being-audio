add_executable(hx-render render.cpp)
hba_build_for_host_only(hx-render)
target_link_libraries(hx-render PRIVATE hx_engine hba_core hx_warnings)
