add_executable(pv-render pv_render.cpp)
hba_build_for_host_only(pv-render)
target_compile_features(pv-render PRIVATE cxx_std_20)
target_link_libraries(pv-render PRIVATE pv_engine hba_core pv_warnings)
