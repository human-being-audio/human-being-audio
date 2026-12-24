add_executable(sk-render render.cpp)
hba_build_for_host_only(sk-render)
target_link_libraries(sk-render PRIVATE sk_engine hba_core sk_warnings)
