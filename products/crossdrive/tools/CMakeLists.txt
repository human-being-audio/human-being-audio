add_executable(xd-render render.cpp)
hba_build_for_host_only(xd-render)
target_link_libraries(xd-render PRIVATE xd_engine hba_core xd_warnings)
