add_library(vl_engine STATIC
    include/vl/engine.h
    src/wavetables.h
    src/shapers.h
    src/fx.h
    src/engine.cpp)

target_include_directories(vl_engine PUBLIC include)
target_compile_features(vl_engine PUBLIC cxx_std_20)
target_link_libraries(vl_engine PUBLIC vl_core hba_dsp PRIVATE vl_warnings)
hba_require_nonblocking(vl_engine)
