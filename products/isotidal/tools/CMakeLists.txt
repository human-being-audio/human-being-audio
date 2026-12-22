add_executable(so-render render.cpp)
hba_build_for_host_only(so-render)
target_link_libraries(so-render PRIVATE so_engine hba_core so_warnings)
