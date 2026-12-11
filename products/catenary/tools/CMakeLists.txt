add_executable(ct-render render.cpp)
hba_build_for_host_only(ct-render)
target_link_libraries(ct-render PRIVATE ct_engine hba_core ct_warnings)
