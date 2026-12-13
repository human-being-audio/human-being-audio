add_executable(vr-render render.cpp)
hba_build_for_host_only(vr-render)
target_link_libraries(vr-render PRIVATE vr_engine hba_core vr_warnings)
