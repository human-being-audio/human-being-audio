add_executable(wk-render render.cpp)
hba_build_for_host_only(wk-render)
target_link_libraries(wk-render PRIVATE wk_engine wk_gpu_compute hba_core wk_warnings)
