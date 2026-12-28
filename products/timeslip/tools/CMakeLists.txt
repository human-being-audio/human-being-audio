add_executable(tl-render render.cpp)
hba_build_for_host_only(tl-render)
target_link_libraries(tl-render PRIVATE tl_engine hba_core tl_warnings)
