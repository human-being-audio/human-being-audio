add_library(cn_engine STATIC
    include/cn/engine.h
    include/cn/sculpt.h
    src/engine.cpp
    src/sculpt.cpp)

target_include_directories(cn_engine PUBLIC include)
target_compile_features(cn_engine PUBLIC cxx_std_20)
target_link_libraries(cn_engine PUBLIC cn_core hba_dsp PRIVATE cn_warnings)
hba_require_nonblocking(cn_engine)
