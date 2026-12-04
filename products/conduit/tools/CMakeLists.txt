add_executable(cd-render render.cpp)
hba_build_for_host_only(cd-render)
target_link_libraries(cd-render PRIVATE cd_engine cd_core hba_core cd_warnings)
