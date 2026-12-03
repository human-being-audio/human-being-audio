add_executable(bn-render render.cpp)
hba_build_for_host_only(bn-render)
target_link_libraries(bn-render PRIVATE bn_engine bn_core hba_core bn_warnings)
