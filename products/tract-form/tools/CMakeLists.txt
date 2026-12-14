add_executable(tf-render render.cpp)
hba_build_for_host_only(tf-render)
target_link_libraries(tf-render PRIVATE tf_engine hba_core tf_warnings)
