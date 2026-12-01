add_library(vl_engine STATIC
    include/vl/engine.h
    src/wavetables.h
    src/shapers.h
    src/fx.h
    src/adsr.h
    src/comb.h
    src/engine.cpp)

target_include_directories(vl_engine PUBLIC include)
target_compile_features(vl_engine PUBLIC cxx_std_20)
target_link_libraries(vl_engine PUBLIC vl_core hba_dsp PRIVATE vl_warnings)
hba_require_nonblocking(vl_engine)

# Internal headers, for the unit tests of the individual DSP pieces.
add_library(vl_engine_internal INTERFACE)
target_include_directories(vl_engine_internal INTERFACE src)
target_link_libraries(vl_engine_internal INTERFACE vl_engine)
