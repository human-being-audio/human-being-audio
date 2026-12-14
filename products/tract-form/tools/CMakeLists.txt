add_library(tf_offline STATIC offline.cpp)
target_include_directories(tf_offline PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
hba_build_for_host_only(tf_offline)
target_link_libraries(tf_offline PUBLIC tf_engine PRIVATE tf_warnings)

add_executable(tf-render render.cpp)
hba_build_for_host_only(tf-render)
target_link_libraries(tf-render PRIVATE tf_offline hba_core tf_warnings)
