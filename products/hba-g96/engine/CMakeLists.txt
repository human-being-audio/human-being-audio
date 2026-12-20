add_library(ts_engine STATIC
    include/ts/engine.h
    src/engine.cpp
    src/halo.h)

target_include_directories(ts_engine PUBLIC include)
target_compile_features(ts_engine PUBLIC cxx_std_20)
target_link_libraries(ts_engine PUBLIC ts_core hba_dsp PRIVATE ts_warnings)
hba_require_nonblocking(ts_engine)
