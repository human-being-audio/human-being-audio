add_executable(ss-render render.cpp)
hba_build_for_host_only(ss-render)
target_link_libraries(ss-render PRIVATE ss_engine ss_warnings)
